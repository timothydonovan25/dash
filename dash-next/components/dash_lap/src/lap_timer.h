// Lap timing by itself: fixes in, crossings out. No topics, no tasks. Works in metres around the finish line.
#pragma once
#include <cstdint>
#include "dash/geo.h"
#include "dash/types.h"

namespace dash::lap {
struct Line {                                             // crossed in the direction of `heading_deg` only
    float x_m, y_m, heading_deg;                          // around the finish line; that line itself is at 0, 0
};
// The place `d` away from lat, lon
inline void geo_move(double& lat, double& lon, Local d) {
    lon += double(d.x_m / std::cos(float(lat) * RAD_PER_DEG)) / M_PER_DEG;
    lon += lon >= 180 ? -360 : lon < -180 ? 360 : 0;
    lat += double(d.y_m) / M_PER_DEG;
}
struct Fix {
    int64_t t_us;
    Local p;
    float mps;
};
// Where between a and b the line is crossed, as a time. The path is straight, the speed changes evenly from a to b.
// `reach_m` is the half width. 0 = not crossed.
struct Crossing { int64_t t_us; float mps; Local p; };
Crossing cross(const Line& l, float reach_m, const Fix& a, const Fix& b);

// The newest fix, if it can time something
inline bool timed(const GpsState& g) { return g.fix && g.fix_us; }
struct Rules { float half_m, arm_mps; int64_t min_us; };  // from the settings
struct Result {
    enum Kind : uint8_t { None, Start, Finish, Stop } kind;
    int64_t t_us;                                         // of the crossing. Stop: of the fix that ended the timing
    int32_t ms;                                           // Finish only
    Local p;                                              // where, not for Stop
};

class LapTimer {
public:
    // `at` is the newest fix, if it is one: a line set while riding is crossed at once, and lap 0 starts there
    void set_line(double lat, double lon, float heading_deg, const GpsState& at);
    void clear_line() { *this = {}; }
    bool arm();                                           // the running lap is given up; false = there was none
    Result fix(const GpsState& g, const Rules& r);        // each new fix

    bool has_line() const { return has_line_; }
    double lat() const { return lat_; }
    double lon() const { return lon_; }
    float heading_deg() const { return line_.heading_deg; }
    int64_t start_us() const { return start_us_; }        // of the running lap, 0 = not timing
    // The way of the last fix(), from `before` to `now`. before().t_us == 0: there was none
    const Fix& before() const { return before_; }
    const Fix& now() const { return last_; }
    int64_t last_fix_us() const { return last_.t_us; }    // no crossing before this can still come. 0 = no fix since the line
private:
    Fix local(const GpsState& g) const;
    bool has_line_ = false;
    double lat_ = 0, lon_ = 0;
    Line line_{};
    Fix last_{}, before_{};
    int64_t start_us_ = 0;
    bool left_ = false;                                   // the bike was away from the line since start_us
};
}  // namespace dash::lap
