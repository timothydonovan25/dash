// Supply: 1 ms averages in, key-off flag and battery state out. All voltages are battery side, in mV
// (divider and input diode already added).
#pragma once
#include <cstdint>
#include "dash/types.h"

namespace dash {
// ADC pin mV -> battery side mV. 100k over 22.1k.
constexpr int32_t battery_mv(int32_t pin_mv, int32_t diode_mv) { return pin_mv * 1221 / 221 + diode_mv; }

// Runs in the ADC interrupt, once per ms. Integers only.
// Key-off = 2 ms in a row below 9 V after a sound supply. If the dash is still alive 500 ms later it was not a
// key-off (long crank, sag, USB took over): the flag clears, and it needs a sound supply again before the next one.
class KeyOff {
public:
    static constexpr int32_t FAIL_MV = 9000, GOOD_MV = 9500;
    static constexpr int FAIL_MS = 2, GOOD_MS = 20, GIVE_UP_MS = 500;
    // Returns true while failing.
    inline __attribute__((always_inline)) bool step(int32_t mv) {
        low_ = mv < FAIL_MV ? low_ + 1 : 0;
        good_ = mv >= GOOD_MV ? (good_ < GOOD_MS ? good_ + 1 : good_) : 0;
        if (failing_) {
            if (good_ >= GOOD_MS || ++failing_ms_ >= GIVE_UP_MS) failing_ = false;
        } else if (good_ >= GOOD_MS) {
            armed_ = true;
        } else if (armed_ && low_ >= FAIL_MS) {
            failing_ = true;
            armed_ = false;
            failing_ms_ = 0;
        }
        return failing_;
    }
private:
    int low_ = 0, good_ = 0, failing_ms_ = 0;
    bool armed_ = false, failing_ = false;
};

// Runs in the power task, 10 Hz.
class PowerMonitor {
public:
    // avg_mv and min_mv cover the time since the last call.
    PowerState step(int64_t now_us, int32_t avg_mv, int32_t min_mv, int32_t rpm, int32_t batt_high_mv);
private:
    PowerState s_{};
    int kind_count_ = 0;
    int64_t start_us_ = 0, engine_on_us_ = 0, charging_us_ = 0;
    float slow_v_ = 0;                                    // 1 s smoothing
    bool engine_seen_ = false;
};
}  // namespace dash
