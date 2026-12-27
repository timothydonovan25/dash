// What each screen shows. Every function describes the complete screen; scene.cpp finds the changes.
#include "dash/latency.h"
#include "widgets.h"

namespace dash {
static Text centi(int cg) { return fixed(cg != UNKNOWN, cg == UNKNOWN ? 0 : cg / 100.0, 2); }
static void lean_gauge(Scene& s, const Model& m, int y, int h) {
    constexpr int W = Model::LEAN_PX_MAX;
    centre_bar(s, 3 + W, W, y, h, m.lean_px == UNKNOWN ? 0 : m.lean_px, YELLOW, YELLOW);
}

static void speed_screen(Scene& s, const Model& m) {
    for (int i = 0; i < 8; i++) {                            // 16 levels: a slow fade is not a redraw per step
        const int v = (m.lamps.pwm[i] + 8) / 16 * 16;
        const auto part = [v](int c) { return 35 + (c - 35) * std::min(v, 240) / 240; };
        s.fill(box(3 + i * 60, 3, 54, 24),
               i < 3 ? rgb(part(35), part(255), part(35)) : i < 6 ? rgb(part(255), part(200), part(35)) : rgb(part(255), part(35), part(35)));
    }
    const int red = m.set.flash_rpm * Model::BAR_W / m.rpm_scale;
    s.fill(box(3, 35, red, 28), DARK);
    s.fill(box(3 + red, 35, Model::BAR_W - red, 28), RED_ZONE);
    s.fill(box(3, 35, m.rpm_px, 28), m.rpm_px >= red ? RED : GREEN, TAG_RPM);
    for (int k = 1000; k < m.rpm_scale; k += 1000) s.fill(box(3 + k * Model::BAR_W / m.rpm_scale, 63, 2, 5), GREY);

    s.text(FONT_HUGE, 344, 78, R, WHITE, num(m.mph), TAG_SPEED);
    s.text(FONT_SMALL, 3, 225, L, GREY, "mph");
    s.text(FONT_BIG, 420, 78, C, m.gear.gear == 0 ? GREEN : WHITE, gear_text(m));
    s.text(FONT_MID, 477, 154, R, WHITE, num(m.rpm), TAG_RPM);
    s.text(FONT_SMALL, 352, 166, L, GREY, "rpm");
    s.text(FONT_MID, 477, 203, R, WHITE, clock_text(m));

    lean_gauge(s, m, 250, 24);
    char lean[12] = "--";
    if (m.lean != UNKNOWN) snprintf(lean, sizeof lean, "%d" DEG, std::abs(m.lean));
    s.text(FONT_MID, 370, 250, R, WHITE, lean);
    if (m.gps_known) s.textf(FONT_SMALL, 477, 246, R, GREY, "%d sat", m.gps.sats);
    else s.text(FONT_SMALL, 477, 246, R, YELLOW, "no fix");
    s.textf(FONT_SMALL, 477, 264, R, GREY, "HDOP %s", fixed(m.gps_known, m.gps.hdop, 1).s);

    const char* bad = "";
    for (int d = int(Dev::Count) - 1; d >= 0; d--) {
        const DevState st = health_get(Dev(d)).state;
        if (st == DevState::Fault || st == DevState::Absent) bad = dev_name(Dev(d));
    }
    const Text odo = miles(m.totals.valid, m.totals.odo_mm), trip = miles(m.totals.valid, m.totals.trip_a_mm);
    if (*bad) {                                              // make room for the name
        s.textf(FONT_SMALL, 3, 285, L, WHITE, "ODO %s", odo.s);
        s.textf(FONT_SMALL, 3, 302, L, WHITE, "TRIP %s", trip.s);
    } else {
        s.textf(FONT_MID, 3, 285, L, WHITE, "ODO %s", odo.s);
        s.textf(FONT_MID, 477, 285, R, WHITE, "TRIP %s", trip.s);
    }
    s.text(FONT_MID, 477, 285, R, YELLOW, bad);
}

static void minimal_screen(Scene& s, const Model& m) {
    s.text(FONT_HUGE, 406, 40, R, WHITE, num(m.mph), TAG_SPEED);
    s.text(FONT_BIG, 240, 240, C, WHITE, clock_text(m));
}

static void trip_screen(Scene& s, const Model& m) {
    const Totals& t = m.totals;
    row(s, 14, "Odometer", miles(t.valid, t.odo_mm));
    row(s, 66, "Trip A", miles(t.valid, t.trip_a_mm));
    row(s, 118, "Trip B", miles(t.valid, t.trip_b_mm));
    row(s, 170, "Engine hours", fixed(t.valid, std::floor(t.engine_s / 360.0) / 10, 1));
    row(s, 222, "Top speed", fixed(t.valid, t.top_mph, 0));
    s.text(FONT_SMALL, 10, 290, L, GREY, "Hold E: reset trip A and top speed");
}

static void engine_screen(Scene& s, const Model& m) {
    constexpr int TOP = 100, H = Model::HISTORY_H, X = 12;
    s.text(FONT_BIG, 250, 16, R, WHITE, num(m.rpm), TAG_RPM);
    s.text(FONT_SMALL, 260, 60, L, GREY, "rpm");
    s.text(FONT_BIG, 340, 16, C, m.gear.gear == 0 ? GREEN : WHITE, gear_text(m));
    s.textf(FONT_MID, 477, 20, R, WHITE, "%s V", fixed(m.power.kind == SupplyKind::Bike, m.power.volts, 1).s);
    s.sweep(m.rpm_history, X, TOP, H, GREEN);
    s.fill(box(X, TOP + H - m.set.flash_rpm * H / m.rpm_scale, Sweep::N, 2), RED);
    s.fill(box(X, TOP + H, Sweep::N, 2), GREY);
    s.textf(FONT_SMALL, X, 300, L, GREY, "18 s  0 - %d rpm  line %d", m.rpm_scale, int(m.set.flash_rpm));
}

static void imu_screen(Scene& s, const Model& m) {
    const AttitudeState& a = m.att;
    const bool k = m.att_known;
    s.text(FONT_BIG, 150, 14, R, WHITE, num(m.lean));
    s.text(FONT_SMALL, 160, 58, L, GREY, "lean");
    s.text(FONT_BIG, 380, 14, R, WHITE, num(m.pitch));
    s.text(FONT_SMALL, 390, 58, L, GREY, "pitch");
    lean_gauge(s, m, 90, 20);
    s.text(FONT_SMALL, 325, 94, L, GREY, "g: fwd, left, vert");
    s.text(FONT_MID, 130, 130, R, WHITE, centi(m.fwd_cg));
    s.text(FONT_MID, 290, 130, R, WHITE, centi(m.lat_cg));
    s.text(FONT_MID, 450, 130, R, WHITE, centi(m.vert_cg));
    s.textf(FONT_MID, 10, 176, L, a.airborne ? YELLOW : WHITE, "Air %s s", fixed(k, a.airtime_ms / 1000.0, 2).s);
    s.textf(FONT_MID, 470, 176, R, WHITE, "Landing %s g", fixed(k, a.landing_g, 1).s);
    s.textf(FONT_MID, 10, 222, L, GREY, "Peak L %s" DEG "  R %s" DEG, fixed(k, a.max_lean_left_deg, 0).s, fixed(k, a.max_lean_right_deg, 0).s);
    s.textf(FONT_MID, 470, 222, R, GREY, "Air %s s", fixed(k, a.best_airtime_ms / 1000.0, 2).s);
    s.textf(FONT_MID, 10, 262, L, GREY, "g fwd %s  brake %s  side %s", fixed(k, a.max_fwd_g, 1).s, fixed(k, a.max_brake_g, 1).s, fixed(k, a.max_lat_g, 1).s);
    s.text(FONT_SMALL, 10, 302, L, GREY, "Hold E: reset peaks");
}

// ---- DIAG: small text, read while standing still, refreshed 4 times per second ----
static constexpr int LINE = 20;
static void devices_screen(Scene& s, const Model&) {
    static const char* const STATE[] = {"starting", "ok", "absent", "FAULT"};
    static constexpr Color COLOR[] = {GREY, GREEN, YELLOW, RED};
    s.text(FONT_MID, 10, 6, L, WHITE, "DEVICES");
    s.text(FONT_SMALL, 470, 18, R, GREY, "faults");
    for (int d = 0; d < int(Dev::Count); d++) {
        const Health h = health_get(Dev(d));
        const int y = 48 + d * 26;
        s.text(FONT_SMALL, 10, y, L, WHITE, dev_name(Dev(d)));
        s.text(FONT_SMALL, 170, y, L, COLOR[int(h.state)], STATE[int(h.state)]);
        s.text(FONT_SMALL, 270, y, L, WHITE, reason_text(h.reason));
        s.textf(FONT_SMALL, 470, y, R, GREY, "%u", h.faults);
    }
}
static void sensors_screen(Scene& s, const Model& m) {
    static const char* const SOURCE[] = {"none", "front", "fused", "rear", "GPS"};
    const SpeedState& v = m.speed;
    const GpsState& g = m.gps;
    int y = 8;
    auto line = [&](const char* label) { s.text(FONT_SMALL, 10, y, L, GREY, label); y += LINE; return y - LINE; };
    auto wheel = [&](const char* label, const Wheel& w, float slip) {
        const int at = line(label);
        s.textf(FONT_SMALL, 130, at, L, w.alive ? WHITE : YELLOW, "%s mph  %s  %lu edges  slip %s%%", fixed(true, w.mph, 1).s,
                w.alive ? "alive" : "dead", (unsigned long)w.edges, fixed(true, slip, 0).s);
    };
    wheel("Front wheel", v.front, v.front_slip_pct);
    wheel("Rear wheel", v.rear, v.rear_slip_pct);
    s.textf(FONT_SMALL, 130, line("Fused"), L, WHITE, "%s mph  +- %s", fixed(v.fused_valid, v.fused_mph, 1).s,
            fixed(v.fused_valid, v.fused_sigma_mph, 2).s);
    s.textf(FONT_SMALL, 130, line("Shown"), L, WHITE, "%s mph from %s", num(m.mph).s, SOURCE[int(v.shown_source) % 5]);
    s.textf(FONT_SMALL, 130, line("Gear"), L, WHITE, "%s%s", gear_text(m).s, m.gear.neutral ? "  switch: neutral" : "");
    s.textf(FONT_SMALL, 130, line("Sparks"), L, WHITE, "%lu ok %lu bad %lu lost", (unsigned long)m.tach.sparks,
            (unsigned long)m.tach.rejected, (unsigned long)m.tach.missed);
    s.textf(FONT_SMALL, 130, line("Rpm raw"), L, WHITE, "%ld", long(m.tach.rpm_raw));
    s.textf(FONT_SMALL, 130, line("Attitude"), L, WHITE, "lean %s  pitch %s  yaw %s/s", fixed(m.att_known, m.att.lean_deg, 1).s,
            fixed(m.att_known, m.att.pitch_deg, 1).s, fixed(m.att_known, m.att.yaw_dps, 0).s);
    s.textf(FONT_SMALL, 130, line("GPS"), L, m.gps_known ? WHITE : YELLOW, "%s  %d sat  HDOP %s",
            m.gps_known ? "fix" : "no fix", g.sats, fixed(m.gps_known, g.hdop, 1).s);
    s.textf(FONT_SMALL, 130, line("Position"), L, WHITE, "%s  %s", fixed(m.gps_known, g.lat_deg, 3).s, fixed(m.gps_known, g.lon_deg, 3).s);
    s.textf(FONT_SMALL, 130, line("GPS speed"), L, WHITE, "%s mph  %s" DEG "  %s ft", fixed(m.gps_known, g.speed_mph, 1).s,
            fixed(m.gps_known, g.course_deg, 0).s, fixed(m.gps_known, g.alt_ft, 0).s);
    s.textf(FONT_SMALL, 130, line("GPS link"), L, WHITE, "%lu baud  %d Hz  %lu ok %lu bad", (unsigned long)g.baud, g.rate_hz,
            (unsigned long)g.sentences, (unsigned long)g.bad_checksums);
    s.textf(FONT_SMALL, 130, line("Last sentence"), L, WHITE, "%s s ago", fixed(g.rx_us != 0, double(m.now - g.rx_us) / 1e6, 1).s);
    s.textf(FONT_SMALL, 130, line("UTC"), L, WHITE, "%s  (local %s)", m.clock.valid ? "known" : "--", clock_text(m).s);
}
static void system_screen(Scene& s, const Model& m) {
    static const char* const KIND[] = {"--", "USB", "bike"};
    static const char* const VERDICT[] = {"--", "good", "weak", "bad", "not charging", "overcharging"};
    const SystemState y_ = g_system.get();
    const BusErrors b = g_bus_errors.get();
    const LampFaults f = g_lamp_faults.get();
    const PowerState& p = m.power;
    const LogState& l = m.log;
    int y = 8;
    auto line = [&](const char* label) { s.text(FONT_SMALL, 10, y, L, GREY, label); y += LINE; return y - LINE; };
    s.textf(FONT_SMALL, 130, line("Supply"), L, WHITE, "%s  %s V  %s", KIND[int(p.kind) % 3],
            fixed(p.kind != SupplyKind::Unknown, p.volts, 2).s, VERDICT[int(p.verdict) % 6]);
    s.textf(FONT_SMALL, 130, line("Battery"), L, WHITE, "rest %s  crank %s  charge %s", fixed(p.rest_v > 0, p.rest_v, 1).s,
            fixed(p.crank_min_v > 0, p.crank_min_v, 1).s, fixed(p.charge_v > 0, p.charge_v, 1).s);
    s.textf(FONT_SMALL, 130, line("Temperature"), L, WHITE, "chip %s" DEG "C  IMU %s" DEG "C", fixed(true, y_.chip_c, 0).s, fixed(true, y_.imu_c, 0).s);
    s.textf(FONT_SMALL, 130, line("CPU load"), L, WHITE, "core 0 %d %%  core 1 %d %%", y_.core_load_pct[0], y_.core_load_pct[1]);
    s.textf(FONT_SMALL, 130, line("Internal RAM"), L, WHITE, "%lu kB free, lowest %lu", (unsigned long)(y_.free_internal / 1024), (unsigned long)(y_.min_free_internal / 1024));
    s.textf(FONT_SMALL, 130, line("PSRAM"), L, WHITE, "%lu kB free", (unsigned long)(y_.free_psram / 1024));
    s.textf(FONT_SMALL, 130, line("Last reset"), L, WHITE, "reason %d", y_.reset_reason);
    s.textf(FONT_SMALL, 130, line("Lamp bus"), L, WHITE, "%lu errors", (unsigned long)b.lamp_i2c);
    s.textf(FONT_SMALL, 130, line("Lamp outputs"), L, f.open_mask | f.short_mask | f.overtemp ? YELLOW : WHITE, "open %03x  short %03x%s", f.open_mask, f.short_mask,
            f.overtemp ? "  HOT" : "");
    s.textf(FONT_SMALL, 130, line("Button bus"), L, WHITE, "%lu errors  %lu resets", (unsigned long)b.pod_i2c, (unsigned long)b.pod_resets);
    s.textf(FONT_SMALL, 130, line("IMU"), L, WHITE, "%lu errors  %lu missed", (unsigned long)b.imu_spi, (unsigned long)b.imu_missed);
    s.textf(FONT_SMALL, 130, line("Card"), L, WHITE, "%s  %lu MB free  %lu errors", l.mounted ? "mounted" : l.card_in ? "not mounted" : "none",
            (unsigned long)l.free_mb, (unsigned long)l.card_errors);
    s.textf(FONT_SMALL, 130, line("Ride log"), L, WHITE, "s%03lu  %lu rows", (unsigned long)l.session, (unsigned long)l.rows);
    s.textf(FONT_SMALL, 130, line("Dropped"), L, l.dropped_rows ? YELLOW : WHITE, "%lu rows  %lu tuning", (unsigned long)l.dropped_rows, (unsigned long)l.tune_dropped);
    s.text(FONT_SMALL, 130, line("Panel"), L, WHITE, m.panel);
}
static void latency_screen(Scene& s) {
    static constexpr int X[] = {232, 290, 348, 412, 474};
    static const char* const HEAD[] = {"n", "p50", "p99", "max", "limit"};
    s.text(FONT_SMALL, 4, 2, L, GREY, "microseconds");
    for (int i = 0; i < 5; i++) s.text(FONT_SMALL, X[i], 2, R, GREY, HEAD[i]);
    for (int i = 0; i < int(Probe::Count); i++) {
        const int y = 20 + i * 16;
        const LatencyHist::Summary h = g_latency[i].summary();
        const uint32_t limit = PROBE[i].target_us;
        const uint32_t v[] = {h.count, h.p50_us, h.p99_us, h.max_us, limit};
        s.text(FONT_SMALL, 4, y, L, WHITE, PROBE[i].name);
        for (int c = 0; c < 5; c++) {
            char t[12] = "";
            if (c == 0 ? true : c == 4 ? limit != 0 : h.count != 0)
                snprintf(t, sizeof t, v[c] > 99'999 ? "%luk" : "%lu", (unsigned long)(v[c] > 99'999 ? v[c] / 1000 : v[c]));
            s.text(FONT_SMALL, X[c], y, R, c == 3 && limit && h.max_us > limit ? RED : c == 4 ? GREY : WHITE, t);
        }
    }
}

