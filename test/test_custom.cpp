// Custom layouts through the real App: modes from a deck, custom screens
// drawn from it, DIAG and CONFIG pinned, short E's action.
#include "check.hpp"
#include "core/layout/deck.hpp"
#include "core/route/navigator.hpp"
#include "ui/app.hpp"
#include "ui/framebuffer_canvas.hpp"
#include <cstring>
#include <vector>

using namespace ui;
using core::nav::Button;
using core::nav::InputEvent;
using core::nav::Mode;
using core::nav::Press;
using core::state::Frame;
namespace lay = core::layout;

namespace {
// The stock modes before 2.34.4, with no custom screen: a plain base for
// the cases below, which add their own screens to it.
void classic(lay::Deck& d) {
    d = lay::Deck{};
    const char* names[3] = {"CRUISE", "TRACK", "STAT"};
    const uint8_t ids[3][7] = {{1, 2, 3, 4, 5, 6, 7}, {8, 9, 10, 11, 12}, {13, 14, 15, 16, 17, 18}};
    const uint8_t counts[3] = {7, 5, 6};
    d.mode_count = 3;
    for (int m = 0; m < 3; ++m) {
        std::strcpy(d.modes[m].name, names[m]);
        d.modes[m].count = counts[m];
        for (int i = 0; i < counts[m]; ++i) d.modes[m].screens[i] = ids[m][i];
    }
}

struct Glass {
    std::vector<Color> px;
    FrameBufferCanvas  canvas;
    Glass() : px(static_cast<size_t>(kScreenW) * kScreenH, 0), canvas(px.data(), kScreenW, kScreenH) {}
    Color at(int x, int y) const { return px[static_cast<size_t>(y) * kScreenW + x]; }
    bool inked(const Rect& r, Color bg) const {
        for (int y = r.y; y < r.y + r.h; ++y)
            for (int x = r.x; x < r.x + r.w; ++x)
                if (at(x, y) != bg) return true;
        return false;
    }
};

class Sink final : public ICommandSink {
public:
    bool post(const core::state::Command& c) override { posted.push_back(c); return true; }
    std::vector<core::state::Command> posted;
};

struct Fixture {
    core::config::Settings settings;
    Sink                   sink;
    SystemInfo             sys;
    Context                ctx;
    App                    app;
    Fixture() : ctx{&settings, &sink, &sys}, app(ctx) {
        settings.splash = false;
        settings.gauge_sweep = false;   // the key-on sweep holds toasts back
        app.bind_settings(&settings);
    }
};

void press(App& a, Canvas& c, Button b, Press p = Press::Short) { a.on_input(InputEvent{b, p}, c); }

void frame(App& app, Glass& g, const Frame& f) {
    app.update(f);
    if (app.needs_full_repaint()) {
        app.render(g.canvas, true);
        app.clear_full_repaint();
    }
}

constexpr Color kPanelInk = rgb(30, 60, 90);
constexpr lay::Builtin kSecond = lay::kTrip;

// Stock modes, then ENDURO: a custom screen and a built-in already in CRUISE.
lay::Deck& enduro() {
    static lay::Deck* d = new lay::Deck;
    classic(*d);
    lay::Screen& s = d->screens[0];
    std::strcpy(s.name, "ENDURO");
    s.flags = lay::Screen::kTitle;
    s.background = color::kBg;
    s.chrome_n = 1;
    s.readout_n = 1;
    s.e_action = 0x0405;   // CONFIG -> Lap -> Clear laps: asks twice
    d->screen_count = 1;
    lay::Chrome& panel = d->chrome[0];
    panel.shape = lay::Shape::FillRoundRect;
    panel.color = kPanelInk;
    panel.x = 20; panel.y = 60; panel.w = 300; panel.h = 140; panel.radius = 8;
    d->chrome_count = 1;
    lay::Readout& r = d->readouts[0];
    r.field = 1;           // engine.rpm
    r.style = lay::Style::Big;
    r.scale = 6;
    r.ink = color::kText;
    r.ground = kPanelInk;
    r.x = 30; r.y = 70; r.w = 280; r.h = 120;
    d->readout_count = 1;
    lay::ModeDef& m = d->modes[d->mode_count++];
    std::strcpy(m.name, "ENDURO");
    m.count = 2;
    m.screens[0] = lay::kCustomBase;
    m.screens[1] = kSecond;
    return *d;
}
}  // namespace

