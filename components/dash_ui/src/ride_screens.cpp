// Riding features: calibration of the gears and mode SPORT.
#include "widgets.h"

namespace dash {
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
