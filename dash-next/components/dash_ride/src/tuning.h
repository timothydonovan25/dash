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
inline constexpr float SLIP_LAG_PITCHES = 2.0f;       // (guess) a wheel's speed is this many magnet distances old at most,
inline constexpr float SLIP_LAG_S = 0.06f;            // or this long: the average in dash_rt/speed
inline constexpr float SLIP_LIFT_DEG = 8;             // (guess) this far off the road one wheel may turn freely
inline constexpr int64_t SLIP_LANDED_US = 500'000;    // (guess) a wheel that still slips so long after landing does slip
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

// Stunts. Angles are against the road, in the direction of the trick
inline constexpr float STUNT_START_DEG = 20;          // (guess)
inline constexpr int64_t STUNT_HOLD_US = 400'000;     // (guess)
inline constexpr float STUNT_END_DEG = 4;             // (guess)
inline constexpr int64_t STUNT_END_US = 120'000;      // (guess)
inline constexpr int64_t STUNT_MIN_US = 500'000;      // (guess) shorter scores nothing
inline constexpr float STUNT_LOOP_DEG = 70;           // (guess)
inline constexpr float STUNT_MIN_MPH = 5;             // (guess) no trick starts slower: stands, ramps, pushing
inline constexpr float STOPPIE_MIN_G = 0.3f;          // (guess) without this braking it is the top of a hill
// Points per second = angle / 10 deg x (1 + speed / 20 mph) x 10
inline constexpr float STUNT_POINT_DEG = 10, STUNT_POINT_MPH = 20, STUNT_POINTS = 10;   // (guess)
inline constexpr float STUNT_SWEET_FROM = 30, STUNT_SWEET_TO = 50, STUNT_SWEET = 1.5f;  // (guess)
inline constexpr float LAND_FROM_DEG = 12;            // (guess) the landing is judged from here to STUNT_END_DEG
inline constexpr float LAND_SMOOTH_DPS = 40, LAND_HARD_DPS = 100;   // (guess) how fast the wheel comes down
inline constexpr float LAND_SMOOTH = 1.2f, LAND_HARD = 0.7f;        // (guess)
inline constexpr int64_t CHAIN_US = 4'000'000;        // (guess) from landing to the next lift
inline constexpr int CHAIN_STEP_X10 = 5, CHAIN_MAX_X10 = 40;        // (guess)
// Slope of the road = slow average of the pitch
inline constexpr float SLOPE_S = 1, SLOPE_OFF_S = 3;  // (guess) near the road; further off it could be a trick
inline constexpr float SLOPE_LANDED_S = 0.3f;         // (guess) after a jump the road is a new one
inline constexpr int64_t LANDED_US = 1'000'000;       // (guess) so long after a jump no trick starts
// A steep hill that begins suddenly looks like a wheelie. It is the road if the pitch does not move (nobody balances so
// well), or if the front wheel speeds up with the bike (in the air nothing drives it)
inline constexpr float ROAD_STILL_DEG = 1.5f;         // (guess)
inline constexpr float ROAD_CALM_S = 0.3f;            // (guess) average that takes the engine's shaking out
inline constexpr int64_t ROAD_STILL_US = 3'000'000;   // (guess)
inline constexpr float ROAD_FASTER_MPH = 4;           // (guess)

// Night dimming: full brightness down to the first sun height, night brightness from the second, a straight line between
inline constexpr float SUN_DAY_DEG = 0, SUN_NIGHT_DEG = -6;   // (guess) sunset, end of civil twilight
inline constexpr float NIGHT_FADE_PCT_S = 0.4f;       // (guess) fastest change: 70 % in 3 minutes
}  // namespace dash::tune
