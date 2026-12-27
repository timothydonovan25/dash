// Bench signals (console command `sim`): a timer interrupt on core 0 triggers the capture hardware by software,
// at exact times, so that core 1 sees edges it did not make itself.
#include "driver/gptimer.h"
#include "esp_attr.h"
#include "dash/settings.h"
#include "rt_hw.h"

namespace dash {
static std::atomic<bool> s_used;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
struct Train { uint64_t period, next; };       // us x 256; period 0 = off
static Train s_train[4];                       // tach, front, rear, false second tach edge
static bool s_second;
static uint64_t s_sweep_from, s_sweep_us;          // timer time of the start, us x 256; duration of one way in us, 0 = off
static uint64_t s_period_from, s_period_to;
static gptimer_handle_t s_timer;
static constexpr uint64_t OFF = UINT64_MAX;

// Integers only: an interrupt may not use the FPU. rpm changes evenly with time, so work in 1 / period.
static IRAM_ATTR uint64_t sweep_period(uint64_t at) {
    const uint32_t t = uint32_t(((at - s_sweep_from) >> 8) % (2 * s_sweep_us)), one = uint32_t(s_sweep_us);
    const int64_t up = t < one ? t : 2 * one - t;
    const int64_t a = int64_t((1ull << 40) / s_period_from), b = int64_t((1ull << 40) / s_period_to);
    return (1ull << 40) / uint64_t(a + (b - a) * up / one);
}
static IRAM_ATTR bool on_alarm(gptimer_handle_t t, const gptimer_alarm_event_data_t* e, void*) {
    portENTER_CRITICAL_ISR(&s_mux);
    const uint64_t now = e->count_value << 8;
    uint64_t next = now + (100'000ull << 8);   // idle: look again in 0.1 s
    for (int i = 0; i < 4; i++) {
        Train& s = s_train[i];
        if (s.next != OFF && s.next <= now) {
            rt_soft_edge(i == 3 ? Edge::Tach : Edge(i));
            if (i == 0 && s_second) s_train[3].next = s.next + (1500ull << 8);
            if (i == 0 && s_sweep_us) s.period = sweep_period(s.next);
            s.next = s.period ? s.next + s.period : OFF;
            if (s.next < now) s.next = now + s.period;   // far behind: do not catch up in a burst
        }
        if (s.next < next) next = s.next;
    }
    portEXIT_CRITICAL_ISR(&s_mux);
    gptimer_alarm_config_t a{};
    a.alarm_count = (next >> 8) + 1;
    if (a.alarm_count < e->count_value + 10) a.alarm_count = e->count_value + 10;
    gptimer_set_alarm_action(t, &a);
    return false;
}
static void start_timer(void* waiter) {        // on core 0, so the interrupt lands there
    gptimer_config_t c{};
    c.clk_src = GPTIMER_CLK_SRC_DEFAULT;
    c.direction = GPTIMER_COUNT_UP;
    c.resolution_hz = 1'000'000;
    gptimer_alarm_config_t a{};
    a.alarm_count = 1000;
    gptimer_event_callbacks_t cb{};
    cb.on_alarm = on_alarm;
    gptimer_handle_t t = nullptr;
    if (gptimer_new_timer(&c, &t) == ESP_OK) {
        if (gptimer_set_alarm_action(t, &a) == ESP_OK && gptimer_register_event_callbacks(t, &cb, nullptr) == ESP_OK &&
            gptimer_enable(t) == ESP_OK && gptimer_start(t) == ESP_OK) s_timer = t;   // else `sim` does nothing
        else gptimer_del_timer(t);
    }
    xTaskNotifyGive(TaskHandle_t(waiter));
    vTaskDelete(nullptr);
}
void rt_test_signal(const TestSignal& s) {
    s_used = true;
    if (!s_timer) {
        for (auto& t : s_train) t = {0, OFF};
        if (xTaskCreatePinnedToCore(start_timer, "sim", 4096, xTaskGetCurrentTaskHandle(), 5, nullptr, 0) != pdPASS) return;
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (!s_timer) return;
    }
    const Settings c = g_settings.get();
    // period = circumference / (speed x magnets); 1 mph = 447.04 mm/s
    auto wheel = [](int32_t mph, int32_t circ_mm, int32_t magnets) -> uint64_t {
        return mph <= 0 ? 0 : uint64_t(256e6 * circ_mm / (447.04 * mph * magnets));
    };
    const auto tach = [&](int32_t rpm) { return (60'000'000ull << 8) * uint32_t(c.turns_per_spark) / uint32_t(rpm); };
    const uint64_t p[3] = {s.rpm <= 0 ? 0 : tach(s.rpm),
                           wheel(s.front_mph, c.front_circ_mm, c.front_magnets),
                           wheel(s.rear_mph, c.rear_circ_mm, c.rear_magnets)};
    uint64_t count = 0;
    gptimer_get_raw_count(s_timer, &count);
    portENTER_CRITICAL(&s_mux);
    s_second = s.second_edge;
    s_sweep_us = s.to_rpm > 0 ? 4'000'000 : 0;
    s_sweep_from = count << 8;
    if (s_sweep_us) s_period_from = p[0], s_period_to = tach(s.to_rpm);
    s_train[3].next = OFF;
    for (int i = 0; i < 3; i++) {
        s_train[i].period = p[i];
        s_train[i].next = p[i] ? (count << 8) + p[i] : OFF;
    }
    portEXIT_CRITICAL(&s_mux);
}
void rt_test_mark_used() { s_used = true; }
bool rt_test_used() { return s_used; }
}  // namespace dash
