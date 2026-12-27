#include "sun.h"
#include <algorithm>
#include <cmath>

namespace dash {
using namespace tune;

float sun_height_deg(double lat, double lon, int64_t utc_s) {
    // The Astronomical Almanac's low precision formulas
    constexpr double RAD = 0.017453292519943295;
    const double d = double(utc_s - 946'728'000) / 86400;              // days since 2000-01-01 12:00
    const double g = std::fmod(357.529 + 0.98560028 * d, 360) * RAD;
    const double l = (std::fmod(280.459 + 0.98564736 * d, 360) + 1.915 * std::sin(g) + 0.020 * std::sin(2 * g)) * RAD;
    const double e = (23.439 - 0.00000036 * d) * RAD;
    const double right = std::atan2(std::cos(e) * std::sin(l), std::cos(l)), decl = std::asin(std::sin(e) * std::sin(l));
    const double turn = std::fmod(280.46061837 + 360.98564736629 * d, 360) + lon;
    const double hour = turn * RAD - right;
    return float(std::asin(std::sin(lat * RAD) * std::sin(decl) + std::cos(lat * RAD) * std::cos(decl) * std::cos(hour)) / RAD);
}

void Night::step(const RideInput& in) {
    if (in.gps_new && good_fix(in)) lat_ = in.gps.lat_deg, lon_ = in.gps.lon_deg, placed_ = true;
    if (!in.set.night_dim) {
        pct_ = 100;                                // off works at once
        last_us_ = in.now_us;
    } else if (in.now_us - last_us_ >= 1'000'000) {
        const float dt = std::min(float(in.now_us - last_us_) * 1e-6f, 2.f);
        last_us_ = in.now_us;
        float want = 100;                          // unknown place or time = day
        if (placed_ && in.clock.valid) {
            const float h = sun_height_deg(lat_, lon_, (in.now_us + in.clock.utc_offset_us) / 1'000'000);
            const float day = std::clamp((h - SUN_NIGHT_DEG) / (SUN_DAY_DEG - SUN_NIGHT_DEG), 0.f, 1.f);
            want = float(in.set.night_pct) + (100 - float(in.set.night_pct)) * day;
        }
        pct_ += std::clamp(want - pct_, -NIGHT_FADE_PCT_S * dt, NIGHT_FADE_PCT_S * dt);
    }
    g_dim_pct.store(int32_t(std::lround(pct_)), std::memory_order_relaxed);
}
}  // namespace dash
