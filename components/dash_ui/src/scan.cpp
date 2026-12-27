#include "scan.h"
#include <algorithm>

namespace dash {
void ScanClock::te(int64_t edge) {
    const int64_t d = edge - edge_;
    if (d == 0) return;
    if (edge_ && d > 0 && d < 8 * NOMINAL_US) {   // further apart the number of periods is a guess
        const int n = int((d + period_ / 2) / period_);
        if (n > 0) {
            const int32_t p = int32_t(d / n);
            if (p > NOMINAL_US * 4 / 5 && p < NOMINAL_US * 5 / 4) period_ += (p - period_) / 4;
        }
    }
    edge_ = edge;
}
int ScanClock::row(int64_t now) const {
    const int64_t age = now - edge_;
    if (!edge_ || age < 0 || age > 8 * NOMINAL_US) return -1;
    const int line = int(age % period_ * LINES / period_) - BLANK;
    return line < 0 ? -1 : std::min(line, SCREEN_W - 1);
}

StripPlan::StripPlan(const Rect& r, int start) : y0_(r.y0), y1_(r.y1) {
    const int a = SCREEN_W - r.x1, b = SCREEN_W - r.x0;
    const int s = start > a && start < b ? start : a;
    leg_[0] = {s, b};
    leg_[1] = {a, s};
}
static Rect rows(int a, int b, int16_t y0, int16_t y1) { return {int16_t(SCREEN_W - b), y0, int16_t(SCREEN_W - a), y1}; }

bool StripPlan::next(Rect& strip, bool& new_window, Rect& window) {
    while (at_ < 2 && leg_[at_].a >= leg_[at_].b) at_++, opened_ = false;
    if (at_ == 2) return false;
    Leg& l = leg_[at_];
    const int n = std::min(l.b - l.a, STRIP_PX / (y1_ - y0_));
    window = rows(l.a, l.b, y0_, y1_);
    strip = rows(l.a, l.a + n, y0_, y1_);
    new_window = !opened_;
    opened_ = true;
    l.a += n;
    return true;
}
int StripPlan::rest(Rect out[2]) const {
    int n = 0;
    for (int i = at_; i < 2; i++)
        if (leg_[i].a < leg_[i].b) out[n++] = rows(leg_[i].a, leg_[i].b, y0_, y1_);
    return n;
}
}  // namespace dash
