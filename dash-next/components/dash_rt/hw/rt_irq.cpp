// The tach-to-lamp path, wheel edges and the 1 kHz tick, all at interrupt level 3 on core 1.
#include "driver/gpio.h"
#include "driver/gpio_filter.h"
#include "driver/gptimer.h"
#include "driver/mcpwm_cap.h"
#include "esp_attr.h"
#include "hal/mcpwm_ll.h"
#include "dash/health.h"
#include "dash/latency.h"
#include "dash/pins.h"
#include "dash/ride.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "lamps.h"
#include "rt_hw.h"
#include "tach.h"

namespace dash {
Ring<WheelEdge, 64> g_wheel_edges;
TaskHandle_t g_rt_task;

static constexpr int GROUP = 0;
static mcpwm_dev_t* const MCPWM = MCPWM_LL_GET_HW(GROUP);
static mcpwm_cap_channel_handle_t s_chan[3];   // by Edge; the driver numbers its channels in this order
static uint32_t s_ticks_per_us;
static uint32_t s_cap_zero;                    // capture count at now_us() == 0, modulo 2^32

static std::atomic<uint32_t> s_ticks;
static std::atomic<bool> s_backlight, s_lamp_test;
static Tach s_tach;
static Lamps s_lamps;
static Settings s_set;
static uint32_t s_set_seq;
static int32_t s_woken_rpm;
static LampState s_shown;

struct Input {
    int64_t last_any, last_good;
    uint32_t rejects;                          // in a row
    int64_t masked_until;                      // edge storm: interrupt off until then, 0 = on
};
static Input s_in[3];
static int64_t s_storm_us;

// Both clocks come from the same crystal, so one offset holds forever. The lateness is a small
// difference modulo 2^32, so the wrap of the capture counter (every 107 s) does not matter.
static IRAM_ATTR int64_t edge_time(uint32_t cap, int64_t now) {
    const int32_t late = int32_t(uint32_t(now) * s_ticks_per_us + s_cap_zero - cap);
    return late <= 0 ? now : now - uint32_t(late) / s_ticks_per_us;
}
static IRAM_ATTR void mask(int ch, bool off) {
    mcpwm_ll_intr_enable(MCPWM, MCPWM_LL_EVENT_CAPTURE(ch), !off);
}
static IRAM_ATTR void tune_edge(TuneType type, int64_t t, int64_t last, bool accepted) {
    if (!g_tune_on.load(std::memory_order_relaxed)) return;
    const uint32_t dt = last ? uint32_t(t - last) : 0;
    TuneRecord r{};
    r.t_us = uint32_t(t);
    r.type = type;
    r.v[0] = int16_t(dt & 0xffff);
    r.v[1] = int16_t(dt >> 16);
    r.v[2] = accepted;
    if (!g_tune_isr.push(r)) g_tune_lost.fetch_add(1, std::memory_order_relaxed);
}

static IRAM_ATTR void show(int64_t now, int64_t edge_us) {
    const LampState& s = s_lamps.update(s_tach.rpm_ahead(s_set.lead_ms), now);
    uint8_t out[LAMP_OUTPUTS]{};
    if (!g_supply_failing.load(std::memory_order_relaxed)) {
        const bool usb = g_usb_power.load(std::memory_order_relaxed);
        const int32_t night = g_dim_pct.load(std::memory_order_relaxed);
        const int32_t lamp_pct = night < s_set.lamp_pct ? night : s_set.lamp_pct;
        const int32_t light_pct = night < s_set.backlight_pct ? night : s_set.backlight_pct;
        for (int i = 0; i < 8; i++) out[i] = lamp_output(s.pwm[i], lamp_pct, usb);
        if (s_backlight.load(std::memory_order_relaxed))
            out[8] = out[9] = out[10] = uint8_t(Lamps::FULL * light_pct / 100);
    }
    lamp_bus_set(out, edge_us);                // first, all the rest can wait
    bool changed = s.lit != s_shown.lit || s.flashing != s_shown.flashing;
    for (int i = 0; i < 8; i++) changed |= s.pwm[i] != s_shown.pwm[i];
    if (changed) { s_shown = s; g_lamps.publish(s); }
    // Any change at a spark may move the bar by a pixel. Between sparks rpm only sinks, 1000 times a second: there 10 is enough
    const int32_t rpm = s_tach.state().rpm, d = rpm - s_woken_rpm;
    if (changed || (edge_us && d) || d >= 10 || d <= -10 || (!rpm && d)) {
        s_woken_rpm = rpm;
        ui_wake_from_isr();
    }
}

static IRAM_ATTR bool on_tach(mcpwm_cap_channel_handle_t, const mcpwm_capture_event_data_t* e, void*) {
    const int64_t now = now_us(), t = edge_time(e->cap_value, now);
    probe(Probe::TachIsr, now - t);
    const bool good = s_tach.edge(t);
    if (good) {
        g_tach.publish(s_tach.state());
        show(now, t);
    } else if (s_tach.burst() > 8 && !s_in[0].masked_until) {  // ringing gives a few edges, a broken wire thousands
        s_in[0].masked_until = s_in[0].last_good + Tach::REFRACTORY_US;
        s_storm_us = now;
        mask(0, true);
    }
    tune_edge(TuneType::Tach, t, s_in[0].last_any, good);
    s_in[0].last_any = t;
    if (good) s_in[0].last_good = t;
    return false;
}

static constexpr int32_t WHEEL_BOUNCE_US = 200;
static IRAM_ATTR bool on_wheel(mcpwm_cap_channel_handle_t, const mcpwm_capture_event_data_t* e, void* arg) {
    Input& in = *static_cast<Input*>(arg);
    const int ch = int(&in - s_in);
    const int64_t now = now_us(), t = edge_time(e->cap_value, now);
    const bool good = !in.last_any || t - in.last_any >= WHEEL_BOUNCE_US;   // quiet before it: a new contact
    tune_edge(ch == int(Edge::Front) ? TuneType::WheelF : TuneType::WheelR, t, in.last_any, good);
    in.last_any = t;
    if (!good) {
        if (++in.rejects > 8 && !in.masked_until) { in.masked_until = now + 1; mask(ch, true); }
        return false;
    }
    in.rejects = 0;
    g_wheel_edges.push({t, ch == int(Edge::Rear)});   // full = the RT task hangs; the watchdog handles that
    BaseType_t woken = pdFALSE;
    xTaskNotifyFromISR(g_rt_task, WAKE_WHEEL, eSetBits, &woken);
    return woken;
}

static IRAM_ATTR bool on_tick(gptimer_handle_t, const gptimer_alarm_event_data_t*, void*) {
    const uint32_t n = s_ticks.load(std::memory_order_relaxed) + 1;
    s_ticks.store(n, std::memory_order_relaxed);
    const int64_t now = now_us();
    if (const uint32_t q = g_settings.seq(); q != s_set_seq) {
        s_set_seq = g_settings.read(s_set);
        s_tach.configure(s_set.turns_per_spark, s_set.tach_smooth_ms);
        s_lamps.configure(s_set);
    }
    if (s_lamp_test.exchange(false, std::memory_order_relaxed)) s_lamps.test(now);
    if (s_tach.tick(now)) g_tach.publish(s_tach.state());
    show(now, 0);
    lamp_bus_tick(now, n);

    for (int ch = 0; ch < 3; ch++) {
        if (!s_in[ch].masked_until || now < s_in[ch].masked_until) continue;
        s_in[ch].masked_until = 0;
        s_in[ch].rejects = 0;
        mcpwm_ll_intr_clear_status(MCPWM, MCPWM_LL_EVENT_CAPTURE(ch));
        mask(ch, false);
    }
    if (n % 64) {}                             // health is for people
    else if (s_storm_us && now - s_storm_us < 1'000'000) health_set(Dev::Tach, DevState::Fault, Reason::BadData);
    else if (s_tach.state().sparks) health_set(Dev::Tach, DevState::Ok);

    BaseType_t woken = pdFALSE;
    xTaskNotifyFromISR(g_rt_task, WAKE_TICK, eSetBits, &woken);
    return woken;
}

// ---- Setup, in the RT task ----
static volatile uint32_t s_cal_cap;
static volatile bool s_cal_done;
static IRAM_ATTR bool on_calibrate(mcpwm_cap_channel_handle_t, const mcpwm_capture_event_data_t* e, void*) {
    s_cal_cap = e->cap_value;
    s_cal_done = true;
    return false;
}
static bool capture_init() {
    mcpwm_cap_timer_handle_t timer;
    mcpwm_capture_timer_config_t tc{};
    tc.group_id = GROUP;
    tc.clk_src = MCPWM_CAPTURE_CLK_SRC_XTAL;
    tc.resolution_hz = 40'000'000;
    uint32_t hz = 0;
    if (mcpwm_new_capture_timer(&tc, &timer) != ESP_OK || mcpwm_capture_timer_get_resolution(timer, &hz) != ESP_OK)
        return false;
    s_ticks_per_us = hz / 1'000'000;
    if (!s_ticks_per_us || hz % 1'000'000) return false;

    const int pins[3] = {pin::TACH, pin::WHEEL_FRONT, pin::WHEEL_REAR};
    for (int i = 0; i < 3; i++) {
        gpio_config_t g{};
        g.pin_bit_mask = 1ULL << pins[i];
        g.mode = GPIO_MODE_INPUT;
        g.pull_up_en = i ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;   // Hall sensors pull to ground
        g.hys_ctrl_mode = GPIO_HYS_SOFT_ENABLE;
        gpio_config(&g);
        gpio_flex_glitch_filter_config_t f{};
        f.clk_src = GLITCH_FILTER_CLK_SRC_DEFAULT;
        f.gpio_num = gpio_num_t(pins[i]);
        f.window_width_ns = f.window_thres_ns = 500;
        gpio_glitch_filter_handle_t filter;
        if (gpio_new_flex_glitch_filter(&f, &filter) == ESP_OK) gpio_glitch_filter_enable(filter);

        mcpwm_capture_channel_config_t cc{};
        cc.gpio_num = pins[i];
        cc.intr_priority = 3;
        cc.prescale = 1;
        cc.flags.pos_edge = true;
        if (mcpwm_new_capture_channel(timer, &cc, &s_chan[i]) != ESP_OK) return false;
    }
    // Offset between the capture counter and now_us(): capture by software between two clock readings
    mcpwm_capture_event_callbacks_t cb{};
    cb.on_cap = on_calibrate;
    if (mcpwm_capture_channel_register_event_callbacks(s_chan[0], &cb, nullptr) != ESP_OK ||
        mcpwm_capture_timer_enable(timer) != ESP_OK || mcpwm_capture_timer_start(timer) != ESP_OK ||
        mcpwm_capture_channel_enable(s_chan[0]) != ESP_OK) return false;
    int64_t best = INT64_MAX;
    static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    for (int i = 0; i < 8; i++) {
        s_cal_done = false;
        portENTER_CRITICAL(&mux);
        const int64_t a = now_us();
        mcpwm_capture_channel_trigger_soft_catch(s_chan[0]);
        const int64_t b = now_us();
        portEXIT_CRITICAL(&mux);
        for (int64_t end = b + 1000; !s_cal_done && now_us() < end;) {}
        if (s_cal_done && b - a < best) {
            best = b - a;
            s_cap_zero = s_cal_cap - uint32_t(a + b) * (s_ticks_per_us / 2);
        }
    }
    if (best == INT64_MAX) return false;
    if (mcpwm_capture_channel_disable(s_chan[0]) != ESP_OK) return false;
    for (int i = 0; i < 3; i++) {
        // The driver only takes an argument that points to internal RAM
        cb.on_cap = i ? on_wheel : on_tach;
        if (mcpwm_capture_channel_register_event_callbacks(s_chan[i], &cb, &s_in[i]) != ESP_OK ||
            mcpwm_capture_channel_enable(s_chan[i]) != ESP_OK) return false;
    }
    return true;
}
void rt_irq_init() {
    g_rt_task = xTaskGetCurrentTaskHandle();
    s_set_seq = g_settings.read(s_set);
    s_tach.configure(s_set.turns_per_spark, s_set.tach_smooth_ms);
    s_lamps.configure(s_set);
    g_tach.publish(s_tach.state());
    g_lamps.publish(s_shown);
    lamp_bus_init();
    if (!capture_init()) {
        s_chan[0] = s_chan[1] = s_chan[2] = nullptr;
        health_set(Dev::Tach, DevState::Fault, Reason::BusError);
        health_set(Dev::WheelFront, DevState::Fault, Reason::BusError);
        health_set(Dev::WheelRear, DevState::Fault, Reason::BusError);
    }
    // Without the tick nothing works, so a failure here may restart the dash
    gptimer_handle_t t;
    gptimer_config_t c{};
    c.clk_src = GPTIMER_CLK_SRC_DEFAULT;
    c.direction = GPTIMER_COUNT_UP;
    c.resolution_hz = 1'000'000;
    c.intr_priority = 3;
    gptimer_alarm_config_t a{};
    a.alarm_count = 1000;
    a.flags.auto_reload_on_alarm = true;
    gptimer_event_callbacks_t cb{};
    cb.on_alarm = on_tick;
    ESP_ERROR_CHECK(gptimer_new_timer(&c, &t));
    ESP_ERROR_CHECK(gptimer_set_alarm_action(t, &a));
    ESP_ERROR_CHECK(gptimer_register_event_callbacks(t, &cb, nullptr));
    ESP_ERROR_CHECK(gptimer_enable(t));
    ESP_ERROR_CHECK(gptimer_start(t));
}
IRAM_ATTR void rt_soft_edge(Edge e) {
    if (s_chan[int(e)]) mcpwm_capture_channel_trigger_soft_catch(s_chan[int(e)]);
}
uint32_t rt_tick_count() { return s_ticks.load(std::memory_order_relaxed); }
void rt_backlight_on() { s_backlight.store(true, std::memory_order_relaxed); }
void rt_lamp_test() { s_lamp_test.store(true, std::memory_order_relaxed); }
}  // namespace dash
