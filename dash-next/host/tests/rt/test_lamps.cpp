#include <chrono>
#include "lamps.h"
#include "test.h"
using namespace dash;

static int full(const LampState& s) { int n = 0; for (auto p : s.pwm) n += p == Lamps::FULL; return n; }
static Lamps make(Settings s = {}) { Lamps l; l.configure(s); return l; }

TEST(lamps_sequence) {
    Lamps l = make();
    int64_t t = 1'000'000;
    CHECK(l.update(0, t).lit == 0 && full(l.update(0, t)) == 0);
    CHECK(l.update(5999, t).lit == 0);
    int last = 0;
    for (int rpm = 6000; rpm <= 8500; rpm += 10) {
        const auto& s = l.update(rpm, t += 1000);
        CHECK(s.lit >= last && s.lit <= last + 1);
        for (int i = 0; i < 8; i++) CHECK((s.pwm[i] == Lamps::FULL) == (i < s.lit));
        last = s.lit;
    }
    CHECK(last == 8 && !l.update(8500, t).flashing);
    Lamps m = make();
    CHECK(m.update(6000, t).lit == 1);
    CHECK(m.update(8399, t).lit == 7);
    CHECK(m.update(8400, t).lit == 8);
}
TEST(lamps_hysteresis) {
    Lamps l = make();
    int64_t t = 1'000'000;
    CHECK(l.update(6000, t).lit == 1);
    CHECK(l.update(5880, t).lit == 1);
    CHECK(l.update(5879, t).lit == 0);
    CHECK(l.update(5999, t).lit == 0);
}
TEST(lamps_fade_in) {
    Lamps l = make();
    int last = -1;
    for (int rpm = 5600; rpm < 6000; rpm += 10) {
        const int p = l.update(rpm, 1000).pwm[0];
        CHECK(p >= last && p <= 100);
        last = p;
    }
    CHECK(last > 80);
    CHECK(l.update(5600, 1000).pwm[0] == 0);
}
TEST(lamps_flash) {
    Lamps l = make();
    int64_t t = 5'000'000;
    CHECK(!l.update(8800, t).flashing);
    CHECK(l.update(8801, t).flashing && full(l.update(8801, t)) == 8);    // starts lit
    int on = 0;
    for (int i = 0; i < 1000; i++) on += full(l.update(8900, t + i * 1000)) == 8;
    CHECK_NEAR(on, 500, 1);
    CHECK(l.update(8700, t).flashing);                                    // hysteresis
    CHECK(!l.update(8600, t).flashing);
}
TEST(lamps_peak_hold) {
    Lamps l = make();
    const int64_t t = 1'000'000;
    l.update(7100, t);                                                    // four lamps
    const auto& s = l.update(3000, t + 1000);
    CHECK(s.lit == 0 && s.pwm[3] == Lamps::FULL && full(s) == 1);
    CHECK(full(l.update(3000, t + 499'000)) == 1);
    CHECK(full(l.update(3000, t + 500'000)) == 0);
    Settings none;
    none.peak_hold_ms = 0;
    Lamps m = make(none);
    m.update(7100, t);
    CHECK(full(m.update(3000, t + 1000)) == 0);
}
TEST(lamps_test_pattern_and_end) {
    Lamps l = make();
    const int64_t t = 1'000'000;
    l.test(t);
    CHECK(full(l.update(0, t)) == 1 && l.update(0, t).pwm[0] == Lamps::FULL);
    CHECK(l.update(0, t + 750'000).pwm[7] == Lamps::FULL);
    CHECK(full(l.update(0, t + 1'000'000)) == 8);
    CHECK(full(l.update(0, t + Lamps::TEST_US)) == 0);
}
TEST(lamps_output_limits) {
    CHECK(lamp_output(254, 100, false) == 254 && lamp_output(254, 100, true) == 96);
    CHECK(lamp_output(254, 5, false) == 12 && lamp_output(254, 5, true) == 12);
    CHECK(lamp_output(100, 100, true) < 40 && lamp_output(0, 100, false) == 0);
    for (int p = 0; p < 255; p++) for (int b = 5; b <= 100; b += 5) CHECK(lamp_output(uint8_t(p), b, true) <= 96);
}
TEST(lamps_extreme_settings) {
    Settings s;
    s.first_lamp_rpm = 14000; s.lamp_span_rpm = 200; s.lamp_hyst_rpm = 500; s.flash_rpm = 1000;
    Lamps l = make(s);
    for (int rpm = 0; rpm < 20000; rpm += 7) l.update(rpm, rpm * 1000);
    for (int rpm = 20000; rpm >= 0; rpm -= 7) l.update(rpm, 40'000'000 - rpm * 1000);
    CHECK(l.update(0, 50'000'000).lit == 0);
}
TEST(lamps_cost) {
    Lamps l = make();
    const auto a = std::chrono::steady_clock::now();
    uint32_t sum = 0;
    for (int i = 0; i < 1'000'000; i++) sum += l.update(5000 + (i & 4095), i).pwm[3];
    const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - a).count() / 1e6;
    printf("measured on the host: Lamps::update %.0f ns (%u)\n", ns, unsigned(sum & 1));
}
