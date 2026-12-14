// Smoothed shapes (CONFIG -> Display -> Smooth shapes, ui::FrameBufferCanvas):
// the same pixels drawn whole or in bands, small features left crisp, lines
// that keep their full-strength core, and no seam through a quad.
#include "check.hpp"
#include "ui/framebuffer_canvas.hpp"
#include <cstdint>
#include <vector>

using namespace ui;

namespace {
constexpr Color kBgC = 0x0000;
constexpr Color kInk = 0xFFFF;   // white on black: any blend is a grey in between

struct Buf {
    std::vector<Color> px;
    FrameBufferCanvas  c;
    explicit Buf(bool smooth = true)
        : px(static_cast<size_t>(kScreenW) * kScreenH, kBgC), c(px.data(), kScreenW, kScreenH) {
        c.set_smooth_shapes(smooth);
    }
    Color at(int x, int y) const { return px[static_cast<size_t>(y) * kScreenW + x]; }
    // Pixels that are neither the background nor the ink: blends.
    int blends(const Rect& r) const {
        int n = 0;
        for (int y = r.y; y < r.bottom(); ++y)
            for (int x = r.x; x < r.right(); ++x)
                if (at(x, y) != kBgC && at(x, y) != kInk) ++n;
        return n;
    }
};

// Everything smoothing touches, as a screen would draw it.
void scene(Canvas& c) {
    c.fill_circle(60, 60, 30, kInk);
    c.fill_circle(140, 60, 3, kInk);                       // a status dot: crisp
    c.fill_arc(240, 80, 60, 48, 240.0f, 480.0f, 0x07E0);  // a gauge band
    c.fill_arc(240, 80, 60, 58, 240.0f, 480.0f, 0xF800);  // a 2-px scale ring: crisp
    c.fill_quad(330, 40, 420, 70, 340, 110, 320, 70, kInk);
    c.fill_triangle(40, 300, 200, 180, 220, 310, 0x001F);
    c.fill_round_rect(Rect{250, 170, 200, 120}, 14, 0x39E7);
    c.draw_line(10, 150, 300, 230, kInk);
    c.draw_line(470, 10, 440, 300, kInk);
    c.draw_circle(380, 230, 40, kInk);
}
}  // namespace

