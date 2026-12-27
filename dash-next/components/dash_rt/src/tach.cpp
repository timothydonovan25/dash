#include "tach.h"

namespace dash {
static constexpr int32_t SLOPE_MS = 100;
static constexpr uint32_t MAX_PERIOD_US = 2'000'000;     // keeps the 32-bit products below in range
static inline bool near(uint32_t a, uint32_t b, uint32_t part) {   // |a - b| <= b / part
    return (a > b ? a - b : b - a) <= b / part;
}
// x += (target - x) * dt / (tau + dt)
static inline int32_t follow(int32_t x, int32_t target, uint32_t dt, uint32_t tau) {
    const int32_t a = int32_t((dt << 10) / (tau + dt));
    return x + (target - x) * a / 1024;
}

void Tach::configure(int32_t turns, int32_t smooth_ms) {
    smooth_us_ = uint32_t(smooth_ms) * 1000;
    if (turns == turns_) return;
    turns_ = turns;
    um_per_min_ = 60'000'000u * uint32_t(turns);
    cand_ = 0;                                            // other scale: learn the pace again
    locked_ = false;                                      // last_ stays, so that tick() still sees a lost signal
}

void Tach::accept(int64_t t, uint32_t period, bool jump) {
    const int32_t raw = int32_t(um_per_min_ / period);
    const bool late = period > period_ + period_ / 8;     // tick() has shown the drop already: keep it
    if (jump || late || !locked_) filt16_ = raw * 16;
    else filt16_ = follow(filt16_, raw * 16, period, smooth_us_);
    if (!locked_) slow16_ = filt16_;
    else slow16_ = follow(slow16_, filt16_, period, SLOPE_MS * 1000);
    locked_ = true;
    period_ = period;
    // Four turns without a spark is a stopped engine. With one spark in two turns that is only one lost
    // spark, so wait a little longer.
    zero_after_ = turns_ == 1 ? period * 15 / 4 : period * 9 / 4;
    last_ = t;
    cand_ = 0;
    s_.sparks++;
    s_.rpm_raw = raw;
    s_.rpm = (filt16_ + 8) / 16;
    s_.t_us = s_.edge_us = t;
}

bool Tach::edge(int64_t t) {
    const int64_t prev = cand_ ? cand_ : last_;
    // A spark at its expected time counts even right behind an early edge: then that one was the extra edge
    const bool on_time = cand_ && locked_ && near(uint32_t(t - last_), period_, 16);
    if (prev && t - prev < REFRACTORY_US && !on_time) {
        s_.rejected++;
        burst_++;
        return false;
    }
    burst_ = 0;
    if (!last_ || t - last_ > MAX_PERIOD_US) {            // first spark: no period yet
        last_ = t;
        cand_ = 0;
        locked_ = false;
        s_.sparks++;
        s_.edge_us = t;
        return true;
    }
    const uint32_t whole = uint32_t(t - last_);
    if (cand_) {
        const uint32_t a = uint32_t(cand_ - last_), b = uint32_t(t - cand_);
        if (locked_ && near(whole, period_, 8)) {         // the engine kept its pace: that was an extra edge
            s_.rejected++;
            accept(t, whole, false);
        } else if (near(b, a, 2)) {                       // two alike: the pace is new
            s_.sparks++;
            accept(t, b, true);
        } else {                                          // no sense in it yet: judge the next pair
            last_ = cand_;
            cand_ = t;
            locked_ = false;
        }
        return true;
    }
    if (!locked_ || whole < period_ - period_ / 4) {
        cand_ = t;
        return true;
    }
    // Twice in a row is no longer a missed spark but half the speed
    if (!was_missed_ && near(whole, 2 * period_, 8)) {
        was_missed_ = true;
        s_.missed++;
        accept(t, whole / 2, false);
    } else {
        was_missed_ = false;
        accept(t, whole, false);
    }
    return true;
}

bool Tach::tick(int64_t now) {
    if (!last_ || s_.rpm == 0) return false;
    if (now - last_ <= int64_t(period_ + period_ / 8)) return false;
    const uint32_t gap = now - last_ > MAX_PERIOD_US ? MAX_PERIOD_US : uint32_t(now - last_);
    int32_t cap = int32_t(um_per_min_ / gap);
    if (gap > zero_after_ || cap < 100) {
        cap = 0;
        s_.rpm_raw = 0;
        last_ = cand_ = 0;
        locked_ = was_missed_ = false;
        filt16_ = slow16_ = 0;
    }
    if (cap >= s_.rpm) return false;
    s_.rpm = cap;
    s_.t_us = now;
    return true;
}

int32_t Tach::rpm_ahead(int32_t lead_ms) const {
    // While the reading is being capped there is no slope to trust
    if (!lead_ms || s_.rpm != (filt16_ + 8) / 16) return s_.rpm;
    const int32_t p = s_.rpm + (filt16_ - slow16_) / 16 * lead_ms / SLOPE_MS;
    return p < 0 ? 0 : p;
}
}  // namespace dash
