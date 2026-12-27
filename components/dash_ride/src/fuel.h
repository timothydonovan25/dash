// Fuel estimate from rpm and the power that the ride needs. There is no throttle sensor.
#pragma once
#include "common.h"

namespace dash {
class Fuel {
public:
    void load();
    void step(const RideInput& in, uint32_t stop);
    const FuelState& state() const { return s_; }
private:
    Stored store_{"fuel_used"};       // millionths of a gallon since the tank was full
    double used_ = 0, session_ = 0;   // gallons
    float push_g_ = 0;
    int64_t last_us_ = 0, published_ = 0;
    uint32_t stop_ = 0;
    FuelState s_{};
};
}  // namespace dash
