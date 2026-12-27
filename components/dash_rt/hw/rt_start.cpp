// The RT task: IMU, wheels, speed, gear. It wakes on the 1 kHz tick, on each wheel edge and on each IMU sample.
#include "driver/gpio.h"
#include "esp_task_wdt.h"
#include "dash/health.h"
#include "dash/latency.h"
#include "dash/pins.h"
#include "dash/tasks.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "attitude.h"
#include "gear.h"
#include "rt_hw.h"
#include "speed.h"

namespace dash {
static Speed s_speed;
static Gear s_gear;
static Attitude s_att;
static Settings s_set;
static std::atomic<bool> s_level, s_reset_peaks;

static void tune(const TuneRecord& r) {
    if (g_tune_on.load(std::memory_order_relaxed) && !g_tune_rt.push(r)) g_tune_lost.fetch_add(1, std::memory_order_relaxed);
}
static void event(int64_t now, EventId id, uint32_t arg) {
    tune({uint32_t(now), TuneType::Event, 0, {int16_t(id), int16_t(arg)}});
}

static void wheel_health(Dev d, const Wheel& w) {
    if (!w.alive) health_set(d, DevState::Fault, Reason::Quiet);
    else if (w.edges) health_set(d, DevState::Ok);
}
static void speed_cycle(int64_t now, const Motion& m) {
    static uint32_t gps_seq;
    static float woken_mph;
    static int8_t woken_gear;
    if (g_gps.seq() != gps_seq) {
        GpsState g;
        gps_seq = g_gps.read(g);
        s_speed.gps(g);
    }
    int64_t edge = 0;
    for (WheelEdge e; g_wheel_edges.pop(e);) {
        s_speed.edge(e.rear, e.t_us);
        if (!edge) edge = e.t_us;
    }
    const SpeedState& s = s_speed.step(now, m);
    g_speed.publish(s);
    if (edge) probe(Probe::SpeedEdge, now_us() - edge);
    const GearState& g = s_gear.update(now, gpio_get_level(gpio_num_t(pin::NEUTRAL)) == 0, g_tach.get().rpm, s.rear, s_set);
    g_gear.publish(g);
    // The digits show whole mph: wake the display for a quarter of one
    const float d = s.shown_mph - woken_mph;
    if (d > 0.25f || d < -0.25f || (s.shown_mph == 0 && d != 0) || g.gear != woken_gear) {
        woken_mph = s.shown_mph;
        woken_gear = g.gear;
        ui_wake();
    }
    wheel_health(Dev::WheelFront, s.front);
    wheel_health(Dev::WheelRear, s.rear);

    static int64_t tuned;
    static int8_t tuned_gear;
    if (now - tuned >= 20'000) {
        tuned = now;
        auto x100 = [](float mph) { return int16_t(mph * 100); };
        const GpsState gps = g_gps.get();
        tune({uint32_t(now), TuneType::Speed, 0,
              {x100(s.front.mph), x100(s.rear.mph), x100(s.fused_mph), x100(gps_fresh(gps, now) ? gps.speed_mph : 0)}});
    }
    if (g.gear != tuned_gear) event(now, EventId::Gear, uint32_t(tuned_gear = g.gear));
}
static void attitude_cycle(const ImuSample& i) {
    static float woken_lean;
    const SpeedState v = g_speed.get();
    const bool flying = s_att.state().airborne;
    if (s_reset_peaks.exchange(false, std::memory_order_relaxed)) s_att.reset_peaks();
    const AttitudeState& a = s_att.sample(i.raw, i.t_us, v.fused_mph / 2.236936f, v.fused_valid);
    g_attitude.publish(a);
    probe(Probe::ImuAge, now_us() - i.t_us);
    const int16_t* c = i.raw.acc;
    const int16_t* w = i.raw.gyro;
    tune({uint32_t(i.t_us), TuneType::Imu, 0, {c[0], c[1], c[2], w[0], w[1], w[2], i.temp}});
    if (a.airborne != flying)
        event(i.t_us, a.airborne ? EventId::Takeoff : EventId::Landing, a.airborne ? 0 : a.airtime_ms < 32767 ? a.airtime_ms : 32767);
    const float d = a.lean_deg - woken_lean;
    if (d > 0.5f || d < -0.5f) { woken_lean = a.lean_deg; ui_wake(); }
}
// The rider asked for "calibrate level": wait up to 3 s for a quiet second.
static void level_cycle(int64_t now) {
    static int64_t until;
    if (s_level.exchange(false, std::memory_order_relaxed)) until = now + 3'000'000;
    if (now > until) return;
    int32_t lean, pitch;
    if (!s_att.level(lean, pitch)) return;
    until = 0;
    settings_set(SetId::lean_zero_cdeg, lean);
    settings_set(SetId::pitch_zero_cdeg, pitch);
}
static void publish_errors(int64_t now) {
    static BusErrors old;
    BusErrors e{};
    e.lamp_i2c = g_lamp_errors.load(std::memory_order_relaxed);
    e.pod_i2c = g_pod_errors.load(std::memory_order_relaxed);
    e.pod_resets = g_pod_resets.load(std::memory_order_relaxed);
    e.imu_spi = g_imu_errors.load(std::memory_order_relaxed);
    e.imu_missed = g_imu_missed.load(std::memory_order_relaxed);
    g_bus_errors.publish(e);
    if (e.lamp_i2c != old.lamp_i2c) event(now, EventId::LampErrors, e.lamp_i2c);
    if (e.pod_i2c != old.pod_i2c) event(now, EventId::PodErrors, e.pod_i2c);
    if (e.imu_spi != old.imu_spi) event(now, EventId::ImuErrors, e.imu_spi);
    old = e;
}

static void rt_task(void*) {
    gpio_config_t n{};
    n.pin_bit_mask = 1ULL << pin::NEUTRAL;
    n.mode = GPIO_MODE_INPUT;
    n.pull_up_en = GPIO_PULLUP_ENABLE;
    gpio_config(&n);
    rt_irq_init();
    imu_init();
    esp_task_wdt_add(nullptr);
    uint32_t set_seq = g_settings.read(s_set);
    s_speed.configure(s_set);
    s_att.configure(s_set.lean_zero_cdeg, s_set.pitch_zero_cdeg);
    int64_t next_s = 0;
    for (;;) {
        uint32_t why = 0;
        xTaskNotifyWait(0, UINT32_MAX, &why, pdMS_TO_TICKS(100));
        esp_task_wdt_reset();
        ImuSample i;
        if ((why & WAKE_IMU) && imu_read(i)) {
            attitude_cycle(i);
            g_imu_temp_c.store(float(i.temp) / 132.48f + 25, std::memory_order_relaxed);
        }
        if (!(why & (WAKE_TICK | WAKE_WHEEL))) continue;
        const int64_t now = now_us();
        if (g_settings.seq() != set_seq) {
            set_seq = g_settings.read(s_set);
            s_speed.configure(s_set);
            s_att.configure(s_set.lean_zero_cdeg, s_set.pitch_zero_cdeg);
        }
        if (!imu_poll(now) && s_att.state().valid) {
            s_att.lost(now);
            g_attitude.publish(s_att.state());
            ui_wake();
        }
        const AttitudeState& a = s_att.state();
        speed_cycle(now, {a.valid, s_att.accel_mps2(), a.pitch_deg});
        level_cycle(now);
        if (now >= next_s) {
            next_s = now + 1'000'000;
            publish_errors(now);
        }
    }
}
void rt_start() {
    spi_init();
    xTaskCreatePinnedToCore(rt_task, task::RT.name, task::RT.stack, nullptr, task::RT.priority, nullptr, task::RT.core);
    pod_start();
}
void rt_command(RtCommand c) {
    switch (c) {
    case RtCommand::LampTest: rt_lamp_test(); break;
    case RtCommand::CalibrateLevel: s_level.store(true, std::memory_order_relaxed); break;
    case RtCommand::ResetPeaks: s_reset_peaks.store(true, std::memory_order_relaxed); break;
    }
}
}  // namespace dash
