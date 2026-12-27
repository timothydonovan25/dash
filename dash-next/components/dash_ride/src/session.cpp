#include "session.h"
#include <algorithm>

namespace dash {
using namespace tune;

void Session::step(const RideInput& in) {
    const SpeedState& v = in.speed;
    const bool rolling = v.fused_valid && v.fused_mph >= ROLLING_MPH;
    if (v.t_us > last_us_) {
        if (last_us_ && rolling) riding_us_ += v.t_us - last_us_;
        last_us_ = v.t_us;
        if (v.shown_source != SpeedSource::None) s_.top_mph = std::max(s_.top_mph, v.shown_mph);
    }
    if (in.attitude.airborne && !airborne_) s_.jumps++;
    airborne_ = in.attitude.airborne;

    if (in.gps_new && good_fix(in)) {
        const GpsState& g = in.gps;
        s_.alt_min_ft = s_.alt_known ? std::min(s_.alt_min_ft, g.alt_ft) : g.alt_ft;
        s_.alt_max_ft = s_.alt_known ? std::max(s_.alt_max_ft, g.alt_ft) : g.alt_ft;
        s_.alt_ft = g.alt_ft;
        s_.alt_known = true;
        if (!traced_) g_trip_trace.restart(g.lat_deg, g.lon_deg);
        // At rest a fix wanders, and the map would show it
        if (!traced_ || rolling || (!v.fused_valid && g.speed_mph >= ROLLING_MPH)) g_trip_trace.add(g.lat_deg, g.lon_deg);
        traced_ = true;
    }
    if (in.now_us - published_ < 500'000) return;
    published_ = in.now_us;
    s_.distance_mi = float(double(v.distance_mm) / 1'609'344);
    s_.riding_s = uint32_t(riding_us_ / 1'000'000);
    s_.avg_mph = riding_us_ > 1'000'000 ? s_.distance_mi * 3.6e9f / float(riding_us_) : 0;
    g_session.publish(s_);
}
}  // namespace dash
