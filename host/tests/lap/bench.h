// Shared by the lap tests: lap_step() with a synthetic ride, and what it said.
#pragma once
#include <cstdlib>
#include <vector>
#include "dash/ride.h"
#include "dash/topics.h"
#include "synth/card.h"
#include "synth/ride.h"
#include "test.h"
using namespace dash;
using namespace synth;

// The storage task's side: the job that waits, and the card that is in (null = none). In test_tracks.cpp
extern CardJob* g_waiting;
extern Card* g_card;
void storage_poll();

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
        g_waiting = nullptr, g_card = nullptr;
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
inline double worst_ms(const Seen& s, const Ride& r, int laps) {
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
inline Seen run(const Track& t, const Options& o) {
    const Ride r = make(t, o);
    Bench b;
    b.line_at(r);
    b.ride(r);
    return b.seen;
}
