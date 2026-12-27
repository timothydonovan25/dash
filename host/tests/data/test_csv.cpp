#include <chrono>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>
#include "byte_queue.h"
#include "csv.h"
#include "test.h"
using namespace dash;

static std::string row(const RowInput& r) {
    char b[CSV_ROW_MAX];
    return std::string(b, size_t(csv_row(b, r)));
}
static RowInput full() {
    RowInput r{};
    r.t_us = 12'340'000;
    r.tach.rpm = 6543;
    r.lamps.lit = 3;
    r.speed.t_us = r.t_us - 500;
    r.speed.front = {41.256f, 1, 1, true};
    r.speed.rear = {42.0f, 1, 1, true};
    r.speed.fused_mph = 41.3f, r.speed.fused_sigma_mph = 0.4f, r.speed.fused_valid = true;
    r.speed.shown_mph = 41.256f, r.speed.shown_source = SpeedSource::Front;
    r.speed.rear_slip_pct = 1.7f;
    r.gear = {3, false};
    r.attitude.sample_us = r.t_us - 300, r.attitude.valid = true;
    r.attitude.lean_deg = -12.34f, r.attitude.pitch_deg = 2.04f;
    r.attitude.fwd_g = 0.1234f, r.attitude.lat_g = -0.05f, r.attitude.vert_g = 1.002f, r.attitude.airborne = true;
    r.gps.fix = true, r.gps.rx_us = r.t_us - 100'000;
    r.gps.lat_deg = 47.12345678, r.gps.lon_deg = -0.0000012;
    r.gps.speed_mph = 41.1f, r.gps.course_deg = 271.25f, r.gps.alt_ft = 1234.5f, r.gps.hdop = 0.9f, r.gps.sats = 11;
    r.gps.utc_ms = 1'798'000'000'120;
    r.power.kind = SupplyKind::Bike, r.power.volts = 14.123f;
    return r;
}
TEST(csv_header_is_exact) {
    CHECK(std::string(CSV_HEADER) ==
          "# RaceRender Data\nTime,Latitude,Longitude,MPH,RPM,X,Y,Lap,Heading,Gear,Lean,Pitch,GVert,LapTime,Sats,Flags,FrontMPH,RearMPH,GpsMPH,HDOP,GpsUtc,FusedMPH,FusedSigma,AltFt,HR,NavTurnFt,NavDestMi,LimitMPH,Volts,ShiftLamps,SlipPct,ThrottlePct,MapKpa,EngineTempF,IntakeTempF,InjRaw,FrontPsi,RearPsi,GpsPhone\n");
}
TEST(csv_row_is_exact) {
    CHECK(row(full()) ==
          "12.340,47.1234568,-0.0000012,41.26,6543,0.123,-0.050,0,271.3,3,-12.3,2.0,1.002,0,11,6,41.26,42.00,41.10,0.9,"
          "1798000000.120,41.30,0.40,1234.5,0,0,0,0,14.12,3,1.7,0,0,0,0,0,0,0,0\n");
}
TEST(csv_missing_is_zero_never_old) {
    RowInput r{};
    r.t_us = 5'001'000;
    r.gear.gear = -1;
    const std::string empty = row(r);
    CHECK(empty.rfind("5.001,0.0000000,0.0000000,0.00,0,", 0) == 0);
    std::string h = CSV_HEADER;
    h = h.substr(h.find('\n') + 1);
    const auto commas = [](const std::string& s) { int n = 0; for (char c : s) n += c == ','; return n; };
    CHECK(commas(empty) == 38 && commas(h) == 38);
    r = full();                                          // the same values, but everything stopped 3 s ago
    r.t_us += 3'000'000;
    const std::string s = row(r);
    CHECK(s == "15.340,0.0000000,0.0000000,0.00,6543,0.000,0.000,0,0.0,3,0.0,0.0,0.000,0,0,0,0.00,0.00,0.00,0.0,"
               "0.000,0.00,0.00,0.0,0,0,0,0,14.12,3,0.0,0,0,0,0,0,0,0,0\n");
    r = full();
    r.attitude.lean_deg = NAN, r.speed.rear_slip_pct = INFINITY;
    CHECK(row(r).find("nan") == std::string::npos && row(r).find("inf") == std::string::npos);
}
TEST(csv_row_fits_and_cost) {
    RowInput r = full();
    r.t_us = int64_t(1) << 52;
    r.speed.t_us = r.attitude.sample_us = r.gps.rx_us = r.t_us;
    r.speed.fused_mph = r.speed.shown_mph = r.speed.front.mph = r.speed.rear.mph = -1e14f;
    r.attitude.lean_deg = r.attitude.pitch_deg = r.attitude.fwd_g = r.attitude.lat_g = r.attitude.vert_g = -1e14f;
    r.gps.speed_mph = r.gps.course_deg = r.gps.alt_ft = r.gps.hdop = r.power.volts = r.speed.rear_slip_pct = r.speed.fused_sigma_mph = -1e14f;
    r.gps.lat_deg = r.gps.lon_deg = -9e9;
    CHECK(row(r).size() < size_t(CSV_ROW_MAX));
    r = full();
    char b[CSV_ROW_MAX];
    const auto t0 = std::chrono::steady_clock::now();
    int n = 0;
    for (int i = 0; i < 20000; i++) r.t_us += 1000, n += csv_row(b, r);
    const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / 20000;
    printf("  csv row %d bytes, %.0f ns (measured on the host, with sanitizers)\n", n / 20000, ns);
}
TEST(csv_rows_are_evenly_spaced) {
    RowClock c;
    uint32_t skip;
    CHECK(c.due(1000, 0, skip) == 0);
    int64_t last = 0;
    int rows = 0;
    for (int64_t t = 1'234'567; t < 11'234'567; t += 1300) {        // polled at uneven moments
        const int64_t r = c.due(t, 50, skip);
        if (!r) continue;
        CHECK(skip == 0 && r % 20'000 == 0 && t - r < 1300);
        if (last) CHECK(r - last == 20'000);
        last = r, rows++;
    }
    CHECK(rows == 500);
    CHECK(c.due(last + 100'000, 50, skip) == last + 100'000 && skip == 4);
    const int64_t r = c.due(last + 1'200'000, 10, skip);            // new rate: a new grid, nothing skipped
    CHECK(r == 0 && skip == 0 && c.next_us() % 100'000 == 0);
}
TEST(csv_file_names) {
    char b[48];
    log_path(b, sizeof b, 7, 0, 0, "csv");
    CHECK(!strcmp(b, "logs/s007.csv"));
    log_path(b, sizeof b, 1234, 1'798'329'600'000 - 1, 0, "tun");   // last millisecond of 2026-12-26 UTC
    CHECK(!strcmp(b, "logs/2026-12-26_s1234.tun"));
    log_path(b, sizeof b, 7, 1'798'329'600'000 - 1, 60, "csv");
    CHECK(!strcmp(b, "logs/2026-12-27_s007.csv"));
    log_path(b, sizeof b, 7, 1'835'395'200'000, 0, "csv");
    CHECK(!strcmp(b, "logs/2028-02-29_s007.csv"));
    log_path(b, sizeof b, 7, 1'772'323'200'000, 0, "csv");
    CHECK(!strcmp(b, "logs/2026-03-01_s007.csv"));
    log_path(b, sizeof b, 7, 1'798'761'600'000, 0, "csv");
    CHECK(!strcmp(b, "logs/2027-01-01_s007.csv"));
    CHECK(session_of("s007.csv") == 7 && session_of("2026-12-26_s1234.tun") == 1234 && session_of("S012.CSV") == 12);
    CHECK(session_of("setup.txt") == 0 && session_of("2026-12-26.csv") == 0 && session_of("s.csv") == 0);
}
// The storage task's view: write, fail, go back to the last safe byte.
TEST(queue_survives_card_stall_and_loss) {
    std::vector<uint8_t> mem(256 * 1024);
    ByteQueue q;
    q.init(mem.data(), uint32_t(mem.size()));
    std::string sent, file;
    size_t safe = 0;
    int dropped = 0;
    RowInput r = full();
    for (int tick = 0; tick < 50 * 60; tick++) {                    // 60 s at 50 Hz
        r.t_us += 20'000;
        const std::string s = row(r);
        if (q.push(s.data(), uint32_t(s.size()))) sent += s;
        else dropped++;
        const int sec = tick / 50;
        if (sec >= 10 && sec < 20) continue;                        // 10 s stall
        uint32_t n;
        const uint8_t* p = q.read_ptr(n);
        file.append(reinterpret_cast<const char*>(p), n);
        q.advance(n);
        if (tick == 1530) file.resize(safe), q.rewind();            // card lost everything since the sync
        else if (tick % 250 == 0) q.commit(), safe = file.size();
    }
    while (q.unread()) {
        uint32_t n;
        const uint8_t* p = q.read_ptr(n);
        file.append(reinterpret_cast<const char*>(p), n);
        q.advance(n);
    }
    CHECK(dropped == 0 && file == sent);
}
TEST(queue_full_is_refused_whole) {
    uint8_t mem[16];
    ByteQueue q;
    CHECK(!q.push("x", 1) && q.unread() == 0);                      // no memory: nothing fits
    q.init(mem, 16);
    CHECK(q.push("0123456789", 10) && !q.push("abcdefg", 7) && q.push("abcdef", 6));
    q.advance(12);
    CHECK(!q.push("x", 1));                                         // read, but not safe yet
    q.commit();
    CHECK(q.push("ghijkl", 6) && q.unread() == 10);
    uint32_t n;
    q.read_ptr(n);
    CHECK(n == 4);
    q.clear();
    CHECK(q.unread() == 0 && q.push("0123456789abcdef", 16));
}
TEST(tune_mark_layout_matches_the_host_tool) {
    const TuneMark m = tune_mark(0x1122334455667788);
    const uint8_t want[20] = {0x88, 0x77, 0x66, 0x55, 0xFF, 1, 'D', 'T', 'U', 'N', 20, 0, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11};
    CHECK(!memcmp(&m, want, 20));
}
