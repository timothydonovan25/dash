// Wheelies and stoppies: IMU pitch against the slope of the road.
#pragma once
#include "common.h"

namespace dash {
class Stunts {
public:
    void step(const RideInput& in);
    const StuntState& state() const { return s_; }
    float tilt_deg() const { return tilt_; }      // pitch - slope, nose up > 0. 0 = unknown or in the air
private:
    enum Mode : uint8_t { Riding, Lifting /* above 20 deg, not yet for 0.4 s */, Trick, Looped } mode_ = Riding;
    void follow_road(float pitch, float dt, int64_t t, float mph);
    void lift(const RideInput& in, StuntKind k);
    void finish(const RideInput& in, StuntGrade g, int64_t end);
    void drop();                                  // forget the present trick

    StuntState s_{};
    float slope_ = 0, tilt_ = 0, brake_g_ = 0;
    bool known_ = false;
    int64_t last_ = 0, landed_ = 0, published_ = 0;
    // The present trick
    int64_t start_ = 0, high_ = 0, low_ = 0;      // last time above LAND_FROM_DEG; first time below STUNT_END_DEG
    uint64_t start_mm_ = 0;
    float start_mph_ = 0, raw_points_ = 0;
    float calm_ = 0, still_deg_ = 0;              // average pitch; where it last stood still
    int64_t still_since_ = 0;
    int64_t last_end_ = 0;
    uint8_t chain_x10_ = 0;                       // of the last scored trick
    bool changed_ = false;
};
}  // namespace dash
