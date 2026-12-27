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
}  // namespace dash::tune
