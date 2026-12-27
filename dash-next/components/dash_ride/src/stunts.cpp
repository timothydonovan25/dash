#include "stunts.h"
#include <algorithm>
#include <cmath>
#include "dash/geo.h"

namespace dash {
using namespace tune;

void Stunts::drop() {
    if (s_.live.kind != StuntKind::None) changed_ = true;
    s_.live = {};
    mode_ = Riding;
}
void Stunts::follow_road(float pitch, float dt, int64_t t, float mph) {
    float tau = std::fabs(tilt_) < STUNT_END_DEG || mph < STUNT_MIN_MPH ? SLOPE_S : SLOPE_OFF_S;
    if (landed_ && t - landed_ < LANDED_US) tau = SLOPE_LANDED_S;
    slope_ += (pitch - slope_) * dt / (tau + dt);
    tilt_ = pitch - slope_;
}
void Stunts::lift(const RideInput& in, StuntKind k) {
    mode_ = Lifting;
    s_.live = {};
    s_.live.kind = k;
    s_.live.chain_x10 = 10;
    start_ = high_ = still_since_ = in.attitude.sample_us;
    low_ = 0;
    if (chain_x10_ && start_ - last_end_ <= CHAIN_US) s_.live.chain_x10 = uint8_t(std::min(chain_x10_ + CHAIN_STEP_X10, CHAIN_MAX_X10));
    start_mm_ = in.speed.distance_mm;
    start_mph_ = in.speed.fused_mph;
    raw_points_ = 0;
    calm_ = still_deg_ = in.attitude.pitch_deg;
}
void Stunts::finish(const RideInput& in, StuntGrade g, int64_t end) {
    Stunt r = s_.live;
    r.ms = int32_t((end - start_) / 1000);
    const bool looped = g == StuntGrade::LoopOut;
    drop();
    if (!looped && end - start_ < STUNT_MIN_US) return;
    r.grade = g;
    const float k = looped ? 0 : g == StuntGrade::Smooth ? LAND_SMOOTH : g == StuntGrade::Hard ? LAND_HARD : 1;
    r.points = int32_t(std::lround(raw_points_ * k * float(r.chain_x10) / 10));
    s_.last = r;
    s_.last_us = in.now_us;
    changed_ = true;
    if (looped) {
        chain_x10_ = 0;
        mode_ = Looped;
        return;
    }
    chain_x10_ = r.chain_x10;
    last_end_ = end;
    s_.score += r.points;
    s_.count++;
    Stunt& best = r.kind == StuntKind::Wheelie ? s_.best_wheelie : s_.best_stoppie;
    if (r.points > best.points) best = r;
}

void Stunts::step(const RideInput& in) {
    const AttitudeState& a = in.attitude;
    const SpeedState& v = in.speed;
    const int64_t t = a.sample_us;
    const float mph = v.fused_valid ? v.fused_mph : 0;
    if (!a.valid || (last_ && t - last_ > SAMPLE_GAP_US)) {
        drop();
        known_ = false;
        tilt_ = 0;
        last_ = a.valid ? t : 0;
    } else if (a.airborne) {
        drop();                                           // the slope waits for the ground
        landed_ = last_ = t;
        tilt_ = 0;
    } else if (t > last_) {
        const float dt = last_ ? float(t - last_) * 1e-6f : 0;
        last_ = t;
        if (!known_) slope_ = a.pitch_deg, brake_g_ = 0;
        known_ = true;
        brake_g_ += (std::sin(a.pitch_deg * RAD_PER_DEG) - a.fwd_g - brake_g_) * dt / (0.1f + dt);
        tilt_ = a.pitch_deg - slope_;

        if (mode_ == Looped && (std::fabs(tilt_) < STUNT_END_DEG || mph < STUNT_MIN_MPH)) mode_ = Riding;
        const bool on_ground_long = !landed_ || t - landed_ >= LANDED_US;
        if (mode_ == Riding) {
            const bool up = tilt_ >= STUNT_START_DEG, over = tilt_ <= -STUNT_START_DEG && brake_g_ >= STOPPIE_MIN_G;
            if ((up || over) && mph >= STUNT_MIN_MPH && on_ground_long) lift(in, up ? StuntKind::Wheelie : StuntKind::Stoppie);
            else follow_road(a.pitch_deg, dt, t, mph);
        }
        const float angle = s_.live.kind == StuntKind::Stoppie ? -tilt_ : tilt_;
        if (mode_ == Lifting) {
            if (angle < STUNT_START_DEG) drop();
            else if (t - start_ >= STUNT_HOLD_US) { mode_ = Trick; changed_ = true; }
        }
        if (mode_ == Lifting || mode_ == Trick) {
            Stunt& l = s_.live;
            const float up = std::max(angle, 0.f);
            const float sweet = up >= STUNT_SWEET_FROM && up <= STUNT_SWEET_TO ? STUNT_SWEET : 1;
            raw_points_ += up / STUNT_POINT_DEG * (1 + mph / STUNT_POINT_MPH) * sweet * STUNT_POINTS * dt;
            l.points = int32_t(raw_points_ * float(l.chain_x10) / 10);
            l.ms = int32_t((t - start_) / 1000);
            l.max_deg = std::max(l.max_deg, angle);
            if (angle >= LAND_FROM_DEG) high_ = t;
            if (angle >= STUNT_END_DEG) low_ = 0;
            else if (!low_) low_ = t;
            if (!low_) l.distance_ft = float(v.distance_mm - start_mm_) * 1e-3f / M_PER_FT;
            calm_ += (a.pitch_deg - calm_) * dt / (ROAD_CALM_S + dt);
            if (std::fabs(calm_ - still_deg_) > ROAD_STILL_DEG) still_deg_ = calm_, still_since_ = t;
            const bool driven = l.kind == StuntKind::Wheelie && v.front.alive && mph > start_mph_ + ROAD_FASTER_MPH && v.front.mph > mph - 1;
            if (angle > STUNT_LOOP_DEG) finish(in, StuntGrade::LoopOut, t);
            else if (driven || t - still_since_ > ROAD_STILL_US) {
                drop();
                slope_ = a.pitch_deg;
                tilt_ = 0;
            } else if (low_ && t - low_ >= STUNT_END_US) {
                const float dps = (LAND_FROM_DEG - STUNT_END_DEG) / (float(low_ - high_) * 1e-6f);
                finish(in, dps <= LAND_SMOOTH_DPS ? StuntGrade::Smooth : dps >= LAND_HARD_DPS ? StuntGrade::Hard : StuntGrade::Normal, low_);
            }
        }
        if (mode_ == Trick) s_.angle_deg = std::max(angle, 0.f);
        else s_.angle_deg = 0;
    }
    if (mode_ != Trick && !changed_) return;
    if (!changed_ && in.now_us - published_ < 100'000) return;
    StuntState out = s_;
    if (mode_ == Lifting) out.live = {};                  // not a trick yet
    g_stunt.publish(out);
    published_ = in.now_us;
    changed_ = false;
}
}  // namespace dash
