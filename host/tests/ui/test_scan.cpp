#include <initializer_list>
#include <vector>
#include "scan.h"
#include "test.h"
using namespace dash;

TEST(scan_clock_learns_the_real_period) {
    for (int period : {16'500, 12'000, 21'000}) {
        ScanClock c(483, 3);
        CHECK(!c.known(1000));
        int64_t t = 1'000'000;
        c.te(t), c.te(t += period);                                       // detection sees two edges in a row
        for (int i = 0; i < 200; i++) c.te(t += period * (1 + i % 3));    // later some are not seen
        CHECK_NEAR(c.period_us(), period, 20);
        const auto read_at = [&](int row) { return t + (3 + row) * period / 483; };
        CHECK(c.reads(0, t) == 0 && c.reads(479, t) == 0);
        CHECK(c.reads(240, read_at(240) - 60) == 0 && c.reads(240, read_at(240) + 60) == 1);
        CHECK(c.reads(240, read_at(240) + period - 60) == 1 && c.reads(240, read_at(240) + period + 60) == 2);
        CHECK(!c.known(t + 1'000'000));                                   // TE is gone
        c.te(int64_t(1) << 40);                                           // one corrupt stamp must not stick
        CHECK(!c.known(t + 1'000'000));
        c.te(t + 1'000'000), c.te(t + 1'000'000);
        CHECK(c.known(t + 1'008'000));
        CHECK_NEAR(c.period_us(), period, 20);
    }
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
// seen in scan order, the picture may change only at one row, the same one in every refresh.
struct Refresh { int lines, blank; double us; };
static constexpr Refresh ILI9488{504, 24, 17138}, ST7365{483, 3, 16881};   // the second one is measured
static int tears(const Refresh& f, const Rect& r, double phase_us, int px_ns, double late_us) {
    const double P = f.us, LINE_US = P / f.lines;
    ScanClock c(f.lines, f.blank);
    c.te(1), c.te(1 + int64_t(P));
    const double t0 = 1 + P + phase_us + 500;         // expected first pixel
    StripPlan p(r, start_row(c, r, int64_t(t0), px_ns));
    std::vector<double> written(SCREEN_W, -1);        // by panel row
    double t = t0 + late_us;
    Rect s, w;
    bool open;
    while (p.next(s, open, w)) {
        for (int x = s.x1 - 1; x >= s.x0; x--) written[SCREEN_W - 1 - x] = t += s.h() * px_ns * 1e-3;
        t += 7;                                       // gap between strips
    }
    int bad = 0, where = -1;
    for (int frame = 1; frame < 7; frame++) {
        int last = -1;
        for (int row = SCREEN_W - r.x1; row < SCREEN_W - r.x0; row++) {
            const double read = 1 + frame * P + (f.blank + row) * LINE_US;
            const int now = read > written[row];
            if (last >= 0 && now != last) bad += where >= 0 && row != where, where = row;
            last = now;
        }
    }
    return bad;
}
TEST(reader_never_crosses_the_writer) {
    for (const Refresh& f : {ILI9488, ST7365})
      for (const Rect& r : {SCREEN, box(116, 75, 230, 166), box(3, 35, 474, 28), box(0, 0, 200, 320), box(400, 0, 80, 320)})
        for (int div : {3, 4, 5, 6, 7, 8})            // 80 MHz / div
            for (double late : {0., 80.}) {
                int bad = 0, n = 0;
                for (double phase = 0; phase < f.us; phase += 50, n++) bad += tears(f, r, phase, 25 * div, late) > 0;
                if (bad) printf("  %d lines, %dx%d, %.2f MHz, %.0f us late: %d of %d phases tear\n", f.lines, r.w(), r.h(), 80. / div, late, bad, n);
                CHECK(bad == 0);
            }
    int bad = 0;                                      // the check can fail: a 6.7 MHz frame takes 2.7 refreshes
    for (double phase = 0; phase < ILI9488.us; phase += 500) bad += tears(ILI9488, SCREEN, phase, 25 * 12, 0) > 0;
    CHECK(bad > 0);
}
