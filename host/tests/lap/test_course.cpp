// Reference lap, live delta, sectors, peaks, table and map.
#include <memory>
#include "bench.h"
#include "course.h"
#include "lap_limits.h"

TEST(path_gets_coarser_when_full) {
    auto mem = std::make_unique<lap::Point[]>(lap::Path::CAP);
    lap::Path p;
    p.init(mem.get());
    p.begin({0, 0});
    for (int i = 1; i <= 20'000; i++) p.add({float(i), 0}, i * 50);       // 20 km, a point per metre
    p.end({20'000.5f, 0}, 1'000'025);
    CHECK(p.size() > lap::Path::CAP / 2 && p.size() <= lap::Path::CAP);
    CHECK(p[0].ms == 0 && p[p.size() - 1].ms == 1'000'025);
    for (uint32_t i = 1; i < p.size(); i++) CHECK(p[i].x_m > p[i - 1].x_m);
    int32_t ms;
    const lap::Line l = p.split(1 / 3.f, ms);
    CHECK_NEAR(l.x_m, 6666.8, 2);
    CHECK_NEAR(ms, 333'340, 100);
    CHECK_NEAR(l.heading_deg, 90, 0.01);
}
TEST(course_delta_follows_the_truth) {
    // Lap 1 is the reference (fastest so far) for lap 2, and so on. True delta: same place, time against time
    for (const bool cross : {false, true}) for (const int hz : {10, 1}) {
        const Track t = cross ? eight() : oval();
        Options o;
        o.hz = hz, o.laps = 3, o.swing = 0.2, o.noise_m = 0.5;
        o.pace = {1, 1, 0.9, 0.9};                       // lap 1 (index) starts at pace 1 and changes to 0.9 half way
        o.line_s = 20;                                    // the eight crosses itself away from the line
        const Ride r = make(t, o);
        Bench b;
        b.line_at(r);
        double worst = 0;
        int valid = 0, all = 0;
        double at_half = 0;
        b.after = [&] {
            b.collect();
            const LapState l = g_lap.get();
            if (l.count != 1 || l.phase != LapPhase::Timing) return;
            all++;
            valid += l.delta_valid;
            const double part = double(b.in.now_us - 250'000 - r.cross_us[1]) / double(r.cross_us[2] - r.cross_us[1]);
            if (part > 0.05 && part < 0.45) worst = std::max(worst, std::fabs(l.delta_ms / 1000.0));
            if (part < 0.98) at_half = l.delta_ms / 1000.0;
        };
        b.ride(r);
        const double end = double(r.cross_us[2] - r.cross_us[1] - (r.cross_us[1] - r.cross_us[0])) / 1e6;
        printf("  %s %2d Hz: same pace within %.2f s, end %.2f s (true %.2f)\n", cross ? "eight" : "oval ", hz, worst, at_half, end);
        CHECK(valid > all * 95 / 100);
        CHECK(worst < 0.2);
        CHECK_NEAR(at_half, end, 0.3);
    }
}
TEST(course_no_delta_beside_the_track_and_it_comes_back) {
    const Track t = oval();
    Options o;
    o.laps = 3;
    Ride r = make(t, o);
    const int64_t from = r.cross_us[1] + 6'000'000, to = from + 5'000'000;
    for (auto& g : r.gps) if (g.fix_us > from && g.fix_us < to) g.lat_deg -= 200 / M_PER_DEG;
    Bench b;
    b.line_at(r);
    int off = 0, back = 0;
    b.after = [&] {
        b.collect();
        const LapState l = g_lap.get();
        if (b.in.now_us > from + 500'000 && b.in.now_us < to) off += l.delta_valid;
        if (b.in.now_us > to + 1'000'000 && b.in.now_us < r.cross_us[2]) back += !l.delta_valid;
    };
    b.ride(r);
    CHECK(off == 0 && back == 0);
}
TEST(course_sectors_and_ideal) {
    const Track t = oval();
    Options o;
    o.laps = 4, o.swing = 0;
    o.pace = {1, 1, 1.2, 1};                              // half laps: 1 1 | 1 1.2 | 1.2 1 | 1 1
    const Ride r = make(t, o);
    Bench b;
    b.line_at(r);
    int first = 0;
    b.after = [&] {
        b.collect();
        const LapState l = g_lap.get();
        if (l.count == 0) CHECK(!l.splits_known && !l.ideal_ms && !l.delta_valid);
        if (l.count == 1 && !first++) {
            CHECK(l.splits_known && l.sector == 0);
            CHECK_NEAR(l.sector_ms[0] + l.sector_ms[1] + l.sector_ms[2], l.last_ms, 0);
            CHECK_NEAR(l.sector_ms[0], l.last_ms / 3.0, 5);
            CHECK(l.ideal_ms == l.last_ms);
        }
    };
    b.ride(r);
    const LapState l = g_lap.get();
    const double third = t.length / 3 / o.speed_mps * 1000;
    CHECK_NEAR(l.best_sector_ms[0], third / 1.2, 8);      // lap 2
    CHECK_NEAR(l.best_sector_ms[1], third / 2 + third / 2 / 1.2, 8);
    CHECK_NEAR(l.best_sector_ms[2], third / 1.2, 8);      // lap 1
    CHECK(l.ideal_ms == l.best_sector_ms[0] + l.best_sector_ms[1] + l.best_sector_ms[2] && l.ideal_ms < l.best_ms);
    CHECK(l.record_ms == l.best_ms);
}
TEST(course_lap_with_a_gap_is_no_reference) {
    const Track t = oval();
    Options o;
    o.laps = 3, o.pace = {1, 1, 1.2, 1.2};
    const int64_t at = make(t, o).cross_us[2] - o.start_us + 16'000'000;   // in the fast last lap, away from line and splits
    o.hidden = [at](int64_t us) { return us > at && us < at + 3'000'000; };
    const Ride r = make(t, o);
    Bench b;
    b.line_at(r);
    b.ride(r);
    const LapState l = g_lap.get();
    CHECK(l.count == 3 && l.last_ms == b.seen.events[3].ms);
    CHECK(l.record_ms == b.seen.events[2].ms);            // the clean one
}
TEST(course_learnt_from_a_wrong_lap) {
    // The first lap goes through the paddock: a small circle at the line. Then the real track. The splits must move there
    const Track big = oval(), small = Track([](double u) {
        const double a = 2 * M_PI * u;
        return std::pair{60 * std::sin(a), -60 + 60 * std::cos(a)};
    });
    Options o;
    o.laps = 1, o.lead_in_m = 20, o.swing = 0;
    Ride r = make(small, o);
    Options o2;
    o2.laps = 5, o2.lead_in_m = 5, o2.start_us = r.gps.back().fix_us + 300'000;
    const Ride rest = make(big, o2);
    r.gps.insert(r.gps.end(), rest.gps.begin(), rest.gps.end());
    Bench b;
    b.line_at(r);
    b.ride(r);
    const LapState l = g_lap.get();
    CHECK(l.count >= 5 && l.splits_known);
    CHECK(l.best_ms > 30'000 && l.record_ms == l.best_ms && l.ideal_ms > 30'000);
    CHECK(g_lap_table.get().best.ms == l.best_ms);
}
TEST(course_peaks_belong_to_their_lap) {
    const Track t = oval();
    for (const int hz : {10, 1}) {
        Options o;
        o.hz = hz, o.laps = 3;
        const Ride r = make(t, o);
        Bench b;
        b.line_at(r);
        b.after = [&] {
            b.collect();
            // Highest rpm of each lap 2 s before its end; lean to the left in the middle of lap 1 only
            const int64_t now = b.in.now_us;
            int lap = -1;
            while (lap + 1 < int(r.cross_us.size()) && now >= r.cross_us[size_t(lap + 1)]) lap++;
            b.in.tach.rpm = 1000;
            const int64_t left = lap >= 0 && lap < 3 ? r.cross_us[size_t(lap + 1)] - now : 0;
            if (std::llabs(left - 2'000'000) < 50'000) b.in.tach.rpm = 1500 + 1000 * lap;
            b.in.attitude.valid = true, b.in.attitude.sample_us = now;
            b.in.attitude.lean_deg = lap == 1 && left > 10'000'000 && left < 20'000'000 ? -40.f : 25.f;
        };
        b.ride(r);
        const LapTable k = g_lap_table.get();
        CHECK(k.count == 3 && k.lap[0].number == 2 && k.lap[2].number == 0);
        CHECK(k.lap[2].top_rpm == 1500 && k.lap[1].top_rpm == 2500 && k.lap[0].top_rpm == 3500);
        CHECK(k.lap[1].lean_left_deg == 40 && k.lap[0].lean_left_deg == 0);
        CHECK(k.lap[0].lean_right_deg == 25 && k.lap[0].top_mph > 60 && k.lap[0].top_mph < 70);
        CHECK(k.best.ms == g_lap.get().best_ms);
        b.command(RideCommand::ClearLaps);
        b.step();
        CHECK(g_lap_table.get().count == 0 && g_lap_table.get().best.ms == 0 && g_lap.get().record_ms > 0);
    }
}
TEST(course_table_keeps_the_newest) {
    const Track t = oval(100, 20);
    Options o;
    o.laps = 24, o.pace = {1, 1.3, 1};
    const Ride r = make(t, o);
    Bench b;
    b.line_at(r);
    b.ride(r);
    const LapTable k = g_lap_table.get();
    CHECK(k.count == 20 && k.lap[0].number == 23 && k.lap[19].number == 4 && k.best.number < 2);
}
TEST(course_map) {
    const Track t = oval();
    Options o;
    o.laps = 2;
    Ride r = make(t, o);
    for (size_t i = 50; i < r.gps.size(); i += 70) r.gps[i].fix = false, r.gps[i].lat_deg = 0;      // reports without a fix draw nothing
    Bench b;
    auto pts = std::make_unique<TracePoint[]>(Trace::CAP);
    Trace::View v{};
    b.line_at(r);
    uint32_t running = 0;
    int16_t south = 0;
    b.after = [&] {
        b.collect();
        if (g_lap.get().count == 0 && g_lap_trace.copy(pts.get(), v)) {
            running = v.count;
            for (uint32_t i = 0; i < v.count; i++) south = std::min(south, pts[i].y);
        }
    };
    b.ride(r);
    CHECK(south > -10);
    CHECK(running > 100);                                 // the first lap draws itself
    CHECK(g_lap_trace.copy(pts.get(), v) && v.count > 200);
    CHECK_NEAR(v.lat0, r.line_lat, 1e-6);
    float x0 = 0, x1 = 0, y1 = 0;
    for (uint32_t i = 0; i < v.count; i++) {
        x0 = std::min(x0, float(pts[i].x) * v.unit_m), x1 = std::max(x1, float(pts[i].x) * v.unit_m);
        y1 = std::max(y1, float(pts[i].y) * v.unit_m);
    }
    CHECK_NEAR(x0, -190, 3);
    CHECK_NEAR(x1, 190, 3);
    CHECK_NEAR(y1, 80, 2);
}
TEST(course_narrow_line_keeps_the_splits_wide) {
    // A finish line of 10 ft each way; away from it the rider takes another way, 26 ft to the side
    const Track t = oval();
    Options o;
    o.laps = 4, o.pace = {1, 1, 1.1, 1.1};
    Ride r = make(t, o);
    for (auto& g : r.gps)
        if (g.fix_us > r.cross_us[1] + 4'000'000 && g.fix_us < r.cross_us[2] - 4'000'000) g.lat_deg += 8 / M_PER_DEG;
    Bench b;
    b.in.set.line_half_ft = 10;
    b.line_at(r);
    bool counted = false;
    b.after = [&] {
        b.collect();
        const LapState l = g_lap.get();
        if (l.count == 2) counted |= l.best_ms == l.last_ms;
    };
    b.ride(r);
    CHECK(counted);                                       // lap 1 was faster and passed both splits
}
