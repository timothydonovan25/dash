// Renders every screen with the real drawing code, strip by strip, to PNG files.
//   build-host/shots <folder>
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
    g.rx_us = s_now, g.fix = true, g.lat_deg = 42.3601, g.lon_deg = -71.0589, g.speed_mph = 47, g.course_deg = 211, g.alt_ft = 640;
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
    bool ok = true;
    auto save = [&](const std::string& name, bool live = true) {
        s_now += 300'000;          // DIAG refreshes 4 times per second
        if (live) publish();       // older values would be shown as unknown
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
    for (int i = 0; i < int(ScreenId::Count); i++) {
        ui.nav.screen = ScreenId(i), ui.nav.row = i % 3;
        char n[40];
        snprintf(n, sizeof n, "%02d_%s_%s", i + 1, MODE_NAME[int(SCREEN_INFO[i].mode)], SCREEN_INFO[i].name);
        save(n);
    }
    ui.nav = {};
    press(ui, Button::B, ButtonAction::Press), press(ui, Button::B, ButtonAction::Long);
    save("20_jump_list");
    ui.nav = {};
    health_set(Dev::WheelFront, DevState::Fault, Reason::Quiet);
    save("21_fault_name");
    for (int i = 0; i < 40; i++) s_now += 50'000, publish(), ui.update(s_now);
    save("22_alert");
    return ok ? 0 : 1;
}
