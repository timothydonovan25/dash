// Finish line and crossings, driven through lap_step() with synthetic rides.
#include <cstdlib>
#include <vector>
#include "dash/ride.h"
#include "dash/topics.h"
#include "lap_timer.h"
#include "synth/ride.h"
#include "test.h"
using namespace dash;
using namespace synth;

namespace {
struct Seen {
    std::vector<LapEvent> events;
    std::vector<Popup> popups;
    int count(LapEvent::Kind k) const { int n = 0; for (auto& e : events) n += e.kind == k; return n; }
    int count(PopupKind k) const { int n = 0; for (auto& p : popups) n += p.kind == k; return n; }
};
// Sets the line at the true place by a fix there, then rides. Checks that events keep the promise of g_lap_decided_us.
struct Bench : Driver {
    Seen seen;
    int64_t decided = 0;
    Bench() {
        lap_init();
        LapEvent e;
        Popup p;
        while (g_lap_events.pop(e)) {}
        while (g_popups.pop(p)) {}
        g_lap_decided_us.publish(INT64_MAX);
        in.now_us = 1'000'000;
        after = [this] { collect(); };
    }
    void collect() {
        LapEvent e;
        Popup p;
        while (g_lap_events.pop(e)) {
            if (decided != INT64_MAX) CHECK(e.t_us >= decided);
            if (!seen.events.empty()) CHECK(e.t_us >= seen.events.back().t_us);
            seen.events.push_back(e);
        }
        while (g_popups.pop(p)) seen.popups.push_back(p);
        decided = g_lap_decided_us.get();
    }
    void line_at(const Ride& r) {                         // rolls over the place at 6 mph, below the arming speed
        GpsState g = r.gps.front();
        g.fix_us = g.rx_us = in.now_us;
        g.lat_deg = r.line_lat, g.lon_deg = r.line_lon, g.course_deg = r.line_heading;
        g.speed_mph = 6, g.fix = true;
        in.gps = g, in.gps_new = true;
        command(RideCommand::SetLine);
        step();
    }
};
// Worst error of the lap times and the number of laps
double worst_ms(const Seen& s, const Ride& r, int laps) {
    double worst = 0;
    size_t k = 1;
    for (auto& e : s.events) {
        if (e.kind != LapEvent::Finish) continue;
        if (k >= r.cross_us.size()) return 1e9;
        worst = std::max(worst, std::fabs(e.ms - double(r.cross_us[k] - r.cross_us[k - 1]) / 1000));
        k++;
    }
    return int(k) - 1 == laps ? worst : 1e9;
}
Seen run(const Track& t, const Options& o) {
    const Ride r = make(t, o);
    Bench b;
    b.line_at(r);
    b.ride(r);
    return b.seen;
}
}  // namespace

