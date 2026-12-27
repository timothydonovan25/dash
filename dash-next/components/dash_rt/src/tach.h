// Spark edges to rpm. Integers only: it runs in the tach interrupt and in the 1 kHz lamp tick.
//
// An edge is one of: ringing (within 3.9 ms of the last one: ignored), early (less than 3/4 of the
// period: kept as a candidate, and the next edge decides if it was an extra spark or a real jump),
// one missed spark (twice the period), or normal. Between edges tick() lowers an overdue reading.
#pragma once
#include <cstdint>
#include "dash/types.h"

namespace dash {
class Tach {
public:
    void configure(int32_t turns_per_spark, int32_t smooth_ms);
    bool edge(int64_t t_us);              // false = rejected as ringing
    bool tick(int64_t now_us);            // true = the reading changed
    const TachState& state() const { return s_; }
    int32_t rpm_ahead(int32_t lead_ms) const;  // reading predicted from its slope
    // Edges rejected since the last accepted one: many mean a storm.
    uint32_t burst() const { return burst_; }
    static constexpr int32_t REFRACTORY_US = 3900;   // 15,000 rpm at one spark per turn is 4000

private:
    void accept(int64_t t, uint32_t period, bool jump);
    uint32_t um_per_min_ = 60'000'000;    // us per minute x turns per spark: rpm = this / period
    uint32_t smooth_us_ = 5000;
    int64_t last_ = 0, cand_ = 0;         // last accepted edge; undecided early edge; 0 = none
    uint32_t period_ = 0;                 // believed spark period
    uint32_t zero_after_ = 0;             // silence that means "stopped"
    bool locked_ = false;                 // two consistent periods seen since the start
    bool was_missed_ = false;
    int32_t filt16_ = 0, slow16_ = 0;     // rpm x 16: smoothed, and following 100 ms behind
    uint32_t burst_ = 0;
    int32_t turns_ = 1;
    TachState s_{};
};
}  // namespace dash