int main() {
    CASE("the stock deck: CRUISE's second screen is the rider's custom one");
    {
        static lay::Deck d;
        lay::default_deck(d);
        lay::Error e;
        CHECK(lay::validate(d, &e));
        Fixture fx;
        Glass g;
        fx.app.set_deck(&d);
        fx.app.begin(g.canvas);
        CHECK(fx.app.current_id() == ScreenId::Speed);
        press(fx.app, g.canvas, Button::B);
        CHECK(fx.app.current_id() == ScreenId::Custom);
        CHECK(std::strcmp(fx.app.current().name(), "CRUISE") == 0);
    }

    CASE("the speed holds its number until 0.8 away, on SPEED and on a custom screen");
    {
        static lay::Deck d;
        lay::default_deck(d);
        Fixture fx;
        Glass g;
        fx.app.set_deck(&d);
        fx.app.begin(g.canvas);
        for (int screen = 0; screen < 2; ++screen) {
            const auto shot = [&](float mph) {
                core::state::Frame f{};
                f.gnss.fix = true;
                f.motion.front_mph = f.motion.best_mph = mph;
                fx.app.update(f);
                fx.app.render(g.canvas, true);
                return std::vector<uint16_t>(std::begin(g.px), std::end(g.px));
            };
            const auto fifty = shot(50.0f);
            CHECK(shot(50.7f) == fifty);
            const auto fifty_one = shot(50.9f);
            CHECK(fifty_one != fifty);
            CHECK(shot(50.3f) == fifty_one);
            CHECK(shot(50.1f) == fifty);
            press(fx.app, g.canvas, Button::B);
        }
    }

    CASE("a classic deck changes nothing from the compiled-in switch");
    {
        static lay::Deck d;
        classic(d);
        Fixture plain, decked;
        Glass g1, g2;
        decked.app.set_deck(&d);
        plain.app.begin(g1.canvas);
        decked.app.begin(g2.canvas);
        CHECK(decked.app.layout().mode_count == plain.app.layout().mode_count);
        for (int m = 0; m < core::nav::kModeCount; ++m)
            CHECK(decked.app.layout().screens[m] == plain.app.layout().screens[m]);
        // Walk every mode with A and every screen with B (DIAG and CONFIG
        // have their own ways in): the same screen, the same title.
        for (int m = 0; m < core::nav::kModeCount; ++m) {
            const bool walk = m < 3;
            const int n = walk ? plain.app.layout().screens[m] : 1;
            for (int i = 0; i < n; ++i) {
                CHECK(plain.app.current_id() == decked.app.current_id());
                CHECK(std::strcmp(plain.app.mode_name(), decked.app.mode_name()) == 0);
                if (walk) {
                    press(plain.app, g1.canvas, Button::B);
                    press(decked.app, g2.canvas, Button::B);
                }
            }
            press(plain.app, g1.canvas, Button::A);
            press(decked.app, g2.canvas, Button::A);
        }
    }

    CASE("a custom mode: its screens, its name, DIAG and CONFIG after it");
    {
        Fixture fx;
        Glass g;
        fx.app.set_deck(&enduro());
        fx.app.begin(g.canvas);
        CHECK(fx.app.layout().mode_count == 6);
        for (int i = 0; i < 3; ++i) press(fx.app, g.canvas, Button::A);
        CHECK(std::strcmp(fx.app.mode_name(), "ENDURO") == 0);
        CHECK(fx.app.current_id() == ScreenId::Custom);
        CHECK(std::strcmp(fx.app.current().name(), "ENDURO") == 0);
        press(fx.app, g.canvas, Button::B);
        CHECK(fx.app.current_id() == static_cast<ScreenId>(kSecond));
        press(fx.app, g.canvas, Button::B);
        CHECK(fx.app.current_id() == ScreenId::Custom);
        // A cycles the riding modes: from the last, CRUISE.
        press(fx.app, g.canvas, Button::A);
        CHECK(std::strcmp(fx.app.mode_name(), "CRUISE") == 0);
        // GO TO lists the modes: the deck's four, then DIAG, CONFIG, Wi-Fi.
        auto go = [&](int ups) {
            press(fx.app, g.canvas, Button::A, Press::Long);
            press(fx.app, g.canvas, Button::B);
            press(fx.app, g.canvas, Button::B, Press::Long);
            CHECK(fx.app.current_id() == ScreenId::Picker);
            for (int i = 0; i < ups; ++i) press(fx.app, g.canvas, Button::C);
            press(fx.app, g.canvas, Button::E);
        };
        go(3);
        CHECK(std::strcmp(fx.app.mode_name(), "DIAG") == 0);
        CHECK(fx.app.current_id() == ScreenId::DiagMenu);
        press(fx.app, g.canvas, Button::E);   // the menu's first page: DIAG still works
        CHECK(fx.app.current_id() == ScreenId::Sensors);
        go(2);
        CHECK(std::strcmp(fx.app.mode_name(), "CONFIG") == 0);
        CHECK(fx.app.current_id() == ScreenId::Config);
        press(fx.app, g.canvas, Button::A);
        CHECK(std::strcmp(fx.app.mode_name(), "CRUISE") == 0);
        // The deck's own screen is in GO TO under its own name and mode.
        go(0);   // CRUISE, where GO TO's cursor starts: E lists its screens
        CHECK(fx.app.current_id() == ScreenId::Picker);
        press(fx.app, g.canvas, Button::E);   // its first: home
        CHECK(fx.app.current_id() == ScreenId::Speed);
        // Long A is home from anywhere.
        for (int i = 0; i < 3; ++i) press(fx.app, g.canvas, Button::A);
        press(fx.app, g.canvas, Button::A, Press::Long);
        CHECK(fx.app.current_id() == ScreenId::Speed);
    }

    CASE("a custom screen draws its chrome and its readout, and repaints the readout");
    {
        Fixture fx;
        Glass g;
        fx.app.set_deck(&enduro());
        fx.app.resume_place(3 << 8);
        fx.app.begin(g.canvas);
        CHECK(fx.app.current_id() == ScreenId::Custom);
        Frame f{};
        f.engine.rpm = 7000.0f;
        frame(fx.app, g, f);
        CHECK(g.at(22, 120) == kPanelInk);                 // the panel, outside the readout
        CHECK(g.inked(Rect{30, 70, 280, 120}, kPanelInk)); // the digits
        CHECK(g.inked(Rect{0, 0, 480, 28}, color::kBg));   // the title bar

        // A new value: only the readout goes to the panel.
        f.engine.rpm = 9000.0f;
        fx.app.update(f);
        CHECK(!fx.app.needs_full_repaint());
        App::Damage dmg[App::kMaxDamage];
        const size_t n = fx.app.damage(dmg, App::kMaxDamage);
        for (size_t k = 0; k < n; ++k)
            std::printf("    damage %zu: %d,%d %dx%d\n", k, dmg[k].r.x, dmg[k].r.y, dmg[k].r.w, dmg[k].r.h);
        CHECK(n == 1);
        if (n == 1) {
            CHECK(dmg[0].r.x == 30 && dmg[0].r.y == 70 && dmg[0].r.w == 280);
        }
        fx.app.clear_damage();
        fx.app.update(f);
        CHECK(fx.app.damage(dmg, App::kMaxDamage) == 0);   // unchanged: nothing sent
    }

    CASE("short E runs the screen's action, asking twice when CONFIG would");
    {
        Fixture fx;
        Glass g;
        fx.app.set_deck(&enduro());
        fx.app.resume_place(3 << 8);
        fx.app.begin(g.canvas);
        Frame f{};
        frame(fx.app, g, f);
        press(fx.app, g.canvas, Button::E);
        CHECK(fx.sink.posted.empty());
        CHECK(fx.app.current().prompt() != nullptr);
        fx.app.update(f);
        CHECK(fx.app.toast().active());
        press(fx.app, g.canvas, Button::C);                // cancels (and steps back a screen)
        CHECK(fx.app.current().prompt() == nullptr);
        press(fx.app, g.canvas, Button::D);                // and forward again
        CHECK(fx.app.current_id() == ScreenId::Custom);
        press(fx.app, g.canvas, Button::E);
        press(fx.app, g.canvas, Button::E);
        CHECK(fx.sink.posted.size() == 1);
        if (!fx.sink.posted.empty())
            CHECK(fx.sink.posted[0].id == core::state::CommandId::LapClear);
    }

    CASE("a new deck while running goes home and repaints");
    {
        Fixture fx;
        Glass g;
        fx.app.set_deck(&enduro());
        fx.app.resume_place(3 << 8);
        fx.app.begin(g.canvas);
        fx.app.clear_full_repaint();
        static lay::Deck stock;
        lay::default_deck(stock);
        fx.app.set_deck(&stock, &g.canvas);
        CHECK(fx.app.current_id() == ScreenId::Speed);
        CHECK(fx.app.needs_full_repaint());
        CHECK(fx.app.layout().mode_count == 5);
        fx.app.set_deck(nullptr, &g.canvas);   // back to the compiled-in switch
        CHECK(fx.app.current_id() == ScreenId::Speed);
    }

    CASE("a deck place out of range is ignored");
    {
        Fixture fx;
        Glass g;
        fx.app.set_deck(&enduro());
        fx.app.resume_place((3 << 8) | 7);
        fx.app.begin(g.canvas);
        CHECK(fx.app.current_id() == ScreenId::Speed);
    }

    CASE("every style renders inside its box");
    {
        static lay::Deck d;
        classic(d);
        lay::Screen& s = d.screens[0];
        std::strcpy(s.name, "ALL");
        s.flags = 0;
        d.screen_count = 1;
        // Every style there is, six to a row.
        int i = 0;
        for (int st = 0; st < static_cast<int>(lay::Style::kCount); ++st) {
            lay::Readout& r = d.readouts[i];
            r.field = 1;
            r.style = static_cast<lay::Style>(st);
            r.ink = color::kAccent;
            r.ground = color::kBg;
            r.lo = 0; r.hi = 12000;
            r.x = static_cast<int16_t>((i % 6) * 80);
            r.y = static_cast<int16_t>((i / 6) * 106);
            r.w = 76; r.h = 100;
            r.scale = 2;
            ++i;
        }
        CHECK(i == 16);
        d.readout_count = static_cast<uint16_t>(i);
        s.readout_n = static_cast<uint8_t>(i);
        d.modes[0].screens[0] = lay::kCustomBase;
        lay::Error e;
        CHECK(lay::validate(d, &e));
        Fixture fx;
        Glass g;
        fx.app.set_deck(&d);
        fx.app.begin(g.canvas);
        Frame f{};
        f.nav.following = true;   // so Turn draws an arrow, not only "--"
        f.nav.phase = static_cast<uint8_t>(core::route::Phase::Guiding);
        std::strcpy(f.nav.cue_road, "Main St");
        f.nav.limit_mph = 45;     // so Limit draws, under and then over
        for (uint32_t t = 0; t < 2000; t += 100) {
            f.t_ms = t;
            f.engine.rpm = static_cast<float>(t * 5);
            f.nav.cue_kind = static_cast<uint8_t>(t / 100 % 10);   // every CueKind
            f.nav.cue_turn_deg = static_cast<int16_t>(static_cast<int>(t / 10 % 360) - 180);
            f.nav.to_cue_ft = 2000.0f - t;
            f.nav.limit_delta_mph = t / 100 % 2 ? 6.0f : -3.0f;
            frame(fx.app, g, f);
            App::Damage dmg[App::kMaxDamage];
            const size_t n = fx.app.damage(dmg, App::kMaxDamage);
            for (size_t k = 0; k < n; ++k) {
                FrameBufferCanvas win(g.px.data(), kScreenW, kScreenH);
                fx.app.draw_damage(win, dmg[k]);
            }
            fx.app.clear_damage();
        }
        {   // the last frame was 6 over: SPEED's amber block
            const lay::Readout& r = d.readouts[static_cast<int>(lay::Style::Limit)];
            CHECK(r.style == lay::Style::Limit);
            CHECK(g.px[static_cast<size_t>(r.y + 1) * kScreenW + r.x + 1] == color::kWarn);
        }
        for (int k = 0; k < i; ++k) {
            const lay::Readout& r = d.readouts[k];
            if (!g.inked(Rect{r.x, r.y, r.w, r.h}, color::kBg))
                std::printf("    style %d drew nothing\n", static_cast<int>(r.style));
            CHECK(g.inked(Rect{r.x, r.y, r.w, r.h}, color::kBg));
        }
        // And nothing outside it: a repaint clears only the box (a gauge and
        // a lamp of radius side/2 were one pixel over).
        const WidgetList wl = fx.app.current().widgets();
        for (size_t k = 0; k < wl.count; ++k) {
            std::vector<Color> px(static_cast<size_t>(kScreenW) * kScreenH, 0x1234);
            FrameBufferCanvas c(px.data(), kScreenW, kScreenH);
            wl.items[k]->render(c);
            size_t out = 0;
            for (int y = 0; y < kScreenH; ++y)
                for (int x = 0; x < kScreenW; ++x)
                    out += px[static_cast<size_t>(y) * kScreenW + x] != 0x1234 &&
                           !wl.items[k]->bounds.contains(static_cast<int16_t>(x), static_cast<int16_t>(y));
            if (out) std::printf("    style %d: %zu px outside its box\n", static_cast<int>(d.readouts[k].style), out);
            CHECK(out == 0);
        }
    }

    CASE("segments light up to the value, in warn and alarm colours past the limits");
    {
        static lay::Deck d;
        Frame f{};
        // 0..10000 rpm over 10 segments of 20 px; warn at 6000, alarm at 8000.
        auto make = [&](lay::Style st, int16_t w, int16_t h) {
            classic(d);
            lay::Screen& s = d.screens[0];
            std::strcpy(s.name, "SEG");
            s.flags = 0;
            d.screen_count = 1;
            lay::Readout& r = d.readouts[0];
            r = lay::Readout{};
            r.field = 1;
            r.style = st;
            r.ink = color::kGood;
            r.ground = color::kBg;
            r.lo = 0; r.hi = 10000; r.warn = 6000; r.alarm = 8000;
            r.flags = lay::Readout::kWarn | lay::Readout::kAlarm;
            r.x = 40; r.y = 100; r.w = w; r.h = h;
            d.readout_count = 1;
            s.readout_n = 1;
            d.modes[0].screens[0] = lay::kCustomBase;
        };
        make(lay::Style::Segments, 240, 36);   // pitch 20: 12 segments
        lay::Error e;
        CHECK(lay::validate(d, &e));
        Fixture fx;
        Glass g;
        fx.app.set_deck(&d);
        fx.app.begin(g.canvas);
        f.engine.rpm = 9000.0f;
        frame(fx.app, g, f);
        // 12 segments of 20 px: the first green, the 9th (7083 rpm) amber, the
        // 11th (8750) red, the 12th (9583) dark at 9000 rpm.
        CHECK(g.at(45, 118) == color::kGood);
        CHECK(g.at(40 + 8 * 20 + 5, 118) == color::kWarn);
        CHECK(g.at(40 + 10 * 20 + 5, 118) == color::kAlarm);
        CHECK(g.at(40 + 11 * 20 + 5, 118) == color::kPanel);

        // Upright, it fills from the bottom.
        make(lay::Style::Segments, 30, 200);
        Fixture fx2;
        Glass g2;
        fx2.app.set_deck(&d);
        fx2.app.begin(g2.canvas);
        f.engine.rpm = 2000.0f;
        frame(fx2.app, g2, f);
        CHECK(g2.at(55, 295) == color::kGood);    // the bottom segment
        CHECK(g2.at(55, 105) == color::kPanel);   // the top one
    }

    CASE("a centre bar fills from zero either way");
    {
        static lay::Deck d;
        classic(d);
        lay::Screen& s = d.screens[0];
        std::strcpy(s.name, "LEAN");
        s.flags = 0;
        d.screen_count = 1;
        lay::Readout& r = d.readouts[0];
        r.field = 0;
        for (size_t k = 0; k < lay::field_count(); ++k)
            if (std::strcmp(lay::fields()[k].path, "att.lean_deg") == 0) r.field = lay::fields()[k].id;
        CHECK(r.field != 0);
        r.style = lay::Style::Center;
        r.ink = color::kAccent;
        r.lo = -60; r.hi = 60;
        r.x = 40; r.y = 100; r.w = 244; r.h = 20;   // inside: 240 px, zero at x 162
        d.readout_count = 1;
        s.readout_n = 1;
        d.modes[0].screens[0] = lay::kCustomBase;
        Fixture fx;
        Glass g;
        fx.app.set_deck(&d);
        fx.app.begin(g.canvas);
        Frame f{};
        for (uint8_t k = 0; k < core::state::kDevCount; ++k)
            f.health.dev[k].state = core::state::DevState::Ok;
        f.att.lean_deg = 30.0f;    // right: from zero to three quarters
        frame(fx.app, g, f);
        CHECK(g.at(200, 110) == color::kAccent);
        CHECK(g.at(130, 110) == color::kPanel);
        f.att.lean_deg = -30.0f;   // left
        fx.app.update(f);
        fx.app.render(g.canvas, true);
        CHECK(g.at(130, 110) == color::kAccent);
        CHECK(g.at(200, 110) == color::kPanel);
    }

    CASE("a custom screen costs render's stack at most 1 kB over the largest built-in screen");
    {
        // The slot without it: what render's stack paid before custom screens.
        using Others = ScreenStorage<
            SpeedScreen, MediaScreen, MinimalScreen, TripScreen, NavScreen, TripMapScreen, PhoneScreen,
            RaceScreen, LapScreen, LapHistoryScreen, TrackMapScreen, SessionScreen, AllDataScreen,
            EngineScreen, AttitudeScreen, PerfScreen, StuntScreen, HeartScreen, DiagMenuScreen,
            SensorsScreen, GpsScreen, FusionScreen, SystemScreen, PowerScreen, BusScreen, RadioScreen,
            UpdateScreen, ConfigScreen, GearCalScreen>;
        std::printf("    CustomScreen %zu bytes, the slot without it %zu\n", sizeof(CustomScreen), Others::size);
        // 24 readouts (2.27) made it the largest; start_render sizes the stack
        // from sizeof(ui::App), so the slot's growth is paid there.
        CHECK(sizeof(CustomScreen) <= Others::size + 1024);
        CHECK(AllScreens::size >= sizeof(CustomScreen));
    }

    return check::report("custom");
}
