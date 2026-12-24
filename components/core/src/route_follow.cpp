#include "core/route/follow.hpp"
#include <cmath>

namespace core::route {

uint8_t LimitHold::update(uint8_t raw, uint32_t now_ms, uint32_t hold_ms) {
    if (!have_ || raw == shown_) {
        shown_ = cand_ = raw;
        cand_ms_ = now_ms;
        have_ = true;
    } else if (raw != cand_) {
        cand_ = raw;
        cand_ms_ = now_ms;
    } else if (now_ms - cand_ms_ >= hold_ms) {
        shown_ = raw;
    }
    return shown_;
}

void Follower::reset() {
    last_ = Progress{};
    seg_ = 0;
    off_since_ms_ = 0;
    max_along_dm_ = 0;
    mph_.reset();
    turn_back_ = off_ = asked_ = arrived_ = false;
}

namespace {
// Whether a segment of direction (dx east, dy north) points more than 90
// degrees away from `course_deg`: its dot product with the course is negative.
bool against(double dx, double dy, float course_deg) {
    const double c = course_deg * 3.14159265358979323846 / 180.0;
    return dx * std::sin(c) + dy * std::cos(c) < 0.0;
}
}  // namespace

Progress Follower::update(const Route& r, Point pos, bool fix, uint32_t now_ms,
                          float course_deg) {
    if (r.n_pts < 2) {
        reset();
        return last_;
    }
    if (!fix) {
        // Hold the last answer; a gap in the fix is not leaving the route.
        Progress p = last_;
        p.on = false;
        p.reroute = false;
        return p;
    }
    const uint32_t last_seg = r.n_pts - 2;
    const uint32_t lo = seg_ > cfg_.back_segs ? seg_ - cfg_.back_segs : 0;
    const uint32_t hi = seg_ + cfg_.ahead_segs < last_seg ? seg_ + cfg_.ahead_segs : last_seg;
    const double cl = std::cos(pos.lat_e7 * 1e-7 * 3.14159265358979323846 / 180.0);
    const bool heading = course_deg >= 0.0f;
    // A segment against the course counts as off_route_dm further away, so
    // where the route uses a road both ways, the side being ridden wins.
    const double pen_e7 = cfg_.off_route_dm / 0.111194926644559;
    const double pen = pen_e7 * pen_e7;
    double best = 1e18, best_t = 0, best_raw = 0;
    bool best_against = false;
    uint32_t best_seg = seg_;
    for (uint32_t i = lo; i <= hi; ++i) {
        const Point a = r.pts[i].p, b = r.pts[i + 1].p;
        const double ax = (a.lon_e7 - pos.lon_e7) * cl, ay = a.lat_e7 - pos.lat_e7;
        const double dx = (b.lon_e7 - a.lon_e7) * cl, dy = b.lat_e7 - a.lat_e7;
        const double l2 = dx * dx + dy * dy;
        double t = l2 > 0 ? -(ax * dx + ay * dy) / l2 : 0;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        const double ex = ax + dx * t, ey = ay + dy * t;
        const double raw = ex * ex + ey * ey;
        const bool wrong = heading && l2 > 0 && against(dx, dy, course_deg);
        const double d2 = wrong ? raw + pen : raw;
        if (d2 < best) { best = d2; best_raw = raw; best_seg = i; best_t = t; best_against = wrong; }
    }
    seg_ = best_seg;
    const RoutePoint& a = r.pts[seg_];
    const RoutePoint& b = r.pts[seg_ + 1];
    // e7 degrees of latitude to decimetres: 1e-7 deg = 0.0111 m.
    const double xtrack_dm = std::sqrt(best_raw) * 0.111194926644559;

    Progress p;
    p.on = true;
    p.seg = seg_;
    p.along_dm = a.dist_dm + uint32_t((b.dist_dm - a.dist_dm) * best_t + 0.5);
    p.xtrack_dm = uint32_t(xtrack_dm + 0.5);
    const uint32_t at_ds = a.time_ds + uint32_t((b.time_ds - a.time_ds) * best_t + 0.5);
    p.remain_dm = r.total_dm > p.along_dm ? r.total_dm - p.along_dm : 0;
    p.remain_ds = r.total_ds > at_ds ? r.total_ds - at_ds : 0;
    p.name_off = a.name_off;
    // The first reading on a route shows at once; after that a change
    // has to hold for limit_hold_ms.
    p.mph = mph_.update(a.mph, now_ms, cfg_.limit_hold_ms);
    p.flags = a.flags;
    p.cap_mph = a.cap_mph;
    for (uint32_t c = 0; c < r.n_cues; ++c) {
        if (r.cues[c].dist_dm > p.along_dm || r.cues[c].kind == CueKind::Arrive) {
            p.cue = c;
            p.to_cue_dm = r.cues[c].dist_dm > p.along_dm ? r.cues[c].dist_dm - p.along_dm : 0;
            break;
        }
    }

    if (p.along_dm > max_along_dm_) max_along_dm_ = p.along_dm;
    if (max_along_dm_ > cfg_.wrong_way_dm) turn_back_ = false;
    else if (heading) turn_back_ = turns_back(course_deg, float(bearing_deg(a.p, b.p)));
    p.turn_back = turn_back_;
    p.start = max_along_dm_ <= cfg_.wrong_way_dm;
    if (p.turn_back) p.to_cue_dm = 0;
    p.wrong_way = best_against && p.along_dm + cfg_.wrong_way_dm <= max_along_dm_;
    p.off_route = p.xtrack_dm > cfg_.off_route_dm || p.wrong_way;
    if (p.off_route) {
        if (!off_) { off_ = true; off_since_ms_ = now_ms; }
        if (!asked_ && now_ms - off_since_ms_ >= cfg_.off_route_ms) {
            p.reroute = true;
            asked_ = true;
        }
    } else {
        off_ = asked_ = false;
    }
    if (!p.off_route && p.remain_dm <= cfg_.arrive_dm) arrived_ = true;
    p.arrived = arrived_;
    last_ = p;
    return p;
}

}  // namespace core::route
