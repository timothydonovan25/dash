#include "totals.h"

namespace dash {
static constexpr const char *K_TOT = "tot", *K_A = "trip_a", *K_B = "trip_b", *K_TOP = "top";

bool TotalsKeeper::load(KvStore& kv) {
    uint64_t tot = 0, a = 0, b = 0, top = 0;
    const KvResult r = kv.get(K_TOT, tot), ra = kv.get(K_A, a), rb = kv.get(K_B, b), rt = kv.get(K_TOP, top);
    valid_ = false;
    if (r == KvResult::Error || ra == KvResult::Error || rb == KvResult::Error || rt == KvResult::Error) return false;
    if (r == KvResult::NotFound) {
        // First start ever: nothing is there. An odometer that is missing beside the others is a loss, not a zero.
        if (ra == KvResult::Ok || rb == KvResult::Ok || rt == KvResult::Ok) return false;
        if (!kv.set(K_TOT, 0) || !kv.set(K_A, 0)) return false;
    }
    // Movement before NVS was read is already in the counters: add to them.
    odo_mm_ += packed_odo_mm(tot);
    engine_us_ += packed_engine_s(tot) * uint64_t(1'000'000);
    start_a_mm_ = a * 100 < packed_odo_mm(tot) ? a * 100 : packed_odo_mm(tot);
    start_b_mm_ = b * 100 < packed_odo_mm(tot) ? b * 100 : packed_odo_mm(tot);
    top_mph_ = float(top) / 10;
    saved_ = tot;
    saved_top_ = top;
    return valid_ = true;
}
void TotalsKeeper::update(int64_t now, uint64_t distance_mm, bool engine_on, float mph) {
    if (distance_mm != last_distance_) moved_us_ = now;
    if (distance_mm > last_distance_) odo_mm_ += distance_mm - last_distance_;
    last_distance_ = distance_mm;                         // a counter that restarted only moves the base
    const int64_t dt = now - last_us_;
    if (engine_on && last_us_ && dt > 0 && dt < 5'000'000) engine_us_ += uint64_t(dt);
    last_us_ = now;
    if (mph > top_mph_) top_mph_ = mph;
}
Totals TotalsKeeper::get() const {
    return {valid_, odo_mm_, odo_mm_ - start_a_mm_, odo_mm_ - start_b_mm_, uint32_t(engine_us_ / 1'000'000), top_mph_};
}
bool TotalsKeeper::save_due(int64_t now) const {
    if (!valid_ || frozen_ || !still(now)) return false;
    const uint64_t p = packed();
    return p >> 28 != saved_ >> 28 || uint32_t(top_mph_ * 10) > saved_top_ ||
           packed_engine_s(p) >= packed_engine_s(saved_) + ENGINE_SAVE_S;
}
bool TotalsKeeper::save_key_off(KvStore& kv) {
    if (!valid_ || frozen_) return true;
    const uint64_t p = packed();
    if (p == saved_) return true;
    if (!kv.set(K_TOT, p)) return false;
    saved_ = p;
    return true;
}
bool TotalsKeeper::save(KvStore& kv) {
    if (!save_key_off(kv)) return false;
    const uint64_t top = uint32_t(top_mph_ * 10);
    if (!valid_ || frozen_ || top == saved_top_) return true;
    if (!kv.set(K_TOP, top)) return false;
    saved_top_ = top;
    return true;
}
bool TotalsKeeper::reset_trip(KvStore& kv, bool trip_a) {
    if (!valid_) return false;
    (trip_a ? start_a_mm_ : start_b_mm_) = odo_mm_;
    if (trip_a) top_mph_ = 0;
    if (frozen_) return true;
    return save(kv) && kv.set(trip_a ? K_A : K_B, odo_mm_ / 100);   // odometer first: a start must never be ahead of it
}

Settings settings_read(KvStore& kv) {
    Settings s;
    for (int i = 0; i < int(SetId::Count); i++) {
        uint64_t v;
        if (kv.get(SETTING[i].key, v) != KvResult::Ok) continue;
        const int64_t x = int64_t(v);
        if (x == int32_t(x)) s.*SETTING[i].field = setting_valid(SetId(i), int32_t(x));
    }
    return s;
}
bool settings_write(KvStore& kv, const Settings& now, Settings& saved) {
    bool ok = true;
    for (const SettingInfo& i : SETTING) {
        if (now.*i.field == saved.*i.field) continue;
        if (kv.set(i.key, uint64_t(int64_t(now.*i.field)))) saved.*i.field = now.*i.field;
        else ok = false;
    }
    return ok;
}
}  // namespace dash
