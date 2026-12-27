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
    ShownNumber s;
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
TEST(wire_time_of_updates_on_race) {
    Bench b;
    b.ui->nav.screen = ScreenId::Race;
    LapState l{};
    l.phase = LapPhase::Timing, l.start_us = b.t - 83'000'000, l.delta_valid = true, l.delta_ms = -300;
    g_lap.publish(l);
    g_gear.publish({3, false});
    tach(b, 7000); b.step(); b.flush();
    tach(b, 7130); b.step(); b.flush();
    printf("  RACE rpm only: %6d px, %d windows, %.2f ms of wire (computed)\n", b.pixels, b.rects, b.wire_ms());
    CHECK(b.pixels > 0 && b.pixels <= 20 * 44);              // only the columns between the two values
    l.delta_ms = -400;
    g_lap.publish(l);
    tach(b, 7300); b.step(80); b.flush();
    printf("  RACE tenth:    %6d px, %d windows, %.2f ms\n", b.pixels, b.rects, b.wire_ms());
    CHECK(b.wire_ms() <= 1);
    CHECK(b.exact());
    g_lap.publish({});
}
TEST(popup_strip_wire_time_and_priority) {
    Bench b;
    tach(b, 7000); speed(b, 47); lean(b, 10); b.step(); b.flush();
    const std::vector<Color> before = b.panel;
    g_popups.push({b.t, PopupKind::BestLap, 0, 83'450});
    lean(b, 10); speed(b, 47); b.step(); b.flush();
    printf("  popup appears: %6d px, %d windows, %.2f ms of wire (computed)\n", b.pixels, b.rects, b.wire_ms());
    CHECK(b.pixels == 480 * 42 && b.exact());
    StuntState t{};
    t.live = {StuntKind::Wheelie, StuntGrade::None, 10, 120, 800, 31, 20};
    t.angle_deg = 28;
    g_stunt.publish(t);                                      // a trick hides the message
    b.step(); b.flush();
    CHECK(b.exact() && b.ui->model.stunt_deg == 28);
    t.last = t.live, t.last_us = b.t, t.live = {};
    g_stunt.publish(t);
    b.step(2000); b.flush();
    CHECK(b.panel != before);
    health_set(Dev::Imu, DevState::Fault, Reason::NoReply);
    for (int i = 0; i < 30; i++) b.step(50);
    const Scene& s = b.ui->scene();
    CHECK(strcmp(s[s.size() - 1].s, "E: OK") == 0);          // the alert beats both
    health_set(Dev::Imu, DevState::Ok);
    for (int i = 0; i < 60; i++) b.step(50);
    lean(b, 10); speed(b, 47); b.step(); b.flush();
    CHECK(b.panel == before && b.exact());
    g_stunt.publish({});
}
TEST(every_popup_text_fits) {
    Bench b;
    auto fits = [&b] {
        const Scene& s = b.ui->scene();
        for (int k = 0; k < s.size(); k++) CHECK(s[k].r.empty() || (s[k].r.x0 >= -FONT_OVERHANG && s[k].r.x1 <= SCREEN_W + FONT_OVERHANG && strlen(s[k].s) < 47));
    };
    for (int k = 0; k < int(PopupKind::Count); k++)
        for (int arg = 0; arg < 7; arg++) {
            g_popups.push({b.t, PopupKind(k), uint8_t(arg), 123'456});
            b.step(3501);
            CHECK(b.ui->model.popup != nullptr);
            fits();
        }
    for (int g = 0; g < 5; g++) {
        StuntState t{};
        t.last = {StuntKind::Wheelie, StuntGrade(g), 40, 99'999, 25'600, 71, 1234};
        t.last_us = b.t;
        if (g == 0) t.live = t.last, t.angle_deg = 71;
        g_stunt.publish(t);
        b.step(); fits();
        for (int k = 1; k < b.ui->scene().size(); k++) {      // the parts of the strip do not overlap
            const Item &x = b.ui->scene()[k - 1], &y = b.ui->scene()[k];
            const bool apart = x.kind != Item::Kind::Text || x.r.y0 < 278 || y.r.y0 < 278 || x.r.x1 <= y.r.x0 + 2 * FONT_OVERHANG;
            if (!apart) printf("  '%s' to %d, '%s' from %d\n", x.s, x.r.x1, y.s, y.r.x0);
            CHECK(apart);
        }
    }
    g_stunt.publish({});
}
TEST(e_on_race_arms_and_sets_the_line) {
    Bench b;
    for (ScreenId s : {ScreenId::Speed, ScreenId::Laps, ScreenId::Race}) {
        b.ui->nav.screen = s;
        g_ride_commands = 0;
        b.ui->button({b.t, Button::E, ButtonAction::Press});
        b.ui->button({b.t, Button::E, ButtonAction::Release});
        CHECK(g_ride_commands == (s == ScreenId::Race ? 1u << int(RideCommand::ArmLap) : 0));
        g_ride_commands = 0;
        b.ui->button({b.t, Button::E, ButtonAction::Press});
        b.ui->button({b.t, Button::E, ButtonAction::Long});
        b.ui->button({b.t, Button::E, ButtonAction::Release});
        CHECK(g_ride_commands == (s == ScreenId::Race ? 1u << int(RideCommand::SetLine) : 0));
    }
    g_ride_commands = 0;
}
TEST(config_actions_reach_the_ride_task) {
    Bench b;
    const struct { ScreenId screen; int from_end, taps; RideCommand command; } CASE[] = {
        {ScreenId::CfgTrack, 3, 1, RideCommand::SetLine}, {ScreenId::CfgTrack, 2, 1, RideCommand::ClearLaps},
        {ScreenId::CfgTrack, 1, 2, RideCommand::ForgetTrack}, {ScreenId::CfgGears, 1, 1, RideCommand::GearCalStart},
        {ScreenId::CfgFuel, 2, 1, RideCommand::FilledUp}, {ScreenId::CfgFuel, 1, 2, RideCommand::ServiceDone}};
    for (const auto& c : CASE) {
        b.ui->nav.screen = c.screen, b.ui->nav.row = cfg_rows(c.screen) - c.from_end;
        for (int i = 0; i < c.taps; i++) {
            CHECK(g_ride_commands == 0);
            b.ui->button({b.t, Button::E, ButtonAction::Press});
            b.ui->button({b.t, Button::E, ButtonAction::Release});
        }
        CHECK(g_ride_commands.exchange(0) == 1u << int(c.command));
    }
}
TEST(calibration_takes_the_screen_and_the_buttons) {
    Bench b;
    b.ui->nav.screen = ScreenId::CfgGears;
    const auto ends = [&b](std::initializer_list<ButtonAction> acts, Button k) {
        g_ride_commands = 0;
        for (ButtonAction a : acts) b.ui->button({b.t, k, a});
        return g_ride_commands.exchange(0);
    };
    const auto bit = [](RideCommand c) { return 1u << int(c); };
    using A = ButtonAction;
    for (auto p : {GearCalState::Ready, GearCalState::Measuring, GearCalState::GearDone, GearCalState::Review}) {
        GearCalState c{};
        c.phase = p, c.gear = 5, c.steady_ms = 10'000, c.wait = GearCalState::RatioMoves;
        for (int i = 0; i < 5; i++) c.measured[i] = i == 2 ? 0 : 888.8f, c.error_pct[i] = -88.8f;
        g_gear_cal.publish(c);
        const bool review = p == GearCalState::Review;
        CHECK(ends({A::Press, A::Release}, Button::E) == bit(review ? RideCommand::GearCalAccept : RideCommand::GearCalNext));
        CHECK(ends({A::Press, A::Long, A::Release}, Button::E) == (review ? 0 : bit(RideCommand::GearCalSkip)));
        CHECK(ends({A::Press, A::Release}, Button::B) == bit(RideCommand::GearCalCancel));
        CHECK(ends({A::Press, A::Long, A::Release}, Button::A) == 0);
        CHECK(ends({A::Press, A::Repeat, A::Release}, Button::D) == 0);
        CHECK(b.ui->nav.screen == ScreenId::CfgGears && !b.ui->nav.menu && b.ui->nav.row == 0 && !b.ui->nav.editing);
        tach(b, 14950); speed(b, 128); b.step(); b.flush();
        CHECK(b.exact());
        const Scene& s = b.ui->scene();
        CHECK(strcmp(s[0].s, "GEAR CALIBRATION") == 0);
        for (int i = 0; i < s.size(); i++) CHECK(s[i].r.empty() || (s[i].r.x0 >= -FONT_OVERHANG && s[i].r.x1 <= SCREEN_W + FONT_OVERHANG));
    }
    for (int w = 0; w <= int(GearCalState::RatioMoves); w++) {
        g_gear_cal.publish({GearCalState::Measuring, GearCalState::Wait(w), 3, 5000, {}, {}});
        b.step();
        const Scene& s = b.ui->scene();
        for (int i = 0; i < s.size(); i++) CHECK(s[i].r.x1 <= SCREEN_W + FONT_OVERHANG);
    }
    g_gear_cal.publish({});
    b.step(); b.flush();
    CHECK(b.exact() && strcmp(b.ui->scene()[0].s, "GEAR CALIBRATION") != 0);
    CHECK(ends({A::Press, A::Release}, Button::A) == 0 && b.ui->nav.screen == ScreenId::Speed);
}
TEST(slip_bar_shows_only_while_there_is_a_peak) {
    Bench b;
    tach(b, 7000); speed(b, 47); lean(b, 10); b.step(); b.flush();
    const std::vector<Color> before = b.panel;
    const int items = b.ui->scene().size();
    SlipState v{};
    v.spin_pct = 24, v.spin_peak_pct = 31;
    g_slip.publish(v);
    speed(b, 47); lean(b, 10); b.step(); b.flush();
    printf("  slip bar appears: %6d px, %.2f ms of wire (computed)\n", b.pixels, b.wire_ms());
    CHECK(b.pixels == 480 * 10 && b.exact() && b.ui->scene().size() == items);
    v.spin_pct = 0, v.lock_pct = 100, v.lock_peak_pct = 100, v.lock_front = true;
    g_slip.publish(v);
    speed(b, 47); lean(b, 10); b.step(); b.flush();
    CHECK(b.exact() && b.pixels <= 480 * 10);
    v.spin_pct = 900, v.spin_peak_pct = 900;                 // a wheel spinning at standstill
    g_slip.publish(v);
    speed(b, 47); lean(b, 10); b.step(); b.flush();
    CHECK(b.exact());
    settings_set(SetId::slip_bar, 0);
    speed(b, 47); lean(b, 10); b.step(); b.flush();
    CHECK(b.panel == before);
    settings_set(SetId::slip_bar, 1);
    g_slip.publish({});
    speed(b, 47); lean(b, 10); b.step(); b.flush();
    CHECK(b.panel == before && b.pixels == 0);
}
TEST(waypoints_select_drop_and_clear) {
    Bench b;
    b.ui->nav.screen = ScreenId::Waypoints;
    const auto send = [&b](Button k, std::initializer_list<ButtonAction> acts) { for (ButtonAction a : acts) b.ui->button({b.t, k, a}); };
    using A = ButtonAction;
    send(Button::D, {A::Press, A::Repeat, A::Release});
    CHECK(b.ui->nav.row == 2 && b.ui->nav.screen == ScreenId::Waypoints);
    g_ride_commands = 0;
    send(Button::E, {A::Press, A::Release});
    CHECK(g_ride_commands.exchange(0) == 1u << int(RideCommand::DropWaypoint + WaypointId::Camp));
    send(Button::E, {A::Press, A::Long, A::Release});
    CHECK(g_ride_commands.exchange(0) == 1u << int(RideCommand::ClearWaypoint + WaypointId::Camp));
    send(Button::C, {A::Press}); send(Button::C, {A::Press}); send(Button::C, {A::Press});
    CHECK(b.ui->nav.row == 4);                               // wraps
    GuideState g{};
    g.valid = true;
    for (int i = 0; i < 5; i++) g.w[i] = {true, 0, 0, 150.f, 90};
    for (int deg = 0; deg < 360; deg += 7) {                 // the arrow turns without leaving anything behind
        g.w[4].bearing_deg = float(deg);
        g_guide.publish(g);
        b.step(); b.flush();
        CHECK(b.exact());
    }
    send(Button::B, {A::Press});
    CHECK(b.ui->nav.screen == ScreenId::Fuel && b.ui->nav.row == 0);
    g_guide.publish({});
}
TEST(service_alert_has_the_lowest_priority) {
    Bench b;
    g_service.publish({true, true, -3});
    for (int i = 0; i < 120; i++) b.step(50);
    CHECK(b.ui->alerts.current() == Alert::ServiceDue);
    health_set(Dev::WheelRear, DevState::Fault, Reason::Quiet);
    for (int i = 0; i < 30; i++) b.step(50);
    CHECK(b.ui->alerts.current() == Alert::RearWheel);
    health_set(Dev::WheelRear, DevState::Ok);
    g_service.publish({});
    g_fuel.publish({true, 0, 1.6f, 1.4f, 0});                // an empty tank is an estimate, not an alert
    for (int i = 0; i < 120; i++) b.step(50);
    CHECK(b.ui->alerts.current() == Alert::Count);
    g_fuel.publish({});
}
TEST(both_maps_share_one_view) {
    static TracePoint buf[2][Trace::CAP];
    static Bench& b = *new Bench;
    b.ui->model.map.init();
    g_lap_trace.init(buf[0], 1, 5), g_trip_trace.init(buf[1], 4, 10);
    g_lap_trace.restart(42, -71), g_trip_trace.restart(42, -71);
    for (int i = 0; i < 300; i++) g_lap_trace.add(42 + i * 0.0001, -71), g_trip_trace.add(42, -71 + i * 0.0003);
    int bad = 0;
    for (int i = 0; i < 6; i++) {
        b.ui->nav.screen = i & 1 ? ScreenId::TripMap : ScreenId::LapMap;
        b.ui->button({b.t, Button::E, ButtonAction::Press});
        b.ui->damage.add(SCREEN);
        b.step(); b.flush();
        const MapView& m = b.ui->model.map;
        const TracePoint first = m.px()[0], last = m.px()[m.count() - 1];
        bad += !b.exact() || m.count() < 100 || (i & 1 ? first.y != last.y || last.x < first.x + 200 : first.x != last.x || last.y > first.y - 200);
    }
    CHECK(bad == 0);
}
static void start_with(Bench& b, int splash, int sweep) {
    Settings s;
    s.splash = splash, s.start_sweep = sweep;
    g_settings.publish(s);
    g_tach.publish({}), g_speed.publish({}), g_lamps.publish({}), g_attitude.publish({});
    b.step(); b.flush();
}
TEST(splash_and_sweep_are_off_by_default) {
    Bench b;
    start_with(b, 0, 0);
    const std::vector<Color> first = b.panel;
    for (int i = 0; i < 300; i++) { b.step(); b.flush(); CHECK(b.pixels == 0); }
    CHECK(b.panel == first);
}
TEST(splash_then_sweep_then_the_real_picture) {
    Bench plain, b;
    start_with(plain, 0, 0);
    start_with(b, 1, 1);
    CHECK(strcmp(b.ui->scene()[8].s, "DASH") == 0);
    int top = 0;
    for (int i = 0; i < 99; i++) { b.step(); b.flush(); CHECK(b.ui->model.splash); }
    for (int i = 0; i < 100; i++) {
        b.step(); b.flush();
        CHECK(!b.ui->model.splash && b.exact());
        top = std::max(top, b.ui->model.rpm_px);
    }
    CHECK(top == Model::BAR_W);
    b.step(); b.flush();
    CHECK(b.ui->model.rpm_px == 0 && b.panel == plain.panel);
    CHECK(b.ui->rpm_us == 0);                                // the sweep is not a latency sample
}
TEST(live_data_or_a_button_ends_the_intro) {
    {
        Bench b;
        start_with(b, 1, 1);
        tach(b, 1500); b.step(); b.flush();
        CHECK(!b.ui->model.splash && b.ui->model.rpm == 1500 && b.exact());
        g_tach.publish({});
        b.step(); CHECK(b.ui->model.rpm_px == 0);            // and it does not come back
    }
    {
        Bench b;
        start_with(b, 0, 1);
        b.step(300); CHECK(b.ui->model.rpm_px > 200);
        speed(b, 5); b.step(); CHECK(b.ui->model.rpm_px == 0);
    }
    {
        Bench b;
        start_with(b, 1, 0);
        b.ui->button({b.t, Button::B, ButtonAction::Press});
        b.step(); b.flush();
        CHECK(!b.ui->model.splash && b.ui->nav.screen == ScreenId::Minimal && b.exact());
    }
    g_settings.publish(Settings{});
}
TEST(map_render_time_per_strip) {
    using Clock = std::chrono::steady_clock;
    static TracePoint buf[Trace::CAP];
    static Bench& b = *new Bench;
    b.ui->model.map.init();
    b.ui->nav.screen = ScreenId::LapMap;
    g_lap_trace.init(buf, 1, 5);
    g_lap_trace.restart(42, -71);
    for (int i = 0; i < 2040; i++) g_lap_trace.add(42 + 0.01 * std::sin(i * 0.05) * std::cos(i * 0.003), -71 + 0.013 * std::cos(i * 0.05));
    b.step();
    std::vector<Color> px(STRIP_PX);
    double worst = 0;
    for (int x = 0; x < SCREEN_W; x += 32) {
        const auto t0 = Clock::now();
        for (int i = 0; i < 50; i++) { Canvas c(px.data(), box(x, 0, 32, SCREEN_H)); b.ui->render(c); }
        worst = std::max(worst, std::chrono::duration<double, std::micro>(Clock::now() - t0).count() / 50);
    }
    printf("  slowest MAP strip %.0f us with %u points (host, with sanitizers)\n", worst, unsigned(b.ui->model.map.count()));
    CHECK(b.ui->model.map.count() > 1500);
}
TEST(e_clears_perf) {
    Bench b;
    b.ui->nav.screen = ScreenId::Perf;
    b.ui->button({b.t, Button::E, ButtonAction::Press});
    b.ui->button({b.t, Button::E, ButtonAction::Release});
    CHECK(g_ride_commands.exchange(0) == 1u << int(RideCommand::ClearPerf));
}
TEST(last_lap_blinks_only_for_five_seconds) {
    Bench b;
    b.ui->nav.screen = ScreenId::Race;
    LapState l{};
    l.phase = LapPhase::Ready, l.last_ms = l.best_ms = 83'450, l.finish_us = b.t, l.last_is_best = true;
    g_lap.publish(l);
    int changes = 0;
    b.step(); b.flush();
    for (int i = 0; i < 480; i++) { b.step(); b.flush(); changes += b.pixels > 0; }
    CHECK(changes >= 18 && changes <= 20);
    b.step(300); b.flush();
    for (int i = 0; i < 100; i++) { b.step(); b.flush(); CHECK(b.pixels == 0); }
    g_lap.publish({});
}
TEST(map_grows_by_small_pieces_and_rescales_at_most_once_per_second) {
    static TracePoint buf[Trace::CAP];
    static Bench& b = *new Bench;                            // its buffers live for good, as on the board
    b.ui->model.map.init();
    b.ui->nav.screen = ScreenId::LapMap;
    g_lap_trace.init(buf, 1, 5);
    g_lap_trace.restart(42, 179.9999);                       // across the date line
    b.step(); b.flush();
    const MapView& m = b.ui->model.map;
    uint32_t version = m.version();
    int64_t changed = 0;
    int full = 0, early = 0, bad = 0, most = 0;
    for (int i = 0; i < 30'000; i++) {                       // a growing spiral; the buffer is thinned out as well
        const double a = i * 0.0002, lon = 179.9999 + a * std::cos(a * 9);
        g_lap_trace.add(42 + a * std::sin(a * 9), lon > 180 ? lon - 360 : lon);
        b.step(); b.flush();
        if (m.version() != version) {
            early += b.t - changed < 990'000;
            version = m.version(), changed = b.t, full++;
        } else if (i > 100) {
            most = std::max(most, b.pixels);
        }
        if (i % 97 == 0) bad += !b.exact();
    }
    printf("  map: %d redraws, otherwise at most %d px\n", full, most);
    CHECK(early <= 3);                                      // the first points, and a thinned buffer
    CHECK(bad == 0 && full > 3 && full < 60 && most < 5000 && m.count() > 500);
    int x, y;
    CHECK(m.place(42, 179.9999, x, y) && !m.place(43, 179.9999, x, y));
    g_lap_trace.restart(10, 10);                             // another place: nothing of the old line stays
    b.step(); b.flush();
    CHECK(m.count() == 0 && b.exact());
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
    LapState l{};
    l.phase = LapPhase::Timing, l.track = 15, l.start_us = b.t - 754'000'000, l.finish_us = b.t, l.last_ms = l.best_ms = l.ideal_ms = l.record_ms = 754'560;
    l.count = 199, l.delta_valid = true, l.delta_ms = 99'900, l.splits_known = true;
    for (int i = 0; i < 3; i++) l.sector_ms[i] = l.best_sector_ms[i] = 754'560;
    g_lap.publish(l);
    LapTable table{};
    table.count = LapTable::N, table.best = {199, 14950, 754'560, 128, 61, 62};
    for (LapRecord& r : table.lap) r = table.best;
    g_lap_table.publish(table);
    g_session.publish({1234.5f, 128, 88, 360'000, 1234, true, 12'345, -1234, 13'999});
    GuideState guide{};
    guide.valid = true;
    for (Waypoint& w : guide.w) w = {true, 0, 0, 9'999'999.f, 354};
    g_guide.publish(guide);
    g_fuel.publish({true, 10, 10, 10, 1234});
    PerfState p{};
    for (int i = 0; i < int(PerfId::Count); i++) p.last[i] = p.best[i] = 59'990;
    p.last_trap_mph = p.best_trap_mph = 128.8f;
    g_perf.publish(p);
    StuntState st{};
    st.last = st.best_wheelie = st.best_stoppie = {StuntKind::Wheelie, StuntGrade::LoopOut, 40, 99'999, 25'600, 71, 12'345};
    st.score = 9'999'999, st.count = 1234;
    g_stunt.publish(st);
    tach(b, 14950); speed(b, 128); lean(b, -58); b.step(300);
    for (int i = 0; i < int(ScreenId::Count); i++) {
        b.ui->nav.screen = ScreenId(i), b.ui->nav.row = 0;
        tach(b, 14950); speed(b, 128); lean(b, -58); b.step(300);
        const Scene& s = b.ui->scene();
        CHECK(s.size() > 0 && s.size() < Scene::MAX - 8);            // room for the alert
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
TEST(laps_that_do_not_count_and_a_line_never_saved) {
    Bench b;
    const auto shows = [&b](const char* t) { const Scene& s = b.ui->scene(); for (int k = 0; k < s.size(); k++) if (!strcmp(s[k].s, t)) return true; return false; };
    LapTable t{};
    t.count = 1, t.lap[0].ms = 83'450;                    // it missed a split: a lap, but not the best
    g_lap_table.publish(t);
    b.ui->nav.screen = ScreenId::Laps;
    b.step(300);
    CHECK(shows("1:23.45") && !shows("No laps yet"));
    g_popups.push({b.t, PopupKind::TrackForgotten, 255, 0});
    b.step(3501);
    CHECK(shows("Finish line forgotten"));
    g_lap_table.publish({});
}
