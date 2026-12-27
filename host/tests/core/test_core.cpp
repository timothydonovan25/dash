#include <atomic>
#include <memory>
#include <thread>
#include "dash/health.h"
#include "dash/latency.h"
#include "dash/ride.h"
#include "dash/ring.h"
#include "dash/settings.h"
#include "dash/time.h"
#include "dash/topic.h"
#include "dash/topics.h"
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
TEST(geo_distance_bearing_and_date_line) {
    const Local e = geo_local(42, -71, 42, -70.99), s = geo_local(42, -71, 41.99, -71);
    CHECK(std::fabs(geo_distance_m(e) - 826.3f) < 1 && std::fabs(geo_bearing_deg(e) - 90) < 0.01f);
    CHECK(std::fabs(geo_distance_m(s) - 1112) < 1 && std::fabs(geo_bearing_deg(s) - 180) < 0.01f);
    CHECK(std::fabs(geo_local(0, 179.999, 0, -179.999).x_m - 222.4f) < 1);
}
TEST(trace_grows_halves_and_restarts) {
    auto buf = std::make_unique<TracePoint[]>(Trace::CAP), out = std::make_unique<TracePoint[]>(Trace::CAP);
    Trace t;
    Trace::View v{};
    t.add(42, -71);                                                 // no buffer: nothing happens
    CHECK(t.copy(out.get(), v) && v.count == 0);
    t.init(buf.get(), 1, 5);
    t.restart(42, -71);
    auto north = [&](int i) { t.add(42 + i * 10 / M_PER_DEG, -71); };   // 10 m per point
    north(0), north(0), north(1);
    CHECK(t.copy(out.get(), v) && v.count == 2 && out[1].y == 10 && out[1].x == 0 && v.lat0 == 42);
    const uint32_t before = v.generation;
    for (int i = 2; i < int(Trace::CAP); i++) north(i);
    CHECK(t.copy(out.get(), v) && v.count == Trace::CAP && v.generation == before);   // only the tail was copied
    north(int(Trace::CAP));
    CHECK(t.copy(out.get(), v) && v.count == Trace::CAP / 2 + 1 && v.generation != before);
    CHECK(out[1].y == 20 && out[v.count - 1].y == int(Trace::CAP) * 10);
    t.restart(43, -71);
    CHECK(t.copy(out.get(), v) && v.count == 0 && v.lat0 == 43);
}
TEST(trace_copy_never_shows_a_torn_line) {                          // x == y in every good point
    auto buf = std::make_unique<TracePoint[]>(Trace::CAP), out = std::make_unique<TracePoint[]>(Trace::CAP);
    static Trace t;
    t.init(buf.get(), 1, 0);
    t.restart(0, 0);
    std::atomic<bool> stop{false};
    std::thread w([&] {
        for (int i = 0; !stop; i = (i + 1) % 30000) {
            if (!i) t.restart(0, 0);
            t.add(i / M_PER_DEG, i / M_PER_DEG);
        }
    });
    Trace::View v{};
    for (int i = 0; i < 20000; i++) {
        if (!t.copy(out.get(), v)) continue;
        for (uint32_t k = 1; k < v.count; k++)
            if (out[k].x != out[k].y || out[k].x < out[k - 1].x) { CHECK(!"torn"); i = 20000; break; }
    }
    stop = true;
    w.join();
}
TEST(ride_input_takes_commands_and_new_fixes_once) {
    static RideInput in;
    ride_command(RideCommand::SetLine);
    ride_command(RideCommand::ClearWaypoint + WaypointId::Mark);
    g_gps.publish({});
    host_set_time_us(5'000);
    ride_input_read(in);
    CHECK(in.has(RideCommand::SetLine) && in.has(RideCommand::ClearWaypoint + WaypointId::Mark) && !in.has(RideCommand::ArmLap));
    CHECK(in.gps_new && in.now_us == 5'000 && in.gear.gear == -1 && in.set.line_half_ft == 50);
    ride_input_read(in);
    CHECK(!in.gps_new && !in.commands);
}
