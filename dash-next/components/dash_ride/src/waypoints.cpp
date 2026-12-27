#include "waypoints.h"
#include <cmath>
#include "dash/geo.h"

namespace dash {
using namespace tune;
// lat and lon in 1e-7 degrees. A cleared place needs a value, as a key cannot be removed: outside of the world.
static constexpr uint64_t CLEARED = 0x8000'0000'8000'0000;

static uint64_t pack(double lat, double lon) {
    return uint64_t(uint32_t(int32_t(std::lround(lat * 1e7)))) << 32 | uint32_t(int32_t(std::lround(lon * 1e7)));
}
static bool unpack(uint64_t v, double& lat, double& lon) {
    lat = int32_t(v >> 32) * 1e-7;
    lon = int32_t(uint32_t(v)) * 1e-7;
    return std::fabs(lat) <= 90 && std::fabs(lon) <= 180;
}

void Waypoints::load() {
    for (int i = 0; i < N; i++) {
        place_[i].value = CLEARED;
        place_[i].load();
        s_.w[i].set = unpack(place_[i].value, s_.w[i].lat, s_.w[i].lon);
    }
    start_time_.load();
}
void Waypoints::put(int i, const GpsState& g, int64_t utc_s) {
    place_[i].put(pack(g.lat_deg, g.lon_deg));
    s_.w[i].set = unpack(place_[i].value, s_.w[i].lat, s_.w[i].lon);
    if (i == int(WaypointId::Start)) {
        start_time_.put(uint64_t(utc_s));
        start_done_ = true;
    }
}
void Waypoints::start_rule(const RideInput& in) {
    if (start_done_ || !in.gps_new || !in.gps.utc_ms || !good_fix(in)) return;
    const int64_t now = in.gps.utc_ms / 1000, then = int64_t(start_time_.value), offset = in.set.utc_offset_min * 60;
    const bool keep = s_.w[0].set && then && now >= then && now - then < START_KEEP_S && (now + offset) / 86400 == (then + offset) / 86400;
    if (keep) start_done_ = true;
    else put(0, in.gps, now);
}
void Waypoints::step(const RideInput& in, uint32_t stop) {
    start_rule(in);
    bool changed = false;
    for (int i = 0; i < N; i++) {
        const WaypointId id = WaypointId(i);
        const bool drop = in.has(RideCommand::DropWaypoint + id);
        if (!drop && !in.has(RideCommand::ClearWaypoint + id)) continue;
        if (drop && !good_fix(in)) {
            popup(in, PopupKind::WaypointRefused, 0, uint8_t(i));
            continue;
        }
        if (drop) put(i, in.gps, in.gps.utc_ms / 1000);
        else {
            place_[i].put(CLEARED);
            s_.w[i] = {};
        }
        changed = true;
        popup(in, drop ? PopupKind::WaypointSet : PopupKind::WaypointCleared, 0, uint8_t(i));
        if (!place_[i].save()) popup(in, PopupKind::SaveFailed);
    }
    for (Stored& p : place_) p.save_at_stop(stop);
    // After the place: with only one of the two saved, the next ride sets START again
    if (place_[0].saved()) start_time_.save_at_stop(stop);

    if (!changed && in.now_us - published_ < 500'000) return;
    published_ = in.now_us;
    s_.valid = gps_fresh(in.gps, in.now_us);
    for (Waypoint& w : s_.w) {
        if (!w.set || !s_.valid) continue;
        const Local p = geo_local(in.gps.lat_deg, in.gps.lon_deg, w.lat, w.lon);
        w.distance_m = geo_distance_m(p);
        w.bearing_deg = geo_bearing_deg(p);
    }
    g_guide.publish(s_);
}
}  // namespace dash
