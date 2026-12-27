// What several riding features share.
#pragma once
#include "dash/ride.h"
#include "dash/topics.h"
#include "tuning.h"

namespace dash {
inline void popup(const RideInput& in, PopupKind k, int32_t value = 0, uint8_t arg = 0) { g_popups.push({in.now_us, k, arg, value}); }

inline bool good_fix(const RideInput& in) {
    const GpsState& g = in.gps;
    return gps_fresh(g, in.now_us) && g.sats >= tune::GOOD_SATS && g.hdop > 0 && g.hdop <= tune::GOOD_HDOP;
}

// Number of the present stop, 0 = moving, unknown, or not yet still for long enough.
class Standing {
public:
    uint32_t update(const RideInput& in) {
        const SpeedState& v = in.speed;
        if (!v.t_us || !v.fused_valid || v.fused_mph >= tune::STAND_MPH) since_ = 0;
        else if (!since_) since_ = v.t_us;
        const bool still = since_ && v.t_us - since_ >= tune::STAND_US;
        if (still && !still_) count_++;
        still_ = still;
        return still ? count_ : 0;
    }
private:
    int64_t since_ = 0;
    uint32_t count_ = 0;
    bool still_ = false;
};
}  // namespace dash
