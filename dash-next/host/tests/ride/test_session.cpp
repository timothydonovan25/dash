#include "bike.h"
#include "session.h"
using namespace dash;

TEST(session_counts_distance_time_and_jumps) {
    Bike b;
    Session s;
    b.each = [&] { s.step(b.in); };
    b.run(10);                                            // standing is not riding time
    b.to_mph(40, 4);
    b.run(60);
    b.to_mph(0, -5);
    b.run(30);
    const SessionState& x = s.state();
    CHECK_NEAR(x.distance_mi, b.d / 1609.344, 0.001);
    CHECK_NEAR(x.riding_s, 60 + 17.88 / 4 + 17.88 / 5, 1.5);
    CHECK_NEAR(x.avg_mph, x.distance_mi * 3600 / (60 + 8.05), 0.5);
    CHECK_NEAR(x.top_mph, 40, 0.2);
    CHECK(!x.alt_known);
    for (int i = 0; i < 3; i++) {
        b.in.attitude.airborne = true;
        b.run(0.4);
        b.in.attitude.airborne = false;
        b.run(1);
    }
    CHECK(x.jumps == 3);
}
TEST(session_altitude_needs_a_good_fix) {
    Bike b;
    Session s;
    b.hz = 1;
    b.each = [&] { s.step(b.in); };
    b.in.gps.alt_ft = 500;
    b.run(5);
    b.in.gps.alt_ft = 650;
    b.run(5);
    b.each = [&] { b.in.gps.hdop = 9; b.in.gps.alt_ft = -3000; s.step(b.in); };
    b.run(5);
    CHECK_NEAR(s.state().alt_ft, 650, 0);
    CHECK_NEAR(s.state().alt_min_ft, 500, 0);
    CHECK_NEAR(s.state().alt_max_ft, 650, 0);
}
TEST(trip_map_follows_the_ride_and_ignores_standstill) {
    static TracePoint buf[Trace::CAP], out[Trace::CAP];
    g_trip_trace.init(buf, tune::TRIP_UNIT_M, tune::TRIP_STEP_M);
    Bike b;
    b.lon = 179.9995;                                     // across the date line
    b.hz = 10;
    b.course = 90;
    Session s;
    b.each = [&] { if (b.in.gps.lon_deg > 180) b.in.gps.lon_deg -= 360; s.step(b.in); };
    b.run(5);
    b.each = [&] { b.in.gps.lat_deg += 0.0002 * (b.in.now_us / 100'000 % 2); s.step(b.in); };
    b.run(10);                                            // 22 m of noise at rest
    Trace::View v{};
    CHECK(g_trip_trace.copy(out, v) && v.count == 1);
    b.each = [&] { if (b.in.gps.lon_deg > 180) b.in.gps.lon_deg -= 360; s.step(b.in); };
    b.to_mph(30, 4);
    b.run(60);
    CHECK(g_trip_trace.copy(out, v));
    CHECK_NEAR(out[v.count - 1].x * 4, b.d, 20);
    CHECK_NEAR(out[v.count - 1].y, 0, 1);
    CHECK_NEAR(v.count, b.d / 13.4, 12);
}
