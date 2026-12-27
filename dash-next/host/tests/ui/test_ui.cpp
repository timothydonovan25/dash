#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>
#include "dash/parts.h"
#include "scan.h"
#include "test.h"
#include "ui.h"
using namespace dash;

static int s_commands, s_resets;
namespace dash {
void rt_command(RtCommand) { s_commands++; }
void data_command(DataCommand) { s_resets++; }
}

// A panel in memory. The UI writes only damaged strips to it, as the driver does.
struct Bench {
    std::unique_ptr<Ui> ui = std::make_unique<Ui>();
    std::vector<Color> panel = std::vector<Color>(SCREEN_W * SCREEN_H, 0xdead);
    int64_t t = 100'000'000;
    int pixels = 0, rects = 0;
    Bench() { g_settings.publish(Settings{}); for (int i = 0; i < int(Dev::Count); i++) health_set(Dev(i), DevState::Ok); }

    static void put(std::vector<Color>& to, const Rect& r, const std::vector<Color>& px) {
        for (int x = r.x0; x < r.x1; x++)
            for (int y = r.y0; y < r.y1; y++) to[y * SCREEN_W + x] = px[(r.x1 - 1 - x) * r.h() + y - r.y0];
    }
    void flush(int abort_after = -1) {              // abort: a button interrupts, the rest stays damaged
        pixels = rects = 0;
        for (Dirty d; ui->damage.pop(d);) {
            StripPlan p(d.r, rand() % SCREEN_W);
            rects++;
            Rect r, w;
            for (bool open; p.next(r, open, w);) {
                std::vector<Color> px(r.area());
                Canvas c(px.data(), r);
                ui->render(c);
                put(panel, r, px);
                pixels += r.area();
                if (abort_after-- == 0) {
                    Rect rest[2];
                    for (int i = 0, n = p.rest(rest); i < n; i++) ui->damage.add(rest[i]);
                    return;
                }
            }
        }
    }
    void step(int ms = 10) { ui->update(t += ms * 1000); }
    bool exact() const {
        std::vector<Color> px(SCREEN_W * SCREEN_H), whole(px);
        Canvas c(px.data(), SCREEN);
        ui->render(c);
        put(whole, SCREEN, px);
        return whole == panel;
    }
    double wire_ms() const { return pixels * 80e-6 + rects * 0.024; }   // computed: 25 MHz, 2 bytes per pixel
};
static void tach(Bench& b, int rpm) { g_tach.publish({b.t, b.t, rpm, rpm, 1, 0, 0}); }
static void speed(Bench& b, float mph) {
    SpeedState s{};
    s.t_us = b.t + 10'000, s.shown_mph = mph, s.shown_source = SpeedSource::Front;
    g_speed.publish(s);
}
static void lean(Bench& b, float deg) {
    AttitudeState a{};
    a.sample_us = b.t + 10'000, a.valid = true, a.lean_deg = deg, a.vert_g = 1;
    g_attitude.publish(a);
}

