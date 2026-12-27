#include <map>
#include <string>
#include "test.h"
#include "totals.h"
using namespace dash;

struct FakeKv final : KvStore {
    std::map<std::string, uint64_t> m;
    std::string bad;                 // this key fails to read
    bool fail_writes = false;
    int writes = 0;
    KvResult get(const char* k, uint64_t& v) override {
        if (bad == k || bad == "*") return KvResult::Error;
        auto i = m.find(k);
        if (i == m.end()) return KvResult::NotFound;
        v = i->second;
        return KvResult::Ok;
    }
    bool set(const char* k, uint64_t v) override {
        if (fail_writes) return false;
        writes++;
        m[k] = v;
        return true;
    }
};
static constexpr int64_t S = 1'000'000;

TEST(totals_first_start_and_save_at_stop) {
    FakeKv kv;
    TotalsKeeper t;
    CHECK(t.load(kv) && t.get().valid && t.get().odo_mm == 0);
    kv.writes = 0;
    uint64_t d = 0;
    int64_t now = 0;
    for (int i = 0; i < 200; i++) t.update(now += S / 2, d += 5000, true, 22.4f);   // 100 s, 1 km
    CHECK(!t.save_due(now));                                    // moving: no flash write
    t.update(now += 2 * S, d, true, 0);
    CHECK(t.save_due(now) && t.save(kv) && kv.writes == 2 && !t.save_due(now));
    TotalsKeeper u;
    CHECK(u.load(kv));
    CHECK(u.get().odo_mm == 1'000'000 && u.get().trip_a_mm == 1'000'000 && u.get().engine_s == 101);
    CHECK_NEAR(u.get().top_mph, 22.4, 0.11);
    kv.writes = 0;
    CHECK(u.save_key_off(kv) && kv.writes == 0);                // nothing new: no write at key-off
    for (int i = 0; i < 122; i++) u.update(now += S / 2, 0, true, 0);
    CHECK(u.save_due(now));                                     // idling: engine time once a minute
}
TEST(totals_failed_read_never_writes) {
    for (const char* bad : {"tot", "trip_a", "trip_b", "top", "*"}) {
        FakeKv kv;
        kv.m = {{"tot", totals_pack(5'000'000, 77)}, {"trip_a", 100}};
        const auto before = kv.m;
        kv.bad = bad;
        TotalsKeeper t;
        CHECK(!t.load(kv) && !t.get().valid);
        t.update(S, 0, true, 10);
        t.update(10 * S, 99999, true, 10);
        t.update(20 * S, 99999, true, 10);
        CHECK(!t.save_due(20 * S));
        t.save(kv), t.save_key_off(kv), t.reset_trip(kv, true);
        CHECK(kv.m == before);
    }
    FakeKv kv;                                                  // odometer entry gone, others there
    kv.m = {{"trip_a", 100}};
    TotalsKeeper t;
    CHECK(!t.load(kv) && kv.writes == 0);
}
TEST(totals_trip_reset_and_counter_restart) {
    FakeKv kv;
    TotalsKeeper t;
    t.load(kv);
    t.update(S, 12'345, false, 50);
    CHECK(t.reset_trip(kv, true));
    CHECK(t.get().trip_a_mm == 0 && t.get().trip_b_mm == 12'345 && t.get().top_mph == 0);
    TotalsKeeper u;
    CHECK(u.load(kv) && u.get().trip_a_mm == 0 && u.get().odo_mm == 12'300 && u.get().top_mph == 0);
    t.update(2 * S, 100, false, 0);                             // counter restarted: no jump, never backwards
    CHECK(t.get().odo_mm == 12'345);
    t.update(3 * S, 1100, false, 0);
    CHECK(t.get().odo_mm == 13'345 && t.get().trip_a_mm == 1000);
    kv.m["trip_b"] = 999'999;                                   // a start ahead of the odometer is not a huge trip
    CHECK(u.load(kv) && u.get().trip_b_mm < 100'000);
}
TEST(totals_trips_go_on_after_a_restart) {
    FakeKv kv;
    kv.m = {{"tot", totals_pack(5'000'000, 60)}, {"trip_a", 20'000}, {"trip_b", 30'000}, {"top", 555}};
    TotalsKeeper t;
    CHECK(t.load(kv) && t.get().trip_a_mm == 3'000'000 && t.get().trip_b_mm == 2'000'000);
    CHECK_NEAR(t.get().top_mph, 55.5, 0.01);
    t.update(S, 0, false, 0);
    CHECK(!t.save_due(9 * S));
    t.update(2 * S, 0, false, 60);                              // only the top speed is new
    CHECK(t.save_due(9 * S) && t.save(kv) && kv.m["top"] == 600);
    FakeKv dead;                                                // first start on a flash that takes no writes
    dead.fail_writes = true;
    TotalsKeeper u;
    CHECK(!u.load(dead) && !u.get().valid);
}
TEST(totals_moved_before_load_and_test_signal) {
    FakeKv kv;
    kv.m = {{"tot", totals_pack(1'000'000, 3600)}, {"trip_a", 0}};
    TotalsKeeper t;
    t.update(S, 500, false, 0);
    CHECK(t.load(kv) && t.get().odo_mm == 1'000'500 && t.get().engine_s == 3600);
    t.stop_saving();
    t.update(2 * S, 900'000, true, 99);
    CHECK(!t.save_due(9 * S) && t.save(kv) && t.save_key_off(kv) && kv.writes == 0);
}
TEST(totals_failed_write_is_retried) {
    FakeKv kv;
    TotalsKeeper t;
    t.load(kv);
    t.update(S, 5000, false, 0);
    kv.fail_writes = true;
    CHECK(!t.save(kv) && t.save_due(9 * S));
    kv.fail_writes = false;
    CHECK(t.save(kv) && packed_odo_mm(kv.m["tot"]) == 5000);
}
TEST(totals_pack_limits) {
    const uint64_t p = totals_pack(4'000'000'000'000, 200'000'000);   // 4 million km, 55,000 h
    CHECK(packed_odo_mm(p) == 4'000'000'000'000 && packed_engine_s(p) == 200'000'000);
}
TEST(settings_storage) {
    FakeKv kv;
    kv.m = {{"first_lamp_rpm", 99999}, {"lead_ms", uint64_t(-5)}, {"log_hz", 12}, {"gear1", uint64_t(1) << 40},
            {"lean_zero_cdeg", uint64_t(-300)}};
    kv.bad = "gear2";
    Settings s = settings_read(kv);
    CHECK(s.first_lamp_rpm == 14000 && s.lead_ms == 0 && s.log_hz == 10);
    CHECK(s.gear1 == 420 && s.gear2 == 290 && s.lean_zero_cdeg == -300);
    Settings now = s;
    now.log_hz = 50;
    now.pitch_zero_cdeg = -70;
    CHECK(settings_write(kv, now, s) && kv.writes == 2 && s.log_hz == 50);
    CHECK(settings_write(kv, now, s) && kv.writes == 2);
    kv.fail_writes = true;
    now.lead_ms = 100;
    CHECK(!settings_write(kv, now, s) && s.lead_ms == 0);
    CHECK(settings_read(kv).pitch_zero_cdeg == -70);
}
