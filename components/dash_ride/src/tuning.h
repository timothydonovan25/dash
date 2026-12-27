// Every threshold of the riding features. (guess) = never seen a real ride.
#pragma once
#include <cstdint>

namespace dash::tune {
// Standing still, for everything that waits for a stop
inline constexpr float STAND_MPH = 0.5f;              // the speed filter gives exactly 0 at rest
inline constexpr int64_t STAND_US = 1'000'000;
// A GPS fix good enough to store or draw
inline constexpr float GOOD_HDOP = 3.0f;
inline constexpr int GOOD_SATS = 5;

// Performance timers
inline constexpr float ONSET_G = 0.03f;               // (guess) less push than this is noise or sensor offset
inline constexpr int64_t ONSET_MAX_US = 1'500'000;    // (guess) the wheels must follow the push within this time
inline constexpr int64_t CATCH_MAX_US = 1'000'000;    // the wheels give the true speed at the latest this long after moving
inline constexpr float UNSEEN_MAX_M = 1.0f;           // road before the wheel sensors see it: under two magnets
inline constexpr float LAUNCH_DROP_MPH = 5;           // (guess) lost this much from the top of the run: it is over
inline constexpr int64_t LAUNCH_MAX_US = 60'000'000;  // (guess)
inline constexpr float BRAKE_MIN_G = 0.2f;            // (guess) a longer way than this gives is coasting
inline constexpr int64_t SAMPLE_GAP_US = 250'000;     // never interpolate over more

// Session and trip map
inline constexpr float ROLLING_MPH = 2;               // (guess) wheels turning: riding time, trip map
inline constexpr float TRIP_UNIT_M = 4;               // grid of the trip map: +-131 km
inline constexpr float TRIP_STEP_M = 10;              // first distance between two points

// Gear calibration
inline constexpr float CAL_FAST_S = 0.15f, CAL_SLOW_S = 1.5f;   // two averages: their difference is the movement
inline constexpr float CAL_RPM_MOVE = 0.04f;          // (guess) share of the value
inline constexpr float CAL_MPH_MOVE = 0.04f;          // (guess)
inline constexpr float CAL_RATIO_MOVE = 0.015f;       // (guess) a slipping clutch or another gear
inline constexpr float CAL_MIN_MPH = 6;               // (guess)
inline constexpr float CAL_MIN_RPM = 1500;            // (guess)
inline constexpr int64_t CAL_SETTLE_US = 1'000'000;   // the averages start again: this long before they count
inline constexpr int64_t CAL_NEED_US = 10'000'000;    // steady time for each gear
inline constexpr float CAL_OTHER_RATIO = 0.05f;       // (guess) this far from what was measured before = another gear
inline constexpr int64_t CAL_OTHER_US = 2'000'000;    // (guess) for this long: measure from the start
inline constexpr int64_t AUTO_STRETCH_US = 3'000'000; // (guess) length of one steady stretch
inline constexpr int64_t AUTO_APART_US = 30'000'000;  // between two stretches of a gear
inline constexpr int AUTO_STRETCHES = 8;
inline constexpr float AUTO_AGREE = 0.01f;            // (guess) all of them this close to their mean
inline constexpr float AUTO_CYCLE = 0.01f;            // most change in one power cycle
inline constexpr float AUTO_TOTAL = 0.05f;            // most distance from the calibrated value

// Slip bar
inline constexpr float SLIP_MIN_MPH = 8;              // (guess) below this one magnet more or less looks like slip
inline constexpr float SLIP_MIN_PCT = 8;              // (guess) less is tyre growth, bends and noise
inline constexpr float SLIP_LIFT_DEG = 8;             // (guess) this far off the road one wheel may turn freely
inline constexpr int64_t SLIP_HOLD_US = 700'000;

// Waypoints
inline constexpr int64_t START_KEEP_S = 6 * 3600;     // a younger START of the same day stays

// Fuel estimate: burn = idle + (full - idle) x load. The load model is in OPEN.md
inline constexpr float FUEL_MASS_KG = 200;            // (guess) bike and rider
inline constexpr float FUEL_ROLL_N = 40;              // (guess) rolling resistance
inline constexpr float FUEL_DRAG = 0.4f;              // (guess) half air density x drag area, N per (m/s)^2
inline constexpr float FUEL_FULL_W = 25'000;          // (guess) wheel power at the full-load rate
inline constexpr float FUEL_IDLE_RPM = 1800, FUEL_TOP_RPM = 9000;   // (guess)
inline constexpr float FUEL_RPM_SHARE = 0.2f;         // (guess) share of the load that only turns the engine
inline constexpr float FUEL_PUSH_S = 0.5f;            // average of the push, or bumps would look like power
inline constexpr float FUEL_RANGE_MIN_MI = 1;         // no range before this distance
}  // namespace dash::tune
