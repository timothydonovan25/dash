// Which screen is shown, and what a button means there (BRIEF 5.4). No drawing, no topics.
#pragma once
#include "dash/settings.h"
#include "dash/types.h"

namespace dash {
enum class Mode : uint8_t { Ride, Track, Sport, Engine, Diag, Config, Count };
enum class ScreenId : uint8_t {
    Speed, Minimal, Trip, TripMap, Waypoints, Fuel, Race, Lap, Laps, LapMap, Session, Perf, Stunt, Engine, Imu, DiagDevices, DiagSensors, DiagSystem, DiagLatency,
    CfgEngine, CfgLamps, CfgSpeed, CfgGears, CfgAttitude, CfgLog, CfgSystem, CfgTrack, CfgFuel, CfgExtras, Count
};
struct ScreenInfo { Mode mode; const char* name; };
extern const ScreenInfo SCREEN_INFO[int(ScreenId::Count)];
extern const char* const MODE_NAME[int(Mode::Count)];
inline bool is_config(ScreenId s) { return SCREEN_INFO[int(s)].mode == Mode::Config; }

// One line of a CONFIG screen: a setting, or an action when `set` is Count.
enum class CfgAction : uint8_t { None, LampTest, CalibrateLevel, ResetTripB, SetLine, ClearLaps, ForgetTrack, CalibrateGears, FilledUp, ServiceDone };
struct CfgRow { SetId set; CfgAction action; };
constexpr bool asks_twice(CfgAction a) { return a == CfgAction::ForgetTrack || a == CfgAction::ServiceDone; }
int cfg_rows(ScreenId s);                   // 0 outside CONFIG
CfgRow cfg_row(ScreenId s, int row);
int select_rows(ScreenId s);                // lines that C and D select: of CONFIG or WAYPOINTS

struct NavResult {
    enum Kind : uint8_t { None, Step, Run, TapE /* not in CONFIG or the list */, LongE, Cancel } kind = None;
    int steps = 0;                          // Step: change the selected setting
    CfgAction action = CfgAction::None;     // Run
};

class Nav {
public:
    ScreenId screen = ScreenId::Speed;
    bool menu = false;                      // the jump list lies over the screen
    bool editing = false;
    bool overlay = false;                   // the calibration has the screen: only E, and B = Cancel
    int row = 0;                            // selected line of the list or of CONFIG
    bool sure = false;                      // the selected action was accepted once and asks again
    NavResult button(const ButtonEvent& e);
    bool e_accepts(const ButtonEvent& e) const {   // a short E, before button() sees the event
        return e.button == Button::E && e.action == ButtonAction::Release && e_down_ && !e_long_;
    }
    void forget_e() { e_down_ = false; }           // this E was used for something else
private:
    void go(ScreenId s) { screen = s, menu = editing = sure = false, row = 0; }
    ScreenId sibling(int step) const;
    ScreenId next_mode() const;
    void move(int step, int count);
    ScreenId before_b_ = ScreenId::Speed;   // long B: the press has already changed the screen
    int repeats_ = 0;
    bool e_down_ = false, e_long_ = false;
};
}  // namespace dash
