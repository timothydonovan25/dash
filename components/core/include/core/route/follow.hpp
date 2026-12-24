// Following a route (docs/navigation.md §5): where the bike is along it,
// the next cue, what is left, and whether the rider has left it.
//
// Runs in `logic` on every pass. Pure: the position comes in (fused
// between GPS fixes by the caller, or cues feel a second late at 1 Hz),
// and so does the time.
#pragma once
#include <cstdint>
#include "core/route/route.hpp"

namespace core::route {

struct FollowConfig {
    uint32_t off_route_dm = 500;     // 50 m from the line ...
    uint32_t off_route_ms = 5000;    // ... for 5 s: a reroute. Tune on the road.
    uint32_t arrive_dm    = 300;     // within 30 m of the end
    uint32_t back_segs    = 8;       // how far back along the line to look
    uint32_t ahead_segs   = 400;     // and forward
    // Riding against the route's direction (the GPS course over 90 degrees
    // from the segment matched) and this far back from the furthest point
    // reached: off the route, as if beyond off_route_dm. A road that runs
    // back beside the route kept the bike within 50 m of it, and the
    // distance to the turn grew instead of a reroute.
    uint32_t wrong_way_dm = 200;
    // A new posted limit shows once the bike has been on it this long. At
    // a junction the nearest segment can swap between two roads, and an
    // untagged stub between two tagged roads reads 0, so the raw value
    // flickered.
    uint32_t limit_hold_ms = 2000;
};

struct Progress {
    bool     on        = false;   // a route is being followed and there is a fix
    bool     off_route = false;   // beyond off_route_dm right now
    bool     reroute   = false;   // true on the one update the off-route timer runs out
    bool     wrong_way = false;   // riding against the route (FollowConfig::wrong_way_dm)
    // At the route's start and heading away from it: the next cue is a
    // U-turn, here (to_cue_dm 0). Holds through a stop, until turned round.
    bool     turn_back = false;
    bool     arrived   = false;   // latched until reset()
    // Not yet past wrong_way_dm along the route (or no fix since reset()):
    // NAV shows the way to set off in place of the first cue.
    bool     start     = true;
    uint32_t seg       = 0;       // the segment the bike is on
    uint32_t along_dm  = 0;       // from the route's start
    uint32_t xtrack_dm = 0;       // distance from the line
    uint32_t cue       = kNone;   // the next cue ahead, an index into Route::cues
    uint32_t to_cue_dm = 0;
    uint32_t remain_dm = 0;
    uint32_t remain_ds = 0;       // at the graph's speeds
    uint32_t name_off  = 0;       // the road the bike is on
    uint8_t  mph       = 0;       // its tagged limit, 0 unknown; held (limit_hold_ms)
    uint8_t  flags     = 0;       // its Attr flags
    uint8_t  cap_mph   = 0;       // its Attr::cap_mph (not held)
};

// A posted limit as shown: the first reading at once, a change only once
// it has held `hold_ms`. Used by Follower and, off a route, by `logic`.
class LimitHold {
public:
    uint8_t update(uint8_t raw, uint32_t now_ms, uint32_t hold_ms);
    void reset() { *this = LimitHold{}; }

private:
    uint8_t  shown_ = 0;        // the limit reported
    uint8_t  cand_ = 0;         // the raw limit, if different, and since when
    uint32_t cand_ms_ = 0;
    bool     have_ = false;     // shown_ has been set since reset()
};

class Follower {
public:
    explicit Follower(const FollowConfig& c = FollowConfig()) : cfg_(c) {}

    void reset();     // a new route
    // `course_deg`: the direction of travel, clockwise from north, or
    // negative when not known (stopped, slow, no fix).
    Progress update(const Route& r, Point pos, bool fix, uint32_t now_ms,
                    float course_deg = -1.0f);

private:
    FollowConfig cfg_;
    Progress last_{};
    uint32_t seg_ = 0;
    uint32_t off_since_ms_ = 0;
    uint32_t max_along_dm_ = 0;   // the furthest along the route reached
    LimitHold mph_;               // Progress::mph, reset with each route
    bool turn_back_ = false;
    bool off_ = false;
    bool asked_ = false;
    bool arrived_ = false;
};

}  // namespace core::route
