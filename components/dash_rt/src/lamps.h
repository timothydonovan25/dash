// Rpm to eight shift lamps. Integers only: it runs in the tach interrupt and in the 1 kHz tick.
#pragma once
#include <cstdint>
#include "dash/settings.h"
#include "dash/types.h"

namespace dash {
class Lamps {
public:
    void configure(const Settings& s);
    const LampState& update(int32_t rpm, int64_t now_us);
    void test(int64_t now_us) { test_until_ = now_us + TEST_US; }
    static constexpr int64_t TEST_US = 1'600'000;     // one by one for 0.8 s, then all for 0.8 s
    static constexpr int64_t FLASH_HALF_US = 50'000;
    static constexpr uint8_t FULL = 254;              // 255 would switch off the chip's fault detection
private:
    int32_t on_[8]{}, off_[8]{};                      // rpm where a lamp lights and goes out
    int32_t flash_on_ = 0, flash_off_ = 0, step_ = 1;
    int64_t hold_us_ = 0;
    int peak_ = 0;                                    // highest lamp count within the hold time
    int64_t peak_until_ = 0, flash_start_ = 0, test_until_ = 0;
    LampState s_{};
};
// Last stage: brightness and the USB limit (96 of 255). Not part of LampState.
uint8_t lamp_output(uint8_t pwm, int32_t lamp_pct, bool usb);
}  // namespace dash
