// Wheelspin and lock-up for the bar over the screens.
#pragma once
#include "common.h"

namespace dash {
class Slip {
public:
    // tilt: pitch against the road. In a wheelie the front wheel turns freely, in a stoppie the rear wheel.
    void step(const RideInput& in, float tilt_deg);
    const SlipState& state() const { return s_; }
private:
    SlipState s_{};
    int64_t spin_us_ = 0, lock_us_ = 0;   // time of the peaks
    int64_t front_up_us_ = 0, rear_up_us_ = 0;   // last time that wheel was up or at rest, 0 = it turns with the road
};
}  // namespace dash
