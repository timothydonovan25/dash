#include <cstring>
#include <vector>
#include "canvas.h"
#include "test.h"
using namespace dash;

using Image = std::vector<Color>;   // rider order, full screen
static void put(Image& im, const Rect& r, const std::vector<Color>& strip) {
    for (int x = r.x0; x < r.x1; x++)
        for (int y = r.y0; y < r.y1; y++) im[y * SCREEN_W + x] = strip[(r.x1 - 1 - x) * r.h() + y - r.y0];
}
static void paint(Canvas& c) {
    c.fill(c.rect(), rgb(10, 10, 10));
    c.fill(box(-20, 30, 300, 41), rgb(255, 0, 0));
    c.fill(box(470, 300, 100, 100), rgb(0, 255, 0));
    c.text(FONT_HUGE, -30, 60, "0123", rgb(255, 255, 255));
    c.text(FONT_MID, 201, 33, "Agj|_ 32" DEG, rgb(255, 200, 0));
    c.text(FONT_SMALL, 440, 311, "clipped", rgb(0, 200, 255));
    c.line(SCREEN, 20, 300, 140, 200, 1, rgb(255, 255, 0));
    c.line(SCREEN, 150, 310, 153, 190, 2, rgb(255, 255, 0));
    c.line(box(200, 200, 60, 60), 4000, 230, -4000, 100, 1, rgb(0, 255, 255));
}
static Image draw(int w, int h) {
    Image im(SCREEN_W * SCREEN_H, 0xdead);
    for (int x = 0; x < SCREEN_W; x += w)
        for (int y = 0; y < SCREEN_H; y += h) {
            const Rect r = intersect(box(x, y, w, h), SCREEN);
            std::vector<Color> px(r.area());     // exact size: the address checker sees any overrun
            Canvas c(px.data(), r);
            paint(c);
            put(im, r, px);
        }
    return im;
}
TEST(strips_leave_no_seam) {
    const Image whole = draw(SCREEN_W, SCREEN_H);
    CHECK(draw(32, SCREEN_H) == whole);
    CHECK(draw(7, 13) == whole);         // odd starts inside glyph bytes
    CHECK(draw(1, SCREEN_H) == whole);
}
TEST(fill_covers_exactly_its_rectangle) {
    const Image im = draw(SCREEN_W, SCREEN_H);
    CHECK(im[30 * SCREEN_W + 0] == rgb(255, 0, 0));
    CHECK(im[29 * SCREEN_W + 0] == rgb(10, 10, 10));
    CHECK(im[300 * SCREEN_W + 479] == rgb(0, 255, 0));
    CHECK(im[299 * SCREEN_W + 479] == rgb(10, 10, 10));
}
TEST(line_has_no_gap_at_any_angle_and_stays_in_its_clip) {
    std::vector<Color> px(100 * 100);
    for (int deg = 0; deg < 360; deg += 5) {
        std::fill(px.begin(), px.end(), 0);
        Canvas c(px.data(), box(0, 0, 100, 100));
        const float a = float(deg) * 0.0174533f;
        const int x = 50 + int(std::lround(std::cos(a) * 40)), y = 50 + int(std::lround(std::sin(a) * 40));
        c.line(SCREEN, 50, 50, x, y, 1, 1);
        const auto at = [&](int cx, int cy) { return px[(99 - cx) * 100 + cy]; };
        bool whole = true;
        for (int i = 0; i <= 40; i++) whole &= at(50 + int(std::lround((x - 50) * i / 40.0)), 50 + int(std::lround((y - 50) * i / 40.0))) == 1;
        CHECK(whole && at(49, 49) == 1 && at(51, 51) == 1);
        int n = 0;
        for (Color p : px) n += p;
        CHECK(n > 110 && n < 260);
    }
    const Image im = draw(SCREEN_W, SCREEN_H);
    CHECK(im[230 * SCREEN_W + 199] != rgb(0, 255, 255));
}
TEST(memory_is_in_panel_order) {   // rightmost column first, top to bottom
    Color px[6]{};
    Canvas c(px, box(100, 50, 2, 3));
    c.fill(box(101, 50, 1, 1), 1);
    c.fill(box(100, 52, 1, 1), 2);
    CHECK(px[0] == 1 && px[5] == 2);
}
TEST(blending_stays_between_the_two_colours) {
    std::vector<Color> px(60 * 60, rgb(0, 0, 0));
    Canvas c(px.data(), box(0, 0, 60, 60));
    c.text(FONT_BIG, 5, 1, "8", rgb(255, 255, 255));
    int partial = 0, full = 0;
    for (Color p : px) {
        const int r = p >> 11, g = p >> 5 & 63, b = p & 31;
        CHECK(r == b && std::abs(g - 2 * r) <= 2);     // grey stays grey
        partial += p != 0 && p != 0xffff;
        full += p == 0xffff;
    }
    CHECK(partial > 20 && full > 500);
}
TEST(digits_have_one_width) {
    for (const Font* f : {&FONT_HUGE, &FONT_BIG, &FONT_MID, &FONT_SMALL})
        for (char d = '0'; d <= '9'; d++) CHECK(f->find(d)->advance == f->find('0')->advance && f->find(d)->w);
}
