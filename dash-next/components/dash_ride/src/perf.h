// Acceleration, distance and braking timers from the fused speed.
//
// The wheels show a start late: nothing is seen before the first magnet passes, up to 0.4 s after the bike moves. So the
// start is the moment when the forward push of the IMU began, and the unseen road is added. Without an IMU the start
// is the first movement that the wheels show.
#pragma once
#include "common.h"

namespace dash {
class Perf {
public:
    void step(const RideInput& in, bool standing);
    const PerfState& state() const { return s_; }
private:
    struct Sample { int64_t t; float mph; uint64_t mm; };
    struct Brake { bool on; int64_t t; double mm; };
    void push(const RideInput& in, float dt);
    void launch(const RideInput& in, const Sample& a, const Sample& b);
    void brake(const RideInput& in, const Sample& a, const Sample& b);
    void result(const RideInput& in, PerfId id, double value);

    PerfState s_{};
    Sample last_{};
    uint8_t alive_ = 0;               // bit 0 front, bit 1 rear
    bool staged_ = false, running_ = false;
    int64_t onset_ = 0;               // start of the present push
    float push_mps_ = 0, push_m_ = 0; // speed and road that the push explains
    Sample from_{};                   // start of the run: time by the IMU, distance by the wheels
    int64_t moved_ = 0;               // first movement of the wheels
    bool caught_ = false;
    float unseen_m_ = 0, run_ft_ = 0, top_mph_ = 0;
    uint8_t done_ = 0;                // bit n = PerfId n
    Brake brake_[2]{};                // from 30, from 60
    int64_t published_ = 0;
    bool changed_ = false;
};
}  // namespace dash
