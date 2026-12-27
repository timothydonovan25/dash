#include <initializer_list>
#include <vector>
#include "scan.h"
#include "test.h"
using namespace dash;

TEST(scan_clock_learns_the_real_period) {
    ScanClock c;
    CHECK(c.row(1000) == -1);
    int64_t t = 1'000'000;
    for (int i = 0; i < 200; i++) c.te(t += 16'500 * (1 + i % 3));   // 3.7 % fast, some edges not seen
    CHECK_NEAR(c.period_us(), 16'500, 20);
    CHECK(c.row(t) == -1);                                            // blanking comes first
    const double line = 16'500.0 / ScanClock::LINES;
    CHECK_NEAR(c.row(t + int64_t(line * (ScanClock::BLANK + 240))), 240, 1);
    CHECK_NEAR(c.row(t + 16'500 + int64_t(line * (ScanClock::BLANK + 10))), 10, 2);
    CHECK(c.row(t + 1'000'000) == -1);                                // TE is gone
    c.te(t + 1'000'000), c.te(t + 1'000'000);                         // comes back, repeated stamp
    CHECK_NEAR(c.period_us(), 16'500, 20);
    c.te(int64_t(1) << 40);                                           // one corrupt stamp must not stick
    CHECK(c.row(t + 1'000'100) == -1);
    c.te(t + 1'000'000);
    CHECK(c.row(t + 1'000'000 + 8'000) > 0);
}
TEST(strip_plan_covers_every_line_once) {
    for (const Rect& r : {SCREEN, box(100, 78, 117, 166), box(5, 3, 1, 300), box(0, 0, 480, 1)})
        for (int start : {-1, 0, 100, 363, 479}) {
            StripPlan p(r, start);
            std::vector<int> n(SCREEN_W);
            Rect s, w;
            bool open;
            int windows = 0;
            while (p.next(s, open, w)) {
                CHECK(s.area() <= STRIP_PX && s.y0 == r.y0 && s.y1 == r.y1 && s.x1 == w.x1);
                windows += open;
                for (int x = s.x0; x < s.x1; x++) n[x]++;
            }
            CHECK(windows >= 1 && windows <= 2);
            bool ok = true;
            for (int x = 0; x < SCREEN_W; x++) ok &= n[x] == (x >= r.x0 && x < r.x1);
            CHECK(ok);
        }
}
TEST(rest_is_what_was_not_returned) {
    StripPlan p(SCREEN, 200);
    Rect s, w, rest[2];
    bool open;
    p.next(s, open, w);
    CHECK(p.rest(rest) == 2 && rest[0].area() + rest[1].area() + s.area() == SCREEN.area());
}
// The panel reads line after line while strips arrive. In one refresh a line shows old or new pixels;
// seen in scan order, the picture may change from old to new only once, and never back.
static int tears(const Rect& r, double phase_us, double strip_gap_us) {
    constexpr double P = ScanClock::NOMINAL_US, LINE_US = P / ScanClock::LINES;
    ScanClock c;
    c.te(1);
    const double t0 = 1 + phase_us;
    StripPlan p(r, c.row(int64_t(t0)) + LEAD_ROWS);
    std::vector<double> written(SCREEN_W, -1);        // by panel row
    double t = t0 + 500;                              // first strip rendered
    Rect s, w;
    bool open;
    while (p.next(s, open, w)) {
        for (int x = s.x1 - 1; x >= s.x0; x--) written[SCREEN_W - 1 - x] = t += s.h() * 0.08;
        t += strip_gap_us;
    }
    int bad = 0;
    for (int frame = 0; frame < 4; frame++) {
        int changes = 0, last = -1;
        for (int row = SCREEN_W - r.x1; row < SCREEN_W - r.x0; row++) {
            const double read = 1 + frame * P + (ScanClock::BLANK + row) * LINE_US;
            const int now = read > written[row];
            changes += last >= 0 && now != last;
            last = now;
        }
        bad += changes > 1;
    }
    return bad;
}
TEST(reader_never_crosses_the_writer) {
    int bad = 0;
    for (double phase = 0; phase < ScanClock::NOMINAL_US; phase += 50) bad += tears(SCREEN, phase, 10);
    CHECK(bad == 0);
    bad = 0;
    for (double phase = 0; phase < ScanClock::NOMINAL_US; phase += 50) bad += tears(box(116, 75, 230, 166), phase, 10);
    CHECK(bad == 0);
}