// ---- CONFIG and the jump list ----
static constexpr int ROWS = 7, ROW_Y = 50, ROW_H = 38;
static int first_row(int selected, int count) { return std::clamp(selected - ROWS / 2, 0, std::max(0, count - ROWS)); }

static void config_screen(Scene& s, const Model& m, const Nav& n) {
    static const char* const ACTION[] = {"", "Lamp test", "Calibrate level", "Reset trip B", "Set finish line here", "Clear laps", "Forget track",
                                         "Calibrate gears", "Filled up", "Service done"};
    const int count = cfg_rows(n.screen), first = first_row(n.row, count);
    s.textf(FONT_MID, 10, 10, L, WHITE, "CONFIG  %s", SCREEN_INFO[int(n.screen)].name);
    s.text(FONT_SMALL, 470, 20, R, GREY, n.editing ? "C / D change, E done" : "E edit, B next group");
    for (int i = 0; i < std::min(ROWS, count); i++) {
        const int k = first + i, y = ROW_Y + i * ROW_H;
        const bool sel = k == n.row;
        const CfgRow r = cfg_row(n.screen, k);
        s.fill(box(3, y - 5, 474, ROW_H - 2), !sel ? BLACK : n.editing ? RED_ZONE : SELECT);
        if (r.set == SetId::Count) {
            s.text(FONT_MID, 10, y, L, WHITE, ACTION[int(r.action)]);
            s.text(FONT_MID, 470, y, R, sel && n.sure ? YELLOW : GREY, sel && n.sure ? "Sure? E" : "E");
        } else {
            const SettingInfo& i2 = SETTING[int(r.set)];
            s.text(FONT_MID, 10, y, L, WHITE, i2.label);
            s.textf(FONT_MID, 470, y, R, WHITE, "%ld %s", long(m.set.*i2.field), i2.unit);
        }
    }
}
static void menu_screen(Scene& s, const Nav& n) {
    constexpr int count = int(ScreenId::Count);
    const int first = first_row(n.row, count);
    s.text(FONT_MID, 10, 10, L, WHITE, "GO TO");
    s.text(FONT_SMALL, 470, 20, R, GREY, "C / D select, E go, A back");
    for (int i = 0; i < ROWS; i++) {
        const int k = first + i, y = ROW_Y + i * ROW_H;
        s.fill(box(3, y - 5, 474, ROW_H - 2), k == n.row ? SELECT : BLACK);
        s.text(FONT_MID, 10, y, L, GREY, MODE_NAME[int(SCREEN_INFO[k].mode)]);
        s.text(FONT_MID, 180, y, L, WHITE, SCREEN_INFO[k].name);
    }
}

