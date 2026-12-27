#include "lamps.h"

namespace dash {
static constexpr int32_t FADE_MAX = 100;   // clearly less than a lit lamp

void Lamps::configure(const Settings& s) {
    for (int i = 0; i < 8; i++) {
        on_[i] = s.first_lamp_rpm + s.lamp_span_rpm * i / 7;
        off_[i] = on_[i] - s.lamp_hyst_rpm;
    }
    step_ = s.lamp_span_rpm / 7;
    flash_on_ = s.flash_rpm;
    flash_off_ = s.flash_rpm - s.lamp_hyst_rpm;
    hold_us_ = int64_t(s.peak_hold_ms) * 1000;
}

const LampState& Lamps::update(int32_t rpm, int64_t now) {
    int lit = s_.lit;
    while (lit < 8 && rpm >= on_[lit]) lit++;
    while (lit > 0 && rpm < off_[lit - 1]) lit--;
    s_.lit = uint8_t(lit);

    const bool flash = rpm > (s_.flashing ? flash_off_ : flash_on_);
    if (flash && !s_.flashing) flash_start_ = now;
    s_.flashing = flash;

    if (flash || lit >= peak_) {
        peak_ = flash ? 8 : lit;
        peak_until_ = now + hold_us_;
    } else if (now >= peak_until_) {
        peak_ = lit;
    }

    if (now < test_until_) {
        const int n = int((now - (test_until_ - TEST_US)) / (TEST_US / 16));
        for (int i = 0; i < 8; i++) s_.pwm[i] = n >= 8 || n == i ? FULL : 0;
        return s_;
    }
    if (flash) {
        const bool dark = uint32_t(now - flash_start_) / uint32_t(FLASH_HALF_US) & 1;
        for (auto& p : s_.pwm) p = dark ? 0 : FULL;
        return s_;
    }
    for (int i = 0; i < 8; i++) s_.pwm[i] = i < lit ? FULL : 0;
    if (lit < 8) {
        const int32_t in = rpm - (on_[lit] - step_);
        // Squared, because the eye sees low levels too well
        if (in > 0) {
            const int32_t f = in >= step_ ? 256 : in * 256 / step_;
            s_.pwm[lit] = uint8_t(FADE_MAX * f / 256 * f / 256);
        }
    }
    if (peak_ > lit) s_.pwm[peak_ - 1] = FULL;
    return s_;
}

uint8_t lamp_output(uint8_t pwm, int32_t pct, bool usb) {
    int32_t top = Lamps::FULL * pct / 100;
    if (usb && top > 96) top = 96;
    return uint8_t(pwm * top / Lamps::FULL);
}
}  // namespace dash
