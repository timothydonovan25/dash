// The holding queue between the row clock and the text: every row once, in order, in the right lap.
#include <memory>
#include <string>
#include <vector>
#include "lap_rows.h"
#include "test.h"
using namespace dash;

namespace {
struct Log {
    std::unique_ptr<RowInput[]> mem{new RowInput[LapRows::ROWS]{}};
    LapRows q;
    std::vector<std::string> lines;
    int64_t now = 0, decided = INT64_MAX, longest = 0;
    int rows = 0, taken = 0;
    explicit Log(bool memory = true) { q.init(memory ? mem.get() : nullptr); }
    void row(int64_t t) {
        RowInput r{};
        r.t_us = now = t;
        q.add(r);
        taken++;
        drain();
    }
    void drain() {
        char b[CSV_ROW_MAX];
        while (const int n = q.next(b, now, decided)) {
            lines.emplace_back(b, size_t(n - 1));
            if (!q.next_is_row()) continue;
            rows++;
            longest = std::max(longest, now - int64_t(std::stod(lines.back()) * 1e6 + 0.5));
        }
    }
    static std::string col(const std::string& s, int n) {
        size_t a = 0;
        while (n--) a = s.find(',', a) + 1;
        return s.substr(a, s.find(',', a) - a);
    }
};
}  // namespace

TEST(lap_line_text) {
    char b[CSV_ROW_MAX];
    CHECK(std::string(b, size_t(csv_lap(b, 0, 163'084))) == "# Lap 0: 00:02:43.08\n");
    CHECK(std::string(b, size_t(csv_lap(b, 65535, 7'199'996))) == "# Lap 65535: 02:00:00.00\n");
}
TEST(lap_rows_without_a_line_hold_nothing) {
    Log l;
    for (int i = 1; i < 100; i++) {
        l.row(i * 20'000);
        CHECK(l.rows == i);
        RowInput r{};
        r.t_us = i * 20'000;
        char b[CSV_ROW_MAX];
        CHECK(l.lines.back() + "\n" == std::string(b, size_t(csv_row(b, r))));
    }
}
TEST(lap_rows_right_place_at_1_hz_with_a_lost_fix) {
    // Fixes each second, known 0.2 s later; the one at 5 s is lost. Crossings at 2.505 and 4.700
    Log l;
    for (int64_t t = 100'000; t <= 9'000'000; t += 100'000) {
        l.now = t;
        if (t % 1'000'000 == 200'000 && t != 5'200'000) {
            const int64_t fix = t - 200'000;
            if (fix == 3'000'000) l.q.event({LapEvent::Start, 7, 0, 2'505'000});
            if (fix == 6'000'000) l.q.event({LapEvent::Finish, 7, 2195, 4'700'000});
            if (fix == 8'000'000) l.q.event({LapEvent::Stop, 8, 0, 7'000'000});
            l.decided = fix;
        }
        l.row(t);
    }
    CHECK(l.longest <= LapRows::HOLD_US);
    l.now += 3'000'000;
    l.drain();
    CHECK(l.rows == 90 && l.lines.size() == 91);
    int64_t last = 0;
    for (size_t i = 0; i < l.lines.size(); i++) {
        const std::string& s = l.lines[i];
        if (s[0] == '#') {
            CHECK(s == "# Lap 7: 00:00:02.20" && Log::col(l.lines[i - 1], 0) == "4.600" && Log::col(l.lines[i + 1], 0) == "4.700");
            continue;
        }
        const int64_t t = int64_t(std::stod(s) * 1000 + 0.5);
        CHECK(t == last + 100);
        last = t;
        const std::string lap = Log::col(s, 7), time = Log::col(s, 13), flags = Log::col(s, 15);
        if (t < 2505 || t >= 7000) CHECK(lap == "0" && time == "0" && flags == "0");
        else if (t < 4700) CHECK(lap == "7" && flags == "8" && std::fabs(std::stod(time) * 1000 - double(t - 2505)) < 0.6);
        else CHECK(lap == "8" && flags == "8" && std::fabs(std::stod(time) * 1000 - double(t - 4700)) < 0.6);
    }
}
TEST(lap_rows_gps_lost_for_good) {
    Log l;
    l.decided = 1'000'000;                                // and never again
    for (int64_t t = 1'000'000; t < 10'000'000; t += 20'000) l.row(t);
    CHECK(l.longest <= LapRows::HOLD_US + 20'000 && l.taken - l.rows <= 125);
    l.decided = INT64_MAX;                                // the lap timer notices
    l.drain();
    CHECK(l.rows == l.taken);
    l.q.event({LapEvent::Stop, 0, 0, 5'000'000});         // late: from the next row on
    l.row(10'000'000);
    CHECK(l.rows == l.taken);
}
TEST(lap_rows_an_hour_at_50_hz) {
    Log l;
    uint16_t lap = 0;
    int finished = 0;
    for (int64_t i = 1; i <= 3600 * 50; i++) {
        const int64_t t = i * 20'000;
        l.now = t;
        if (i % 50 == 10) {                               // a fix per second, 0.2 s late
            const int64_t fix = t - 200'000;
            const bool line = i / 50 % 600 >= 20;         // the line is cleared and set now and then
            if (i / 50 % 60 == 30 && line) {
                l.q.event({finished ? LapEvent::Finish : LapEvent::Start, lap, 60'000, fix - 333'333});
                if (finished++) lap++;
            }
            l.decided = line ? fix : INT64_MAX;
        }
        l.row(t);
        if (l.lines.size() > 1000) l.lines.clear();
    }
    l.decided = INT64_MAX;
    l.drain();
    CHECK(l.rows == l.taken && l.taken == 180'000 && lap == finished - 1);
}
TEST(lap_rows_without_memory_and_log_off) {
    Log l(false);
    l.decided = 0;
    l.q.event({LapEvent::Start, 0, 0, 100'000});
    l.row(50'000);
    l.row(150'000);
    CHECK(l.rows == 2 && Log::col(l.lines[1], 13) == "0.050");
    Log off;                                              // laps go by while nothing is logged: no old lines later
    for (uint16_t i = 0; i < 100; i++) {
        CHECK(off.q.wants_event());
        off.q.event({i ? LapEvent::Finish : LapEvent::Start, uint16_t(i ? i - 1 : 0), 1000, (i + 1) * 1'000'000});
        off.q.no_rows();
    }
    off.row(100'500'000);
    CHECK(off.lines.size() == 1 && Log::col(off.lines[0], 7) == "99" && Log::col(off.lines[0], 13) == "0.500");
}
