// Rpm per mph of each gear: measured with the rider (guided) or slowly on the way (automatic).
//
// Stored: the calibrated values, the last automatic values and the ones before them. A setting that is none of the three was
// changed by the rider and becomes the new calibrated value. "Before" covers a power cut between our write and the storage
// task's write of the setting. Automatic values are applied at a stop only, so both writes happen close together.
#pragma once
#include "common.h"

namespace dash {
// Are rpm, rear wheel speed and their ratio still?
class Steady {
public:
    GearCalState::Wait update(const RideInput& in, float dt);   // None = still
    float ratio() const { return mph_[0] > 0 ? rpm_[0] / mph_[0] : 0; }
    void restart() { since_ = 0; }
private:
    int64_t since_ = 0;
    float rpm_[2]{}, mph_[2]{}, ratio_[2]{};                     // fast and slow average
};
class GearCal {
public:
    void load();
    void step(const RideInput& in, uint32_t stop);
    const GearCalState& state() const { return s_; }
private:
    struct Gears { int32_t v[5]; };
    static uint64_t pack(const Gears& g);
    static Gears unpack(uint64_t v);
    void guided(const RideInput& in, float dt);
    void next_gear();
    void settings_changed(const RideInput& in);
    void collect(const RideInput& in, float dt);
    void apply(uint32_t stop);

    Steady steady_;
    GearCalState s_{};
    double turns_ = 0, road_ = 0;     // sums of rpm and mph over the steady time
    int64_t steady_us_ = 0, other_us_ = 0;
    int64_t last_us_ = 0, published_ = 0;

    Stored cal_store_{"gear_cal"}, auto_store_{"gear_auto"}, before_store_{"gear_before"};
    Gears cal_{}, auto_{}, before_{};
    Gears start_{};                   // at power-on: the 1 % counts from here
    bool started_ = false, known_ = false;
    struct Votes { int n; float sum; int64_t last_us; int32_t want; } votes_[5]{};
    int8_t gear_ = -1;                // of the present stretch
    int64_t stretch_us_ = 0;
    double stretch_rpm_ = 0, stretch_mph_ = 0;
    uint32_t applied_stop_ = 0;
};
}  // namespace dash
