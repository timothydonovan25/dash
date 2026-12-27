#include "bike.h"
#include "perf.h"
using namespace dash;

namespace {
struct Rig : Bike {
    Perf p;
    explicit Rig(int64_t t0 = 5'000'000) : Bike(t0) { popups(PopupKind::PerfBest); each = [this] { p.step(in, stop); }; }
    int32_t last(PerfId i) const { return p.state().last[int(i)]; }
    int32_t best(PerfId i) const { return p.state().best[int(i)]; }
};
double secs(double ft, double a) { return std::sqrt(2 * ft * M_PER_FT / a); }
constexpr double V30 = 30 * 0.44704, V60 = 60 * 0.44704;
}

TEST(perf_launch_times_are_interpolated) {
    Rig r;
    r.run(1.5);
    CHECK(r.p.state().phase == PerfState::Staged);
    r.run(9, 4.03);
    CHECK_NEAR(r.last(PerfId::Z30), V30 / 4.03 * 1000, 8);
    CHECK_NEAR(r.last(PerfId::Z60), V60 / 4.03 * 1000, 8);
    CHECK_NEAR(r.last(PerfId::Ft60), secs(60, 4.03) * 1000, 12);
    CHECK_NEAR(r.last(PerfId::Ft330), secs(330, 4.03) * 1000, 12);
    CHECK_NEAR(r.last(PerfId::Mile8), 0, 0);              // 660 ft takes 10 s
    r.run(3, 4.03);
    CHECK_NEAR(r.last(PerfId::Mile8), secs(660, 4.03) * 1000, 12);
    CHECK_NEAR(r.p.state().last_trap_mph, secs(660, 4.03) * 4.03 / 0.44704, 0.3);
    CHECK(popups(PopupKind::PerfBest) == 5);
    CHECK(r.p.state().phase == PerfState::Rolling);
}
TEST(perf_start_is_the_push_not_the_first_magnet) {
    Rig r;
    r.noise_g = 0.1f;                                     // a shaking engine
    r.run(3);
    // As in the speed filter: 0 until the first magnet at 0.3 m, true from the second one
    const double d0 = r.d;
    uint64_t mm = r.in.speed.distance_mm;
    r.each = [&] {
        const double m = r.d - d0;
        const bool seen = m > 0.6;
        SpeedState& s = r.in.speed;
        if (m > 0.3 && !seen) s.fused_mph *= 0.3f;
        if (m <= 0.3) s.fused_mph = 0;
        mm += uint64_t(s.fused_mph * 0.44704 * 10);
        s.distance_mm = mm;
        r.stop = r.standing.update(r.in);
        r.p.step(r.in, r.stop);
    };
    r.run(6, 5);
    CHECK_NEAR(r.last(PerfId::Z30), V30 / 5 * 1000, 60);  // 350 ms wrong without the IMU
    CHECK_NEAR(r.last(PerfId::Ft60), secs(60, 5) * 1000, 80);
}
TEST(perf_works_without_an_imu_and_with_noise) {
    Rig r;
    r.in.attitude.valid = false;
    r.noise_mph = 0.2f;
    r.run(2);
    r.run(7, 5);
    CHECK_NEAR(r.last(PerfId::Z30), V30 / 5 * 1000, 80);
    CHECK_NEAR(r.last(PerfId::Z60), V60 / 5 * 1000, 80);
}
TEST(perf_needs_a_stop_of_one_second) {
    Rig r;
    r.run(2);
    r.run(3, 5);
    const int32_t first = r.last(PerfId::Z30);
    r.to_mph(0, -6);
    r.run(0.5);
    r.run(4, 8);
    CHECK(r.last(PerfId::Z30) == first && first > 0);
}
TEST(perf_keeps_the_best_and_clears) {
    Rig r;
    for (double a : {4.0, 6.0, 5.0}) {
        r.run(2);
        r.to_mph(35, a);
        r.to_mph(0, -6);
    }
    CHECK_NEAR(r.best(PerfId::Z30), V30 / 6 * 1000, 10);
    CHECK_NEAR(r.last(PerfId::Z30), V30 / 5 * 1000, 10);
    CHECK(popups(PopupKind::PerfBest, int(PerfId::Z30)) == 2);
    r.command(RideCommand::ClearPerf);
    r.step();
    CHECK(!r.best(PerfId::Z30) && !r.last(PerfId::Z30) && !g_perf.get().best[int(PerfId::Z30)]);
}
TEST(perf_braking_is_a_distance) {
    Rig r;
    r.to_mph(70, 8);
    r.to_mph(0, -7.3);
    CHECK_NEAR(r.last(PerfId::Brake60), V60 * V60 / 2 / 7.3 / 0.3048 * 10, 8);
    CHECK_NEAR(r.last(PerfId::Brake30), V30 * V30 / 2 / 7.3 / 0.3048 * 10, 8);
}
TEST(perf_braking_that_does_not_reach_zero_or_coasting_counts_nothing) {
    Rig r;
    r.to_mph(70, 8);
    r.to_mph(20, -7);
    r.to_mph(70, 5);
    CHECK(!r.last(PerfId::Brake60) && !r.last(PerfId::Brake30));
    r.to_mph(0, -1);                                      // 0.1 g
    CHECK(!r.last(PerfId::Brake60) && !r.last(PerfId::Brake30));
    r.to_mph(40, 5);
    r.to_mph(0, -7);
    CHECK(!r.last(PerfId::Brake60) && r.last(PerfId::Brake30));
}
TEST(perf_dead_sensor_ends_the_run) {
    Rig r;
    r.run(2);
    r.run(1.5, 5);
    r.in.speed.front.alive = false;
    r.run(5, 5);
    CHECK(!r.last(PerfId::Z30) && !r.last(PerfId::Z60));
    r.to_mph(0, -7);                                      // the rear wheel alone is enough for new runs
    CHECK(r.last(PerfId::Brake60));
    r.to_mph(70, 5);
    r.run(0.1, -7);
    r.in.speed.fused_valid = false;
    r.in.commands = 0;
    const int32_t before = r.last(PerfId::Brake60);
    r.to_mph(0, -9);
    CHECK(r.last(PerfId::Brake60) == before);
}
TEST(perf_survives_a_gap_and_late_steps) {
    Rig r;
    r.run(2);
    r.run(1, 5);
    r.in.now_us += 400'000;                               // speed task stood still: do not interpolate
    r.run(6, 5);
    CHECK(!r.last(PerfId::Z30));
    RideInput none{};
    Perf p;
    for (int i = 0; i < 10; i++) { none.now_us += 10'000; p.step(none, false); }
    CHECK(p.state().phase == PerfState::Rolling);
}
