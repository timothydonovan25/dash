#include <atomic>
#include <thread>
#include "dash/health.h"
#include "dash/latency.h"
#include "dash/ring.h"
#include "dash/settings.h"
#include "dash/topic.h"
#include "test.h"
using namespace dash;

TEST(latency_buckets_cover_and_increase) {
    for (uint32_t v = 0; v < 2'000'000; v = v < 5000 ? v + 1 : v + v / 97) {
        const int b = LatencyHist::bucket(v);
        CHECK(b >= 0 && b < LatencyHist::BUCKETS);
        CHECK(LatencyHist::upper_us(b) >= v);                       // never better than the truth
        CHECK(LatencyHist::upper_us(b) <= v + v / 8 + 1);           // and at most 12.5 % worse
        CHECK(b == 0 || LatencyHist::upper_us(b - 1) < v);
    }
}
TEST(latency_percentiles) {
    LatencyHist h;
    CHECK(h.summary().count == 0 && h.summary().p99_us == 0);
    for (int i = 1; i <= 1000; i++) h.record(i);
    h.record(-5);                                                   // clamped to 0
    auto s = h.summary();
    CHECK(s.count == 1001 && s.max_us == 1000);
    CHECK(s.p50_us >= 500 && s.p50_us <= 563);
    CHECK(s.p99_us >= 990 && s.p99_us <= 1000);
    h.record(int64_t(1) << 40);                                     // a stall: lands in the last bucket
    CHECK(h.summary().max_us == 0x7fffffff);
    h.reset();
    h.record(100);
    s = h.summary();
    CHECK(s.count == 1 && s.p50_us == 100 && s.p99_us == 100 && s.max_us == 100);
}
struct Pair { int64_t a, b[6]; };
TEST(topic_never_tears) {
    static Topic<Pair> t;
    CHECK(t.seq() == 0 && t.get().a == 0);
    std::atomic<bool> stop{false};
    std::thread w([&] { for (int64_t i = 1; !stop; i++) t.publish({i, {i, i, i, i, i, i}}); });
    int64_t last = 0;
    for (int i = 0; i < 300000; i++) {
        Pair p;
        t.read(p);
        if (p.a != p.b[0] || p.a != p.b[5] || p.a < last) { CHECK(!"torn or backwards"); break; }
        last = p.a;
    }
    stop = true;
    w.join();
}
TEST(ring_order_and_full) {
    static Ring<int, 4> r;
    int v;
    CHECK(!r.pop(v));
    for (int i = 0; i < 4; i++) CHECK(r.push(i));
    CHECK(!r.push(9));
    for (int i = 0; i < 4; i++) CHECK(r.pop(v) && v == i);
    static Ring<int, 64> q;
    std::thread w([] { for (int i = 0; i < 100000;) if (q.push(i)) i++; });
    for (int i = 0; i < 100000;) if (q.pop(v)) { if (v != i) { CHECK(v == i); break; } i++; }
    w.join();
}
TEST(settings_defaults_limits_steps) {
    CHECK(g_settings.get().first_lamp_rpm == 6000 && g_settings.get().gear5 == 130);
    settings_set(SetId::lamp_pct, 500);
    CHECK(g_settings.get().lamp_pct == 100);
    settings_set(SetId::log_hz, 30);
    CHECK(g_settings.get().log_hz == 25);
    CHECK(setting_step(SetId::log_hz, 10, 1) == 25 && setting_step(SetId::log_hz, 0, -1) == 0);
    CHECK(setting_step(SetId::first_lamp_rpm, 6000, -2) == 5800);
    Settings bad;
    bad.front_magnets = 0;                                          // would divide by zero
    settings_load(bad);
    CHECK(g_settings.get().front_magnets == 1 && g_settings.get().log_hz == 10);
}
TEST(health_counts_transitions) {
    health_set(Dev::Imu, DevState::Fault, Reason::NoReply);
    health_set(Dev::Imu, DevState::Fault, Reason::Timeout);
    CHECK(health_get(Dev::Imu).faults == 1 && health_get(Dev::Imu).reason == Reason::Timeout);
    health_set(Dev::Imu, DevState::Ok);
    health_set(Dev::Imu, DevState::Fault, Reason::NoReply);
    CHECK(health_get(Dev::Imu).faults == 2 && health_get(Dev::Lamps).state == DevState::Starting);
}
