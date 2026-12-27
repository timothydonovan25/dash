// Lap timing: the ride task's snapshot in, the topics g_lap* out. The rules are in lap_timer and course.
#include <algorithm>
#include <cmath>
#include "course.h"
#include "dash/parts.h"
#include "dash/ride.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "lap_limits.h"
#include "lap_sim.h"
#include "lap_timer.h"
#include "tracks.h"

namespace dash {
namespace {
using namespace lap;
constexpr int64_t PUBLISH_US = 100'000;
constexpr float MAP_UNIT_M = 0.5f, MAP_STEP_M = 3;        // +-16 km around the line
constexpr uint32_t MAP_POINTS_PER_STEP = 48;              // a new map is copied over some steps

struct Peaks {
    float mph = 0, left = 0, right = 0;
    int32_t rpm = 0;
    void add(const Peaks& p) { mph = std::max(mph, p.mph), left = std::max(left, p.left), right = std::max(right, p.right), rpm = std::max(rpm, p.rpm); }
};

struct Lap {
    LapTimer timer;
    LapRun run;
    Tracks tracks;
    int slot = -1;                // of the present track on the card that is in, -1 = not there (yet)
    int loading = -1;             // slot asked for; -1 with a load under way = no longer wanted
    bool unsaved = false;         // the present track is newer than the card
    bool told = false;            // "save failed" was shown for it
    int64_t retry_us = 0;         // after a failed write
    LapState out{};
    LapTable table{};
    Peaks lap_peaks, new_peaks;   // of the running lap up to the last fix, and since then
    uint32_t map_next = 0;        // next point of the reference lap for the map
    uint16_t number = 0;          // of the running or next lap. Goes on after "clear laps": the log needs it once only
    float course = -1;            // last one from riding, -1 = none yet
    int64_t publish_us = 0;

