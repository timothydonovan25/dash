// What several riding features share.
#pragma once
#include "dash/parts.h"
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

// One value in ride_store(). It is written when the rider asks for it (save), else at the next stop, one try per stop.
class Stored {
public:
    explicit Stored(const char* key) : key_(key) {}
    // Leaves `value` as it is when nothing is stored
    KvResult load() {
        const KvResult r = ride_store().get(key_, value);
        readable = r != KvResult::Error;
        return r;
    }
    void put(uint64_t v) {
        if (v == value && !dirty_) return;
        value = v;
        dirty_ = true;
    }
    bool save() {                     // true = it is in flash
        if (dirty_ && readable && ride_store().set(key_, value)) dirty_ = false;
        return !dirty_ && readable;
    }
    bool saved() const { return !dirty_; }
    bool save_at_stop(uint32_t stop) {
        if (!dirty_) return readable;
        if (!stop || stop == tried_) return false;
        tried_ = stop;
        return save();
    }
    uint64_t value = 0;
    bool readable = false;            // false = never write it, show unknown
private:
    const char* key_;
    bool dirty_ = false;
    uint32_t tried_ = 0;
};
}  // namespace dash
