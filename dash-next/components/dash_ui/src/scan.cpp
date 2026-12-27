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
            if (p > 10'000 && p < 25'000) period_ += learned_ ? (p - period_) / 4 : p - period_, learned_ = true;
        }
    }
    edge_ = edge;
}
int ScanClock::reads(int row, int64_t t) const {
    const int32_t t_row = int32_t(t - edge_) - (blank_ + row) * period_ / lines_;
    return t_row >= 0 ? t_row / period_ + 1 : -(-t_row / period_);
}

int start_row(const ScanClock& c, const Rect& r, int64_t first, int32_t px_ns) {
    const int a = SCREEN_W - r.x1, b = SCREEN_W - r.x0;
    if (!c.known(first)) return a;
    const int32_t row_ns = r.h() * px_ns;
    // A leg is clean if all its rows are written between the same two reads. Time runs evenly along a
    // leg for both sides, so its two ends decide. slack: how late the strips may come.
    for (const int slack : {800, 200}) {
        const auto clean = [&](int from, int to, int64_t t) {
            const int n = c.reads(from, t);
            const int64_t end = t + int64_t(to - from) * row_ns / 1000;
            return n == c.reads(from, t + slack) && n == c.reads(to - 1, end) && n == c.reads(to - 1, end + slack);
        };
        for (int s = a; s < b; s += 8)
            if (clean(s, b, first) && (s == a || clean(a, s, first + int64_t(b - s) * row_ns / 1000))) return s;
    }
    return a;                               // the bus is too slow, or was just interrupted: one refresh may tear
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
