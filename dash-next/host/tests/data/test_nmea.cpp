#include <cstdlib>
#include <cstring>
#include <string>
#include "nmea.h"
#include "test.h"
using namespace dash;

static std::string nmea(const std::string& body) {
    uint8_t c = 0;
    for (char x : body) c ^= uint8_t(x);
    char t[8];
    snprintf(t, sizeof t, "*%02X\r\n", c);
    return "$" + body + t;
}
static std::string rmc(const char* time, const char* date = "261226", char status = 'A', const char* talker = "GN") {
    return nmea(std::string(talker) + "RMC," + time + "," + status + ",4807.0380,N,01131.0000,W,22.40,084.4," + date + ",,,A");
}
static std::string gga(const char* time, const char* talker = "GN") {
    return nmea(std::string(talker) + "GGA," + time + ",4807.0380,N,01131.0000,W,1,08,0.9,545.4,M,46.9,M,,");
}
static int feed(Nmea& n, const std::string& s, int64_t t) {
    int epochs = 0;
    for (char c : s) epochs += n.byte(c, t);
    return epochs;
}
static constexpr int64_t S = 1'000'000;
static constexpr int64_t NOON = 1'798'243'200'000 + 12 * 3'600'000;   // 2026-12-26 12:00 UTC in ms

TEST(nmea_epoch) {
    for (const char* talker : {"GP", "GN"}) {
        Nmea n;
        CHECK(feed(n, gga("120000.000", talker), 5 * S) == 0);
        CHECK(feed(n, rmc("120000.000", "261226", 'A', talker), 5 * S + 9) == 1);
        const GpsState& s = n.state();
        CHECK(s.fix && s.rx_us == 5 * S + 9 && s.sats == 8 && s.sentences == 2 && s.bad_checksums == 0);
        CHECK_NEAR(s.lat_deg, 48.1173, 1e-7);
        CHECK_NEAR(s.lon_deg, -11.5166667, 1e-6);
        CHECK_NEAR(s.speed_mph, 25.777, 0.01);
        CHECK_NEAR(s.alt_ft, 1789.4, 0.1);
        CHECK_NEAR(s.course_deg, 84.4, 0.01);
        CHECK(s.utc_ms == NOON);
        CHECK(feed(n, rmc("120000.100"), 6 * S) == 0 && feed(n, gga("120000.100"), 6 * S) == 1);   // the other order
        CHECK(n.state().rate_hz == 10);
    }
}
TEST(nmea_bad_input) {
    Nmea n;
    std::string s = gga("120000.000");
    s[20] ^= 1;
    CHECK(feed(n, s, S) == 0 && n.good() == 0);
    CHECK(feed(n, rmc("120000.000"), S) == 0);                       // half an epoch is not published
    const std::string cut = rmc("120001.000");
    CHECK(feed(n, cut.substr(0, 30) + gga("120001.000"), S) == 0);   // truncated, next line follows at once
    CHECK(feed(n, rmc("120001.000").substr(0, 60) + "\r\n", S) == 0);
    CHECK(feed(n, "$" + std::string(500, 'A') + "\r\n$\r\n$*\r\n$*0\r\n\xff\xfe$GNRMC*zz\r\n", S) == 0);
    CHECK(feed(n, nmea("GNRMC") + nmea("GNRMC,,,,,,,,,") + nmea("GNGGA,,,,,,,,,") + nmea("GN") + nmea("PMTK001,220,3"), S) == 1);
    CHECK(!n.state().fix && n.state().utc_ms == 0);
    CHECK(feed(n, gga("120002.000") + rmc("120002.000"), S) == 1 && n.state().fix);
}
TEST(nmea_no_fix_and_loss) {
    Nmea n;
    CHECK(feed(n, gga("000010.000") + rmc("000010.000", "060180", 'V'), S) == 1);
    CHECK(!n.state().fix && n.state().utc_ms == 0 && !n.clock().valid());
    feed(n, gga("120000.000") + rmc("120000.000"), 2 * S);
    CHECK(!n.expire(4 * S) && gps_fresh(n.state(), 4 * S));          // one missed second at 1 Hz is normal
    CHECK(n.expire(5 * S) && !n.state().fix && !n.expire(6 * S));
    CHECK(n.clock().valid());                                        // the clock carries on
}
TEST(nmea_midnight) {
    Nmea n;
    feed(n, gga("235959.900") + rmc("235959.900", "311226"), 10 * S);
    const int64_t a = n.state().utc_ms;
    feed(n, gga("000000.000") + rmc("000000.000", "010127"), 10 * S + 100'000);
    CHECK(n.state().utc_ms - a == 100 && n.state().rate_hz == 10);
}
TEST(clock_mapping_with_jitter_and_drift) {
    ClockMap c;
    srand(1);
    const int64_t base = NOON * 1000;
    double worst = 0;
    for (int i = 0; i < 36000; i++) {                                // 1 h at 10 Hz, the P4 clock runs 10 ppm fast
        const int64_t utc = i * 100'000LL, p4 = 7 * S + utc + utc / 100'000;
        const int64_t delay = 60'000 + (rand() % 100 ? rand() % 20'000 : 150'000);
        c.add(base + utc, p4 + delay);
        const double err = double(c.offset_us() - (base + utc - p4 - 60'000));
        if (i > 100 && std::fabs(err) > worst) worst = std::fabs(err);
    }
    printf("  clock error beyond the constant delay: worst %.0f us (computed, 20 ms jitter)\n", worst);
    CHECK(worst < 3000);
    const int64_t before = c.offset_us();
    for (int i = 0; i < 6; i++) c.add(base + 3'700 * S + i * 100'000 - 2 * S, 7 * S + 3'700 * S + i * 100'000);   // UTC corrected by -2 s
    CHECK(c.offset_us() < before - S);
}
// A receiver with a baud rate of its own, deaf or not.
struct Module {
    uint32_t baud = 9600, port = 0;
    bool deaf = false, only_rate_deaf = false;
    int hz = 1, lost = 0;
    int64_t next = 0;
    uint32_t good = 0;
    uint8_t rate = 0;
    int bauds_tried = 0;
    void run(GpsLink& l, int64_t& now, int seconds) {
        for (const int64_t end = now + seconds * S; now < end; now += 50'000) {
            while (next <= now) {
                next += S / hz;
                if (port == baud) good += 2, rate = uint8_t(hz);
            }
            const auto a = l.step(now, good, rate);
            if (a.send && port == baud && !deaf) {
                if (strstr(a.send, "PMTK251,115200")) baud = 115200;
                else if (strstr(a.send, "PMTK220,100") && lost-- <= 0) hz = 10;
            }
            if (a.baud) port = a.baud, bauds_tried++;
        }
    }
};
TEST(gps_link_cold_start) {
    Module m;
    GpsLink l;
    int64_t now = S;
    m.run(l, now, 5);
    CHECK(m.baud == 115200 && m.port == 115200 && m.hz == 10 && l.locked());
    m.baud = 9600, m.hz = 1;                                         // it lost power
    m.run(l, now, 12);
    CHECK(m.port == 115200 && m.hz == 10);
}
TEST(gps_link_already_fast_and_lost_command) {
    Module m;
    m.baud = 115200, m.lost = 1;
    GpsLink l;
    int64_t now = S;
    m.run(l, now, 20);
    CHECK(m.port == 115200 && m.hz == 10);
}
TEST(gps_link_deaf_module_stays) {
    Module m;
    m.deaf = true;
    GpsLink l;
    int64_t now = S;
    m.run(l, now, 20);
    CHECK(m.port == 9600 && l.locked());
    const int tried = m.bauds_tried;
    m.run(l, now, 60);
    CHECK(m.bauds_tried == tried && m.port == 9600);                 // no more experiments
}
TEST(gps_link_other_rates) {
    for (uint32_t b : {38400u, 57600u, 4800u}) {
        Module m;
        m.baud = b;
        GpsLink l;
        int64_t now = S;
        m.run(l, now, 16);
        CHECK(m.port == 115200 && m.hz == 10);
    }
}
