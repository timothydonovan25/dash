// The only file that touches NVS. Namespaces dn_tot, dn_cfg and dn_ride; the rest belongs to the old firmware.
#include <atomic>
#include <mutex>
#include "nvs.h"
#include "nvs_flash.h"
#include "dash/health.h"
#include "dash/parts.h"
#include "dash/settings.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "internal.h"
#include "totals.h"

namespace dash {
namespace {
struct Nvs : KvStore {
    nvs_handle_t h = 0;
    KvResult get(const char* key, uint64_t& v) override {
        if (!h) return KvResult::Error;
        const esp_err_t e = nvs_get_u64(h, key, &v);
        return e == ESP_OK ? KvResult::Ok : e == ESP_ERR_NVS_NOT_FOUND ? KvResult::NotFound : KvResult::Error;
    }
    bool set(const char* key, uint64_t v) override {
        return h && nvs_set_u64(h, key, v) == ESP_OK && nvs_commit(h) == ESP_OK;
    }
};
Nvs s_tot, s_cfg;
struct RideNvs final : Nvs {
    bool set(const char* key, uint64_t v) override { return !g_supply_failing && !rt_test_used() && Nvs::set(key, v); }
};
RideNvs s_ride;
// Held across a write as well: NVS would make the key-off save wait just as long, and the order stays right.
// FreeRTOS mutexes inherit priority, so the power task lifts the storage task.
std::mutex s_lock;
TotalsKeeper s_totals;
Settings s_saved;                        // what dn_cfg holds. Storage task only
uint32_t s_saved_seq;
std::atomic<uint32_t> s_reset;           // bit 0 trip A, bit 1 trip B

// Caller holds s_lock.
void update_locked() {
    const SpeedState v = g_speed.get();
    if (rt_test_used()) s_totals.stop_saving();
    s_totals.update(now_us(), v.distance_mm, g_tach.get().rpm > 0, v.shown_source == SpeedSource::None ? -1 : v.shown_mph);
}
void report(bool ok) {
    if (!s_totals.get().valid) health_set(Dev::Totals, DevState::Fault, Reason::ReadFailed);
    else health_set(Dev::Totals, ok ? DevState::Ok : DevState::Fault, ok ? Reason::None : Reason::WriteFailed);
}
}  // namespace

void storage_load() {
    // Any error leaves the handles 0: defaults, totals invalid, no writes. Never an erase.
    if (nvs_flash_init() == ESP_OK) {
        if (nvs_open("dn_cfg", NVS_READWRITE, &s_cfg.h) != ESP_OK) s_cfg.h = 0;
        if (nvs_open("dn_tot", NVS_READWRITE, &s_tot.h) != ESP_OK) s_tot.h = 0;
        if (nvs_open("dn_ride", NVS_READWRITE, &s_ride.h) != ESP_OK) s_ride.h = 0;
    }
    s_saved = settings_read(s_cfg);
    settings_load(s_saved);
    s_saved_seq = g_settings.seq();
    std::lock_guard<std::mutex> g(s_lock);
    s_totals.load(s_tot);
    g_totals.publish(s_totals.get());
    report(true);
}
void storage_poll() {
    bool still, ok = true;
    {
        std::lock_guard<std::mutex> g(s_lock);
        update_locked();
        const uint32_t reset = s_reset.exchange(0);
        if (reset & 1) ok &= s_totals.reset_trip(s_tot, true);
        if (reset & 2) ok &= s_totals.reset_trip(s_tot, false);
        const int64_t now = now_us();
        still = s_totals.still(now);
        if (s_totals.save_due(now)) ok &= s_totals.save(s_tot);
        g_totals.publish(s_totals.get());
        report(ok);
    }
    if (!still || !s_cfg.h || g_supply_failing) return;
    Settings now;
    const uint32_t seq = g_settings.read(now);
    if (seq != s_saved_seq && settings_write(s_cfg, now, s_saved)) s_saved_seq = seq;
}
bool storage_save_key_off() {
    std::lock_guard<std::mutex> g(s_lock);
    update_locked();
    return s_totals.save_key_off(s_tot);
}
KvStore& ride_store() { return s_ride; }
bool storage_get(const char* key, uint64_t& v) { return s_tot.get(key, v) == KvResult::Ok; }
bool storage_set(const char* key, uint64_t v) { return s_tot.set(key, v); }

void data_command(DataCommand c) { s_reset.fetch_or(c == DataCommand::ResetTripA ? 1 : 2); }
}  // namespace dash
