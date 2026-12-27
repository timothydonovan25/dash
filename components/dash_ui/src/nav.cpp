#include "nav.h"
#include <algorithm>
#include "dash/ride.h"

namespace dash {
const ScreenInfo SCREEN_INFO[int(ScreenId::Count)] = {
    {Mode::Ride, "SPEED"}, {Mode::Ride, "MINIMAL"}, {Mode::Ride, "TRIP"},
    {Mode::Ride, "TRIP MAP"}, {Mode::Ride, "WAYPOINTS"}, {Mode::Ride, "FUEL"},
    {Mode::Track, "RACE"}, {Mode::Track, "LAP"}, {Mode::Track, "LAPS"}, {Mode::Track, "MAP"}, {Mode::Track, "SESSION"},
    {Mode::Sport, "PERF"}, {Mode::Sport, "STUNT"},
    {Mode::Engine, "ENGINE"}, {Mode::Engine, "IMU"},
    {Mode::Diag, "DEVICES"}, {Mode::Diag, "SENSORS"}, {Mode::Diag, "SYSTEM"}, {Mode::Diag, "LATENCY"},
    {Mode::Config, "ENGINE"}, {Mode::Config, "LAMPS"}, {Mode::Config, "SPEED"}, {Mode::Config, "GEARS"},
    {Mode::Config, "ATTITUDE"}, {Mode::Config, "LOG"}, {Mode::Config, "SYSTEM"},
    {Mode::Config, "TRACK"}, {Mode::Config, "FUEL"}, {Mode::Config, "EXTRAS"},
};
const char* const MODE_NAME[int(Mode::Count)] = {"RIDE", "TRACK", "SPORT", "ENGINE", "DIAG", "CONFIG"};

static constexpr int N = int(ScreenId::Count);
static SetGroup group_of(ScreenId s) { return SetGroup(int(s) - int(ScreenId::CfgEngine)); }
static_assert(int(ScreenId::CfgExtras) - int(ScreenId::CfgEngine) == int(SetGroup::Extras));

static constexpr struct { ScreenId screen; CfgAction action; } ACTIONS[] = {     // after the settings, in this order
    {ScreenId::CfgLamps, CfgAction::LampTest}, {ScreenId::CfgGears, CfgAction::CalibrateGears},
    {ScreenId::CfgAttitude, CfgAction::CalibrateLevel}, {ScreenId::CfgSystem, CfgAction::ResetTripB},
    {ScreenId::CfgTrack, CfgAction::SetLine}, {ScreenId::CfgTrack, CfgAction::ClearLaps}, {ScreenId::CfgTrack, CfgAction::ForgetTrack},
    {ScreenId::CfgFuel, CfgAction::FilledUp}, {ScreenId::CfgFuel, CfgAction::ServiceDone},
};
CfgRow cfg_row(ScreenId s, int row) {
    for (int i = 0; i < int(SetId::Count); i++)
        if (SETTING[i].group == group_of(s) && row-- == 0) return {SetId(i), CfgAction::None};
    for (const auto& a : ACTIONS)
        if (a.screen == s && row-- == 0) return {SetId::Count, a.action};
    return {SetId::Count, CfgAction::None};
}
int cfg_rows(ScreenId s) {
    if (!is_config(s)) return 0;
    int n = 0;
    for (const auto& a : ACTIONS) n += a.screen == s;
    for (const SettingInfo& i : SETTING) n += i.group == group_of(s);
    return n;
}

int select_rows(ScreenId s) { return s == ScreenId::Waypoints ? int(WaypointId::Count) : cfg_rows(s); }

ScreenId Nav::sibling(int step) const {     // inside the mode, with wrap
    int s = int(screen);
    do s = (s + step + N) % N;
    while (SCREEN_INFO[s].mode != SCREEN_INFO[int(screen)].mode);
    return ScreenId(s);
}
ScreenId Nav::next_mode() const {           // its first screen
    const Mode m = Mode((int(SCREEN_INFO[int(screen)].mode) + 1) % int(Mode::Count));
    int s = 0;
    while (SCREEN_INFO[s].mode != m) s++;
    return ScreenId(s);
}
void Nav::move(int step, int count) { row = (row + step + count) % count; }

NavResult Nav::button(const ButtonEvent& e) {
    const bool press = e.action == ButtonAction::Press, held = e.action == ButtonAction::Long;
    if (e.button != Button::E && press) sure = false;       // anything but a second E means no
    if (overlay && e.button != Button::E) {
        before_b_ = screen;                                 // if B stays down, its long press opens the list from here
        if (e.button == Button::B && press) return {NavResult::Cancel, 0, CfgAction::None};
        return {};
    }
    switch (e.button) {
    case Button::A:
        if (held) go(ScreenId::Speed);
        else if (press) go(menu ? screen : next_mode());
        break;
    case Button::B:
        if (held) {
            go(before_b_);
            menu = true, row = int(screen);
        } else if (press) {
            before_b_ = screen;
            go(menu ? screen : sibling(+1));
        }
        break;
    case Button::C:
    case Button::D: {
        if (!press && e.action != ButtonAction::Repeat) break;
        const int down = e.button == Button::D ? 1 : -1;
        repeats_ = press ? 0 : repeats_ + 1;
        if (menu) move(down, N);
        else if (editing) return {NavResult::Step, repeats_ > 10 ? -5 * down : -down, CfgAction::None};
        else if (const int rows = select_rows(screen)) move(down, rows);
        else if (press) go(sibling(down));
        break;
    }
    case Button::E:
        if (press) {
            e_down_ = true, e_long_ = false;
        } else if (held) {
            e_long_ = true, sure = false;
            if (!menu) return {NavResult::LongE, 0, CfgAction::None};
        } else if (e.action == ButtonAction::Release) {
            const bool accept = e_accepts(e);
            e_down_ = false;
            if (!accept) break;
            if (overlay) return {NavResult::TapE, 0, CfgAction::None};
            if (menu) {
                go(ScreenId(row));
            } else if (is_config(screen)) {
                const CfgRow r = cfg_row(screen, row);
                if (r.set == SetId::Count) {
                    sure = asks_twice(r.action) && !sure;
                    if (sure) return {};
                    return {NavResult::Run, 0, r.action};
                }
                editing = !editing;
            } else {
                return {NavResult::TapE, 0, CfgAction::None};
            }
        }
        break;
    }
    return {};
}
}  // namespace dash
