#include "bike.h"
#include "sun.h"
using namespace dash;

TEST(sun_matches_published_sunrise_and_sunset) {
    // At the published minute the middle of the sun is 0.833 degrees below the horizon (refraction and radius)
    constexpr int64_t JUN21 = 1'718'928'000, DEC21 = 1'734'739'200;    // 2024, 00:00 UTC
    const auto at = [](int h, int m) { return h * 3600 + m * 60; };
    const struct { double lat, lon; int64_t t; } SUN[] = {
        {51.507, -0.128, JUN21 + at(3, 43)}, {51.507, -0.128, JUN21 + at(20, 21)},       // London
        {40.713, -74.006, DEC21 + at(12, 17)}, {40.713, -74.006, DEC21 + at(21, 32)},    // New York
        {-33.869, 151.209, DEC21 - 86400 + at(18, 41)}, {-33.869, 151.209, DEC21 + at(9, 5)},   // Sydney
    };
    for (const auto& s : SUN) CHECK_NEAR(sun_height_deg(s.lat, s.lon, s.t), -0.833, 0.25);
    CHECK_NEAR(sun_height_deg(51.507, -0.128, JUN21 + at(12, 2)), 90 - 51.507 + 23.44, 0.1);   // noon
    CHECK(sun_height_deg(70, 25, JUN21) > 0);             // midnight sun
}
TEST(night_fades_slowly_and_unknown_is_day) {
    Bike b;                                               // 45 N 122 W, 2027-01-15 08:00 UTC = midnight there
    Night n;
    b.in.set.night_dim = 1;
    b.each = [&] { n.step(b.in); };
    b.run(30);
    CHECK(g_dim_pct == 100);                              // no fix yet
    b.hz = 1;
    b.run(60);
    CHECK(g_dim_pct > 70 && g_dim_pct < 80);
    b.hz = 0;                                             // GPS lost: the place stays
    b.run(180);
    CHECK(g_dim_pct == 30);
    b.in.clock.utc_offset_us += 12 * 3'600'000'000LL;     // noon
    b.run(60);
    CHECK(g_dim_pct > 50 && g_dim_pct < 58);
    b.in.set.night_dim = 0;
    b.step();
    CHECK(g_dim_pct == 100);
    b.in.set.night_dim = 1;
    b.in.clock.valid = false;
    b.run(60);
    CHECK(g_dim_pct == 100);
}