    void popup(int64_t now, PopupKind k, uint8_t arg = 0, int32_t value = 0) { g_popups.push({now, k, arg, value}); }
    void clear_session() {
        out.count = 0;
        out.last_ms = out.best_ms = out.ideal_ms = 0;
        out.finish_us = 0, out.last_is_best = false;
        run.clear_session();
        table = {};
        g_lap_table.publish(table);
    }
    void new_map() {
        g_lap_trace.restart(timer.lat(), timer.lon());
        map_next = 0;
    }
    void drop_line(const RideInput& in);
    void forget(const RideInput& in);
    void cards(const RideInput& in);
    void loaded(const RideInput& in);
    void changed(int64_t now) { if (!unsaved) unsaved = true, told = false, retry_us = now + RETRY_US; }
    void map_step();
    void peaks(const RideInput& in);
    void finished(const RideInput& in, const Result& r, const LapRun::Verdict& v);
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
        geo_move(lat, lon, {way * std::sin(a), way * std::cos(a)});
    }
    if (timer.start_us()) stop_event(in.now_us);
    timer.set_line(lat, lon, course, g);
    run.new_line();
    clear_session();
    new_map();
    slot = loading = -1;                                  // the place decides which track this is
    unsaved = false;
    changed(in.now_us);
    popup(in.now_us, PopupKind::LineSet);
}
// "Forget track": the line goes, and its file if there is one
void Lap::forget(const RideInput& in) {
    if (!timer.has_line()) return;
    popup(in.now_us, PopupKind::TrackForgotten, uint8_t(slot));       // 255 = it never was on the card
    if (slot >= 0) tracks.forget(slot);
    drop_line(in);
}
void Lap::drop_line(const RideInput& in) {
    if (timer.start_us()) stop_event(in.now_us);
    timer.clear_line();
    run.new_line();
    clear_session();
    new_map();
    slot = loading = -1;
    unsaved = false;
}
void Lap::loaded(const RideInput& in) {
    const TrackHead h = tracks.head(loading);
    slot = loading;
    loading = -1;
    timer.set_line(h.lat, h.lon, h.heading_deg, in.gps);
    clear_session();
    Course c;
    const uint32_t points = tracks.take_loaded(c, run.reference());
    run.known(c, points);
    new_map();
    unsaved = false;
    if (!tracks.newest(slot)) changed(in.now_us);         // so that the card knows which track was used last
    popup(in.now_us, PopupKind::TrackFound, uint8_t(slot));
}
void Lap::cards(const RideInput& in) {
    const auto failed = [&] {
        retry_us = in.now_us + RETRY_US;
        if (!told) popup(in.now_us, PopupKind::SaveFailed);
        told = true;
    };
    switch (tracks.step(in.log.mounted)) {
    case Tracks::Event::Loaded: if (loading >= 0 && !timer.start_us()) loaded(in); else loading = -1; break;
    case Tracks::Event::LoadFailed: loading = -1, retry_us = in.now_us + RETRY_US; break;
    case Tracks::Event::Saved: if (!unsaved) told = false; break;
    case Tracks::Event::SaveFailed: unsaved = timer.has_line(); if (unsaved) failed(); break;
    case Tracks::Event::RemoveFailed: popup(in.now_us, PopupKind::SaveFailed); break;
    case Tracks::Event::Ready: retry_us = 0; break;
    case Tracks::Event::None: break;
    }
    if (!tracks.ready()) {
        slot = loading = -1;
        if (unsaved && !told && in.now_us > retry_us) failed();       // no card
        return;
    }
    if (!tracks.idle()) return;
    if (unsaved && (in.now_us >= retry_us || !told)) {
        if (slot < 0) slot = tracks.choose(timer.lat(), timer.lon());
        if (slot < 0) return failed();
        unsaved = false;
        return tracks.save(slot, timer.lat(), timer.lon(), timer.heading_deg(), run.course(), run.reference());
    }
    // Look for a saved track: at each good fix, as long as no lap runs and the present line is far away or not on this card
    if (!in.gps_new || timer.start_us() || in.now_us < retry_us || !gps_fresh(in.gps, in.now_us) || in.gps.hdop > LINE_MAX_HDOP) return;
    int found;
    if (timer.has_line() && geo_distance_m(geo_local(timer.lat(), timer.lon(), in.gps.lat_deg, in.gps.lon_deg)) <= RECALL_M) {
        if (slot >= 0) return;
        found = tracks.near(timer.lat(), timer.lon(), SAME_M);        // the card came back, or another one with the same track
        if (found >= 0 && tracks.head(found).lat == timer.lat() && tracks.head(found).lon == timer.lon() &&
            tracks.head(found).record_ms == run.course().record_ms) {
            slot = found;
            return;
        }
    } else {
        found = tracks.near(in.gps.lat_deg, in.gps.lon_deg, RECALL_M);
    }
    if (found < 0) return;
    loading = found;
    tracks.load(found);
}
// Every step: the fix that ends the lap comes later, so what came after the last fix waits for it
void Lap::peaks(const RideInput& in) {
    Peaks p;
    if (in.speed.shown_source != SpeedSource::None && in.now_us - in.speed.t_us < 200'000) p.mph = in.speed.shown_mph;
    p.rpm = in.tach.rpm;
    if (p.mph > LEAN_MIN_MPH && in.attitude.valid && in.now_us - in.attitude.sample_us < 200'000)
        (in.attitude.lean_deg < 0 ? p.left : p.right) = std::fabs(in.attitude.lean_deg);
    new_peaks.add(p);
}
void Lap::finished(const RideInput& in, const Result& r, const LapRun::Verdict& v) {
    if (v.relearnt) out.best_ms = 0, table.best = {};
    const bool best = v.counts && (!out.best_ms || r.ms < out.best_ms);
    out.count++;
    out.last_ms = r.ms;
    out.finish_us = r.t_us;
    out.last_is_best = best;
    const LapRecord rec{number, uint16_t(std::clamp<int32_t>(lap_peaks.rpm, 0, 65535)), r.ms, lap_peaks.mph, lap_peaks.left, lap_peaks.right};
    std::copy_backward(table.lap, table.lap + LapTable::N - 1, table.lap + LapTable::N);
    table.lap[0] = rec;
    table.count = uint8_t(std::min<int>(table.count + 1, LapTable::N));
    if (best) {
        out.best_ms = r.ms;
        table.best = rec;
        popup(in.now_us, PopupKind::BestLap, 0, r.ms);
    }
    g_lap_table.publish(table);
    number++;
}
void Lap::fix(const RideInput& in) {
    const Rules rules{float(in.set.line_half_ft) * M_PER_FT, float(in.set.lap_arm_mph) * MPS_PER_MPH, int64_t(in.set.lap_min_s) * 1'000'000};
    const Result r = timer.fix(in.gps, rules);
    const LapRun::Verdict v = run.fix(timer, r, rules.half_m);
    if (r.kind == Result::None) {
        lap_peaks.add(new_peaks);
    } else {
        // What came since the last fix goes to the lap that holds more of that time
        const bool to_old = r.t_us - timer.before().t_us > timer.now().t_us - r.t_us;
        if (to_old) lap_peaks.add(new_peaks);
        if (r.kind == Result::Finish) {
            g_lap_events.push({LapEvent::Finish, number, r.ms, r.t_us});
            finished(in, r, v);
        } else {
            g_lap_events.push({r.kind == Result::Start ? LapEvent::Start : LapEvent::Stop, number, 0, r.t_us});
        }
        lap_peaks = to_old ? Peaks{} : new_peaks;
        publish_us = 0;
    }
    new_peaks = {};
    if (v.changed) changed(in.now_us);
    if (v.new_reference || (r.kind == Result::Start && !run.course().record_ms)) new_map();
    if (!run.course().record_ms && timer.start_us() && timer.before().t_us) g_lap_trace.add(in.gps.lat_deg, in.gps.lon_deg);
}
void Lap::map_step() {
    if (!run.course().record_ms) return;
    Path& ref = run.reference();
    for (uint32_t n = 0; n < MAP_POINTS_PER_STEP && map_next < ref.size(); n++, map_next++) {
        double lat = timer.lat(), lon = timer.lon();
        geo_move(lat, lon, {ref[map_next].x_m, ref[map_next].y_m});
        g_lap_trace.add(lat, lon);
    }
}
void Lap::publish(const RideInput& in, bool at_once) {
    const bool gps = timer.last_fix_us() && in.now_us - timer.last_fix_us() < LOST_US;
    const int64_t decided = timer.has_line() && gps ? timer.last_fix_us() : INT64_MAX;
    if (decided != g_lap_decided_us.get()) g_lap_decided_us.publish(decided);
    if (!at_once && in.now_us < publish_us) return;
    publish_us = in.now_us + PUBLISH_US;
    out.t_us = in.now_us;
    out.phase = !timer.has_line() ? LapPhase::NoLine : !gps ? LapPhase::NoGps : timer.start_us() ? LapPhase::Timing : LapPhase::Ready;
    out.track = int8_t(slot);
    out.start_us = timer.start_us();
    out.line_lat = timer.lat(), out.line_lon = timer.lon(), out.line_heading_deg = timer.heading_deg();
    out.record_ms = run.course().record_ms;
    out.delta_valid = gps && run.delta(out.delta_ms);
    const Sectors& sec = run.sectors();
    out.splits_known = run.course().has_splits;
    out.sector = sec.now;
    out.ideal_ms = sec.ideal_ms();
    std::copy_n(sec.ms, 3, out.sector_ms);
    std::copy_n(sec.best_ms, 3, out.best_sector_ms);
    g_lap.publish(out);
}
Lap s;
OvalSim s_sim;
bool s_no_cards;                  // the oval was used: its line and laps must never reach the card
}  // namespace

void lap_init() {
    static Point* const paths = static_cast<Point*>(big_alloc(2 * Path::CAP * sizeof(Point)));
    static TracePoint* const map = static_cast<TracePoint*>(big_alloc(Trace::CAP * sizeof(TracePoint)));
    static void* const file = big_alloc(Tracks::FILE_MAX);
    s = {};
    s_sim.restart();
    s_no_cards = false;
    s.tracks.init(file);
    s.run.init(paths, paths ? paths + Path::CAP : nullptr);
    g_lap_trace.init(map, MAP_UNIT_M, MAP_STEP_M);
}
static void step(const RideInput& in) {
    if (in.gps_new && timed(in.gps) && in.gps.speed_mph >= COURSE_MIN_MPH) s.course = in.gps.course_deg;
    s.peaks(in);
    if (in.gps_new) s.fix(in);
    if (in.has(RideCommand::ClearLaps)) {
        s.clear_session();
        s.popup(in.now_us, PopupKind::LapsCleared);
    }
    if (in.has(RideCommand::ArmLap) && s.timer.arm()) {
        s.run.stop();
        s.stop_event(in.now_us);
    }
    if (in.has(RideCommand::SetLine)) s.set_line(in);
    if (in.has(RideCommand::ForgetTrack)) s.forget(in);
    if (!s_no_cards) s.cards(in);
    s.map_step();
    s.publish(in, in.commands & 0xF);
}
void lap_step(const RideInput& real) {
    const int32_t mph = g_lap_sim_mph.load(std::memory_order_relaxed);
    if (mph <= 0 && !s_sim.running()) return step(real);
    static RideInput in;                                  // the same, with the oval as GPS
    static GpsState oval;
    in = real;
    if (mph <= 0 || !s_sim.running()) {                   // begins or ends: the present line belongs to the other world
        s_no_cards = true;
        s.drop_line(in);
        s.course = -1;
        s_sim.restart();
        oval = {};
        if (mph <= 0) return step(real);
        in.commands |= 1u << int(RideCommand::SetLine);
    }
    in.gps_new = s_sim.fix(in.now_us, float(mph), oval);
    in.gps = oval;
    step(in);
}
}  // namespace dash