const char* grade_text(StuntGrade g) {
    static const char* const T[] = {"", "smooth", "ok", "hard", "loop-out"};
    return T[std::min(int(g), 4)];
}
const char* waypoint_name(int id) {
    static const char* const T[] = {"START", "TRUCK", "CAMP", "FUEL", "MARK"};
    static_assert(sizeof T / sizeof *T == int(WaypointId::Count));
    return T[std::clamp(id, 0, int(WaypointId::Count) - 1)];
}
const char* perf_name(PerfId id) {
    static const char* const T[] = {"0-30 mph", "0-60 mph", "60 ft", "330 ft", "1/8 mile", "Brake 30-0", "Brake 60-0"};
    static_assert(sizeof T / sizeof *T == int(PerfId::Count));
    return T[std::min(int(id), int(PerfId::Count) - 1)];
}
Text perf_text(PerfId id, int32_t v) {
    Text t;
    const bool ft = perf_is_distance(id);
    snprintf(t.s, sizeof t.s, "%.20s %s", fixed(v > 0, ft ? v / 10.0 : v / 1000.0, ft ? 0 : 2).s, ft ? "ft" : "s");
    return t;
}

static constexpr Rect STRIP{0, 278, SCREEN_W, 320};
static void stunt_strip(Scene& s, const Model& m) {
    const bool live = m.stunt.live.kind != StuntKind::None;
    const Stunt& t = live ? m.stunt.live : m.stunt.last;
    const char* name = t.kind == StuntKind::Wheelie ? "WHEELIE" : "STOPPIE";
    s.fill(STRIP, live ? rgb(0, 90, 40) : SELECT);
    s.text(FONT_MID, 8, 286, L, WHITE, name);
    if (live) {
        s.textf(FONT_MID, 226, 286, R, WHITE, "%d" DEG, m.stunt_deg);
        s.textf(FONT_MID, 340, 286, R, WHITE, "%s s", fixed(true, t.ms / 1000.0, 1).s);
        s.textf(FONT_MID, 472, 286, R, YELLOW, "%ld", long(t.points));
    } else {
        s.textf(FONT_SMALL, 158, 298, L, WHITE, "%s" DEG " %s s  %s ft  %s", fixed(true, t.max_deg, 0).s, fixed(true, t.ms / 1000.0, 1).s,
                fixed(true, t.distance_ft, 0).s, grade_text(t.grade));
        s.textf(FONT_MID, 472, 286, R, YELLOW, "%ld", long(t.points));
    }
}
static void popup_strip(Scene& s, const Popup& p) {
    char t[48];
    Color c = SELECT;
    const char* place = waypoint_name(p.arg);
    switch (p.kind) {
    case PopupKind::BestLap: snprintf(t, sizeof t, "BEST LAP  %s", lap_text(p.value, 2).s), c = rgb(0, 110, 40); break;
    case PopupKind::LineSet: snprintf(t, sizeof t, "Finish line set"); break;
    case PopupKind::LineRefused: snprintf(t, sizeof t, "No line: needs GPS and a ride"), c = rgb(140, 80, 0); break;
    case PopupKind::TrackFound: snprintf(t, sizeof t, "Track %d found", p.arg + 1); break;
    case PopupKind::TrackForgotten:                          // 255: it never was on the card
        if (p.arg == 255) snprintf(t, sizeof t, "Finish line forgotten");
        else snprintf(t, sizeof t, "Track %d forgotten", p.arg + 1);
        break;
    case PopupKind::LapsCleared: snprintf(t, sizeof t, "Laps cleared"); break;
    case PopupKind::PerfBest:
        snprintf(t, sizeof t, "BEST %s  %s", perf_name(PerfId(p.arg)), perf_text(PerfId(p.arg), p.value).s), c = rgb(0, 110, 40);
        break;
    case PopupKind::WaypointSet: snprintf(t, sizeof t, "%s set here", place); break;
    case PopupKind::WaypointCleared: snprintf(t, sizeof t, "%s cleared", place); break;
    case PopupKind::WaypointRefused: snprintf(t, sizeof t, "%s not set: no GPS", place), c = rgb(140, 80, 0); break;
    case PopupKind::GearsSaved: snprintf(t, sizeof t, "Gears saved"); break;
    case PopupKind::TankFilled: snprintf(t, sizeof t, "Tank full"); break;
    case PopupKind::ServiceDone: snprintf(t, sizeof t, "Service done"); break;
    default: snprintf(t, sizeof t, "NOT SAVED"), c = rgb(140, 80, 0); break;
    }
    s.fill(STRIP, c);
    s.text(FONT_MID, 8, 286, L, WHITE, t);
}

