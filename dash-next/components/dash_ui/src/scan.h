// Where the panel is reading its memory, and the order in which to write a rectangle so that the
// reader never crosses the writer (DESIGN.md 2.3). Panel rows: row = 479 - screen x.
#pragma once
#include <cstdint>
#include "canvas.h"

namespace dash {
// Follows the TE pulses. The time stamps come from hardware, one read per rectangle is enough.
class ScanClock {
public:
    void te(int64_t edge_us);               // time of the newest TE edge; repeats are fine
    int row(int64_t now_us) const;          // row being read, -1 while blanking or unknown = start at 0
    int32_t period_us() const { return period_; }
    // ILI9488 with TE on: 504 lines per refresh, 58.35 Hz nominal (datasheet B1h table).
    static constexpr int LINES = 504, BLANK = LINES - SCREEN_W;
    static constexpr int32_t NOMINAL_US = 17138;
private:
    int64_t edge_ = 0;
    int32_t period_ = NOMINAL_US;
};

// The writer starts this many panel rows ahead of the reader: 1.4 ms to render and queue the first strip.
inline constexpr int LEAD_ROWS = 40;

// Cuts a rectangle into strips. It starts at panel row `start`, runs to the end, then does the part
// before `start`. The writer is faster than the reader, so it stays ahead of it all the way: every
// line changes once and there is no wait for TE.
class StripPlan {
public:
    StripPlan(const Rect& r, int start_row);
    bool next(Rect& strip, bool& new_window, Rect& window);  // window: the rest of this leg
    int rest(Rect out[2]) const;            // what next() has not returned yet
private:
    struct Leg { int a, b; } leg_[2];       // panel rows
    int16_t y0_, y1_;
    int at_ = 0;
    bool opened_ = false;
};
}  // namespace dash
