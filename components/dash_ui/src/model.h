// The present values as the rider sees them: copies of the topics, plus numbers that do not flicker.
#pragma once
#include <climits>
#include "dash/health.h"
#include "dash/ride.h"
#include "dash/settings.h"
#include "dash/topics.h"
#include "map.h"
#include "scene.h"

namespace dash {
inline constexpr int UNKNOWN = INT_MIN;     // drawn as "--"

// A shown number. It changes only when the value is clearly closer to another step.
class ShownNumber {
public:
    explicit constexpr ShownNumber(float step = 1, float band = 0.2f) : step_(step), limit_(step * (0.5f + band)) {}
    int show(bool known, float v);          // in units of `step`, or UNKNOWN
private:
    float step_, limit_;
    int shown_ = UNKNOWN;
};

struct Model {
    int64_t now = 0;
    const char* panel = "--";      // name of the panel found at start
    Settings set;
    TachState tach;
    LampState lamps;
    SpeedState speed;
    GearState gear;
    AttitudeState att;
    GpsState gps;
    ClockState clock;
    PowerState power;
    Totals totals;
    LogState log;
    LapState lap;
    StuntState stunt;
    GearCalState cal;
    SlipState slip;
    ServiceState service;
    bool splash = false;                          // the start picture hides everything
    const Popup* popup = nullptr;                 // message for the bottom strip
    bool speed_known, att_known, gps_known, log_seen;

    int mph, rpm, rpm_px, lean, lean_px, pitch;   // UNKNOWN or the shown number
    int fwd_cg, lat_cg, vert_cg;                  // g/100, in steps of 5
    int hour = UNKNOWN, minute = UNKNOWN;
    int rpm_scale;                                // right end of the rpm bar
    int delta;                                    // tenths of a second, or UNKNOWN
    int64_t lap_ms;                               // running lap, 0 = none
    bool calibrating() const { return cal.phase != GearCalState::Idle; }
    int stunt_deg;                                // angle of the trick, 0 without one
    int course;                                   // degrees in steps of 5, UNKNOWN when slow
    Sweep rpm_history;
    MapView map;                                  // kept up to date while a map is shown

    void read(int64_t now_us);                    // UI task only

    static constexpr int BAR_W = 474, LEAN_PX_MAX = 150, HISTORY_H = 190;
private:
    ShownNumber mph_, rpm_{50, 0.3f}, bar_{1, 0.3f}, lean_, lean_bar_{1, 0.3f}, pitch_;
    ShownNumber fwd_{0.05f}, lat_{0.05f}, vert_{0.05f};
    ShownNumber delta_{100, 0.2f}, course_{5}, stunt_;
    int64_t next_history_us_ = 0, next_ride_us_ = 0;
};
}  // namespace dash
