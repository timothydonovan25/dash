// Odometer, trips, engine time and stored settings. No NVS here: storage is a KvStore, so tests can fail it.
// Odometer (0.1 m) and engine seconds share one u64, so one NVS entry saves both atomically.
#pragma once
#include <cstdint>
#include "dash/settings.h"
#include "dash/types.h"

namespace dash {
enum class KvResult : uint8_t { Ok, NotFound, Error };
struct KvStore {
    virtual KvResult get(const char* key, uint64_t& v) = 0;
    virtual bool set(const char* key, uint64_t v) = 0;   // true = it is in flash
protected:
    ~KvStore() = default;
};

inline constexpr int64_t STILL_US = 2'000'000;            // no wheel movement for this long = stopped
inline constexpr uint32_t ENGINE_SAVE_S = 60;             // idling at a stop: save the engine time this often

constexpr uint64_t totals_pack(uint64_t odo_mm, uint32_t engine_s) { return odo_mm / 100 << 28 | (engine_s & 0xfffffff); }
constexpr uint64_t packed_odo_mm(uint64_t p) { return (p >> 28) * 100; }
constexpr uint32_t packed_engine_s(uint64_t p) { return uint32_t(p & 0xfffffff); }

// Not thread safe: the owner locks.
class TotalsKeeper {
public:
    bool load(KvStore& kv);                               // false = invalid until restart: nothing is ever written
    // distance_mm is SpeedState's counter since boot. mph < 0 = unknown.
    void update(int64_t now_us, uint64_t distance_mm, bool engine_on, float mph);
    Totals get() const;
    bool still(int64_t now_us) const { return now_us - moved_us_ >= STILL_US; }
    bool save_due(int64_t now_us) const;
    bool save(KvStore& kv);                               // everything that changed; false = a write failed
    bool save_key_off(KvStore& kv);                       // the odometer entry only
    bool reset_trip(KvStore& kv, bool trip_a);
    void stop_saving() { frozen_ = true; }                // test signals were used
private:
    uint64_t packed() const { return totals_pack(odo_mm_, uint32_t(engine_us_ / 1'000'000)); }
    bool valid_ = false, frozen_ = false;
    uint64_t odo_mm_ = 0, start_a_mm_ = 0, start_b_mm_ = 0;
    uint64_t engine_us_ = 0, last_distance_ = 0;
    int64_t last_us_ = 0, moved_us_ = 0;
    float top_mph_ = 0;
    uint64_t saved_ = 0, saved_top_ = 0;
};

// Missing or impossible values become the default or the nearest limit.
Settings settings_read(KvStore& kv);
// Writes the fields where now != saved and copies them to saved. False = at least one write failed.
bool settings_write(KvStore& kv, const Settings& now, Settings& saved);
}  // namespace dash
