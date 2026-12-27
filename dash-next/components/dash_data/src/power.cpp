#include "power.h"

namespace dash {
static constexpr int32_t USB_BELOW_MV = 6000, BIKE_ABOVE_MV = 8000;   // between: a deep crank dip, keep the last answer
static constexpr float DIP_V = 1.0f;                      // this far below rest is the starter motor
static constexpr int32_t CHARGE_RPM = 2500;
static constexpr int64_t CHARGE_US = 5'000'000, SETTLE_US = 1'000'000;

PowerState PowerMonitor::step(int64_t now, int32_t avg_mv, int32_t min_mv, int32_t rpm, int32_t batt_high_mv) {
    const SupplyKind seen = avg_mv < USB_BELOW_MV ? SupplyKind::Usb : avg_mv > BIKE_ABOVE_MV ? SupplyKind::Bike : s_.kind;
    kind_count_ = seen == s_.kind ? 0 : kind_count_ + 1;
    if (kind_count_ >= 3) {                               // 0.3 s
        s_ = {};                                          // another supply: nothing measured before counts
        s_.kind = seen;
        kind_count_ = 0;
        start_us_ = now;
        slow_v_ = avg_mv / 1000.0f;
        engine_seen_ = false;
        engine_on_us_ = charging_us_ = 0;
    }
    s_.volts = avg_mv / 1000.0f;
    slow_v_ += (s_.volts - slow_v_) * 0.1f;
    if (s_.kind != SupplyKind::Bike) return s_;

    const float low = min_mv / 1000.0f;
    if (rpm > 0) {
        if (!engine_on_us_) engine_on_us_ = now;
        if (now - engine_on_us_ >= SETTLE_US) engine_seen_ = true;
    } else {
        engine_on_us_ = 0;
    }
    if (!engine_seen_) {
        const bool dip = s_.rest_v > 0 && low < s_.rest_v - DIP_V;
        if (dip && (s_.crank_min_v == 0 || low < s_.crank_min_v)) s_.crank_min_v = low;
        // Before the first dip and the first spark the battery is at rest
        if (!dip && s_.crank_min_v == 0 && rpm == 0 && now - start_us_ >= SETTLE_US) s_.rest_v = slow_v_;
    }
    charging_us_ = rpm >= CHARGE_RPM ? (charging_us_ ? charging_us_ : now) : 0;
    if (charging_us_ && now - charging_us_ >= CHARGE_US) s_.charge_v = slow_v_;

    const auto below = [](float v, float limit) { return v > 0 && v < limit; };
    s_.verdict = s_.charge_v * 1000 > batt_high_mv ? BatteryVerdict::Overcharging
        : below(s_.charge_v, 13.0f) ? BatteryVerdict::NotCharging
        : below(s_.crank_min_v, 8.0f) || below(s_.rest_v, 11.8f) ? BatteryVerdict::Bad
        : below(s_.crank_min_v, 9.5f) || below(s_.rest_v, 12.3f) ? BatteryVerdict::Weak
        : s_.rest_v > 0 || s_.charge_v > 0 ? BatteryVerdict::Good : BatteryVerdict::Unknown;
    return s_;
}
}  // namespace dash
