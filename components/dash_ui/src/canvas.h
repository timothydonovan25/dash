// One strip of the screen in memory. Callers use rider coordinates: x right, y down, 480 x 320.
// Memory is in panel order (DESIGN.md 2.3): the panel scans from the rider's right to the left, so
// the strip holds whole columns, the rightmost first, each from top to bottom.
#pragma once
#include <cstdint>
#include "font.h"

namespace dash {
inline constexpr int SCREEN_W = 480, SCREEN_H = 320;
inline constexpr int STRIP_PX = 32 * SCREEN_H;

struct Rect {                 // half open: x1 and y1 are outside
    int16_t x0, y0, x1, y1;
    int w() const { return x1 - x0; }
    int h() const { return y1 - y0; }
    int area() const { return empty() ? 0 : w() * h(); }
    bool empty() const { return x0 >= x1 || y0 >= y1; }
    bool operator==(const Rect&) const = default;
};
inline Rect box(int x, int y, int w, int h) { return {int16_t(x), int16_t(y), int16_t(x + w), int16_t(y + h)}; }
Rect intersect(const Rect& a, const Rect& b);
Rect unite(const Rect& a, const Rect& b);   // smallest rectangle around both
inline constexpr Rect SCREEN{0, 0, SCREEN_W, SCREEN_H};

using Color = uint16_t;       // RGB565
constexpr Color rgb(int r, int g, int b) { return Color((r & 0xf8) << 8 | (g & 0xfc) << 3 | b >> 3); }

class Canvas {
public:
    Canvas(Color* px, const Rect& r) : px_(px), r_(r) {}   // px holds r.area() pixels
    const Rect& rect() const { return r_; }
    void fill(const Rect& r, Color c);
    // Line of 2 * half + 1 pixels, half >= 1, inside clip. No antialiasing. Ends within +-8000.
    void line(const Rect& clip, int x0, int y0, int x1, int y1, int half, Color c);
    void text(const Font& f, int x, int y, const char* s, Color c);  // y = top of capitals
private:
    Color* column(int x) const { return px_ + (r_.x1 - 1 - x) * r_.h(); }
    Color* px_;
    Rect r_;
};
}  // namespace dash
