// Five places with bearing and distance. START sets itself once per power cycle.
#pragma once
#include "common.h"

namespace dash {
class Waypoints {
public:
    void load();
    void step(const RideInput& in, uint32_t stop);
    const GuideState& state() const { return s_; }
private:
    static constexpr int N = int(WaypointId::Count);
    void put(int i, const GpsState& g, int64_t utc_s);
    void start_rule(const RideInput& in);

    Stored place_[N]{Stored{"wp_start"}, Stored{"wp_truck"}, Stored{"wp_camp"}, Stored{"wp_fuel"}, Stored{"wp_mark"}};
    Stored start_time_{"wp_start_t"};     // UTC seconds
    bool start_done_ = false;
    int64_t published_ = 0;
    GuideState s_{};
};
}  // namespace dash
