// Complete synthetic rides through the real code from the sensor to the feature.
#include "rig.h"
#include "dash/parts.h"
using namespace full;

namespace dash {
bool card_job(CardJob&) { return false; }
bool rt_test_used() { return false; }
struct NoStore : KvStore {
    KvResult get(const char*, uint64_t&) override { return KvResult::NotFound; }
    bool set(const char*, uint64_t) override { return true; }
} s_store;
KvStore& ride_store() { return s_store; }
}

TEST(full_speed_after_a_wheelie) {                        // the front wheel lands slower than the road
    for (const double secs : {3.0, 12.0}) {
        Rig r;
        r.to_mph(25, 3);
        r.ride(3);
        r.worst_mph = r.spin_peak = 0;
        r.wheelie(40, secs);
        r.ride(2);
        CHECK(r.worst_mph < 2);
        CHECK(r.spin_peak == 0 && r.lock_peak == 0);
    }
}
TEST(full_no_slip_bar_from_a_hard_start_or_stop) {
    Rig r;
    r.ride(3);
    r.to_mph(65, 6);
    r.to_mph(0, -9);
    CHECK(r.spin_peak == 0 && r.lock_peak == 0);
    r.to_mph(30, 4);
    r.ride(2);
    r.spin = 0.4;
    r.ride(1, 1);
    CHECK_NEAR(r.spin_peak, 40, 8);
}
TEST(full_timers) {                                         // the clock passes 2^32 us in this ride
    Rig::s_clock = std::max<int64_t>(Rig::s_clock, 4'294'960'000 - 64'000'000);
    Rig r;
    r.command(RideCommand::ClearPerf);
    r.ride(4);
    r.to_mph(66, 5);
    r.ride(5);
    r.to_mph(0, -7);
    r.ride(2);
    const PerfState p = g_perf.get();
    const double top = 66 * MPH, before = top * top / 10;
    CHECK_NEAR(p.last[int(PerfId::Z30)], 30 * MPH / 5 * 1000, 40);
    CHECK_NEAR(p.last[int(PerfId::Z60)], 60 * MPH / 5 * 1000, 40);
    CHECK_NEAR(p.last[int(PerfId::Ft60)], std::sqrt(2 * 60 * 0.3048 / 5) * 1000, 40);
    CHECK_NEAR(p.last[int(PerfId::Mile8)], (top / 5 + (660 * 0.3048 - before) / top) * 1000, 60);
    CHECK_NEAR(p.last_trap_mph, 66, 0.5);
    CHECK_NEAR(p.last[int(PerfId::Brake30)], 30 * MPH * 30 * MPH / 14 / 0.3048 * 10, 15);
    CHECK_NEAR(p.last[int(PerfId::Brake60)], 60 * MPH * 60 * MPH / 14 / 0.3048 * 10, 30);
    CHECK(int64_t(r.t) > 4'294'967'296);
}
TEST(full_wheelies_hills_and_jumps) {
    for (const uint32_t seed : {1u, 2u}) {
        Rig r(seed);
        const auto tricks = [] { return int(g_stunt.get().count); };
        const auto jumps = [] { return int(g_session.get().jumps); };
        r.ride(3);
        r.to_mph(25, 3);
        r.ride(3);
        const int t0 = tricks(), j0 = jumps();
        for (const double h : {8., -8., 14., 0., 16., 0.}) { r.hill(h, 2); r.ride(8); }
        CHECK(tricks() == t0 && jumps() == j0);           // hills are neither
        for (const auto& [deg, secs] : {std::pair{40., 3.}, {55., 6.}, {30., 12.}}) {
            r.wheelie(deg, secs);
            r.ride(6);
            const Stunt x = g_stunt.get().last;
            CHECK(x.kind == StuntKind::Wheelie);
            CHECK_NEAR(x.max_deg, deg + 4, 6);
            CHECK_NEAR(x.ms / 1000.0, secs + 0.9, 0.4);
        }
        CHECK(tricks() == t0 + 3 && jumps() == j0);
        r.hill(10, 2);                                    // against the road, not the horizon
        r.ride(8);
        r.wheelie(35, 3);
        CHECK_NEAR(g_stunt.get().last.max_deg, 39, 4);
        r.ride(2);
        r.hill(0, 2);
        r.ride(6);
        CHECK(tricks() == t0 + 4);
        r.to_mph(35, 3);
        r.ride(3);
        for (const double air : {0.4, 0.8, 1.3}) { r.jump(20, air); r.ride(5); }
        for (int i = 0; i < 8; i++) { r.jump(12, 0.35); r.ride(0.8); }
        r.ride(2);
        CHECK(jumps() == j0 + 11 && tricks() == t0 + 4);  // jumps are no tricks
        r.to_mph(45, 3);
        r.ride(2);
        r.tip(-30, 0.4, -7);
        r.balance(0.9, -7);
        r.tip(0, 0.3, -3);
        r.ride(5);
        CHECK(tricks() == t0 + 5 && g_stunt.get().last.kind == StuntKind::Stoppie);
        r.to_mph(0, -6);
        r.ride(3);
        CHECK(r.worst_mph < 6);
    }
}
// Twelve laps with a jump and a wheelie on the straight, from the sensors to the lap table
TEST(full_laps) {
    static const synth::Track oval = synth::oval(300, 40);
    for (const int hz : {10, 1}) for (const double lost : {0., 0.05}) {
        Rig r(uint32_t(hz) + 1);
        r.track = &oval, r.hz = hz, r.lost = lost;
        r.s = oval.length - 180;
        r.ride(3);
        r.to_mph(40, 4);
        while (r.s < oval.length) r.tick({});
        const double at = r.s;
        r.command(RideCommand::SetLine);
        std::vector<double> cross{double(r.t) / 1e6};
        double next = at + oval.length;
        const auto passed = [&] {
            if (r.s < next) return;
            cross.push_back(double(r.t) / 1e6 - (r.s - next) / r.v);
            next += oval.length;
        };
        const int tricks = g_stunt.get().count, jumps = g_session.get().jumps;
        bool played = false;
        while (cross.size() < 13) {
            const double u = std::fmod(r.s, oval.length / 2);              // 0 = middle of a straight
            const bool straight = u < 120 || u > 280;
            const double want = (straight ? 50 : 36) + double(cross.size() % 3);
            r.tick({std::clamp((want * MPH - r.v) * 2, -5.0, 3.0), 0, 0});
            passed();
            if (cross.size() == 5 && !played && u > 280 && u < 285) {
                played = true;
                r.jump(12, 0.4);
                r.ride(0.5);
                r.wheelie(35, 1);
                passed();
            }
        }
        r.ride(3);
        const LapState l = g_lap.get();
        const LapTable t = g_lap_table.get();
        double worst = 0;
        int laps = 0;
        for (const LapEvent& e : r.events) {
            if (e.kind != LapEvent::Finish) continue;
            laps++;
            double off = 1e9;
            for (size_t i = 1; i < cross.size(); i++)
                if (std::fabs(cross[i] - double(e.t_us) / 1e6) < 1) off = std::fabs(e.ms - (cross[i] - cross[i - 1]) * 1000);
            worst = std::max(worst, off);
        }
        printf("  %2d Hz, %.0f %% lost, 1 m noise: %d laps, worst error %.0f ms\n", hz, lost * 100, laps, worst);
        CHECK(laps == 12 && l.count == 12 && worst < 250);                 // the noise of the receiver, not the timer
        CHECK(l.splits_known && l.ideal_ms > 0 && l.ideal_ms <= l.best_ms && l.record_ms > 0 && l.delta_valid);
        CHECK_NEAR(t.best.top_mph, 51, 3);
        CHECK_NEAR(t.best.lean_left_deg, 35, 6);
        CHECK(t.best.lean_right_deg < 6);
        CHECK(int(g_stunt.get().count) == tricks + 1 && int(g_session.get().jumps) == jumps + 1);
    }
}