static void alert_banner(Scene& s, const Model& m, const Alerts& a) {
    if (a.current() == Alert::Count) {
        if (!m.set.popups) return;
        if (m.stunt.live.kind != StuntKind::None || stunt_result_shown(m)) stunt_strip(s, m);
        else if (m.popup) popup_strip(s, *m.popup);
        return;
    }
    char t[48];
    auto dev = [&t](Dev d) { snprintf(t, sizeof t, "%s: %s", dev_name(d), reason_text(health_get(d).reason)); };
    const Text volts = fixed(true, m.power.volts, 1);
    switch (a.current()) {
    case Alert::BatteryHigh: snprintf(t, sizeof t, "BATTERY HIGH  %s V", volts.s); break;
    case Alert::BatteryLow: snprintf(t, sizeof t, "BATTERY LOW  %s V", volts.s); break;
    case Alert::LampsLost: dev(Dev::Lamps); break;
    case Alert::ImuLost: dev(Dev::Imu); break;
    case Alert::FrontWheel: dev(Dev::WheelFront); break;
    case Alert::RearWheel: dev(Dev::WheelRear); break;
    case Alert::ServiceDue: snprintf(t, sizeof t, "SERVICE DUE"); break;
    default: snprintf(t, sizeof t, "CARD STOPPED"); break;
    }
    s.fill(STRIP, rgb(200, 0, 0));
    s.text(FONT_MID, 8, 286, L, WHITE, t);
    s.text(FONT_SMALL, 474, 298, R, WHITE, "E: OK");
}