TEST(lap_runs_without_any_data) {
    static RideInput in;
    lap_init();
    for (int i = 0; i < 300; i++) {
        in.now_us += 10'000;
        lap_step(in);
    }
    CHECK(g_lap.get().phase == LapPhase::NoLine && g_lap_decided_us.get() == INT64_MAX);
}
TEST(lap_times_at_10_and_1_hz) {
    const Track t = oval();
    for (const int hz : {10, 1}) {
        Options o;
        o.hz = hz;
        o.pace = {1, 1.1, 0.95, 1.13, 1.07};
        o.jitter_us = 30'000;
        const Ride r = make(t, o);
        Bench b;
        b.line_at(r);
        CHECK(g_lap.get().phase == LapPhase::Ready);
        b.ride(r);
        const double w = worst_ms(b.seen, r, 5);
        printf("  %d Hz: worst lap error %.2f ms (measured on the host)\n", hz, w);
        CHECK(w < (hz == 10 ? 5 : 20));
        const LapState l = g_lap.get();
        CHECK(l.phase == LapPhase::Timing && l.count == 5 && l.last_ms == b.seen.events.back().ms);
        CHECK(b.seen.count(LapEvent::Start) == 1 && b.seen.events[0].lap == 0 && b.seen.events[5].lap == 4);
        CHECK(b.seen.count(PopupKind::BestLap) == 2);     // laps 0 and 3
        CHECK(!l.last_is_best && l.best_ms == b.seen.events[4].ms);
        b.idle(3'000'000);
        CHECK(g_lap.get().phase == LapPhase::NoGps && g_lap_decided_us.get() == INT64_MAX);
    }
}
TEST(lap_noise_and_lost_fixes) {
    const Track t = oval();
    for (const int hz : {10, 1}) {
        Options o;
        o.hz = hz, o.noise_m = 1, o.speed_noise_mps = 0.1;
        o.laps = 10;
        const Ride r = make(t, o);
        Bench b;
        b.line_at(r);
        b.ride(r);
        CHECK(worst_ms(b.seen, r, 10) < 300);             // 1 m at 20 m/s is 50 ms, two ends, some sigmas
    }
    Options o;
    o.lost = 0.3, o.laps = 10;
    CHECK(worst_ms(run(t, o), make(t, o), 10) < 10);
}
TEST(lap_one_lost_fix_at_1_hz_is_no_gap_but_three_are) {
    const Track t = oval();
    Options o;
    o.hz = 1, o.laps = 3;
    const Ride all = make(t, o);
    const int64_t at = all.cross_us[1] - o.start_us;      // hide the fix just before, or some around, the second crossing
    o.hidden = [at](int64_t us) { return us <= at && us > at - 1'000'000; };
    const Ride one = make(t, o);
    CHECK(one.gps.size() == all.gps.size() - 1);
    CHECK(worst_ms(run(t, o), one, 3) < 60);
    o.hidden = [at](int64_t us) { return us > at - 2'000'000 && us < at + 1'500'000; };
    const Seen s = run(t, o);                             // lap 0 ends unseen: given up; a new one starts at the next crossing
    CHECK(s.count(LapEvent::Stop) == 1 && s.count(LapEvent::Start) == 2 && s.count(LapEvent::Finish) == 1);
    CHECK(s.events.back().lap == 0);
    o.hidden = [at](int64_t us) { return us > at + 5'000'000 && us < at + 15'000'000; };
    CHECK(worst_ms(run(t, o), make(t, o), 3) < 20);       // a gap elsewhere changes no lap time
}
TEST(lap_unknown_time_or_no_fix_times_nothing) {
    const Track t = oval();
    Ride r = make(t, {});
    for (auto& g : r.gps) g.fix_us = 0;
    Bench b;
    b.line_at(r);
    b.ride(r);
    CHECK(b.seen.events.empty());
    r = make(t, {});
    for (auto& g : r.gps) g.fix = false;
    Bench c;
    c.line_at(r);
    c.ride(r);
    CHECK(c.seen.events.empty() && g_lap.get().phase == LapPhase::NoGps);
}
TEST(lap_wrong_way_beside_and_slow) {
    const Track t = oval();
    const Ride r = make(t, {});
    {
        Bench b;                                          // the line looks the other way
        Ride back = r;
        back.line_heading += 180;
        b.line_at(back);
        b.ride(r);
        CHECK(b.seen.events.empty());
    }
    for (const double side_ft : {40.0, 60.0}) {           // half width 50 ft
        Bench b;
        Ride beside = r;
        beside.line_lat += side_ft * 0.3048 / M_PER_DEG;
        b.line_at(beside);
        b.ride(r);
        CHECK(b.seen.count(LapEvent::Finish) == (side_ft < 50 ? 5 : 0));
    }
    Options o;
    o.speed_mps = 4, o.swing = 0, o.laps = 1;             // 9 mph
    CHECK(run(t, o).events.empty());
    o.speed_mps = 5;                                      // 11 mph
    CHECK(run(t, o).count(LapEvent::Finish) == 1);
}
TEST(lap_minimum_time) {
    const Track t = oval();                               // ~40 s per lap
    const Ride r = make(t, {});
    Bench b;
    b.in.set.lap_min_s = 60;
    b.line_at(r);
    b.ride(r);
    CHECK(b.seen.count(LapEvent::Finish) == 2 && b.seen.events[1].ms > 60'000);
}
TEST(lap_stop_on_the_line) {
    // Stops 0.5 m after the line for 60 s with noise of 2 m, and rides on: one crossing, not many
    const Track t = oval();
    Options o;
    o.laps = 2;
    Ride r = make(t, o);
    size_t i = 0;
    while (r.gps[i].fix_us < r.cross_us[1]) i++;
    std::vector<GpsState> gps(r.gps.begin(), r.gps.begin() + long(i) + 1);
    std::mt19937 rng(3);
    std::normal_distribution<double> gauss;
    for (int k = 0; k < 600; k++) {
        GpsState g = gps.back();
        g.fix_us += 100'000, g.rx_us += 100'000;
        g.lon_deg = r.line_lon + (0.5 + 2 * gauss(rng)) / (M_PER_DEG * std::cos(45 * M_PI / 180));
        g.speed_mph = float(std::fabs(gauss(rng)) * 0.5);
        gps.push_back(g);
    }
    for (size_t k = i + 1; k < r.gps.size(); k++) {
        GpsState g = r.gps[k];
        g.fix_us += 60'000'000, g.rx_us += 60'000'000;
        gps.push_back(g);
    }
    const Ride whole = r;
    r.gps = gps;
    Bench b;
    b.line_at(r);
    b.ride(r);
    CHECK(b.seen.count(LapEvent::Finish) == 2 && b.seen.count(LapEvent::Stop) == 0);
    CHECK_NEAR(b.seen.events[2].ms, double(whole.cross_us[2] - whole.cross_us[1]) / 1000 + 60'000, 5);
}
TEST(lap_across_the_date_line) {
    const Track t = oval();
    Options o;
    o.lon0 = 179.9999, o.lat0 = -17;
    const Ride r = make(t, o);
    Bench b;
    b.line_at(r);
    b.ride(r);
    CHECK(worst_ms(b.seen, r, 5) < 5);
}
TEST(lap_line_needs_a_good_fix_and_a_heading) {
    const Track t = oval();
    const Ride r = make(t, {});
    Bench b;
    b.command(RideCommand::SetLine);                      // no GPS at all
    b.step();
    CHECK(b.seen.count(PopupKind::LineRefused) == 1);
    GpsState g = r.gps[0];
    g.speed_mph = 0;
    g.fix_us = g.rx_us = b.in.now_us;
    b.in.gps = g, b.in.gps_new = true;
    b.command(RideCommand::SetLine);                      // stands still and never moved: no heading
    b.step();
    CHECK(b.seen.count(PopupKind::LineRefused) == 2 && g_lap.get().phase == LapPhase::NoLine);
    g.speed_mph = 20, g.course_deg = 90;
    g.fix_us = g.rx_us = b.in.now_us;
    b.in.gps = g, b.in.gps_new = true;
    b.step();
    g.speed_mph = 0, g.course_deg = 233;                  // stands: the course is noise, the last one from riding counts
    g.fix_us = g.rx_us = b.in.now_us;
    b.in.gps = g, b.in.gps_new = true;
    b.command(RideCommand::SetLine);
    b.step();
    CHECK(b.seen.count(PopupKind::LineSet) == 1 && std::fabs(g_lap.get().line_heading_deg - 90) < 0.1f);
    b.in.gps.hdop = 9;
    b.command(RideCommand::SetLine);
    b.step();
    b.in.gps.hdop = 1;
    b.idle(2'000'000);                                    // the fix is too old now
    b.command(RideCommand::SetLine);
    b.step();
    CHECK(b.seen.count(PopupKind::LineRefused) == 4 && b.seen.count(PopupKind::LineSet) == 1);
}
TEST(lap_line_set_while_riding_is_where_the_bike_is_now) {
    const Track t = oval();
    for (const int hz : {10, 1}) {
        Options o;
        o.hz = hz, o.laps = 3, o.swing = 0, o.lead_in_m = 140;
        const Ride r = make(t, o);
        Bench b;
        const int64_t press = o.start_us + 3'330'000;     // on the straight
        b.after = [&] { b.collect(); if (std::llabs(b.in.now_us - press) < 5'000) b.command(RideCommand::SetLine); };
        b.ride(r);
        CHECK(b.seen.count(PopupKind::LineSet) == 1);
        // Lap 0 starts at the press itself, and each lap takes what the track takes
        CHECK_NEAR(b.seen.events[0].t_us / 1000, press / 1000, 25);
        const int32_t lap_ms = int32_t(t.length / o.speed_mps * 1000);
        CHECK(b.seen.count(LapEvent::Finish) == 3);
        for (auto& e : b.seen.events) if (e.kind == LapEvent::Finish) CHECK_NEAR(e.ms, lap_ms, 5);
    }
}
TEST(lap_arm_and_clear) {
    const Track t = oval();
    const Ride r = make(t, {});
    Bench b;
    b.line_at(r);
    const int64_t arm = r.cross_us[2] + 5'000'000;
    b.after = [&] {
        b.collect();
        if (std::llabs(b.in.now_us - arm) < 5'000) b.command(RideCommand::ArmLap), b.command(RideCommand::ClearLaps);
        if (std::llabs(b.in.now_us - arm - 1'000'000) < 5'000) {
            const LapState l = g_lap.get();
            CHECK(l.phase == LapPhase::Ready && l.start_us == 0 && l.count == 0 && l.best_ms == 0 && l.last_ms == 0);
        }
    };
    b.ride(r);
    CHECK(b.seen.count(LapEvent::Stop) == 1 && b.seen.count(LapEvent::Start) == 2 && b.seen.count(LapEvent::Finish) == 4);
    CHECK(g_lap.get().count == 2 && b.seen.events.back().lap == 3);        // the log's numbers go on
    CHECK(b.seen.count(PopupKind::LapsCleared) == 1);
}
TEST(lap_gps_clock_corrected) {
    const Track t = oval();
    Ride r = make(t, {});
    for (auto& g : r.gps) if (g.fix_us > r.cross_us[2] + 2'000'000) g.fix_us -= 3'000'000;     // time goes back 3 s
    Bench b;
    b.decided = INT64_MAX;
    b.line_at(r);
    b.after = [&] {                                       // the promise cannot hold here
        LapEvent e;
        while (g_lap_events.pop(e)) b.seen.events.push_back(e);
    };
    b.ride(r);
    CHECK(b.seen.count(LapEvent::Stop) == 1 && b.seen.count(LapEvent::Finish) == 4);
}
TEST(lap_left_running_ends) {
    lap::LapTimer t;
    GpsState g{};
    g.fix = true, g.speed_mph = 30;
    const lap::Rules rules{15, 4, 10'000'000};
    t.set_line(0, 0, 0, g);
    int stops = 0, starts = 0;
    for (int64_t s = 1; s < 8000; s++) {
        g.fix_us = s * 1'000'000;
        g.lat_deg = (double(s) - 5.5) * 13 / M_PER_DEG;   // straight on for hours
        const auto k = t.fix(g, rules).kind;
        starts += k == lap::Result::Start, stops += k == lap::Result::Stop;
    }
    CHECK(starts == 1 && stops == 1 && !t.start_us());
}
