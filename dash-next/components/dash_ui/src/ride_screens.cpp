// Riding features: the later screens of mode RIDE, calibration of the gears and mode SPORT.
#include "widgets.h"

namespace dash {
static Text heading_text(int deg) {
    static const char* const POINT[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    Text t;
    if (deg == UNKNOWN) snprintf(t.s, sizeof t.s, "--");
    else snprintf(t.s, sizeof t.s, "%s %d" DEG, POINT[(deg * 2 + 45) / 90 % 8], deg);
    return t;
}

void trip_map_screen(Scene& s, const Model& m) {
    const SessionState v = g_session.get();
    s.text(FONT_SMALL, 470, 20, R, GREY, "distance mi");
    s.text(FONT_MID, 470, 40, R, WHITE, fixed(g_session.seq() != 0, v.distance_mi, 1));
    s.text(FONT_SMALL, 470, 84, R, GREY, "heading");
    s.text(FONT_MID, 470, 104, R, WHITE, heading_text(m.course));
    s.text(FONT_SMALL, 470, 148, R, GREY, "mph");
    s.text(FONT_MID, 470, 168, R, WHITE, num(m.mph));
    map_frame(s, m);
}

void waypoints_screen(Scene& s, const Model& m, int selected) {
    const GuideState g = g_guide.get();
    for (int i = 0; i < int(WaypointId::Count); i++) {
        const Waypoint& w = g.w[i];
        const int y = 19 + i * 46;
        s.fill(box(3, y - 8, 320, 42), i == selected ? SELECT : BLACK);
        s.text(FONT_MID, 10, y, L, WHITE, waypoint_name(i));
        const bool far = w.distance_m >= 1000 * M_PER_FT;
        if (!w.set) s.text(FONT_MID, 316, y, R, GREY, "not set");
        else s.textf(FONT_MID, 316, y, R, WHITE, "%s %s", fixed(g.valid, far ? w.distance_m / M_PER_MILE : w.distance_m / M_PER_FT, far ? 1 : 0).s, far ? "mi" : "ft");
    }
    s.text(FONT_SMALL, 10, 257, L, GREY, "E: set here      Hold E: clear");

    // Where the selected one lies: seen from the direction of travel, or on a map when the bike does not move
    const Waypoint& w = g.w[std::clamp(selected, 0, int(WaypointId::Count) - 1)];
    if (!w.set || !g.valid) return;
    const int bearing = int(std::lround(w.bearing_deg / 5)) * 5 % 360;
    const float a = float(bearing - (m.course == UNKNOWN ? 0 : m.course)) * RAD_PER_DEG;
    const auto line = [&](float x0, float y0, float x1, float y1) {   // y = towards the waypoint
        const float c = std::cos(a), d = std::sin(a);
        const auto px = [](float v) { return int(std::lround(v)); };
        s.line(px(401 + x0 * c + y0 * d), px(100 + x0 * d - y0 * c), px(401 + x1 * c + y1 * d), px(100 + x1 * d - y1 * c), 3, YELLOW);
    };
    line(0, -50, 0, 50);
    line(0, 50, -24, 20);
    line(0, 50, 24, 20);
    s.text(FONT_SMALL, 401, 166, C, GREY, m.course == UNKNOWN ? "N up" : "from ahead");
    s.text(FONT_MID, 401, 192, C, WHITE, heading_text(bearing));
}

void fuel_screen(Scene& s, const Model& m) {
    const FuelState f = g_fuel.get();
    const ServiceState& v = m.service;
    const auto line = [&s](int y, const char* label, const Text& value, const char* unit) {
        s.text(FONT_MID, 10, y, L, GREY, label);
        s.textf(FONT_MID, 470, y, R, WHITE, "%s %s", value.s, unit);
    };
    line(14, "Fuel left", fixed(f.valid, f.left_gal, 2), "gal");
    line(56, "Range", fixed(f.valid && f.range_mi > 0, f.range_mi, 0), "mi");
    line(98, "Used", fixed(f.valid, f.used_gal, 2), "gal");
    line(140, "Burning now", fixed(f.valid, f.burn_gph, 2), "gal/h");
    s.text(FONT_SMALL, 10, 176, L, YELLOW, "Fuel is an estimate. Do not rely on it.");
    s.fill(box(3, 200, 474, 2), DARK);
    if (!v.enabled) row(s, 214, "Service", "off");
    else if (v.due) row(s, 214, "Service", "DUE", YELLOW);
    else line(214, "Service in", fixed(true, v.left_h, 1), "h");
    s.text(FONT_SMALL, 10, 257, L, GREY, "Filled up, service done: CONFIG FUEL");
}

void gear_cal_screen(Scene& s, const Model& m) {
    using P = GearCalState;
    static const char* const WAIT[] = {"Good, keep going", "No rpm or no speed", "Put it in gear", "Faster, please",
                                       "Hold the rpm still", "Hold the speed still", "Clutch or tyre slips"};
    static_assert(int(P::RatioMoves) == 6);
    const GearCalState& c = m.cal;
    s.text(FONT_MID, 10, 14, L, WHITE, "GEAR CALIBRATION");
    if (c.phase == P::Review) {
        static constexpr int X[] = {60, 200, 340, 470};
        static const char* const HEAD[] = {"gear", "measured", "setting", "error"};
        for (int i = 0; i < 4; i++) s.text(FONT_SMALL, X[i], 54, R, GREY, HEAD[i]);
        for (int i = 0; i < 5; i++) {
            const int y = 76 + i * 34;
            const bool known = c.measured[i] > 0;
            s.text(FONT_MID, X[0], y, R, WHITE, num(i + 1));
            s.text(FONT_MID, X[1], y, R, known ? WHITE : GREY, known ? fixed(true, c.measured[i], 1).s : "skipped");
            s.text(FONT_MID, X[2], y, R, WHITE, num(m.set.*SETTING[int(SetId::gear1) + i].field));
            s.textf(FONT_MID, X[3], y, R, WHITE, "%s %%", fixed(known, c.error_pct[i], 1).s);
        }
        s.text(FONT_SMALL, 10, 257, L, WHITE, "E: save these      B: cancel, change nothing");
        return;
    }
    s.text(FONT_BIG, 60, 70, C, WHITE, num(c.gear));
    char t[48];
    if (c.phase == P::Ready) snprintf(t, sizeof t, "Ride in gear %d, press E", c.gear);
    else if (c.phase == P::GearDone) snprintf(t, sizeof t, "Shift to gear %d, press E", c.gear + 1);
    else snprintf(t, sizeof t, "%s", WAIT[std::min(int(c.wait), 6)]);
    s.text(FONT_MID, 120, 86, L, c.phase == P::Measuring && c.wait != P::None ? YELLOW : WHITE, t);
    const int ms = c.phase == P::GearDone ? 10'000 : std::min<int>(c.steady_ms, 10'000);
    s.fill(box(3, 150, 474, 28), DARK);
    s.fill(box(3, 150, 474 * ms / 10'000, 28), GREEN);
    s.textf(FONT_MID, 10, 192, L, WHITE, "%s of 10 s", fixed(true, ms / 1000, 0).s);
    s.textf(FONT_MID, 470, 192, R, GREY, "%s mph  %s rpm", num(m.mph).s, num(m.rpm).s);
    s.text(FONT_SMALL, 10, 257, L, WHITE, c.phase == P::Measuring ? "Hold E: skip this gear      B: cancel" : "E: go      Hold E: skip      B: cancel");
}

void perf_screen(Scene& s) {
    static const char* const PHASE[] = {"Stop for 1 s to start", "Ready: go", "Running", "Braking"};
    const PerfState p = g_perf.get();
    s.text(FONT_SMALL, 330, 14, R, GREY, "last");
    s.text(FONT_SMALL, 470, 14, R, GREY, "best");
    for (int i = 0; i < int(PerfId::Count); i++) {
        const PerfId id = PerfId(i);
        const int y = 34 + i * 31;
        s.text(FONT_MID, 10, y, L, GREY, perf_name(id));
        s.text(FONT_MID, 330, y, R, WHITE, perf_text(id, p.last[i]));
        s.text(FONT_MID, 470, y, R, p.best[i] > 0 && p.best[i] == p.last[i] ? GREEN : WHITE, perf_text(id, p.best[i]));
    }
    s.textf(FONT_SMALL, 10, 257, L, p.phase == PerfState::Rolling ? GREY : GREEN, "%s", PHASE[int(p.phase) & 3]);
    s.textf(FONT_SMALL, 330, 257, R, GREY, "trap %s", fixed(p.last_trap_mph > 0, p.last_trap_mph, 1).s);
    s.textf(FONT_SMALL, 470, 257, R, GREY, "%s mph", fixed(p.best_trap_mph > 0, p.best_trap_mph, 1).s);
    s.text(FONT_SMALL, 10, 298, L, GREY, "E: clear");
}

void stunt_screen(Scene& s, const Model& m) {
    const StuntState& v = m.stunt;
    const bool live = v.live.kind != StuntKind::None;
    const Stunt& t = live ? v.live : v.last;
    const bool any = t.kind != StuntKind::None;
    s.text(FONT_MID, 10, 14, L, live ? GREEN : GREY, !any ? "No tricks yet" : t.kind == StuntKind::Wheelie ? "WHEELIE" : "STOPPIE");
    s.text(FONT_MID, 470, 14, R, GREY, live ? "" : grade_text(t.grade));
    s.text(FONT_BIG, 130, 54, R, WHITE, num(live ? m.stunt_deg : any ? int(std::lround(t.max_deg)) : UNKNOWN));
    s.text(FONT_SMALL, 138, 99, L, GREY, live ? "deg" : "deg max");
    s.text(FONT_BIG, 470, 54, R, YELLOW, num(any ? t.points : UNKNOWN));
    s.textf(FONT_MID, 10, 128, L, WHITE, "%s s", fixed(any, t.ms / 1000.0, 1).s);
    s.textf(FONT_MID, 250, 128, R, WHITE, "%s ft", fixed(any, t.distance_ft, 0).s);
    s.textf(FONT_MID, 470, 128, R, t.chain_x10 > 10 ? YELLOW : GREY, "chain x%s", fixed(any, t.chain_x10 / 10.0, 1).s);
    s.fill(box(3, 164, 474, 2), DARK);
    const auto best = [&s](int y, const char* label, const Stunt& b) {
        const bool k = b.kind != StuntKind::None;
        s.text(FONT_SMALL, 10, y + 12, L, GREY, label);
        s.textf(FONT_MID, 230, y, R, WHITE, "%s" DEG, fixed(k, b.max_deg, 0).s);
        s.textf(FONT_MID, 340, y, R, WHITE, "%s s", fixed(k, b.ms / 1000.0, 1).s);
        s.text(FONT_MID, 470, y, R, WHITE, num(k ? b.points : UNKNOWN));
    };
    best(174, "best wheelie", v.best_wheelie);
    best(207, "best stoppie", v.best_stoppie);
    s.textf(FONT_MID, 10, 242, L, GREY, "%d tricks", v.count);
    s.textf(FONT_MID, 470, 242, R, WHITE, "Score %ld", long(v.score));
}
}  // namespace dash
