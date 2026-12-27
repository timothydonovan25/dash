#include <initializer_list>
#include "nav.h"
#include "test.h"
using namespace dash;
using A = ButtonAction;

static NavResult hit(Nav& n, Button b, A a) { return n.button({1, b, a}); }
static NavResult tap(Nav& n, Button b) { hit(n, b, A::Press); return hit(n, b, A::Release); }

TEST(a_steps_through_modes) {
    Nav n;
    tap(n, Button::A); CHECK(n.screen == ScreenId::Race);
    tap(n, Button::A); CHECK(n.screen == ScreenId::Perf);
    tap(n, Button::A); CHECK(n.screen == ScreenId::Engine);
    tap(n, Button::A); CHECK(n.screen == ScreenId::DiagDevices);
    tap(n, Button::A); CHECK(n.screen == ScreenId::CfgEngine);
    tap(n, Button::A); CHECK(n.screen == ScreenId::Speed);
}
TEST(b_c_d_step_through_the_screens_of_a_mode) {
    Nav n;
    tap(n, Button::B); CHECK(n.screen == ScreenId::Minimal);
    tap(n, Button::C); CHECK(n.screen == ScreenId::Speed);
    tap(n, Button::C); CHECK(n.screen == ScreenId::Fuel);      // wraps
    tap(n, Button::D); CHECK(n.screen == ScreenId::Speed);
    hit(n, Button::D, A::Press); hit(n, Button::D, A::Repeat);
    CHECK(n.screen == ScreenId::Minimal);                      // holding does not race through screens
}
TEST(long_a_goes_home_from_anywhere) {
    for (int s = 0; s < int(ScreenId::Count); s++) {
        Nav n;
        n.screen = ScreenId(s), n.editing = is_config(n.screen);
        hit(n, Button::A, A::Press); hit(n, Button::A, A::Long); hit(n, Button::A, A::Release);
        CHECK(n.screen == ScreenId::Speed && !n.menu && !n.editing);
    }
}
TEST(long_b_lists_every_screen_and_e_jumps) {
    Nav n;
    n.screen = ScreenId::Trip;
    hit(n, Button::B, A::Press); hit(n, Button::B, A::Long); hit(n, Button::B, A::Release);
    CHECK(n.menu && n.row == int(ScreenId::Trip));             // where the rider was before the press
    hit(n, Button::D, A::Press); hit(n, Button::D, A::Repeat); hit(n, Button::D, A::Release);
    CHECK(n.row == int(ScreenId::Trip) + 2);
    hit(n, Button::E, A::Press); CHECK(n.menu);                // E acts on release
    hit(n, Button::E, A::Release);
    CHECK(!n.menu && int(n.screen) == int(ScreenId::Trip) + 2);
}
TEST(list_can_be_left) {
    for (Button b : {Button::A, Button::B}) {
        Nav n;
        hit(n, Button::B, A::Press); hit(n, Button::B, A::Long); hit(n, Button::B, A::Release);
        tap(n, b);
        CHECK(!n.menu && n.screen == ScreenId::Speed);
    }
}
TEST(long_e_belongs_to_the_screen_and_its_release_does_nothing) {
    Nav n;
    n.screen = ScreenId::CfgLamps;
    hit(n, Button::E, A::Press);
    CHECK(hit(n, Button::E, A::Long).kind == NavResult::LongE);
    CHECK(hit(n, Button::E, A::Release).kind == NavResult::None && !n.editing);
    CHECK(hit(n, Button::E, A::Release).kind == NavResult::None && !n.editing);   // release without press
}
TEST(short_e_reaches_the_screen_but_not_from_the_list) {
    Nav n;
    n.screen = ScreenId::Race;
    CHECK(tap(n, Button::E).kind == NavResult::TapE);
    n.menu = true, n.row = int(ScreenId::Lap);
    CHECK(tap(n, Button::E).kind == NavResult::None && n.screen == ScreenId::Lap);
}
TEST(config_selects_edits_and_leaves) {
    Nav n;
    n.screen = ScreenId::CfgLamps;
    tap(n, Button::D);
    CHECK(n.row == 1 && n.screen == ScreenId::CfgLamps);
    tap(n, Button::E);
    CHECK(n.editing && cfg_row(n.screen, n.row).set == SetId::lamp_span_rpm);
    CHECK(hit(n, Button::C, A::Press).steps == 1);
    CHECK(hit(n, Button::D, A::Press).steps == -1);
    int last = 0;
    for (int i = 0; i < 12; i++) last = hit(n, Button::D, A::Repeat).steps;
    CHECK(last == -5);                                         // faster after a while
    tap(n, Button::E);
    CHECK(!n.editing);
    tap(n, Button::C); tap(n, Button::C);
    CHECK(n.row == cfg_rows(n.screen) - 1);                    // wraps to the action
    hit(n, Button::E, A::Press);
    const NavResult r = hit(n, Button::E, A::Release);
    CHECK(r.kind == NavResult::Run && r.action == CfgAction::LampTest && !n.editing);
    tap(n, Button::B);
    CHECK(n.screen == ScreenId::CfgSpeed && n.row == 0);
}
TEST(forget_track_asks_twice) {
    Nav n;
    n.screen = ScreenId::CfgTrack;
    CHECK(cfg_rows(n.screen) == 6 && cfg_row(n.screen, 3).action == CfgAction::SetLine);
    tap(n, Button::C);
    CHECK(cfg_row(n.screen, n.row).action == CfgAction::ForgetTrack);
    CHECK(tap(n, Button::E).kind == NavResult::None && n.sure);
    CHECK(tap(n, Button::E).action == CfgAction::ForgetTrack && !n.sure);
    CHECK(tap(n, Button::E).kind == NavResult::None && n.sure);
    tap(n, Button::C); tap(n, Button::D);                      // moving away and back means no
    CHECK(!n.sure && tap(n, Button::E).kind == NavResult::None && n.sure);
    hit(n, Button::E, A::Press); hit(n, Button::E, A::Long); hit(n, Button::E, A::Release);
    CHECK(!n.sure);
    tap(n, Button::C);
    CHECK(tap(n, Button::E).action == CfgAction::ClearLaps);   // this one asks once
}
TEST(every_setting_is_in_config_once) {
    int seen[int(SetId::Count)]{};
    for (int s = 0; s < int(ScreenId::Count); s++)
        for (int r = 0; r < cfg_rows(ScreenId(s)); r++) {
            const CfgRow c = cfg_row(ScreenId(s), r);
            if (c.set != SetId::Count) seen[int(c.set)]++;
            else CHECK(c.action != CfgAction::None);
        }
    for (int n : seen) CHECK(n == 1);
}
