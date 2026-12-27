// Mode TRACK: lap timing.
#include "widgets.h"

namespace dash {
static constexpr Color AMBER = rgb(255, 200, 35);            // the middle lamps
static constexpr int DELTA_FULL_MS = 2000;                   // end of the delta bar

static Text delta_text(int tenths) {
    Text t;
    if (tenths == UNKNOWN) { snprintf(t.s, sizeof t.s, "--"); return t; }
    const int a = std::min(std::abs(tenths), 999);
    snprintf(t.s, sizeof t.s, "%s%d.%d", tenths > 0 ? "+" : tenths < 0 ? "-" : "", a / 10, a % 10);
    return t;
}
static Color delta_color(int tenths) { return tenths == UNKNOWN || tenths == 0 ? WHITE : tenths < 0 ? GREEN : RED; }
static const char* phase_text(const Model& m) {
    switch (m.lap.phase) {
    case LapPhase::NoLine: return "No line: hold E to set it here";
    case LapPhase::NoGps: return "No GPS";
    case LapPhase::Ready: return "Ready";
    default: return "Timing";
    }
}
static void phase_line(Scene& s, const Model& m, int x, int y) {
    const LapPhase p = m.lap.phase;
    s.text(FONT_SMALL, x, y, L, p == LapPhase::Timing ? GREEN : p == LapPhase::Ready ? WHITE : YELLOW, phase_text(m));
}
// The last lap blinks for 5 s if it is the best.
static Color last_color(const Model& m) {
    const int64_t age = m.now - m.lap.finish_us;
    return m.lap.last_is_best && age < 5'000'000 && (age / 250'000 & 1) == 0 ? GREEN : WHITE;
}

void race_screen(Scene& s, const Model& m) {
    // Rev bar: each colour starts where its first lamp lights, and only its right end moves.
    const auto at = [&m](int rpm) { return std::clamp(rpm * Model::BAR_W / m.rpm_scale, 0, int(Model::BAR_W)); };
    const int first = m.set.first_lamp_rpm, span = m.set.lamp_span_rpm;
    const int end[] = {at(first + span * 3 / 7), at(first + span * 6 / 7), Model::BAR_W};
    static constexpr Color COLOR[] = {GREEN, AMBER, RED};
    s.fill(box(3, 12, Model::BAR_W, 44), DARK);
    for (int i = 0, from = 0; i < 3; from = end[i++])
        s.fill(box(3 + from, 12, std::clamp(m.rpm_px, from, end[i]) - from, 44), COLOR[i], TAG_RPM);

    if (m.gear.gear == 0) s.text(FONT_BIG, 70, 130, C, GREEN, "N");
    else s.text(FONT_HUGE, 126, 76, R, WHITE, m.gear.gear < 0 ? "-" : num(m.gear.gear).s);
    s.text(FONT_BIG, 470, 72, R, delta_color(m.delta), delta_text(m.delta));
    s.text(FONT_SMALL, 150, 117, L, GREY, "delta");
    s.text(FONT_BIG, 470, 146, R, WHITE, lap_text(m.lap_ms, 1));
    s.text(FONT_SMALL, 150, 191, L, GREY, "lap");
    s.text(FONT_SMALL, 150, 230, L, GREY, "last");
    s.text(FONT_MID, 306, 218, R, last_color(m), lap_text(m.lap.last_ms, 2));
    s.text(FONT_SMALL, 316, 230, L, GREY, "best");
    s.text(FONT_MID, 470, 218, R, WHITE, lap_text(m.lap.best_ms, 2));
    phase_line(s, m, 10, 257);
}

void lap_screen(Scene& s, const Model& m) {
    const LapState& l = m.lap;
    const int half = Model::BAR_W / 2;
    const int px = m.delta == UNKNOWN ? 0 : std::clamp(m.delta * 100 * half / DELTA_FULL_MS, -half, half);
    centre_bar(s, 240, half, 14, 20, px, GREEN, RED);        // left = faster
    s.text(FONT_BIG, 250, 46, R, WHITE, lap_text(m.lap_ms, 1));
    s.text(FONT_BIG, 470, 46, R, delta_color(m.delta), delta_text(m.delta));

    const auto cell = [&s](int x, int y, const char* label, const char* value, Color c) {
        s.text(FONT_SMALL, x, y + 12, L, GREY, label);
        s.text(FONT_MID, x + 220, y, R, c, value);
    };
    cell(10, 120, "last", lap_text(l.last_ms, 2), last_color(m));
    cell(250, 120, "best", lap_text(l.best_ms, 2), WHITE);
    cell(10, 154, "laps", num(l.count), WHITE);
    cell(250, 154, "ideal", lap_text(l.ideal_ms, 2), WHITE);
    for (int i = 0; i < 3; i++) {
        const int x = 10 + i * 156;
        const bool here = l.phase == LapPhase::Timing && l.splits_known && l.sector == i;
        s.fill(box(x, 190, 148, 3), here ? GREEN : DARK);
        s.textf(FONT_SMALL, x, 212, L, GREY, "S%d", i + 1);
        s.text(FONT_MID, x + 148, 200, R, l.sector_ms[i] > 0 && l.sector_ms[i] == l.best_sector_ms[i] ? GREEN : WHITE, lap_text(l.sector_ms[i], 2));
        s.textf(FONT_SMALL, x + 148, 234, R, GREY, "best %s", lap_text(l.best_sector_ms[i], 2).s);
    }
    phase_line(s, m, 10, 257);
    if (l.track >= 0 && l.phase != LapPhase::NoLine) s.textf(FONT_SMALL, 470, 257, R, GREY, "track %d", l.track + 1);
}

void laps_screen(Scene& s) {
    static constexpr int ROWS = 7;
    static constexpr int X[] = {62, 200, 262, 362, 412, 470};
    static const char* const HEAD[] = {"lap", "time", "mph", "rpm", "left", "right"};
    const LapTable t = g_lap_table.get();
    for (int i = 0; i < 6; i++) s.text(FONT_SMALL, X[i], 14, R, GREY, HEAD[i]);
    const auto line = [&s](int y, const LapRecord& r, Color c) {
        s.text(FONT_MID, X[0], y, R, c, num(r.number));
        s.text(FONT_MID, X[1], y, R, c, lap_text(r.ms, 2));
        s.text(FONT_MID, X[2], y, R, c, fixed(true, r.top_mph, 0));
        s.text(FONT_MID, X[3], y, R, c, num(r.top_rpm));
        s.text(FONT_MID, X[4], y, R, c, fixed(true, r.lean_left_deg, 0));
        s.text(FONT_MID, X[5], y, R, c, fixed(true, r.lean_right_deg, 0));
    };
    if (t.best.ms <= 0) {
        s.text(FONT_MID, 240, 130, C, GREY, "No laps yet");
        return;
    }
    line(38, t.best, GREEN);                                 // always in sight, also when it is an old one
    s.fill(box(3, 68, 474, 2), DARK);
    const int n = std::min<int>({t.count, LapTable::N, ROWS});
    for (int i = 0; i < n; i++) line(78 + i * 33, t.lap[i], t.lap[i].number == t.best.number ? GREEN : WHITE);
}

// The bike with its direction, and the frame of both maps.
static void map_frame(Scene& s, const Model& m) {
    s.map(m.map, WHITE);
    if (!m.map.count()) s.text(FONT_MID, 173, 130, C, GREY, "No trace yet");
    else s.text(FONT_SMALL, 10, 14, L, GREY, "N up");
    int x, y;
    if (!m.gps_known || !m.map.place(m.gps.lat_deg, m.gps.lon_deg, x, y)) return;
    if (m.course != UNKNOWN) {
        const float a = float(m.course) * RAD_PER_DEG;
        s.line(x, y, x + int(std::lround(std::sin(a) * 16)), y - int(std::lround(std::cos(a) * 16)), 1, YELLOW);
    }
    s.fill(box(x - 4, y - 4, 9, 9), YELLOW);
}

void lap_map_screen(Scene& s, const Model& m) {
    s.text(FONT_SMALL, 470, 20, R, GREY, "lap");
    s.text(FONT_MID, 470, 40, R, WHITE, lap_text(m.lap_ms, 1));
    s.text(FONT_SMALL, 470, 84, R, GREY, "delta");
    s.text(FONT_MID, 470, 104, R, delta_color(m.delta), delta_text(m.delta));
    s.text(FONT_SMALL, 470, 148, R, GREY, "best");
    s.text(FONT_MID, 470, 168, R, WHITE, lap_text(m.lap.best_ms, 2));
    int x, y;
    if (m.lap.phase != LapPhase::NoLine && m.map.place(m.lap.line_lat, m.lap.line_lon, x, y)) {
        const float a = m.lap.line_heading_deg * RAD_PER_DEG;   // the line lies across the direction of travel
        const int dx = int(std::lround(std::cos(a) * 10)), dy = int(std::lround(std::sin(a) * 10));
        s.line(x - dx, y - dy, x + dx, y + dy, 1, RED);
    }
    map_frame(s, m);
}

void session_screen(Scene& s, const Model& m) {
    const SessionState v = g_session.get();
    const bool k = g_session.seq() != 0;
    const auto cell = [&s](int i, const char* label, const char* value) {
        const int x = i & 1 ? 250 : 10, y = 16 + i / 2 * 52;
        s.text(FONT_SMALL, x, y, L, GREY, label);
        s.text(FONT_MID, x + 220, y + 17, R, WHITE, value);
    };
    cell(0, "Best lap", lap_text(m.lap.best_ms, 2));
    cell(1, "Ideal lap", lap_text(m.lap.ideal_ms, 2));
    cell(2, "Track record", lap_text(m.lap.record_ms, 2));
    cell(3, "Distance mi", fixed(k, v.distance_mi, 1));
    char t[16] = "--";
    if (k) snprintf(t, sizeof t, "%lu:%02lu", (unsigned long)(v.riding_s / 3600), (unsigned long)(v.riding_s / 60 % 60));
    cell(4, "Riding h:min", t);
    cell(5, "Jumps", num(k ? v.jumps : UNKNOWN));
    cell(6, "Top mph", fixed(k, v.top_mph, 0));
    cell(7, "Average mph", fixed(k, v.avg_mph, 0));
    cell(8, "Altitude ft", fixed(v.alt_known, v.alt_ft, 0));
    char r[72] = "--";
    if (v.alt_known) snprintf(r, sizeof r, "%s - %s", fixed(true, v.alt_min_ft, 0).s, fixed(true, v.alt_max_ft, 0).s);
    cell(9, "Low - high", r);
}
}  // namespace dash
