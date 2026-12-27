// Every threshold of the lap timer. (guess) = never seen a real ride.
#pragma once
#include <cstdint>

namespace dash::lap {
inline constexpr int64_t MAX_GAP_US = 2'200'000;          // between two fixes across a line: one lost fix at 1 Hz is 2.0 s
inline constexpr int64_t LOST_US = 2'500'000;             // no fix for this long: NoGps, and the log waits no longer
inline constexpr int64_t CLOCK_JUMP_US = 1'000'000;       // fix_us goes back by more: the GPS time was corrected, start again
inline constexpr int64_t MAX_LAP_US = 7'200'000'000;      // (guess) 2 h: the rider left without stopping the timer
inline constexpr float LEAVE_M = 30;                      // (guess) from the line before it counts again: standing on it is one crossing
inline constexpr float LINE_MAX_HDOP = 4;                 // (guess) a worse fix sets no line
inline constexpr int64_t LINE_MAX_AGE_US = 1'500'000;     // (guess) the position is carried on from the last fix this long
inline constexpr float COURSE_MIN_MPH = 5;                // (guess) below this the course of a fix is noise
}  // namespace dash::lap
