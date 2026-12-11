#include "core/fusion/speed.hpp"
#include <cmath>

namespace core::fusion {
namespace {
// Bit index of each Source, for the per-source rejection timers.
int index_of(uint8_t bit) {
    switch (bit) {
        case kSrcAccel: return 0;
        case kSrcFront: return 1;
        case kSrcRear:  return 2;
        default:        return 3;
    }
}
}  // namespace

void SpeedFilter::start(float v, float var) {
    started_ = true;
    v_ = v < 0.0f ? 0.0f : v;
    // Keep the bias learned so far across a restart: it belongs to the
    // IMU mount, not to the moment the filter lost track.
    p_[0][0] = var;
    p_[0][1] = p_[1][0] = 0.0f;
    if (p_[1][1] <= 0.0f) p_[1][1] = 0.05f * 0.05f;
}

bool SpeedFilter::correct(float z, float r_sigma, float gate_sigma) {
    const float r = r_sigma * r_sigma;
    const float s = p_[0][0] + r;
    const float y = z - v_;
    if (y * y > gate_sigma * gate_sigma * s) return false;
    const float k0 = p_[0][0] / s;
    const float k1 = p_[1][0] / s;
    v_ += k0 * y;
    b_ += k1 * y;
    // P = (I - K H) P, with H = [1 0].
    const float p00 = p_[0][0], p01 = p_[0][1];
    p_[0][0] -= k0 * p00;
    p_[0][1] -= k0 * p01;
    p_[1][0] -= k1 * p00;
    p_[1][1] -= k1 * p01;
    return true;
}

void SpeedFilter::track(uint8_t bit, bool accepted, bool offered, uint32_t now,
                        const SpeedConfig& cfg) {
    const int i = index_of(bit);
    uint32_t& since = reject_since_[i];
    bool& rejecting = rejecting_[i];
    if (!offered) return;
    if (accepted) {
        rejecting = false;
        out_.used |= bit;
        out_.suspect &= static_cast<uint8_t>(~bit);
        return;
    }
    out_.rejected |= bit;
    if (!rejecting) {
        rejecting = true;
        since = now;
    }
    if (now - since >= cfg.suspect_ms) out_.suspect |= bit;
}

// Where a (re)start begins: GPS if it has a fix, else the faster wheel. A
// dead or unfitted wheel reads 0 and, once the filter starts there, agrees
// with it for good: GPS is gated out and nothing calls the wheel suspect
// (the speedo read 0 at 40 mph). A spinning rear starts high instead, and
// falls back the moment it grips.
static float restart_mph(const SpeedInput& in) {
    if (in.gps_ok) return in.gps_mph;
    if (in.front_ok && in.rear_ok) return std::fmax(in.front_mph, in.rear_mph);
    return in.front_ok ? in.front_mph : in.rear_mph;
}

SpeedOutput SpeedFilter::step(const SpeedInput& in, const SpeedConfig& cfg) {
    const uint32_t now = in.t_ms;
    out_.used = 0;
    out_.rejected = 0;

    // The first measurement anyone offers starts the filter (restart_mph).
    if (!started_ || now - last_t_ > cfg.max_dt_ms) {
        const bool any = (in.gps_ok && in.gps_new) || in.front_ok || in.rear_ok;
        if (!any) {
            started_ = false;
            last_t_ = now;
            out_.valid = false;
            return out_;
        }
        start(restart_mph(in), 4.0f);
        last_t_ = now;
        last_fix_t_ = now;
    }

    // --- predict --------------------------------------------------------
    const float dt = static_cast<float>(now - last_t_) / 1000.0f;
    last_t_ = now;
    if (dt > 0.0f) {
        const float a = in.accel_ok ? in.accel_g : b_;   // no IMU: no change
        v_ += (a - b_) * kMphPerSecPerG * dt;
        if (in.accel_ok) ref_dv_ += (in.accel_g - ref_b_) * kMphPerSecPerG * dt;
        // F = [[1, -kG dt], [0, 1]]
        const float f = -kMphPerSecPerG * dt;
        const float p00 = p_[0][0], p01 = p_[0][1], p10 = p_[1][0], p11 = p_[1][1];
        p_[0][0] = p00 + f * (p10 + p01) + f * f * p11 + cfg.q_speed * dt;
        p_[0][1] = p01 + f * p11;
        p_[1][0] = p10 + f * p11;
        p_[1][1] = p11 + cfg.q_bias * dt;
        if (!in.accel_ok) p_[0][0] += 25.0f * dt;        // blind: much less sure
        if (in.accel_ok) out_.used |= kSrcAccel;
    }

    // --- correct --------------------------------------------------------
    // GPS first: it is the referee for the wheels.
    float gps_miss = 0.0f;                 // a rejected fix's innovation
    if (in.gps_ok && in.gps_new) {
        const float h = in.hdop < 1.0f ? 1.0f : in.hdop;
        const bool ok = correct(in.gps_mph, cfg.r_gps_mph * h, cfg.gate_sigma);
        if (!ok) gps_miss = in.gps_mph - v_;
        track(kSrcGps, ok, true, now, cfg);
        if (ok && in.hdop <= cfg.referee_hdop) {
            ref_mph_ = in.gps_mph;
            ref_dv_ = 0.0f;
            ref_b_ = b_;
            ref_t_ = now;
            have_ref_ = true;
        }
    }
    const bool refereed = have_ref_ && now - ref_t_ <= cfg.referee_ms;
    // Carried down with the IMU, never up. A wheel lies high under power
    // (spin) and low under braking (lock). Under braking a stale referee
    // sits above the truth and threw out good wheels; carried down, it does
    // not. Under power a stale referee sits below the truth, which is what
    // catches a spinning rear: carried up, it let a spin of under a quarter
    // through and the filter followed it away from GPS.
    float ref_now = ref_mph_ + (ref_dv_ < 0.0f ? ref_dv_ : 0.0f);
    if (ref_now < 0.0f) ref_now = 0.0f;
    const auto plausible = [&](float w) {
        if (!refereed) return true;
        const float allow = ref_now * 0.25f > cfg.wheel_gps_mph ? ref_now * 0.25f
                                                                 : cfg.wheel_gps_mph;
        return std::fabs(w - ref_now) <= allow;
    };
    bool use_front = in.front_ok && plausible(in.front_mph);
    bool use_rear = in.rear_ok && plausible(in.rear_mph);
    if (use_front && use_rear && std::fabs(in.front_mph - in.rear_mph) > cfg.wheel_split_mph) {
        // Nearer the referee if there is one, else nearer the filter.
        const float ref = refereed ? ref_now : v_;
        if (std::fabs(in.front_mph - ref) <= std::fabs(in.rear_mph - ref)) use_rear = false;
        else use_front = false;
    }
    if (in.front_ok) {
        const bool ok = use_front && correct(in.front_mph, cfg.r_wheel_mph, cfg.gate_sigma);
        track(kSrcFront, ok, true, now, cfg);
    }
    if (in.rear_ok) {
        const bool ok = use_rear && correct(in.rear_mph, cfg.r_wheel_mph, cfg.gate_sigma);
        track(kSrcRear, ok, true, now, cfg);
    }
    if (out_.used & (kSrcGps | kSrcFront | kSrcRear)) last_fix_t_ = now;

    // GPS turned away with no wheel accepted: nothing else is checking the
    // accelerometer, so the filter cannot claim to be surer than GPS is far
    // off. Widen it until that fix would just have passed, and the next one
    // is believed. With 1 Hz fixes, a tilted IMU coasted the filter from 14
    // to 70 mph between two (s156) and every fix after was gated out.
    if (gps_miss != 0.0f && !(out_.used & (kSrcFront | kSrcRear))) {
        const float need = gps_miss * gps_miss / (cfg.gate_sigma * cfg.gate_sigma);
        if (p_[0][0] < need) p_[0][0] = need;
    }

    // Everything offered was rejected for a while: the filter is the one
    // that is wrong. Restart on GPS if it is there, else the faster wheel.
    const uint8_t offered = static_cast<uint8_t>((in.gps_ok ? kSrcGps : 0) |
                                                 (in.front_ok ? kSrcFront : 0) |
                                                 (in.rear_ok ? kSrcRear : 0));
    // GPS suspect while it says moving fast, with a good fix, and every wheel offered reads
    // nothing: sensors reading 0 (unfitted, unplugged) that the filter has
    // grown sure of. They are never suspect, being agreed with, so the rule
    // above never fires, and without this the speedo read 0 at 50 mph
    // (s157). A wheel reads 0 under a moving bike for a second at most (a
    // lock); GPS has been out for `suspect_ms`, so this is not a skid.
    const bool wheels_stopped = (in.front_ok || in.rear_ok) &&
        (!in.front_ok || in.front_mph < cfg.stopped_wheel_mph) &&
        (!in.rear_ok || in.rear_mph < cfg.stopped_wheel_mph);
    const bool gps_outvoted = in.gps_ok && (out_.suspect & kSrcGps) &&
        wheels_stopped && in.gps_mph > cfg.outvote_gps_mph &&
        in.hdop <= cfg.referee_hdop;
    if (gps_outvoted || (offered && (out_.suspect & offered) == offered)) {
        start(restart_mph(in), 4.0f);
        for (bool& r : rejecting_) r = false;
        out_.suspect = 0;
        last_fix_t_ = now;
        ++out_.resets;
    }

    if (v_ < 0.0f) v_ = 0.0f;              // a CRF250F does not reverse
    out_.mph = v_;
    out_.sigma_mph = std::sqrt(p_[0][0] > 0.0f ? p_[0][0] : 0.0f);
    out_.bias_g = b_;
    out_.valid = now - last_fix_t_ <= cfg.coast_ms;
    return out_;
}

void WheelCheck::judge(One& w, bool offered, float wheel_mph, uint8_t bit,
                       const SpeedOutput& out, uint32_t now, const WheelCheckConfig& cfg) {
    const bool moving = offered && out.valid && out.mph >= cfg.moving_mph;
    if (!moving) {
        w.zeroing = false;         // a stop ends the run; parked proves nothing
        return;
    }
    if ((out.rejected & bit) && wheel_mph < cfg.zero_mph) {
        if (!w.zeroing) {
            w.zeroing = true;
            w.zero_since = now;
        }
        if (now - w.zero_since >= cfg.dead_ms) w.verdict = Wheel::Dead;
        return;
    }
    w.zeroing = false;
    if ((out.used & bit) && wheel_mph >= cfg.zero_mph) w.verdict = Wheel::Ok;
}

void WheelCheck::update(const SpeedInput& in, const SpeedOutput& out,
                        const WheelCheckConfig& cfg) {
    judge(f_, in.front_ok, in.front_mph, kSrcFront, out, in.t_ms, cfg);
    judge(r_, in.rear_ok, in.rear_mph, kSrcRear, out, in.t_ms, cfg);
}

float shown_speed_mph(float front_mph, bool front_ok, float rear_mph, bool rear_ok,
                      float gps_mph, bool gps_ok,
                      float fused_mph, bool fused_valid, uint8_t fused_rejected) {
    // The verdict is a pass old (`logic` publishes it at 50 Hz), so a wheel
    // that has just locked was still accepted then, and read 0 for up to
    // 20 ms. So a wheel this far from the fused speed is not believed either,
    // whatever the last pass said: the same allowance the filter's GPS
    // referee gives a wheel, 4 mph or a quarter.
    const auto believed = [&](float w, bool ok, uint8_t bit) {
        if (!ok) return false;
        if (!fused_valid) return true;
        if (fused_rejected & bit) return false;
        const float allow = fused_mph * 0.25f > 4.0f ? fused_mph * 0.25f : 4.0f;
        return std::fabs(w - fused_mph) <= allow;
    };
    if (believed(front_mph, front_ok, kSrcFront)) return front_mph;
    if (fused_valid) return fused_mph;
    // No fused speed past here, so nothing to judge the rear by.
    if (rear_ok) return rear_mph;
    if (gps_ok) return gps_mph;
    return 0.0f;
}

}  // namespace core::fusion