TEST(shown_number_does_not_flicker) {
    Steady s;
    int changes = 0, last = s.show(true, 47.45f);
    for (int i = 0; i < 1000; i++) {
        const int v = s.show(true, 47.5f + (i & 1 ? 0.15f : -0.15f));   // noise around the rounding point
        changes += v != last, last = v;
    }
    CHECK(changes <= 1);
    CHECK(s.show(true, 48.8f) == 49 && s.show(true, 0) == 0);
    CHECK(s.show(false, 48) == UNKNOWN);
    CHECK(s.show(true, 48.4f) == 48);
    CHECK(s.show(true, NAN) == UNKNOWN);
}
TEST(damaged_strips_give_the_same_picture_as_a_full_redraw) {
    srand(7);
    Bench b;
    b.step(); b.flush();
    CHECK(b.exact());
    static const ButtonAction ACT[] = {ButtonAction::Press, ButtonAction::Release, ButtonAction::Long, ButtonAction::Repeat};
    int bad = 0;
    for (int i = 0; i < 1500; i++) {
        if (rand() % 3) tach(b, rand() % 11000);
        if (rand() % 3) speed(b, float(rand() % 1200) / 10);
        if (rand() % 3) lean(b, float(rand() % 1200) / 10 - 60);
        if (rand() % 20 == 0) g_gear.publish({int8_t(rand() % 7 - 1), false});
        if (rand() % 10 == 0) health_set(Dev(rand() % int(Dev::Count)), DevState(rand() % 4), Reason::NoReply);
        LampState l{};
        for (uint8_t& p : l.pwm) p = uint8_t(rand());
        if (rand() % 5 == 0) g_lamps.publish(l);
        if (rand() % 12 == 0) b.ui->button({b.t, Button(rand() % 5), ACT[rand() % 4]});
        b.step(rand() % 100);
        if (rand() % 4 == 0) { b.flush(rand() % 6); continue; }
        b.flush();
        bad += !b.exact();
    }
    CHECK(bad == 0);
}
TEST(unknown_values_are_dashes) {
    Bench b;
    g_speed.publish({}); g_attitude.publish({}); g_totals.publish({});
    b.step();
    CHECK(b.ui->model.mph == UNKNOWN && b.ui->model.lean == UNKNOWN);
    speed(b, 30); b.step(); CHECK(b.ui->model.mph == 30);
    b.step(700); CHECK(b.ui->model.mph == UNKNOWN);          // the source went silent
    tach(b, 7430); b.step(); CHECK(b.ui->model.rpm == 7450);
    health_set(Dev::Tach, DevState::Fault, Reason::BusError);   // the capture hardware did not start
    tach(b, 0); b.step(); CHECK(b.ui->model.rpm == UNKNOWN);
}
TEST(wire_time_of_updates_on_speed) {
    Bench b;
    tach(b, 7000); speed(b, 47); lean(b, 10); b.step(); b.flush();
    speed(b, 48); lean(b, 10); b.step(); b.flush();
    printf("  one digit:     %6d px, %d windows, %.2f ms of wire (computed)\n", b.pixels, b.rects, b.wire_ms());
    CHECK(b.wire_ms() <= 1.6);
    tach(b, 7130); speed(b, 48); lean(b, 10); b.step(); b.flush();
    printf("  rpm only:      %6d px, %d windows, %.2f ms\n", b.pixels, b.rects, b.wire_ms());
    CHECK(b.pixels > 0 && b.wire_ms() <= 0.6);
    tach(b, 7300); speed(b, 49); lean(b, 12); b.step(); b.flush();
    printf("  riding update: %6d px, %d windows, %.2f ms\n", b.pixels, b.rects, b.wire_ms());
    CHECK(b.wire_ms() <= 3);
    lean(b, 12); speed(b, 49); b.step(); b.flush();
    CHECK(b.pixels == 0);                                    // nothing changed: nothing sent
}
TEST(render_time_per_strip) {
    using Clock = std::chrono::steady_clock;
    Bench b;
    tach(b, 8000); speed(b, 88); lean(b, 30); b.step();
    std::vector<Color> px(STRIP_PX);
    double worst = 0;
    for (int x = 0; x < SCREEN_W; x += 32) {
        const auto t0 = Clock::now();
        for (int i = 0; i < 50; i++) { Canvas c(px.data(), box(x, 0, 32, SCREEN_H)); b.ui->render(c); }
        worst = std::max(worst, std::chrono::duration<double, std::micro>(Clock::now() - t0).count() / 50);
    }
    const auto t0 = Clock::now();
    for (int i = 0; i < 1000; i++) b.step(0);
    printf("  slowest SPEED strip %.0f us, layout and compare %.1f us (host, with sanitizers)\n", worst,
           std::chrono::duration<double, std::micro>(Clock::now() - t0).count() / 1000);
}
TEST(alert_shows_on_any_screen_and_e_dismisses_it_first) {
    Bench b;
    b.ui->nav.screen = ScreenId::CfgLamps;
    health_set(Dev::Imu, DevState::Fault, Reason::NoReply);
    for (int i = 0; i < 30; i++) b.step(50);
    CHECK(b.ui->alerts.current() == Alert::ImuLost);
    b.ui->button({b.t, Button::E, ButtonAction::Press});
    b.ui->button({b.t, Button::E, ButtonAction::Release});
    CHECK(b.ui->alerts.current() == Alert::Count && !b.ui->nav.editing);
    b.ui->button({b.t, Button::E, ButtonAction::Press});
    b.ui->button({b.t, Button::E, ButtonAction::Release});
    CHECK(b.ui->nav.editing);                                // the second one reaches the screen
    b.ui->button({b.t, Button::C, ButtonAction::Press});
    CHECK(g_settings.get().first_lamp_rpm == 6100);
    health_set(Dev::Imu, DevState::Ok);
}
TEST(battery_alert_only_on_the_bike) {
    Bench b;
    g_power.publish({SupplyKind::Usb, 5, 0, 0, 0, BatteryVerdict::Unknown});
    for (int i = 0; i < 200; i++) b.step(50);
    CHECK(b.ui->alerts.current() == Alert::Count);
    g_power.publish({SupplyKind::Bike, 11.5f, 0, 0, 0, BatteryVerdict::Weak});
    for (int i = 0; i < 120; i++) b.step(50);
    CHECK(b.ui->alerts.current() == Alert::BatteryLow);
    g_power.publish({SupplyKind::Bike, 11.9f, 0, 0, 0, BatteryVerdict::Weak});    // inside the hysteresis
    for (int i = 0; i < 120; i++) b.step(50);
    CHECK(b.ui->alerts.current() == Alert::BatteryLow);
    g_power.publish({SupplyKind::Bike, 12.6f, 0, 0, 0, BatteryVerdict::Good});
    for (int i = 0; i < 60; i++) b.step(50);
    CHECK(b.ui->alerts.current() == Alert::Count);
}
TEST(long_e_resets_only_on_trip_and_imu) {
    Bench b;
    s_resets = s_commands = 0;
    for (ScreenId s : {ScreenId::Speed, ScreenId::Trip, ScreenId::Imu}) {
        b.ui->nav.screen = s;
        b.ui->button({b.t, Button::E, ButtonAction::Press});
        b.ui->button({b.t, Button::E, ButtonAction::Long});
        b.ui->button({b.t, Button::E, ButtonAction::Release});
    }
    CHECK(s_resets == 1 && s_commands == 1);
}
TEST(diag_text_refreshes_four_times_per_second) {
    Bench b;
    b.ui->nav.screen = ScreenId::DiagSensors;
    b.step(300); b.flush();
    int updates = 0;
    for (int i = 0; i < 100; i++) { tach(b, 1000 + i * 50); b.step(10); b.flush(); updates += b.pixels > 0; }
    CHECK(updates >= 3 && updates <= 5);
}
TEST(every_text_fits_the_screen_and_its_font) {
    Bench b;
    tach(b, 14950); speed(b, 128); lean(b, -58); b.step(300);
    for (int i = 0; i < int(ScreenId::Count); i++) {
        b.ui->nav.screen = ScreenId(i), b.ui->nav.row = 0;
        tach(b, 14950); speed(b, 128); lean(b, -58); b.step(300);
        const Scene& s = b.ui->scene();
        CHECK(s.size() > 0 && s.size() < Scene::MAX - 3);            // room for the alert
        for (int k = 0; k < s.size(); k++) {
            const Item& it = s[k];
            const bool inside = it.r.empty() || (it.r.x0 >= -FONT_OVERHANG && it.r.x1 <= SCREEN_W + FONT_OVERHANG &&
                                                 it.r.y0 >= 0 && it.r.y1 <= SCREEN_H + 1);
            if (!inside) printf("  screen %d: '%s' %d..%d, %d..%d\n", i, it.s, it.r.x0, it.r.x1, it.r.y0, it.r.y1);
            CHECK(inside && strlen(it.s) < sizeof it.s - 1);
            if (it.kind == Item::Kind::Text)
                for (const char* c = it.s; *c; c++) {
                    const Glyph* g = static_cast<const Font*>(it.ref)->find(*c);
                    CHECK(g && g->advance);
                }
        }
    }
}
