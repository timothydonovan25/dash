#include "slip.h"
#include <algorithm>

namespace dash {
using namespace tune;

// True = a new peak
static bool hold(float now, float& peak, int64_t& at, int64_t t) {
    if (now < peak && t - at <= SLIP_HOLD_US) return false;
    peak = now;
    at = t;
    return now > 0;
}
void Slip::step(const RideInput& in, float tilt) {
    const SpeedState& v = in.speed;
    const bool on = v.fused_valid && v.fused_mph >= SLIP_MIN_MPH && !in.attitude.airborne;
    const auto size = [](float pct) { return pct >= SLIP_MIN_PCT ? pct : 0; };
    const bool front = on && v.front.alive && tilt < SLIP_LIFT_DEG, rear = on && v.rear.alive && tilt > -SLIP_LIFT_DEG;
    const float lock_f = front ? size(-v.front_slip_pct) : 0, lock_r = rear ? size(-v.rear_slip_pct) : 0;
    const bool was = s_.spin_pct > 0 || s_.spin_peak_pct > 0 || s_.lock_pct > 0 || s_.lock_peak_pct > 0;
    s_.spin_pct = rear ? size(v.rear_slip_pct) : 0;
    s_.lock_pct = std::min(std::max(lock_f, lock_r), 100.f);
    hold(s_.spin_pct, s_.spin_peak_pct, spin_us_, in.now_us);
    if (hold(s_.lock_pct, s_.lock_peak_pct, lock_us_, in.now_us)) s_.lock_front = lock_f >= lock_r;
    if (was || s_.spin_pct > 0 || s_.lock_pct > 0) g_slip.publish(s_);   // the last one is the return to 0
}
}  // namespace dash
