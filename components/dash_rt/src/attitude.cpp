#include "attitude.h"
#include <cmath>

namespace dash {
static constexpr float RAD = 0.017453293f;
static constexpr int WARM_UP = 100;                 // 50 ms of samples give the first position
static constexpr float CORRECT_S = 2.0f;            // time constant of the accelerometer's correction
static constexpr float BIAS_GAIN = 0.02f;           // 1/s^2: gyro drift found while riding
static constexpr float KIN_S = 0.2f;                // filter of speed change, turn rate and gravity
static constexpr float AIR_G = 0.35f;               // less than this is flying
static constexpr int64_t AIR_MIN_US = 100'000, LANDING_US = 200'000;

static Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static Vec3 operator*(Vec3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
static float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static float norm(Vec3 a) { return std::sqrt(dot(a, a)); }
static float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

void Attitude::configure(int32_t lean, int32_t pitch) {
    if (lean == lean_zero_ && pitch == pitch_zero_) return;
    lean_zero_ = lean;
    pitch_zero_ = pitch;
    cl_ = std::cos(float(lean) * 0.01f * RAD);
    sl_ = std::sin(float(lean) * 0.01f * RAD);
    cp_ = std::cos(float(pitch) * 0.01f * RAD);
    sp_ = std::sin(float(pitch) * 0.01f * RAD);
    warm_ = 0;                                       // find "up" again in the new axes
}
Vec3 Attitude::to_bike(Vec3 v) const {
    const float y = v.y * cl_ - v.z * sl_, z = v.y * sl_ + v.z * cl_;
    return {v.x * cp_ - z * sp_, y, v.x * sp_ + z * cp_};
}
bool Attitude::level(int32_t& lean, int32_t& pitch) const {
    if (still_s_ < 1.0f || !s_.valid) return false;
    lean = int32_t(std::lround(std::atan2(mount_.y, mount_.z) / RAD * 100));
    pitch = int32_t(std::lround(std::atan2(mount_.x, std::hypot(mount_.y, mount_.z)) / RAD * 100));
    return true;
}
void Attitude::lost(int64_t t) {
    warm_ = 0;
    last_ = light_since_ = landed_ = 0;
    still_s_ = 0;
    s_.valid = s_.airborne = false;
    s_.sample_us = t;
}
void Attitude::reset_peaks() {
    s_.max_lean_left_deg = s_.max_lean_right_deg = s_.max_fwd_g = s_.max_brake_g = s_.max_lat_g = 0;
    s_.best_airtime_ms = 0;
}

void Attitude::jump(int64_t t, float force) {
    if (force < AIR_G) {
        if (!light_since_) light_since_ = t;
        if (t - light_since_ >= AIR_MIN_US) {
            s_.airborne = true;
            s_.airtime_ms = uint32_t((t - light_since_) / 1000);
        }
        return;
    }
    if (s_.airborne) {
        if (force < 0.8f) {                          // touching, not landed yet
            s_.airtime_ms = uint32_t((t - light_since_) / 1000);
            return;
        }
        s_.airborne = false;
        landed_ = t;
        s_.landing_g = 0;
        if (s_.airtime_ms > s_.best_airtime_ms) s_.best_airtime_ms = s_.airtime_ms;
    }
    light_since_ = 0;
    if (landed_ && t - landed_ > LANDING_US) landed_ = 0;
    if (landed_ && force > s_.landing_g) s_.landing_g = force;
}

const AttitudeState& Attitude::sample(const ImuRaw& r, int64_t t, float speed, bool speed_ok) {
    if (last_ && t - last_ > 500'000) lost(t);       // too long to bridge with the gyro
    const float dt = last_ ? clampf(float(t - last_) * 1e-6f, 1e-5f, 0.5f) : 0.0005f;
    last_ = t;
    // Chip: forward = +z, left = +x, up = +y
    const Vec3 mount{float(r.acc[2]) / 2048, float(r.acc[0]) / 2048, float(r.acc[1]) / 2048};
    const Vec3 f = to_bike(mount);
    const Vec3 raw_w = to_bike(Vec3{float(r.gyro[2]), float(r.gyro[0]), float(r.gyro[1])} * (RAD / 16.4f));

    if (warm_ < WARM_UP) {                           // plain average, then start from it
        if (!warm_) fast_ = mount_ = {0, 0, 0};
        warm_++;
        fast_ = fast_ + (f - fast_) * (1.0f / float(warm_));
        mount_ = mount_ + (mount - mount_) * (1.0f / float(warm_));
        slow_ = fast_;
        if (warm_ == WARM_UP) {
            const float n = norm(fast_);
            up_ = n > 0.5f ? fast_ * (1 / n) : Vec3{0, 0, 1};
            late_ = up_;
            s_.valid = true;
        }
        s_.sample_us = t;
        return s_;
    }
    fast_ = fast_ + (f - fast_) * (dt / (0.015f + dt));
    slow_ = slow_ + (f - slow_) * (dt / (KIN_S + dt));   // same delay as the speed terms it is compared with
    mount_ = mount_ + (mount - mount_) * (dt / (0.5f + dt));

    // Gyro drift: exact at standstill
    const Vec3 w = raw_w - bias_;
    const float rate = norm(w);
    gyro_dev_ += (rate - gyro_dev_) * (dt / (0.2f + dt));
    const bool still = (!speed_ok || speed < 0.2f) && gyro_dev_ < 3 * RAD && std::fabs(norm(slow_) - 1) < 0.06f;
    still_s_ = still ? still_s_ + dt : 0;
    if (still_s_ > 0.5f && speed_ok) bias_ = bias_ + w * (dt / 1.0f);

    // Turn "up" with the bike
    up_ = up_ - cross(w, up_) * dt;

    // What speed explains: v' forward, v x yaw rate to the left, -v x pitch rate upwards
    const float k = dt / (KIN_S + dt);
    if (speed_ok && v_ok_) {
        const float d = (speed - v_) * k;            // v_ follows the speed; its slope is v'
        v_ += d;
        dv_ = d / dt;
    } else {
        v_ = speed;
        dv_ = 0;
    }
    v_ok_ = speed_ok;
    turn_ += (w.z - turn_) * k;
    tip_ += (w.y - tip_) * k;
    late_ = late_ + (up_ - late_) * k;               // else every quick roll would look like an error

    float trust = 1;
    Vec3 g = slow_;
    if (speed_ok) g = g - Vec3{dv_, speed * turn_, -speed * tip_} * (1 / G);
    else trust = std::fabs(turn_) < 3 * RAD ? 0.3f : 0;
    const float n = norm(g);
    trust *= clampf(1 - std::fabs(n - 1) / 0.25f, 0, 1);    // bumps, jumps: gravity cannot be seen
    if (s_.airborne || light_since_) trust = 0;
    if (trust > 0) {
        const Vec3 err = cross(g * (1 / n), late_);         // axis and size of the error
        up_ = up_ - cross(err, up_) * (trust * dt / CORRECT_S);
        bias_ = bias_ - err * (trust * BIAS_GAIN * dt);
        const float lim = 5 * RAD;
        bias_ = {clampf(bias_.x, -lim, lim), clampf(bias_.y, -lim, lim), clampf(bias_.z, -lim, lim)};
    }
    up_ = up_ * (1 / norm(up_));

    s_.sample_us = t;
    s_.lean_deg = std::asin(clampf(up_.y, -1, 1)) / RAD;
    s_.pitch_deg = std::asin(clampf(up_.x, -1, 1)) / RAD;
    s_.yaw_dps = dot(w, up_) / RAD;
    s_.fwd_g = fast_.x;
    s_.lat_g = fast_.y;
    s_.vert_g = fast_.z;
    jump(t, norm(fast_));

    if (speed_ok && speed > 2) {
        s_.max_lean_right_deg = std::fmax(s_.max_lean_right_deg, s_.lean_deg);
        s_.max_lean_left_deg = std::fmax(s_.max_lean_left_deg, -s_.lean_deg);
        s_.max_fwd_g = std::fmax(s_.max_fwd_g, slow_.x);
        s_.max_brake_g = std::fmax(s_.max_brake_g, -slow_.x);
        s_.max_lat_g = std::fmax(s_.max_lat_g, std::fabs(slow_.y));
    }
    return s_;
}
}  // namespace dash
