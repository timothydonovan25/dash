#include "check.hpp"
#include "core/nav/nav.hpp"
using namespace core::nav;

static State press(State s, Button b, Press p, const Layout& l, uint8_t focus = 0) {
    return step(s, InputEvent{b, p}, l, focus);
}
static State at(Mode m, uint8_t screen, uint8_t focus = 0) {
    State s;
    s.mode = m;
    s.screen = screen;
    s.focus = focus;
    return s;
}

int main() {
    Layout l;                       // whatever nav.hpp says today
    State s;

    CASE("A cycles the riding modes only, and wraps");
    CHECK(riding_modes(l) == 3);
    s = press(s, Button::A, Press::Short, l);   CHECK(s.mode == Mode::Track);
    s = press(s, Button::A, Press::Short, l);   CHECK(s.mode == Mode::Stat);
    s = press(s, Button::A, Press::Short, l);   CHECK(s.mode == Mode::Cruise);   // not DIAG

    CASE("A from DIAG or CONFIG goes back to the first riding mode");
    s = press(at(Mode::Diag, 3, 2), Button::A, Press::Short, l);
    CHECK(s.mode == Mode::Cruise && s.screen == 0 && s.focus == 0);
    s = press(at(Mode::Config, 0, 4), Button::A, Press::Short, l);
    CHECK(s.mode == Mode::Cruise && s.screen == 0);

    CASE("A resets screen and focus");
    s = press(at(Mode::Cruise, 4, 2), Button::A, Press::Short, l);
    CHECK(s.mode == Mode::Track && s.screen == 0 && s.focus == 0);

    CASE("long A escapes to the cruise main screen from anywhere");
    s = press(at(Mode::Config, 0, 4), Button::A, Press::Long, l);
    CHECK(s.mode == Mode::Cruise && s.screen == 0);

    CASE("B walks screens forward and wraps within the mode");
    s = at(Mode::Cruise, 0);
    const int cruise_n = l.screens[static_cast<uint8_t>(Mode::Cruise)];
    for (int i = 0; i < cruise_n; ++i) {
        CHECK(s.screen == i);
        s = press(s, Button::B, Press::Short, l);
    }
    CHECK(s.screen == 0);
    CHECK(s.mode == Mode::Cruise);               // B never changes mode

    CASE("long B is the picker's (ui::App): nav leaves the state alone");
    s = press(at(Mode::Cruise, 2, 1), Button::B, Press::Long, l, 4);
    CHECK(s == at(Mode::Cruise, 2, 1));

    CASE("config mode has one screen, so B is a no-op");
    s = press(at(Mode::Config, 0), Button::B, Press::Short, l);
    CHECK(s.screen == 0);

    CASE("C and D move focus and wrap, where there is focus");
    s = at(Mode::Config, 0);
    s = press(s, Button::D, Press::Short, l, 4);   CHECK(s.focus == 1);
    s = press(s, Button::D, Press::Short, l, 4);   CHECK(s.focus == 2);
    s = press(s, Button::C, Press::Short, l, 4);   CHECK(s.focus == 1);
    s = press(s, Button::C, Press::Short, l, 4);   CHECK(s.focus == 0);
    s = press(s, Button::C, Press::Short, l, 4);   CHECK(s.focus == 3);  // wraps
    s = press(s, Button::D, Press::Short, l, 4);   CHECK(s.focus == 0);  // wraps
    CHECK(s.screen == 0);

    CASE("C and D walk a riding mode's screens where there is nothing to focus");
    s = press(at(Mode::Cruise, 2), Button::C, Press::Short, l, 0);
    CHECK(s.mode == Mode::Cruise && s.screen == 1);       // one back: one press
    s = press(at(Mode::Cruise, 0), Button::C, Press::Short, l, 0);
    CHECK(s.screen == cruise_n - 1);                      // wraps back
    s = press(at(Mode::Stat, 5), Button::D, Press::Short, l, 0);
    CHECK(s.mode == Mode::Stat && s.screen == 0);         // wraps forward
    s = press(at(Mode::Track, 1, 0), Button::D, Press::Short, l, 0);
    CHECK(s.screen == 2 && s.focus == 0);

    CASE("C and D do not walk DIAG's pages or CONFIG");
    s = press(at(Mode::Diag, 3), Button::D, Press::Short, l, 0);
    CHECK(s == at(Mode::Diag, 3));
    s = press(at(Mode::Config, 0), Button::C, Press::Short, l, 0);
    CHECK(s == at(Mode::Config, 0));

    CASE("focus is clamped when a screen shrinks under it");
    s = press(at(Mode::Config, 0, 7), Button::E, Press::Short, l, 3);
    CHECK(s.focus == 2);

    CASE("E, short or long, is the screen's: nav leaves the state alone");
    s = at(Mode::Track, 1, 2);
    CHECK(press(s, Button::E, Press::Short, l, 4) == s);
    CHECK(press(s, Button::E, Press::Long, l, 4) == s);

    CASE("the picker's places: every riding screen, then DIAG, then CONFIG");
    CHECK(place_count(l) == 7 + 5 + 6 + 2);
    CHECK(place_at(l, 0).mode == Mode::Cruise && place_at(l, 0).screen == 0);
    CHECK(place_at(l, 7).mode == Mode::Track && place_at(l, 7).screen == 0);
    CHECK(place_at(l, 17).mode == Mode::Stat && place_at(l, 17).screen == 5);
    CHECK(place_at(l, 18).mode == Mode::Diag && place_at(l, 18).screen == 0);
    CHECK(place_at(l, 19).mode == Mode::Config);
    CHECK(place_at(l, 200).mode == Mode::Cruise);         // past the end: home
    for (uint8_t i = 0; i < place_count(l); ++i) {
        const Place p = place_at(l, i);
        CHECK(place_index(l, at(p.mode, p.screen)) == i);
    }
    CHECK(place_index(l, at(Mode::Diag, 6)) == 18);       // any DIAG page is DIAG

    CASE("a custom layout's places: its modes, then DIAG and CONFIG");
    Layout c;
    c.mode_count = 4;                                     // two riding modes
    c.screens[0] = 3; c.screens[1] = 1; c.screens[2] = kDiagScreens; c.screens[3] = 1;
    CHECK(riding_modes(c) == 2);
    CHECK(place_count(c) == 6);
    CHECK(is_diag(c, place_at(c, 4).mode));
    CHECK(is_config(c, place_at(c, 5).mode));
    s = press(at(static_cast<Mode>(1), 0), Button::A, Press::Short, c);
    CHECK(s.mode == Mode::Cruise);

    CASE("no button sequence can ever produce an out-of-range screen");
    s = State{};
    const Button seq[] = {Button::A, Button::B, Button::B, Button::A,
                          Button::C, Button::D, Button::E, Button::B};
    for (int i = 0; i < 400; ++i) {
        const Button b = seq[i % 8];
        const Press  p = (i % 7 == 0) ? Press::Long : Press::Short;
        s = press(s, b, p, l, static_cast<uint8_t>(i % 5));
        CHECK(static_cast<uint8_t>(s.mode) < l.mode_count);
        CHECK(s.screen < l.screens[static_cast<uint8_t>(s.mode)]);
    }

    return check::report("nav");
}
