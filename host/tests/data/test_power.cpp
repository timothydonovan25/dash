#include "power.h"
#include "test.h"
using namespace dash;

// Feeds a constant level; returns the ms at which the flag first became `want`, or -1.
static int feed(KeyOff& k, int32_t mv, int ms, bool want) {
    int at = -1;
    for (int i = 1; i <= ms; i++)
        if (k.step(mv) == want && at < 0) at = i;
    return at;
}
TEST(power_divider) {
    CHECK_NEAR(battery_mv(2300, 0), 12707, 2);
    CHECK_NEAR(battery_mv(800, 350), 4770, 2);
}
TEST(keyoff_filter_decay_from_12v6) {
    KeyOff k;
    feed(k, 12600, 100, true);
    // 1.8 ms input filter, 1 ms averages
    int at = -1;
    for (int ms = 0; ms < 10 && at < 0; ms++) {
        double sum = 0;
        for (int i = 0; i < 20; i++) sum += 12600 * std::exp(-(ms + i / 20.0) / 1.8);
        if (k.step(int(sum / 20))) at = ms + 1;
    }
    printf("  key-off flag %d ms after the supply stops (computed)\n", at);
    CHECK(at == 3 || at == 2);
    CHECK(feed(k, 0, 100, false) == -1);                       // stays set through the hold-up time
}
TEST(keyoff_crank_dip_recovers) {
    KeyOff k;
    feed(k, 12500, 100, true);
    CHECK(feed(k, 7000, 300, true) == KeyOff::FAIL_MS);
    CHECK(feed(k, 10500, 100, false) == KeyOff::GOOD_MS);
    CHECK(feed(k, 0, 10, true) == KeyOff::FAIL_MS);            // armed again
}
TEST(keyoff_slow_sag_and_long_low_supply) {
    KeyOff k;
    feed(k, 12000, 100, true);
    int raised = 0;
    for (int mv = 12000; mv > 8000; mv--) raised += k.step(mv);   // 1 V/s
    CHECK(raised == KeyOff::GIVE_UP_MS);                       // once, then the display comes back
    CHECK(feed(k, 8000, 5000, true) == -1);
}
TEST(keyoff_usb_start_and_noise) {
    KeyOff k;
    CHECK(feed(k, 4700, 5000, true) == -1);                    // USB never was a sound supply
    feed(k, 12000, 50, true);
    int raised = 0;
    for (int i = 0; i < 5000; i++) raised += k.step(i & 1 ? 8900 : 9100);   // single samples below
    CHECK(raised == 0);
    int edges = 0;
    bool was = false;
    for (int i = 0; i < 5000; i++) {                           // 10 Hz ripple across both limits' lower part
        const bool f = k.step(i / 50 & 1 ? 8800 : 9300);
        edges += f && !was;
        was = f;
    }
    CHECK(edges == 1);
}
struct Bike {
    PowerMonitor m;
    PowerState s{};
    int64_t t = 0;
    void run(int tenths, int avg, int low, int rpm) {
        while (tenths--) s = m.step(t += 100'000, avg, low, rpm, 15200);
    }
};
TEST(power_start_crank_charge) {
    Bike b;
    b.run(2, 12650, 12600, 0);
    CHECK(b.s.kind == SupplyKind::Unknown);
    b.run(30, 12650, 12600, 0);
    CHECK(b.s.kind == SupplyKind::Bike);
    CHECK_NEAR(b.s.rest_v, 12.65, 0.02);
    b.run(5, 10200, 9800, 0);
    b.run(3, 10500, 10100, 300);
    b.run(20, 13500, 13400, 1500);
    CHECK_NEAR(b.s.rest_v, 12.65, 0.02);
    CHECK_NEAR(b.s.crank_min_v, 9.8, 0.01);
    CHECK(b.s.charge_v == 0 && b.s.verdict == BatteryVerdict::Good);
    b.run(80, 14200, 14100, 4000);
    CHECK_NEAR(b.s.charge_v, 14.2, 0.02);
    CHECK(b.s.verdict == BatteryVerdict::Good);
    b.run(100, 15600, 15500, 4000);
    CHECK(b.s.verdict == BatteryVerdict::Overcharging);
    b.run(100, 12400, 12300, 4000);
    CHECK(b.s.verdict == BatteryVerdict::NotCharging);
}
TEST(power_weak_bad_and_usb) {
    Bike b;
    b.run(20, 12500, 12500, 0);
    b.run(5, 9000, 7200, 0);                                   // dips below 8 V but not to USB
    CHECK(b.s.kind == SupplyKind::Bike && b.s.verdict == BatteryVerdict::Bad);
    Bike w;
    w.run(20, 12100, 12100, 0);
    CHECK(w.s.verdict == BatteryVerdict::Weak);
    w.run(10, 4700, 4600, 0);                                  // key off, USB still in
    CHECK(w.s.kind == SupplyKind::Usb && w.s.rest_v == 0 && w.s.verdict == BatteryVerdict::Unknown);
    CHECK_NEAR(w.s.volts, 4.7, 0.001);
}
TEST(power_sag_with_the_engine_running_is_not_cranking) {
    Bike b;
    b.run(8, 12600, 12600, 0);
    CHECK(b.s.rest_v == 0 && b.s.verdict == BatteryVerdict::Unknown);   // not settled yet
    b.run(20, 12600, 12600, 0);
    b.run(5, 11000, 10000, 300);
    b.run(20, 13500, 13400, 1500);
    b.run(5, 9000, 8500, 1500);
    CHECK_NEAR(b.s.crank_min_v, 10, 0.01);
    CHECK_NEAR(b.s.rest_v, 12.6, 0.02);
    b.run(40, 14200, 14100, 4000);
    CHECK(b.s.charge_v == 0);                                  // needs 5 s of charging
    b.run(20, 14200, 14100, 4000);
    CHECK(b.s.charge_v > 13);
}