int main() {
    CASE("drawn in bands, or through a window, it is the same picture");
    {
        Buf whole;
        scene(whole.c);
        // The render task's way: one band of rows at a time, at its origin.
        for (int band : {7, 16, 40}) {
            std::vector<Color> out(static_cast<size_t>(kScreenW) * kScreenH, kBgC);
            std::vector<Color> strip(static_cast<size_t>(kScreenW) * band);
            for (int y0 = 0; y0 < kScreenH; y0 += band) {
                std::fill(strip.begin(), strip.end(), kBgC);
                FrameBufferCanvas bc(strip.data(), kScreenW, static_cast<int16_t>(band));
                bc.set_origin(0, static_cast<int16_t>(y0));
                scene(bc);
                for (int y = y0; y < y0 + band && y < kScreenH; ++y)
                    for (int x = 0; x < kScreenW; ++x)
                        out[static_cast<size_t>(y) * kScreenW + x] = strip[static_cast<size_t>(y - y0) * kScreenW + x];
            }
            int diff = 0;
            for (size_t i = 0; i < out.size(); ++i) diff += out[i] != whole.px[i];
            if (diff) std::printf("    band %d: %d pixels differ\n", band, diff);
            CHECK(diff == 0);
        }
        // A damage window: only a corner of the disc, drawn on its own.
        std::vector<Color> win(40 * 40, kBgC);
        FrameBufferCanvas wc(win.data(), 40, 40);
        CHECK(wc.set_window(70, 30, 40, 40));
        scene(wc);
        int diff = 0;
        for (int y = 0; y < 40; ++y)
            for (int x = 0; x < 40; ++x) diff += win[static_cast<size_t>(y) * 40 + x] != whole.at(70 + x, 30 + y);
        CHECK(diff == 0);
    }

    CASE("smoothing blends the edges of big shapes, and keeps their extent");
    {
        Buf b;
        b.c.fill_circle(100, 100, 20, kInk);
        CHECK(b.blends(Rect{70, 70, 61, 61}) > 40);
        CHECK(b.at(100, 100) == kInk);
        // A crisp disc of radius 20 spans 80..120; the smooth one's last
        // column is half covered and the next is empty.
        CHECK(b.at(120, 100) != kBgC && b.at(120, 100) != kInk);
        CHECK(b.at(121, 100) == kBgC);
        CHECK(b.at(119, 100) == kInk);

        Buf off(false);
        off.c.fill_circle(100, 100, 20, kInk);
        CHECK(off.blends(Rect{70, 70, 61, 61}) == 0);
        CHECK(off.at(120, 100) == kInk);
    }

    CASE("small features stay crisp");
    {
        Buf b;
        b.c.fill_circle(50, 50, 3, kInk);                              // a dot
        b.c.fill_arc(150, 80, 40, 38, 0.0f, 360.0f, kInk);             // a 2-px ring
        b.c.fill_triangle(250, 40, 252, 40, 300, 120, kInk);           // a hairline sliver
        b.c.draw_circle(400, 50, 3, kInk);                             // a small ring
        b.c.fill_round_rect(Rect{20, 200, 60, 30}, 3, kInk);           // a tight corner
        CHECK(b.blends(Rect{0, 0, kScreenW, kScreenH}) == 0);
    }

    CASE("a smoothed line keeps a full-strength pixel at every step");
    {
        Buf b;
        b.c.draw_line(10, 10, 210, 77, kInk);   // shallow
        for (int x = 10; x <= 210; ++x) {
            bool core = false;
            for (int y = 0; y < 100; ++y) core |= b.at(x, y) == kInk;
            if (!core) std::printf("    no core at x %d\n", x);
            CHECK(core);
        }
        CHECK(b.blends(Rect{0, 0, 240, 100}) > 50);   // and it has a fringe
        // Straight and diagonal lines are untouched.
        Buf s;
        s.c.draw_line(10, 150, 200, 150, kInk);
        s.c.draw_line(10, 160, 110, 260, kInk);
        CHECK(s.blends(Rect{0, 140, 240, 130}) == 0);
    }

    CASE("a quad has no seam down its middle; two triangles would");
    {
        Buf q;
        q.c.fill_quad(100, 100, 300, 140, 310, 180, 110, 140, kInk);
        // Along the diagonal from (100,100) to (310,180), well inside.
        int seam = 0;
        for (int i = 20; i <= 190; ++i) {
            const int x = 100 + i, y = 100 + i * 80 / 210;
            seam += q.at(x, y) != kInk;
        }
        CHECK(seam == 0);

        Buf t;
        t.c.fill_triangle(100, 100, 300, 140, 310, 180, kInk);
        t.c.fill_triangle(100, 100, 310, 180, 110, 140, kInk);
        int t_seam = 0;
        for (int i = 20; i <= 190; ++i) {
            const int x = 100 + i, y = 100 + i * 80 / 210;
            t_seam += t.at(x, y) != kInk;
        }
        std::printf("    two triangles: %d seam pixels\n", t_seam);
        CHECK(t_seam > 0);   // why fill_quad exists
    }

    CASE("a panel's smoothed corners, and its straight sides untouched");
    {
        Buf b;
        b.c.fill_round_rect(Rect{100, 100, 120, 80}, 12, kInk);
        CHECK(b.blends(Rect{100, 100, 12, 12}) > 4);        // the corner
        CHECK(b.blends(Rect{112, 100, 96, 80}) == 0);        // between the corners
        CHECK(b.at(100, 140) == kInk && b.at(99, 140) == kBgC);
        CHECK(b.at(160, 100) == kInk && b.at(160, 99) == kBgC);
        CHECK(b.at(100, 100) == kBgC);                       // the corner is cut
    }

    CASE("outlines are closed curves: no gaps in a frame's corners or a circle");
    {
        // Every full-strength pixel of an outline has at least two
        // full-strength neighbours (of its eight): a gap leaves an end with one.
        auto closed = [](const Buf& b, const Rect& r) {
            int ends = 0, ink = 0;
            for (int y = r.y; y < r.bottom(); ++y)
                for (int x = r.x; x < r.right(); ++x) {
                    if (b.at(x, y) != kInk) continue;
                    ++ink;
                    int n = 0;
                    for (int j = -1; j <= 1; ++j)
                        for (int i = -1; i <= 1; ++i)
                            if ((i || j) && b.at(x + i, y + j) == kInk) ++n;
                    if (n < 2) ++ends;
                }
            return ink > 0 && ends == 0;
        };
        for (int smooth = 0; smooth < 2; ++smooth) {
            for (int16_t rad = 1; rad <= 24; ++rad) {
                Buf b(smooth != 0);
                const Rect box{100, 60, 160, 100};
                b.c.draw_round_rect(box, rad, kInk);
                const bool ok = closed(b, Rect{90, 50, 180, 120});
                if (!ok) std::printf("    round rect radius %d, smooth %d: a gap\n", rad, smooth);
                CHECK(ok);
            }
            for (int16_t rad = 2; rad <= 60; rad = static_cast<int16_t>(rad + 3)) {
                Buf b(smooth != 0);
                b.c.draw_circle(240, 160, rad, kInk);
                const bool ok = closed(b, Rect{170, 90, 140, 140});
                if (!ok) std::printf("    circle radius %d, smooth %d: a gap\n", rad, smooth);
                CHECK(ok);
            }
        }
    }

    return check::report("smooth");
}
