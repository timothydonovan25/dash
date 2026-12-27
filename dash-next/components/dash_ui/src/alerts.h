// Alerts over any screen: one at a time, the most important first (BRIEF 5.5).
#pragma once
#include <cstdint>

namespace dash {
enum class Alert : uint8_t { BatteryHigh, LampsLost, BatteryLow, ImuLost, FrontWheel, RearWheel, CardStopped, ServiceDue, Count };

class Alerts {
public:
    // fault[] is the present raw condition of each alert. Call at least a few times per second.
    void update(const bool (&fault)[int(Alert::Count)], int64_t now_us);
    Alert current() const { return current_; }      // Count = none
    bool active(Alert a) const { return state_[int(a)].on; }
    bool dismiss();                                 // hides the current one until its fault clears
private:
    void choose();
    struct State { bool on, dismissed, raw; int64_t since_us; } state_[int(Alert::Count)]{};
    Alert current_ = Alert::Count;
};
}  // namespace dash