static void splash_screen(Scene& s) {
    for (int i = 0; i < 8; i++) s.fill(box(120 + i * 30, 120, 24, 12), i < 3 ? GREEN : i < 6 ? YELLOW : RED);
    s.text(FONT_MID, 240, 150, C, WHITE, "DASH");
}

// Over the top of any screen while a wheel slips: left half = wheelspin, right half = lock-up, growing to the middle.
// Always the same number of items, so that nothing after them moves in the list. Off = all of them empty.
static constexpr float SLIP_FULL_PCT = 50;                   // (guess) end of each half
static void slip_bar(Scene& s, const Model& m) {
    constexpr int HALF = Model::BAR_W / 2, X0 = 3, X1 = X0 + Model::BAR_W, H = 8;
    const SlipState& v = m.slip;
    const bool on = m.set.slip_bar && (v.spin_peak_pct > 0 || v.lock_peak_pct > 0);
    const auto px = [on](float pct) { return on ? int(std::clamp(pct / SLIP_FULL_PCT, 0.f, 1.f) * (HALF - 6)) / 4 * 4 : 0; };   // steps of 4
    const int spin = px(v.spin_pct), spin_peak = px(v.spin_peak_pct), lock = px(v.lock_pct), lock_peak = px(v.lock_peak_pct);
    const Color c = v.lock_front ? RED : rgb(255, 120, 0);   // a locked front wheel is the dangerous one
    s.fill(on ? box(0, 0, SCREEN_W, H + 2) : Rect{}, DARK);
    s.fill(box(X0, 0, spin, H), YELLOW);
    s.fill(spin_peak ? box(X0 + spin_peak, 0, 4, H) : Rect{}, YELLOW);
    s.fill(box(X1 - lock, 0, lock, H), c);
    s.fill(lock_peak ? box(X1 - lock_peak - 4, 0, 4, H) : Rect{}, c);
}

