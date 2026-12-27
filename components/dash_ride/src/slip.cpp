#include "slip.h"
#include <algorithm>
#include <cmath>
#include "dash/geo.h"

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
    const bool on = v.fused_valid && v.fused_mph >= SLIP_MIN_MPH;
    // A wheel's speed is an average over its last magnets, so it lags behind a hard start or stop. That is not slip
    const AttitudeState& a = in.attitude;
    const float push = a.valid ? (a.fwd_g - std::sin(a.pitch_deg * RAD_PER_DEG)) * 9.81f : 0, v_mps = v.fused_mph * MPS_PER_MPH;
    const auto lag = [&](float accel, int32_t circ_mm, int32_t magnets) {
        const float s = std::max(SLIP_LAG_PITCHES * float(circ_mm) * 1e-3f / float(magnets) / v_mps, SLIP_LAG_S);
        return v_mps > 0 ? 100 * std::max(accel, 0.f) * s / v_mps : 0;
    };
    const float slow_f = lag(push, in.set.front_circ_mm, in.set.front_magnets), slow_r = lag(push, in.set.rear_circ_mm, in.set.rear_magnets);
    const float fast_r = lag(-push, in.set.rear_circ_mm, in.set.rear_magnets);
    const auto size = [](float pct, float late) { return pct >= SLIP_MIN_PCT + late ? pct : 0; };
    // A wheel lands slower than the road, and after a stop its speed is 0 until two magnets have passed.
    // Neither is a locked wheel: it counts again once it turns with the road
    const bool air = in.attitude.airborne, slow = v.fused_mph < SLIP_MIN_MPH;
    const auto landed = [&](int64_t& up, bool lifted, float pct) {
        if (lifted || (slow && pct < 0)) up = in.now_us;
        else if (up && (pct > -SLIP_MIN_PCT || in.now_us - up > SLIP_LANDED_US)) up = 0;
        return !up;
    };
    const bool front_down = landed(front_up_us_, air || tilt >= SLIP_LIFT_DEG, v.front_slip_pct);
    const bool rear_down = landed(rear_up_us_, air || tilt <= -SLIP_LIFT_DEG, v.rear_slip_pct);
    const bool front = on && v.front.alive && front_down, rear = on && v.rear.alive && rear_down;
    const float lock_f = front ? size(-v.front_slip_pct, slow_f) : 0, lock_r = rear ? size(-v.rear_slip_pct, slow_r) : 0;
    const bool was = s_.spin_pct > 0 || s_.spin_peak_pct > 0 || s_.lock_pct > 0 || s_.lock_peak_pct > 0;
    s_.spin_pct = rear ? size(v.rear_slip_pct, fast_r) : 0;
    s_.lock_pct = std::min(std::max(lock_f, lock_r), 100.f);
    hold(s_.spin_pct, s_.spin_peak_pct, spin_us_, in.now_us);
    if (hold(s_.lock_pct, s_.lock_peak_pct, lock_us_, in.now_us)) s_.lock_front = lock_f >= lock_r;
    if (was || s_.spin_pct > 0 || s_.lock_pct > 0) g_slip.publish(s_);   // the last one is the return to 0
}
}  // namespace dash
