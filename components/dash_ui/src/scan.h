// Where the panel is reading its memory, and the order in which to write a rectangle so that the
// reader never crosses the writer (DESIGN.md 2.3), whether the bus is faster or slower than the scan. Panel rows: row = 479 - screen x.
#pragma once
#include <cstdint>
#include "canvas.h"

namespace dash {
// Follows the TE pulses. The time stamps come from hardware, one read per rectangle is enough.
class ScanClock {
public:
    // Lines per refresh, and how many of them are blanking after the TE edge. ILI9488: datasheet B1h table.
    explicit ScanClock(int lines = 504, int blank = 24) : lines_(lines), blank_(blank) {}
    void te(int64_t edge_us);               // time of the newest TE edge; repeats are fine
    bool known(int64_t now_us) const { return edge_ && now_us >= edge_ && now_us - edge_ < 8 * NOMINAL_US; }
    // How often the panel has read this row since the refresh of the last edge, at time t. May be negative.
    int reads(int row, int64_t t_us) const;
    int32_t period_us() const { return period_; }
    static constexpr int32_t NOMINAL_US = 17138;   // ILI9488: 58.35 Hz
private:
    int lines_, blank_;
    int64_t edge_ = 0;
    int32_t period_ = NOMINAL_US;
    bool learned_ = false;
};

// The panel row at which to start writing r, so that the reader crosses neither leg of the plan below.
// The picture then changes from old to new at one fixed row, once, without waiting for TE. A fast bus
// starts ahead of the reader; a slow one just behind it, and must finish before the reader has come
// round: that works up to a frame time of about two refreshes. first_us: when the first pixel goes out.
int start_row(const ScanClock& c, const Rect& r, int64_t first_us, int32_t px_ns);

// Cuts a rectangle into strips. It starts at panel row `start`, runs to the end, then does the part
// before `start`.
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
