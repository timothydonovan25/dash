// What the screen files share: colours, number texts, rows. Conditional parts draw an empty text instead of
// nothing, so that the items after them keep their place in the list and are not redrawn.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "ui.h"

namespace dash {
inline constexpr Color WHITE = rgb(255, 255, 255), GREY = rgb(150, 150, 150), DARK = rgb(40, 40, 40);
inline constexpr Color GREEN = rgb(0, 230, 60), YELLOW = rgb(255, 210, 0), RED = rgb(255, 40, 30);
inline constexpr Color RED_ZONE = rgb(90, 0, 0), SELECT = rgb(0, 70, 160);
inline constexpr Align L = Align::Left, C = Align::Center, R = Align::Right;

struct Text { char s[32]; operator const char*() const { return s; } };
inline Text num(int v) {
    Text t;
    if (v == UNKNOWN) snprintf(t.s, sizeof t.s, "--");
    else snprintf(t.s, sizeof t.s, "%d", v);
    return t;
}
inline Text fixed(bool known, double v, int decimals) {      // integers only in printf: no heap, no doubles
    Text t;
    static constexpr int P[] = {1, 10, 100, 1000};
    if (!known || !std::isfinite(v) || std::fabs(v) > 2e6) { snprintf(t.s, sizeof t.s, "--"); return t; }
    const unsigned a = unsigned(std::llround(std::fabs(v) * P[decimals])), p = unsigned(P[decimals]);
    const char* sign = v < 0 && a ? "-" : "";
    if (decimals) snprintf(t.s, sizeof t.s, "%s%u.%0*u", sign, a / p, decimals, a % p);
    else snprintf(t.s, sizeof t.s, "%s%u", sign, a);
    return t;
}
inline Text miles(bool known, uint64_t mm) {                 // cut, not rounded, like any odometer
    Text t;
    if (!known) { snprintf(t.s, sizeof t.s, "--"); return t; }
    const unsigned long long tenths = mm / 160'934;
    snprintf(t.s, sizeof t.s, "%llu.%llu", tenths / 10, tenths % 10);
    return t;
}
// 1:23.45, cut like a stopwatch. 0 and below = none.
inline Text lap_text(int64_t ms, int decimals) {
    Text t;
    if (ms <= 0) { snprintf(t.s, sizeof t.s, "--"); return t; }
    const unsigned v = unsigned(std::min<int64_t>(ms, 59'999'999)), s = v / 1000;
    if (decimals == 1) snprintf(t.s, sizeof t.s, "%u:%02u.%u", s / 60, s % 60, v % 1000 / 100);
    else snprintf(t.s, sizeof t.s, "%u:%02u.%02u", s / 60, s % 60, v % 1000 / 10);
    return t;
}
inline Text clock_text(const Model& m) {
    Text t;
    if (m.hour == UNKNOWN) snprintf(t.s, sizeof t.s, "--:--");
    else snprintf(t.s, sizeof t.s, "%02d:%02d", m.hour, m.minute);
    return t;
}
inline Text gear_text(const Model& m) { return m.gear.gear < 0 ? num(UNKNOWN) : m.gear.gear == 0 ? Text{"N"} : num(m.gear.gear); }

inline void row(Scene& s, int y, const char* label, const char* value, Color c = WHITE) {
    s.text(FONT_MID, 10, y, L, GREY, label);
    s.text(FONT_MID, 470, y, R, c, value);
}
// A bar from the middle to either side. px < 0 = to the left. Two items, so that each keeps one fixed end.
inline void centre_bar(Scene& s, int mid, int half, int y, int h, int px, Color left, Color right) {
    s.fill(box(mid - half, y, 2 * half, h), DARK);
    s.fill(box(mid, y, std::max(px, 0), h), right);
    s.fill(box(mid + std::min(px, 0), y, std::max(-px, 0), h), left);
    s.fill(box(mid - 1, y - 3, 3, h + 6), WHITE);
}

inline bool stunt_result_shown(const Model& m) {
    return m.stunt.last.kind != StuntKind::None && m.now - m.stunt.last_us < Popups::SHOW_US;
}
const char* grade_text(StuntGrade g);
const char* waypoint_name(int id);
const char* perf_name(PerfId id);
Text perf_text(PerfId id, int32_t value);                    // seconds or feet; 0 = none

// ride_screens.cpp
void trip_map_screen(Scene& s, const Model& m);
void waypoints_screen(Scene& s, const Model& m, int selected);
void fuel_screen(Scene& s, const Model& m);
void gear_cal_screen(Scene& s, const Model& m);
void perf_screen(Scene& s);
void stunt_screen(Scene& s, const Model& m);
// track_screens.cpp
void map_frame(Scene& s, const Model& m);                    // m.map with the bike on it
void race_screen(Scene& s, const Model& m);
void lap_screen(Scene& s, const Model& m);
void laps_screen(Scene& s);
void lap_map_screen(Scene& s, const Model& m);
void session_screen(Scene& s, const Model& m);
}  // namespace dash
