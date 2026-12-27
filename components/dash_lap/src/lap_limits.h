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

// Live delta: the bike's place along the reference lap
inline constexpr float MATCH_M = 25;                      // (guess) further from the reference lap: no delta
inline constexpr float MATCH_BACK_M = 10;                 // (guess) noise may move the place back by this much
inline constexpr float MATCH_AHEAD_M = 30;                // (guess) looks ahead by 1.5 x the way since the last match, and this
// Laps recorded for the delta and the splits
inline constexpr float POINT_STEP_M = 1;                  // doubles when the buffer is full
inline constexpr uint32_t MIN_POINTS = 6;                 // fewer make no reference lap
inline constexpr float SPLIT_HALF_M = 15.24f;            // 50 ft: a narrow finish line must not make the splits narrow too
inline constexpr int RELEARN_LAPS = 2;                    // (guess) laps that miss the splits of an unproven track: it was learnt from a wrong lap
// Track memory
inline constexpr float RECALL_M = 457;                    // 1500 ft: a good fix this close brings a saved track back
inline constexpr float SAME_M = 91;                       // 300 ft: a line set this close moves the saved one
inline constexpr int64_t RETRY_US = 10'000'000;           // (guess) after a failed write; and without a card this long the rider is told
inline constexpr float LEAN_MIN_MPH = 10;                 // peak lean counts above this
}  // namespace dash::lap
