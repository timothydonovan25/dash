#include "speed.h"
#include <cmath>

namespace dash {
static constexpr float MPH = 2.236936f;             // per m/s
static constexpr float V_MAX = 58.0f;               // 130 mph: a shorter interval is contact bounce
static constexpr float V_STOP = 0.4f;               // 0.9 mph: a wheel that may only be this fast has stopped
static constexpr float BRAKE_MAX = 15.0f;           // m/s^2: no bike stops faster than 1.5 g
static constexpr float Q = 0.5f;                    // (m/s)^2 per s: error of the acceleration
static constexpr float Q_BLIND = 20.0f;             // the same without an IMU
static constexpr float DEAD_AFTER_S = 3.0f;         // a skid is shorter
static constexpr int64_t LANDED_MAX_US = 2'000'000; // after a wheelie the front wheel agrees again within this time
static constexpr float GPS_PROOF = 3.0f;            // m/s: a poor fix wanders slower than this while the bike stands

static float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

float Speed::W::limit(int64_t now) const {
    if (!total) return 0;
    return now <= last() ? V_MAX : pitch_m * 1e6f / float(now - last());   // an edge may be newer than `now`
}
bool Speed::W::silent(int64_t now, float v) const {
    return !total || float(now - last()) * 1e-6f * (v > V_STOP ? v : V_STOP) > 1.5f * pitch_m;
}
float Speed::W::speed(int64_t now) const {
    if (n < 2) return 0;
    // Average over a turn, which hides unevenly glued magnets, but over at most 60 ms
    uint32_t k = 1;
    const uint32_t most = n - 1 < uint32_t(per_turn) ? n - 1 : uint32_t(per_turn);
    while (k < most && last() - t[(total - 2 - k) % EDGES] <= 60'000) k++;
    const float period = float(last() - t[(total - 1 - k) % EDGES]) / float(k);
    float v = pitch_m * 1e6f / period;
    if (float(now - last()) > 1.25f * period) v = std::fmin(v, limit(now));
    return v < V_STOP ? 0 : v;
}

void Speed::configure(const Settings& s) {
    w_[0].per_turn = s.front_magnets < EDGES - 1 ? s.front_magnets : EDGES - 1;
    w_[1].per_turn = s.rear_magnets < EDGES - 1 ? s.rear_magnets : EDGES - 1;
    w_[0].pitch_m = float(s.front_circ_mm) * 1e-3f / float(s.front_magnets);
    w_[1].pitch_m = float(s.rear_circ_mm) * 1e-3f / float(s.rear_magnets);
}

// Both wheels turn at clearly different speeds: is this the one that slips?
bool Speed::suspect(bool rear, int64_t now) const {
    if (!w_[0].alive || !w_[1].alive) return false;
    const float f = w_[0].speed(now), r = w_[1].speed(now);
    if (f == 0 || r == 0 || std::fabs(f - r) < 0.4f + 0.05f * std::fmax(f, r)) return false;
    const bool wheelie = lifted_ != 0;                          // the front turns freely
    const bool braking = m_.valid && m_.accel_mps2 < -1.5f;     // the slower wheel is locking
    const bool front = wheelie || (braking && f < r);
    return front != rear;                                       // otherwise the rear: wheelspin or engine braking
}
void Speed::correct(float innovation, float r) {
    const float k = p_ / (p_ + r);
    v_ = std::fmax(0.0f, v_ + k * innovation);
    p_ *= 1 - k;
}

void Speed::edge(bool rear, int64_t t) {
    W& w = w_[rear];
    const int64_t before = w.last();
    const float dt = float(t - before) * 1e-6f;
    if (before && dt * V_MAX < w.pitch_m) return;               // bounce
    if (!before || dt * V_STOP > w.pitch_m) w.n = 0;            // first edge after a stop: no speed yet
    w.t[w.total % EDGES] = t;
    w.total++;
    if (w.n < EDGES) w.n++;
    s_.input_us = t;
    if (!w.alive && ++w.revive >= 4) { w.alive = true; w.quiet_s = 0; }
    if (w.n < 2 || !w.alive) return;

    // The interval gives the speed in its middle; acceleration brings it to now
    const float z = std::fmax(0.0f, w.pitch_m / dt + (m_.valid ? m_.accel_mps2 * std::fmin(dt, 0.3f) / 2 : 0));
    const float e = z - v_;
    if (std::fabs(e) > 1.0f + 0.25f * v_ && ++w.outliers < 2) return;   // one lost or extra magnet edge
    if (std::fabs(e) <= 1.0f + 0.25f * v_) w.outliers = 0;
    const float sd = 0.1f + 0.01f * z;
    correct(e, sd * sd * (suspect(rear, t) ? 400.0f : 1.0f));
}

float Speed::past_v(int64_t t) const {
    const int64_t n = t / HIST_US;
    if (t <= 0 || n >= hist_n_ || n < hist_n_ - HIST + 1) return v_;
    return hist_[n % HIST];
}
void Speed::gps(const GpsState& g) {
    gps_ = g;
    if (!g.fix) { gps_moving_ = 0; return; }
    const float z = g.speed_mph / MPH;
    const int64_t t = g.fix_us ? g.fix_us : g.rx_us;
    const bool both_silent = w_[0].silent(t, v_) && w_[1].silent(t, v_);
    if (both_silent && z > GPS_PROOF) {
        if (!gps_moving_++) gps_moving_since_ = t;
        if (gps_moving_ >= 3 && t - gps_moving_since_ >= 900'000) {
            w_[0].alive = w_[1].alive = false;
            w_[0].revive = w_[1].revive = 0;
        }
    } else {
        gps_moving_ = 0;
    }
    if (both_silent && (w_[0].alive || w_[1].alive)) return;     // standstill: do not let noise move the bike
    const float sd = (0.3f + 0.02f * z) * clampf(g.hdop, 1, 10);
    correct(z - past_v(t), sd * sd);
    s_.input_us = g.rx_us;
}

const SpeedState& Speed::step(int64_t now, const Motion& m) {
    const float dt = now_ ? clampf(float(now - now_) * 1e-6f, 0, 0.1f) : 0;
    now_ = now;
    m_ = m;
    const bool gps_ok = gps_fresh(gps_, now);
    const bool f_silent = !w_[0].alive || w_[0].silent(now, v_), r_silent = !w_[1].alive || w_[1].silent(now, v_);
    const bool by_gps = !w_[0].alive && !w_[1].alive && gps_ok;

    if (m.valid) v_ += m.accel_mps2 * dt;
    v_ = clampf(v_, 0, V_MAX);
    p_ = std::fmin(p_ + (m.valid ? Q : Q_BLIND) * dt, 9.0f);
    if (f_silent && r_silent) {
        if (by_gps) {
            if (gps_.speed_mph < 1.5f) v_ = 0;
        } else {
            float most = 0;
            for (const W& w : w_) if (w.alive) most = std::fmax(most, w.limit(now));
            if (most < V_STOP) most = 0;
            if (v_ > most) v_ = std::fmax(most, v_ - (BRAKE_MAX + (m.valid ? std::fabs(m.accel_mps2) : 0)) * dt);
            if (v_ == 0) p_ = 0.25f;
        }
    }
    dist_mm_ += double(v_ * dt * 1000);
    for (const int64_t n = now / HIST_US; hist_n_ <= n; hist_n_++) {
        if (n - hist_n_ > HIST) hist_n_ = n - HIST;
        hist_[hist_n_ % HIST] = v_;
    }

    // A wheel that stays silent while the bike moves is dead. In a wheelie the front may stand still.
    const bool wheelie = m.valid && m.pitch_deg > 12;
    for (int i = 0; i < 2; i++) {
        W& w = w_[i];
        if (!w.alive) continue;
        if (!w.silent(now, v_)) w.quiet_s = 0;
        else if (v_ > 3 && !(i == 0 && wheelie)) w.quiet_s += dt;
        if (w.quiet_s > DEAD_AFTER_S) { w.alive = false; w.revive = 0; }
    }

    s_.t_us = now;
    const float f = w_[0].speed(now), r = w_[1].speed(now);
    s_.front = {f * MPH, w_[0].last(), w_[0].total, w_[0].alive};
    s_.rear = {r * MPH, w_[1].last(), w_[1].total, w_[1].alive};
    s_.fused_mph = v_ * MPH;
    s_.fused_sigma_mph = std::sqrt(p_) * MPH;
    s_.fused_valid = w_[0].alive || w_[1].alive || gps_ok;
    s_.distance_mm = uint64_t(dist_mm_);

    // A front wheel that lands is slower than the road until it has spun up
    if (wheelie) lifted_ = now;
    else if (lifted_ && (now - lifted_ > LANDED_MAX_US || (f > 0 && std::fabs(f - r) < 0.4f + 0.05f * std::fmax(f, r)))) lifted_ = 0;

    const float off = std::fabs(f - v_);
    if (off > 0.7f + 0.08f * v_) { show_front_ = false; agree_since_ = 0; }
    else if (!show_front_ && off < 0.4f + 0.04f * v_) {
        if (!agree_since_) agree_since_ = now;
        if (now - agree_since_ > 500'000) show_front_ = true;
    } else agree_since_ = 0;
    if (w_[0].alive && (show_front_ || !s_.fused_valid)) { s_.shown_source = SpeedSource::Front; s_.shown_mph = s_.front.mph; }
    else if (s_.fused_valid) { s_.shown_source = by_gps ? SpeedSource::Gps : SpeedSource::Fused; s_.shown_mph = s_.fused_mph; }
    else { s_.shown_source = SpeedSource::None; s_.shown_mph = 0; }

    const bool slip = s_.fused_valid && v_ > 1.5f;
    s_.front_slip_pct = slip && w_[0].alive ? (f - v_) / v_ * 100 : 0;
    s_.rear_slip_pct = slip && w_[1].alive ? (r - v_) / v_ * 100 : 0;
    return s_;
}
}  // namespace dash
