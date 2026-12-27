#include "lap_timer.h"
#include <cmath>
#include "lap_limits.h"

namespace dash::lap {
Crossing cross(const Line& l, float reach_m, const Fix& a, const Fix& b) {
    const float h = l.heading_deg * RAD_PER_DEG, s = std::sin(h), c = std::cos(h);
    const auto ahead = [&](Local p) { return (p.x_m - l.x_m) * s + (p.y_m - l.y_m) * c; };
    const auto right = [&](Local p) { return (p.x_m - l.x_m) * c - (p.y_m - l.y_m) * s; };
    const float a0 = ahead(a.p), a1 = ahead(b.p);
    if (!(a0 < 0 && a1 >= 0)) return {};
    const float f = -a0 / (a1 - a0);                      // part of the way
    if (std::fabs(right(a.p) + f * (right(b.p) - right(a.p))) > reach_m) return {};
    // Way to time: with v² growing evenly along the way, t = way / mean speed
    const float v = std::sqrt(a.mps * a.mps + (b.mps * b.mps - a.mps * a.mps) * f);
    const float part = a.mps + v > 0.1f ? f * (a.mps + b.mps) / (a.mps + v) : f;
    return {a.t_us + int64_t(part * float(b.t_us - a.t_us)), v, {a.p.x_m + f * (b.p.x_m - a.p.x_m), a.p.y_m + f * (b.p.y_m - a.p.y_m)}};
}

Fix LapTimer::local(const GpsState& g) const {
    return {g.fix_us, geo_local(lat_, lon_, g.lat_deg, g.lon_deg), g.speed_mph * MPS_PER_MPH};
}
void LapTimer::set_line(double lat, double lon, float heading_deg, const GpsState& at) {
    has_line_ = true;
    lat_ = lat, lon_ = lon;
    line_ = {0, 0, heading_deg};
    start_us_ = 0;
    last_ = timed(at) ? local(at) : Fix{};
    before_ = {};
}
bool LapTimer::arm() {
    const bool was = start_us_ != 0;
    start_us_ = 0;
    return was;
}
Result LapTimer::fix(const GpsState& g, const Rules& r) {
    before_ = {};
    if (!has_line_ || !timed(g)) return {};
    const Fix now = local(g);
    const Fix before = last_;
    if (before.t_us && now.t_us <= before.t_us && now.t_us > before.t_us - CLOCK_JUMP_US) return {};
    last_ = now;
    const bool jump = now.t_us < before.t_us;
    if (start_us_ && (jump || now.t_us - start_us_ > MAX_LAP_US)) {
        start_us_ = 0;
        return {Result::Stop, now.t_us, 0, {}};
    }
    if (!before.t_us || jump) return {};
    before_ = before;
    if (now.t_us - before.t_us > MAX_GAP_US) {
        // Nobody saw when the line was crossed. The lap must not go on as if it had not been
        const float way = std::hypot(now.p.x_m - before.p.x_m, now.p.y_m - before.p.y_m);
        if (!start_us_ || !cross(line_, r.half_m + way, before, now).t_us) return {};
        start_us_ = 0;
        return {Result::Stop, now.t_us, 0, {}};
    }
    left_ |= geo_distance_m(now.p) > LEAVE_M;
    const Crossing c = cross(line_, r.half_m, before, now);
    if (!c.t_us || c.mps < r.arm_mps || (start_us_ && (!left_ || c.t_us - start_us_ < r.min_us))) return {};
    const int64_t start = start_us_;
    start_us_ = c.t_us;
    left_ = false;
    if (!start) return {Result::Start, c.t_us, 0, c.p};
    return {Result::Finish, c.t_us, int32_t((c.t_us - start + 500) / 1000), c.p};
}
}  // namespace dash::lap
