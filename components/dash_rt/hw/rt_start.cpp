// The RT task: IMU, wheels, speed, gear. It wakes on the 1 kHz tick, on each wheel edge and on each IMU sample.
#include "driver/gpio.h"
#include "dash/health.h"
#include "dash/latency.h"
#include "dash/pins.h"
#include "dash/tasks.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "gear.h"
#include "rt_hw.h"
#include "speed.h"

namespace dash {
static Speed s_speed;
static Gear s_gear;
static Settings s_set;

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
}
static void publish_errors() {
    BusErrors e{};
    e.lamp_i2c = g_lamp_errors.load(std::memory_order_relaxed);
    e.pod_i2c = g_pod_errors.load(std::memory_order_relaxed);
    e.pod_resets = g_pod_resets.load(std::memory_order_relaxed);
    g_bus_errors.publish(e);
}

static void rt_task(void*) {
    gpio_config_t n{};
    n.pin_bit_mask = 1ULL << pin::NEUTRAL;
    n.mode = GPIO_MODE_INPUT;
    n.pull_up_en = GPIO_PULLUP_ENABLE;
    gpio_config(&n);
    rt_irq_init();
    uint32_t set_seq = g_settings.read(s_set);
    s_speed.configure(s_set);
    int64_t next_s = 0;
    for (;;) {
        uint32_t why = 0;
        xTaskNotifyWait(0, UINT32_MAX, &why, pdMS_TO_TICKS(100));
        const int64_t now = now_us();
        if (g_settings.seq() != set_seq) {
            set_seq = g_settings.read(s_set);
            s_speed.configure(s_set);
        }
        if (why & (WAKE_TICK | WAKE_WHEEL)) speed_cycle(now, {});
        if (now >= next_s) {
            next_s = now + 1'000'000;
            publish_errors();
        }
    }
}
void rt_start() {
    spi_init();
    xTaskCreatePinnedToCore(rt_task, task::RT.name, task::RT.stack, nullptr, task::RT.priority, nullptr, task::RT.core);
    pod_start();
}
void rt_command(RtCommand c) {
    if (c == RtCommand::LampTest) rt_lamp_test();
}
}  // namespace dash
