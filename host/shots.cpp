// Renders every screen with the real drawing code, strip by strip, to PNG files.
//   build-host/shots <folder>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "dash/latency.h"
#include "dash/parts.h"
#include "scan.h"
#include "ui.h"
using namespace dash;

namespace dash {   // the other parts, absent here
void rt_command(RtCommand) {}
void data_command(DataCommand) {}
}

static uint32_t crc(const std::vector<uint8_t>& d) {
    uint32_t c = ~0u;
    for (uint8_t b : d) {
        c ^= b;
        for (int i = 0; i < 8; i++) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0);
    }
    return ~c;
}
static void be32(std::vector<uint8_t>& v, uint32_t x) { for (int s = 24; s >= 0; s -= 8) v.push_back(uint8_t(x >> s)); }
static void chunk(FILE* f, const char* type, const std::vector<uint8_t>& data) {
    std::vector<uint8_t> len, body(type, type + 4), sum;
    be32(len, uint32_t(data.size()));
    body.insert(body.end(), data.begin(), data.end());
    be32(sum, crc(body));
    fwrite(len.data(), 1, 4, f), fwrite(body.data(), 1, body.size(), f), fwrite(sum.data(), 1, 4, f);
}
static bool write_png(const std::string& path, const std::vector<Color>& im) {   // stored deflate blocks
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    std::vector<uint8_t> head, z{0x78, 0x01};
    be32(head, SCREEN_W), be32(head, SCREEN_H);
    head.insert(head.end(), {8, 2, 0, 0, 0});
    uint32_t a = 1, b = 0;
    constexpr int LINE = 1 + 3 * SCREEN_W;
    for (int y = 0; y < SCREEN_H; y++) {
        z.insert(z.end(), {uint8_t(y == SCREEN_H - 1), LINE & 255, LINE >> 8, uint8_t(~LINE & 255), uint8_t(~LINE >> 8 & 255)});
        auto put = [&](int v) { z.push_back(uint8_t(v)); a = (a + uint32_t(v)) % 65521, b = (b + a) % 65521; };
        put(0);
        for (int x = 0; x < SCREEN_W; x++) {
            const Color c = im[y * SCREEN_W + x];
            put((c >> 11) * 255 / 31), put((c >> 5 & 63) * 255 / 63), put((c & 31) * 255 / 31);
        }
    }
    be32(z, b << 16 | a);
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    chunk(f, "IHDR", head), chunk(f, "IDAT", z), chunk(f, "IEND", {});
    return fclose(f) == 0;
}

