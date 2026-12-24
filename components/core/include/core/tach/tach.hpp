// RPM and wheel speed from edge counts. Pure maths.
//
// The `ctrl` task reads free-running pulse counters at 500 Hz and turns them
// into numbers here. What this has to get right:
//
//  - **Time between edges, not between polls.** At 500 Hz and 6000 rpm the
//    pulses are 10 ms apart, so four ticks in five see nothing. Dividing by
//    the poll interval instead of by the edge interval reads 30000 rpm.
//    That is why the driver timestamps edges in its ISR and why `update()`
//    takes that timestamp rather than working it out from the counter.
//  - **Zero has to mean zero.** With no pulses, an average over the last
//    window decays but never arrives, and the dash reads 400 rpm on a bike
//    that has been switched off for a minute. There is an explicit stall
//    timeout for that.
//  - **A count is only spent with a time.** Pulses that arrive with an edge
//    time no later than the last one (a torn read, a timestamp that went
//    wrong) are left in the counter, not consumed: the next good edge then
//    measures all of them over the whole interval. Consumed, they vanished,
//    and that next reading was one pulse over two intervals, half the rpm.
//  - **The counter wraps.** A uint32 of pulses at 6000 rpm wraps in about
//    eight days of running, and every difference below is an unsigned
//    subtraction so that it does not matter.
#pragma once
#include <cstdint>

namespace core::tach {

struct Config {
    uint8_t  pulses_per_rev = 1;
    // For an ignition that sparks only every other revolution: each pulse
    // is this many revolutions. Settings::tach_revs_per_pulse.
    uint8_t  revs_per_pulse = 1;

    // No pulse for this long and the engine is not running. One revolution
    // at 300 rpm takes 200 ms, so 500 ms is comfortably below any idle.
    uint32_t stall_ms = 500;

    // Smoothing on the displayed rpm, as a time constant (as WheelConfig's
    // tau_ms). It was 0.35 per pulse, and per pulse the lag grew as the
    // engine slowed: 90% of a step took ~105 ms at 3000 rpm and ~32 ms at
    // 10000. In time it is the same at any rpm. 0 shows the raw reading,
    // every revolution's jitter and all. The shift lights read the raw value
    // whatever this is. Settings::tach_smooth_ms.
    uint16_t tau_ms = 5;
    // How far back rpm_rate() looks. Long enough to average out a
    // revolution's jitter, short enough to follow a gear's pull.
    uint16_t rate_window_ms = 100;
};

// How fast the rpm is changing, in rpm per second: the least-squares slope
// of the readings in the last `window_us`. Each reading is one revolution's
// period, and that carries a percent or so of jitter, which a two-point
// derivative turns into thousands of rpm/s (60 rpm over 10 ms at 6000 rpm);
// a slope over ~100 ms of readings brings it down to hundreds. Fixed
// storage: a reading older than the window, or past kMaxSamples, drops out.
class RateEstimator {
public:
    static constexpr int   kMaxSamples = 24;
    // A real engine does not change faster than this; a reading that says
    // it does is a glitch, and is held to it.
    static constexpr float kMaxRpmPerS = 40000.0f;

    void  add(uint64_t t_us, float rpm, uint32_t window_us);
    float rpm_per_s() const { return rate_; }
    void  reset();

private:
    uint64_t t_us_[kMaxSamples] = {};
    float    rpm_[kMaxSamples] = {};
    int      head_ = 0;     // where the next reading goes
    int      n_ = 0;
    float    rate_ = 0.0f;
};

struct WheelConfig {
    uint16_t circumference_mm = 2130;
    uint8_t  pulses_per_rev   = 6;      // magnets, south pole out (unipolar Hall)
    uint32_t stall_ms         = 1500;   // a wheel can legitimately be slow
    // Smoothing as a time constant, not a fraction per pulse. Per pulse, the
    // lag grew as the wheel slowed: ~1.5 pulse intervals, 240 ms at 5 mph
    // and 20 ms at 60. In time, it is about this long at any speed. 20 ms,
    // was 50: 90% of a change in ~50 ms rather than ~115, a little noisier
    // from uneven magnet spacing. Settings::wheel_smooth_ms.
    uint32_t tau_ms           = 20;
};

// One conversion, exposed because it is the thing worth testing on its own.
float rpm_from_pulses(uint32_t pulses, uint32_t dt_us, uint8_t pulses_per_rev);
float mph_from_pulses(uint32_t pulses, uint32_t dt_us, const WheelConfig& c);

// Once a pulse is late, the reading is held to what one pulse in the time
// since the last edge would mean (with 10% slack), as WheelMeter's is: a lost
// signal or a stalling engine falls away at once instead of holding its last
// rpm, and the shift lamps with it, until `stall_ms`. Late is judged against
// the last raw reading, not the smoothed one, so a long `tau_ms` lagging
// behind a slowing engine does not dip between pulses.
class Meter {
public:
    // `total` is the free-running counter and `edge_us` is when its most
    // recent pulse arrived, both from one latched read (hal::IEngineSense).
    // `now_us` is the poll time, and is only used to decide when a pulse is
    // late, and when silence has gone on long enough to mean a stopped engine.
    void update(uint32_t total, uint64_t edge_us, uint64_t now_us,
                const Config& c);

    float rpm() const { return late_ && bound_ < rpm_ ? bound_ : rpm_; }
    // Unsmoothed, for the lamps.
    float raw_rpm() const { return late_ ? bound_ : raw_rpm_; }
    // rpm per second, from the edge timestamps (RateEstimator). 0 until a
    // few edges have arrived, and 0 again when the engine stops. Never a climb
    // while a pulse is late: the lamps' lead would add rpm to a falling reading.
    float rpm_rate() const {
        const float r = rate_.rpm_per_s();
        return late_ && r > 0.0f ? 0.0f : r;
    }
    bool  running() const { return running_; }
    void  reset();

private:
    uint32_t last_total_ = 0;
    uint64_t last_edge_us_ = 0;
    float    rpm_ = 0.0f;
    float    raw_rpm_ = 0.0f;
    float    bound_ = 0.0f;     // the most the rpm can be, while `late_`
    bool     late_ = false;     // the next pulse is overdue
    bool     running_ = false;
    bool     started_ = false;
    RateEstimator rate_;
};

// Between pulses the reading cannot be higher than one pulse's distance
// over the time since the last edge (with 10% slack for uneven magnet
// spacing), so a wheel that is slowing reads slower as soon as its next
// pulse is late, rather than holding its last speed until the next one or
// until `stall_ms`. That bound shapes the output only; the smoothed speed
// underneath is untouched, so the next pulse picks up where it left off.
class WheelMeter {
public:
    void update(uint32_t total, uint64_t edge_us, uint64_t now_us,
                const WheelConfig& c);
    float mph() const { return out_; }
    void  reset();

private:
    uint32_t last_total_ = 0;
    uint64_t last_edge_us_ = 0;
    float    mph_ = 0.0f;      // smoothed, updated on pulses
    float    out_ = 0.0f;      // mph_, bounded by the time since the last edge
    bool     started_ = false;
};

// Which speed to show is core::fusion::shown_speed_mph: it needs the fused
// filter's verdict on each wheel, which this file knows nothing about.

}  // namespace core::tach
