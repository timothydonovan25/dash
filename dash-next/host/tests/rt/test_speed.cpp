#include <chrono>
#include <cstdlib>
#include "gear.h"
#include "speed.h"
#include "test.h"
using namespace dash;

namespace {
constexpr float MPH = 2.236936f;
struct Bike {                                   // 1 kHz world: true speed, wheel factors, sensors that may die
    Speed s;
    Settings set;
    int64_t now = 10'000'000;
    double v = 0, a = 0;                        // m/s
    double f_ratio = 1, r_ratio = 1;            // wheel speed / road speed
    bool f_dead = false, r_dead = false, imu = true, has_gps = false;
    int gps_hz = 10;
    float pitch = 0;
    double fa = 0, ra = 0, true_mm = 0;
    int64_t next_gps = 0;
    SpeedState o{};
    float low = 1e9f, high = 0;
    Bike() { s.configure(set); }
    void ms(int n) {
        while (n--) {
            now += 1000;
            v = std::fmax(0.0, v + a * 1e-3);
            true_mm += v;
            wheel(fa, v * f_ratio, set.front_circ_mm, set.front_magnets, false, f_dead);
            wheel(ra, v * r_ratio, set.rear_circ_mm, set.rear_magnets, true, r_dead);
            if (has_gps && now >= next_gps) {
                next_gps = now + 1'000'000 / gps_hz;
                GpsState g{};
                g.fix = true; g.rx_us = now; g.fix_us = now - 100'000; g.hdop = 1;
                g.speed_mph = float(std::fmax(0.0, v - a * 0.1) * MPH) + float(rand() % 100) * 0.005f;
                s.gps(g);
            }
            o = s.step(now, {imu, float(v > 0 ? a : 0) + 0.2f, pitch});    // with a bias
            low = std::fmin(low, o.fused_mph);
            high = std::fmax(high, o.fused_mph);
        }
    }
    void wheel(double& phase, double speed, int circ, int mag, bool rear, bool dead) {
        const double step = speed * 1e-3 / (circ * 1e-3 / mag);
        phase += step;
        if (phase >= 1) { phase -= 1; if (!dead) s.edge(rear, now - int64_t(phase / step * 1000)); }
    }
    void speed_up(double to, double acc = 4) { a = acc; ms(int((to - v) / acc * 1000)); a = 0; ms(500); }
    void watch() { low = 1e9f; high = 0; }
};
}
TEST(speed_constant) {
    for (double v : {2.0, 10.0, 30.0}) {
        Bike b;
        b.speed_up(v);
        b.watch();
        b.ms(5000);
        CHECK_NEAR(b.low, v * MPH, 0.6);
        CHECK_NEAR(b.high, v * MPH, 0.6);
        CHECK(b.o.shown_source == SpeedSource::Front);
        CHECK_NEAR(b.o.shown_mph, v * MPH, 0.3);
        CHECK_NEAR(b.o.rear.mph, v * MPH, 0.3);
        CHECK_NEAR(b.o.front_slip_pct, 0, 4);
    }
}
TEST(speed_standstill_adds_no_distance) {
    Bike b;
    b.has_gps = true;
    b.ms(60'000);
    CHECK(b.o.distance_mm == 0 && b.o.shown_mph == 0 && b.o.fused_mph == 0);
    b.speed_up(10);
    b.a = -5;
    b.ms(6000);
    b.a = 0;
    const uint64_t d = b.o.distance_mm;
    b.ms(60'000);
    CHECK(b.o.distance_mm == d && b.o.front.alive && b.o.rear.alive);
}
TEST(speed_distance_is_right) {
    Bike b;
    b.speed_up(15);
    b.ms(60'000);
    CHECK_NEAR(double(b.o.distance_mm), b.true_mm, b.true_mm * 0.01);
}
TEST(speed_braking_to_zero) {
    for (bool imu : {true, false}) {
        Bike b;
        b.imu = imu;
        b.has_gps = true;
        b.gps_hz = 1;
        b.speed_up(20);
        b.a = -8;
        double worst = 0;
        while (b.v > 0) { b.ms(1); if (b.v > 1) worst = std::fmax(worst, std::fabs(b.o.fused_mph / MPH - b.v)); }
        CHECK_NEAR(worst, 0, imu ? 0.6 : 1.7);
        b.a = 0;
        b.ms(1700);
        CHECK(b.o.fused_mph == 0 && b.o.shown_mph == 0);
        b.ms(5000);
        CHECK(b.o.fused_mph == 0);
    }
}
TEST(speed_wheelie_front_slows) {
    Bike b;
    b.speed_up(12);
    b.pitch = 35;
    b.watch();
    for (int i = 0; i < 40; i++) { b.f_ratio -= 0.02; b.ms(100); }
    CHECK_NEAR(b.low, 12 * MPH, 2);
    CHECK_NEAR(b.o.fused_mph, 12 * MPH, 1.5);
    CHECK(b.o.shown_source == SpeedSource::Fused && b.o.front_slip_pct < -50);
    b.pitch = 0;
    b.f_ratio = 1;
    b.ms(1500);
    CHECK(b.o.shown_source == SpeedSource::Front && b.o.front.alive);
}
TEST(speed_locked_rear) {
    Bike b;
    b.speed_up(15);
    b.a = -4;
    b.r_ratio = 0;
    b.ms(1500);
    CHECK_NEAR(b.o.fused_mph, b.v * MPH, 1.5);
    CHECK(b.o.rear.alive && b.o.rear_slip_pct < -80);
    b.r_ratio = 0.5;                                    // half locked: turns too slowly
    b.ms(500);
    CHECK_NEAR(b.o.fused_mph, b.v * MPH, 1.5);
}
TEST(speed_front_locking_under_braking) {
    Bike b;
    b.speed_up(15);
    b.a = -6;
    b.f_ratio = 0.5;
    b.ms(700);
    CHECK_NEAR(b.o.fused_mph, b.v * MPH, 1.8);
}
TEST(speed_wheelspin) {
    Bike b;
    b.speed_up(8);
    b.a = 2;
    b.r_ratio = 1.8;
    b.watch();
    b.ms(2000);
    CHECK_NEAR(b.o.fused_mph, b.v * MPH, 1.5);
    CHECK(b.o.rear_slip_pct > 60 && b.o.shown_source == SpeedSource::Front);
}
TEST(speed_one_dead_from_the_start_never_holds_zero) {
    for (bool rear : {false, true})
        for (bool gps : {false, true})
            for (bool imu : {false, true}) {
                Bike b;
                (rear ? b.r_dead : b.f_dead) = true;
                b.has_gps = gps;
                b.imu = imu;
                b.a = 3;
                b.ms(1500);                             // 4.5 m/s
                CHECK_NEAR(b.o.fused_mph, b.v * MPH, 1.5);
                CHECK_NEAR(b.o.shown_mph, b.v * MPH, 1.5);
                b.ms(1500);
                b.a = 0;
                b.watch();
                b.ms(30'000);
                CHECK_NEAR(b.low, b.v * MPH, 1.2);
                CHECK_NEAR(b.high, b.v * MPH, 1.2);
                CHECK(!(rear ? b.o.rear : b.o.front).alive && (rear ? b.o.front : b.o.rear).alive);
                CHECK(b.o.shown_source == (rear ? SpeedSource::Front : SpeedSource::Fused));
            }
}
TEST(speed_one_dies_at_speed) {
    for (bool rear : {false, true}) {
        Bike b;
        b.speed_up(20);
        (rear ? b.r_dead : b.f_dead) = true;
        b.watch();
        b.ms(10'000);
        CHECK_NEAR(b.low, 20 * MPH, 1.2);
        CHECK_NEAR(b.o.shown_mph, 20 * MPH, 1.2);
        b.s.edge(rear, b.now);                          // one stray edge is not a cure
        b.ms(1);
        CHECK(!(rear ? b.o.rear : b.o.front).alive);
        (rear ? b.r_dead : b.f_dead) = false;           // heals
        b.ms(1500);
        CHECK(b.o.front.alive && b.o.rear.alive);
    }
}
TEST(speed_both_dead_with_gps) {
    for (int hz : {1, 10}) {
        Bike b;
        b.f_dead = b.r_dead = b.has_gps = true;
        b.gps_hz = hz;
        b.a = 2;
        b.ms(5000);
        b.a = 0;
        b.ms(4000);
        CHECK_NEAR(b.o.fused_mph, 10 * MPH, 1.5);
        CHECK_NEAR(b.o.shown_mph, 10 * MPH, 1.5);
        CHECK(b.o.shown_source == SpeedSource::Gps);
        const uint64_t d = b.o.distance_mm;
        b.ms(10'000);
        CHECK_NEAR(double(b.o.distance_mm - d), 100'000, 5000);
        b.has_gps = false;                              // everything gone: unknown, not 0
        b.ms(3000);
        CHECK(b.o.shown_source == SpeedSource::None && !b.o.fused_valid);
    }
}
TEST(speed_wandering_fix_at_standstill) {          // under trees or just after a cold start
    Bike b;
    b.ms(5000);
    for (int i = 0; i < 100; i++) {
        b.ms(100);
        GpsState g{};
        g.fix = true, g.rx_us = b.now, g.fix_us = b.now - 100'000, g.hdop = 6, g.speed_mph = 5;
        b.s.gps(g);
    }
    CHECK(b.o.front.alive && b.o.rear.alive && b.o.shown_mph == 0 && b.o.distance_mm == 0);
}
TEST(speed_gps_lost_changes_nothing) {
    Bike b;
    b.has_gps = true;
    b.speed_up(15);
    b.has_gps = false;
    b.watch();
    b.ms(10'000);
    CHECK_NEAR(b.low, 15 * MPH, 0.6);
    CHECK_NEAR(b.high, 15 * MPH, 0.6);
}
TEST(speed_contact_bounce) {
    Bike b;
    b.speed_up(10);
    b.watch();
    for (int i = 0; i < 3000; i++) {
        b.ms(1);
        if (i % 7 == 0) { b.s.edge(false, b.o.front.edge_us + 900); b.s.edge(true, b.o.rear.edge_us + 1500); }
    }
    CHECK_NEAR(b.low, 10 * MPH, 0.6);
    CHECK_NEAR(b.high, 10 * MPH, 0.6);
    CHECK_NEAR(b.o.front.mph, 10 * MPH, 0.3);
}
TEST(speed_uneven_magnets_do_not_flicker) {
    Speed s;
    Settings set;
    s.configure(set);
    int64_t t = 1'000'000;
    float lo = 1e9f, hi = 0;
    for (int i = 0; i < 600; i++) {
        t += 17750 + (i % 6 == 0 ? 530 : i % 6 == 1 ? -530 : 0);   // 20 m/s; one magnet 3 % off (11 mm)
        s.edge(false, t);
        const auto& o = s.step(t, {});
        if (i > 20) { lo = std::fmin(lo, o.front.mph); hi = std::fmax(hi, o.front.mph); }
    }
    CHECK_NEAR(hi - lo, 0, 1.0);
}
TEST(gear_table_clutch_neutral) {
    Gear g;
    Settings s;
    int64_t t = 1'000'000;
    GearState o{};
    auto run = [&](int ms, bool n, int rpm, float mph, bool alive = true) {
        while (ms--) o = g.update(t += 1000, n, rpm, Wheel{mph, t, 1, alive}, s);
    };
    const int32_t table[5] = {420, 290, 215, 165, 130};
    for (int i = 0; i < 5; i++)
        for (float slip : {0.95f, 1.0f, 1.05f}) {
            run(200, false, int(float(table[i]) * 20 * slip), 20);
            CHECK(o.gear == i + 1);
        }
    run(400, false, 1500, 40);                          // clutch in: engine idles
    CHECK(o.gear == -1);
    run(200, false, 165 * 40, 40);
    CHECK(o.gear == 4);
    run(100, false, 1500, 40);                          // short clutch pull: gear stays
    CHECK(o.gear == 4);
    run(400, false, 1500, 0);                           // standing with the clutch in
    CHECK(o.gear == -1 && !o.neutral);
    run(10, true, 1500, 0);                             // the switch chatters
    CHECK(!o.neutral);
    run(30, true, 1500, 0);
    CHECK(o.gear == 0 && o.neutral);
    run(30, false, 1500, 0);
    CHECK(o.gear == -1);
    run(400, false, 4300, 20, false);                   // rear sensor dead
    CHECK(o.gear == -1);
}
TEST(speed_cost) {
    Bike b;
    b.speed_up(15);
    const auto a = std::chrono::steady_clock::now();
    float sum = 0;
    for (int i = 0; i < 1'000'000; i++) sum += b.s.step(b.now += 10, {true, 0, 0}).fused_mph;
    const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - a).count() / 1e6;
    printf("measured on the host: Speed::step %.0f ns (%d)\n", ns, sum > 0);
}