static int64_t s_now = 60'000'000;
static void publish_ride();
static void place(double a, double& lat, double& lon);
static void publish() {
    TachState t{s_now, s_now, 7430, 7450, 51234, 210, 3};
    g_tach.publish(t);
    LampState l{};
    for (int i = 0; i < 4; i++) l.pwm[i] = 254;
    l.pwm[4] = 120, l.lit = 4;
    g_lamps.publish(l);
    SpeedState v{};
    v.t_us = s_now, v.shown_mph = v.fused_mph = 47.3f, v.fused_valid = true, v.fused_sigma_mph = 0.21f;
    v.shown_source = SpeedSource::Front;
    v.front = {47.3f, s_now, 9000, true}, v.rear = {48.1f, s_now, 6000, true};
    v.rear_slip_pct = 1.7f;
    g_speed.publish(v);
    g_gear.publish({4, false});
    AttitudeState a{};
    a.sample_us = s_now, a.valid = true, a.lean_deg = -27.4f, a.pitch_deg = 3.2f, a.fwd_g = 0.22f, a.lat_g = -0.08f, a.vert_g = 1.13f;
    a.airtime_ms = 640, a.landing_g = 3.4f, a.max_lean_left_deg = 41, a.max_lean_right_deg = 38, a.max_fwd_g = 0.6f, a.max_brake_g = 0.8f;
    a.max_lat_g = 0.4f, a.best_airtime_ms = 910;
    g_attitude.publish(a);
    GpsState g{};
    g.rx_us = s_now, g.fix = true, place(2.2, g.lat_deg, g.lon_deg), g.speed_mph = 47, g.course_deg = 211, g.alt_ft = 640;
    g.hdop = 0.9f, g.sats = 11, g.baud = 115200, g.rate_hz = 10, g.sentences = 1200;
    g_gps.publish(g);
    g_clock.publish({int64_t(14 * 60 + 32) * 60'000'000 - s_now, true});
    g_power.publish({SupplyKind::Bike, 13.9f, 12.6f, 9.8f, 14.1f, BatteryVerdict::Good});
    g_totals.publish({true, 3'456'789'000, 38'500'000, 212'000'000, 412'000, 68});
    LogState lg{};
    lg.card_in = lg.mounted = lg.recording = true, lg.session = 17, lg.rows = 5120, lg.free_mb = 29000;
    g_log.publish(lg);
    SystemState y{};
    y.chip_c = 47, y.imu_c = 31, y.free_internal = 410'000, y.min_free_internal = 390'000, y.free_psram = 29'000'000, y.core_load_pct[1] = 21;
    g_system.publish(y);
    publish_ride();
}
// A closed bend shape of about 2 miles, as the ride task would trace it.
static void place(double a, double& lat, double& lon) {
    lat = 42.3601 + 0.0060 * std::sin(a) + 0.0015 * std::sin(3 * a), lon = -71.0589 + 0.0110 * std::cos(a) + 0.0016 * std::cos(2 * a);
}
static void publish_traces() {
    static TracePoint buf[2][Trace::CAP];
    double lat, lon;
    g_lap_trace.init(buf[0], 1, 5), g_trip_trace.init(buf[1], 4, 10);
    g_lap_trace.restart(42.3601, -71.0589), g_trip_trace.restart(42.3601, -71.0589);
    for (int i = 0; i <= 720; i++) {
        place(i * 0.0087266, lat, lon), g_lap_trace.add(lat, lon);
        g_trip_trace.add(42.3601 + i * 0.0002 * std::cos(i * 0.02), -71.0589 + i * 0.0003);
    }
}
static void publish_ride() {
    LapState l{};
    l.t_us = s_now, l.phase = LapPhase::Timing, l.track = 2, l.start_us = s_now - 47'300'000, l.finish_us = l.start_us;
    l.last_ms = 84'120, l.best_ms = 83'450, l.ideal_ms = 82'990, l.record_ms = 82'710, l.count = 7;
    l.delta_valid = l.splits_known = true, l.delta_ms = -340, l.sector = 1;
    const int32_t sector[] = {27'300, 28'410, 28'410}, best[] = {27'300, 28'100, 27'590};
    for (int i = 0; i < 3; i++) l.sector_ms[i] = sector[i], l.best_sector_ms[i] = best[i];
    place(0, l.line_lat, l.line_lon);
    l.line_heading_deg = 10;
    g_lap.publish(l);
    LapTable t{};
    t.count = 8;
    for (int i = 0; i < 8; i++) t.lap[i] = {uint16_t(7 - i), uint16_t(9100 + i * 37), 83'450 + i * i * 170 + (i == 0) * 670, 71.f + i, 38.f + i, 41.f - i};
    t.best = t.lap[1];
    g_lap_table.publish(t);
    GuideState w{};
    w.valid = true;
    w.w[0] = {true, 0, 0, 5230, 48}, w.w[1] = {true, 0, 0, 212, 301}, w.w[3] = {true, 0, 0, 14'800, 190};
    g_guide.publish(w);
    g_fuel.publish({true, 1.12f, 0.48f, 0.71f, 44});
    g_service.publish({true, false, 7.4f});
    PerfState p{};
    const int32_t last[] = {2840, 6910, 2650, 6480, 9950, 412, 1580}, record[] = {2710, 6910, 2610, 6480, 9820, 398, 0};
    for (int i = 0; i < 7; i++) p.last[i] = last[i], p.best[i] = record[i];
    p.last[6] = 0, p.last_trap_mph = 71.3f, p.best_trap_mph = 72.1f, p.phase = PerfState::Staged;
    g_perf.publish(p);
    StuntState st{};
    st.last = {StuntKind::Wheelie, StuntGrade::Smooth, 15, 1240, 2300, 41, 88}, st.last_us = s_now - 8'000'000;
    st.best_wheelie = st.last, st.best_stoppie = {StuntKind::Stoppie, StuntGrade::Hard, 10, 310, 900, 27, 22}, st.score = 4180, st.count = 6;
    g_stunt.publish(st);
    g_session.publish({18.4f, 78, 41, 1640, 6, true, 640, 580, 910});
}
static void press(Ui& ui, Button b, ButtonAction a) { ui.button({s_now, b, a}); }
static std::vector<Color> shoot(Ui& ui) {
    ui.update(s_now);
    ui.damage.add(SCREEN);
    std::vector<Color> im(SCREEN_W * SCREEN_H), px(STRIP_PX);
    for (Dirty d; ui.damage.pop(d);) {
        StripPlan plan(d.r, 100);
        Rect r, w;
        for (bool open; plan.next(r, open, w);) {
            Canvas c(px.data(), r);
            ui.render(c);
            for (int x = r.x0; x < r.x1; x++)
                for (int y = r.y0; y < r.y1; y++) im[y * SCREEN_W + x] = px[(r.x1 - 1 - x) * r.h() + y - r.y0];
        }
    }
    return im;
}

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : ".";
    static Ui ui;
    ui.model.map.init();
    bool ok = true;
    auto save = [&](const std::string& name, bool live = true, const StuntState* trick = nullptr) {
        s_now += 300'000;          // DIAG refreshes 4 times per second
        if (live) publish();       // older values would be shown as unknown
        if (trick) g_stunt.publish(*trick);
        ok &= write_png(dir + "/" + name + ".png", shoot(ui));
    };
    save("00_boot_unknown", false);
    for (int i = 0; i < int(Dev::Count); i++) health_set(Dev(i), DevState::Ok);
    for (int i = 0; i < 300; i++) for (Probe p : {Probe::RpmPixel, Probe::TachLatch, Probe::FullScreen}) probe(p, 100 + i * 5);
    for (int i = 0; i < 600; i++) {
        s_now += 40'000;
        publish();
        TachState t = g_tach.get();
        t.rpm = 3000 + i * 37 % 6000;
        if (i < 599) g_tach.publish(t);
        ui.update(s_now);
    }
    publish_traces();
    for (int i = 0; i < int(ScreenId::Count); i++) {
        ui.nav.screen = ScreenId(i), ui.nav.row = i % 3;
        char n[40];
        snprintf(n, sizeof n, "%02d_%s_%s", i + 1, MODE_NAME[int(SCREEN_INFO[i].mode)], SCREEN_INFO[i].name);
        save(n);
    }
    ui.nav = {};
    press(ui, Button::B, ButtonAction::Press), press(ui, Button::B, ButtonAction::Long);
    save("40_jump_list");
    ui.nav = {};
    health_set(Dev::WheelFront, DevState::Fault, Reason::Quiet);
    save("41_fault_name");
    for (int i = 0; i < 40; i++) s_now += 50'000, publish(), ui.update(s_now);
    save("42_alert");
    health_set(Dev::WheelFront, DevState::Ok);
    for (int i = 0; i < 60; i++) s_now += 50'000, publish(), ui.update(s_now);
    g_popups.push({s_now, PopupKind::BestLap, 0, 83'450});
    save("43_popup");
    StuntState t{};
    g_gear_cal.publish({GearCalState::Measuring, GearCalState::SpeedMoves, 3, 6300, {}, {}});
    save("46_cal_measuring");
    g_gear_cal.publish({GearCalState::GearDone, GearCalState::None, 3, 10'000, {}, {}});
    save("47_cal_done");
    g_gear_cal.publish({GearCalState::Review, GearCalState::None, 5, 0, {418.2f, 291.4f, 0, 166.1f, 128.7f}, {0.4f, -0.5f, 0, -0.7f, 1.0f}});
    save("48_cal_review");
    g_gear_cal.publish({});
    g_slip.publish({22, 34, 9, 18, true});
    save("49_slip_bar");
    g_slip.publish({});
    t.live = {StuntKind::Wheelie, StuntGrade::None, 15, 1240, 2300, 41, 88}, t.angle_deg = 38;
    save("44_stunt_live", true, &t);
    t.last = t.live, t.last.grade = StuntGrade::Smooth, t.last_us = s_now, t.live = {};
    save("45_stunt_result", true, &t);
    Settings intro;                // a second start, with the splash and the sweep on
    intro.splash = intro.start_sweep = 1;
    g_settings.publish(intro), g_tach.publish({}), g_speed.publish({}), g_lamps.publish({});
    static Ui again;
    ok &= write_png(dir + "/50_splash.png", shoot(again));
    s_now += 1'000'000, shoot(again), s_now += 400'000;
    ok &= write_png(dir + "/51_sweep.png", shoot(again));
    return ok ? 0 : 1;
}