void build_screen(Scene& s, const Model& m, const Nav& n, const Alerts& a) {
    if (m.splash) {
        splash_screen(s);
    } else if (m.calibrating()) {
        gear_cal_screen(s, m);
    } else if (n.menu) {
        menu_screen(s, n);
    } else {
        switch (n.screen) {
        case ScreenId::Speed: speed_screen(s, m); break;
        case ScreenId::Minimal: minimal_screen(s, m); break;
        case ScreenId::Trip: trip_screen(s, m); break;
        case ScreenId::TripMap: trip_map_screen(s, m); break;
        case ScreenId::Waypoints: waypoints_screen(s, m, n.row); break;
        case ScreenId::Fuel: fuel_screen(s, m); break;
        case ScreenId::Race: race_screen(s, m); break;
        case ScreenId::Lap: lap_screen(s, m); break;
        case ScreenId::Laps: laps_screen(s); break;
        case ScreenId::LapMap: lap_map_screen(s, m); break;
        case ScreenId::Session: session_screen(s, m); break;
        case ScreenId::Perf: perf_screen(s); break;
        case ScreenId::Stunt: stunt_screen(s, m); break;
        case ScreenId::Engine: engine_screen(s, m); break;
        case ScreenId::Imu: imu_screen(s, m); break;
        case ScreenId::DiagDevices: devices_screen(s, m); break;
        case ScreenId::DiagSensors: sensors_screen(s, m); break;
        case ScreenId::DiagSystem: system_screen(s, m); break;
        case ScreenId::DiagLatency: latency_screen(s); break;
        default: config_screen(s, m, n); break;
        }
    }
    slip_bar(s, m);
    alert_banner(s, m, a);
}
}  // namespace dash
