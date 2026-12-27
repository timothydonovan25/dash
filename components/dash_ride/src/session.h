// Totals of this ride (since power-on) and its trace on the trip map.
#pragma once
#include "common.h"

namespace dash {
class Session {
public:
    void step(const RideInput& in);
    const SessionState& state() const { return s_; }
private:
    SessionState s_{};
    int64_t last_us_ = 0, riding_us_ = 0, published_ = 0;
    bool airborne_ = false, traced_ = false;
};
}  // namespace dash
