// Lap timing: the ride task's snapshot in, the topics g_lap* out. The rules are in lap_timer.
#include <algorithm>
#include "dash/ride.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "lap_limits.h"
#include "lap_timer.h"

namespace dash {
namespace {
using namespace lap;
constexpr int64_t PUBLISH_US = 100'000;

struct Lap {
    LapTimer timer;
    LapState out{};
    uint16_t number = 0;          // of the running or next lap. Goes on after "clear laps": the log needs it once only
    float course = -1;            // last one from riding, -1 = none yet
    int64_t publish_us = 0;

    void popup(int64_t now, PopupKind k, uint8_t arg = 0, int32_t value = 0) { g_popups.push({now, k, arg, value}); }
    void clear_session() {
        out.count = 0;
        out.last_ms = out.best_ms = out.ideal_ms = 0;
        out.finish_us = 0, out.last_is_best = false;
        for (int i = 0; i < 3; i++) out.sector_ms[i] = out.best_sector_ms[i] = 0;
    }
    // Nothing before the last fix can still change, so the log may have written rows up to there
    void stop_event(int64_t now) {
        const int64_t t = timer.last_fix_us();
        g_lap_events.push({LapEvent::Stop, number, 0, now - t < LOST_US ? t : now});
    }
    void set_line(const RideInput& in);
    void fix(const RideInput& in);
    void publish(const RideInput& in, bool at_once);
};
void Lap::set_line(const RideInput& in) {
    const GpsState& g = in.gps;
    const int64_t age = in.now_us - g.fix_us;
    if (!timed(g) || age < 0 || age > LINE_MAX_AGE_US || g.hdop > LINE_MAX_HDOP || course < 0)
        return popup(in.now_us, PopupKind::LineRefused);
    // The bike went on since the fix: carry its position on to now
    double lat = g.lat_deg, lon = g.lon_deg;
    if (g.speed_mph >= COURSE_MIN_MPH) {
        const float way = g.speed_mph * MPS_PER_MPH * float(age) * 1e-6f, a = g.course_deg * RAD_PER_DEG;
        lat += double(way * std::cos(a)) / M_PER_DEG;
        lon += double(way * std::sin(a) / std::cos(float(g.lat_deg) * RAD_PER_DEG)) / M_PER_DEG;
        lon += lon >= 180 ? -360 : lon < -180 ? 360 : 0;
    }
    if (timer.start_us()) stop_event(in.now_us);
    timer.set_line(lat, lon, course, g);
    clear_session();
    popup(in.now_us, PopupKind::LineSet);
}
void Lap::fix(const RideInput& in) {
    const Rules rules{float(in.set.line_half_ft) * M_PER_FT, float(in.set.lap_arm_mph) * MPS_PER_MPH, int64_t(in.set.lap_min_s) * 1'000'000};
    const Result r = timer.fix(in.gps, rules);
    if (r.kind == Result::Start) {
        g_lap_events.push({LapEvent::Start, number, 0, r.t_us});
    } else if (r.kind == Result::Stop) {
        g_lap_events.push({LapEvent::Stop, number, 0, r.t_us});
    } else if (r.kind == Result::Finish) {
        g_lap_events.push({LapEvent::Finish, number, r.ms, r.t_us});
        number++;
        out.count++;
        out.last_ms = r.ms;
        out.finish_us = r.t_us;
        out.last_is_best = !out.best_ms || r.ms < out.best_ms;
        if (out.last_is_best) {
            out.best_ms = r.ms;
            popup(in.now_us, PopupKind::BestLap, 0, r.ms);
        }
    }
    if (r.kind != Result::None) publish_us = 0;
}
void Lap::publish(const RideInput& in, bool at_once) {
    const bool gps = timer.last_fix_us() && in.now_us - timer.last_fix_us() < LOST_US;
    const int64_t decided = timer.has_line() && gps ? timer.last_fix_us() : INT64_MAX;
    if (decided != g_lap_decided_us.get()) g_lap_decided_us.publish(decided);
    if (!at_once && in.now_us < publish_us) return;
    publish_us = in.now_us + PUBLISH_US;
    out.t_us = in.now_us;
    out.phase = !timer.has_line() ? LapPhase::NoLine : !gps ? LapPhase::NoGps : timer.start_us() ? LapPhase::Timing : LapPhase::Ready;
    out.track = -1;
    out.start_us = timer.start_us();
    out.line_lat = timer.lat(), out.line_lon = timer.lon(), out.line_heading_deg = timer.heading_deg();
    g_lap.publish(out);
}
Lap s;
}  // namespace

void lap_init() { s = {}; }
void lap_step(const RideInput& in) {
    if (in.gps_new && timed(in.gps) && in.gps.speed_mph >= COURSE_MIN_MPH) s.course = in.gps.course_deg;
    if (in.gps_new) s.fix(in);
    if (in.has(RideCommand::ClearLaps)) {
        s.clear_session();
        s.popup(in.now_us, PopupKind::LapsCleared);
    }
    if (in.has(RideCommand::ArmLap) && s.timer.arm()) s.stop_event(in.now_us);
    if (in.has(RideCommand::SetLine)) s.set_line(in);
    s.publish(in, in.commands & 0xF);
}
}  // namespace dash
