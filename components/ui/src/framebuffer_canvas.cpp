#include "ui/framebuffer_canvas.hpp"
#include "ui/font_aa.hpp"
#include "ui/theme.hpp"
#include <cmath>

namespace ui {
namespace {
inline int16_t clamp16(int v, int lo, int hi) {
    return static_cast<int16_t>(v < lo ? lo : (v > hi ? hi : v));
}

// `fg` over `bg` at coverage a/15, a channel at a time in RGB565. Straight
// in 565, not linear light: at these sizes the difference is a shade of one
// edge pixel, and it costs nothing to leave out.
inline Color blend565(Color fg, Color bg, uint32_t a) {
    const uint32_t na = 15 - a;
    const uint32_t r = (((fg >> 11) & 0x1F) * a + ((bg >> 11) & 0x1F) * na + 7) / 15;
    const uint32_t g = (((fg >> 5) & 0x3F) * a + ((bg >> 5) & 0x3F) * na + 7) / 15;
    const uint32_t b = ((fg & 0x1F) * a + (bg & 0x1F) * na + 7) / 15;
    return static_cast<Color>((r << 11) | (g << 5) | b);
}

// Coverage 0..1 as the 0..15 blend565 takes.
inline uint32_t cov15(float f) {
    if (f <= 0.0f) return 0;
    if (f >= 1.0f) return 15;
    return static_cast<uint32_t>(f * 15.0f + 0.5f);
}
inline float clamp01(float f) { return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f; }

// Fills [x0, x1) x [y0, y1) of a buffer. Plain arguments, not members: a
// Color store may alias the canvas's int16_t members, and with members the
// P4's compiler reloaded them and multiplied for every pixel (13
// instructions a pixel; 3 this way).
inline void fill_rows(Color* px, int stride, int x0, int y0, int x1, int y1, Color c) {
    for (int y = y0; y < y1; ++y) {
        Color* row = px + y * stride;
        for (int x = x0; x < x1; ++x) row[x] = c;
    }
}

// sin/cos of a clockwise-from-north angle, as (east, north). Multiples of 45
// degrees are exact, so pixels exactly on an axis or diagonal ray are decided
// by exact zeros, not by which side float rounding fell on.
struct Dir { float x, y; };
Dir dir_of(float deg) {
    constexpr float kR = 0.70710678118654752f;
    static const float kS[8] = {0, kR, 1, kR, 0, -kR, -1, -kR};
    static const float kC[8] = {1, kR, 0, -kR, -1, -kR, 0, kR};
    const float q = deg / 45.0f;
    const float fq = std::floor(q);
    if (q == fq) {
        int k = static_cast<int>(fq) % 8;
        if (k < 0) k += 8;
        return Dir{kS[k], kC[k]};
    }
    constexpr float kDegToRad = 0.017453292519943295f;
    return Dir{std::sin(deg * kDegToRad), std::cos(deg * kDegToRad)};
}
}  // namespace

// Smoothing, the one rule: coverage is worked out from the shape's geometry
// at each pixel's centre, never from the pixels drawn before it, so a shape
// drawn in strips (the render task's bands) or through a damage window comes
// out the same as drawn whole. Integer coordinates are pixel centres, and a
// crisp shape's extent is kept: a disc of radius r spans 2r+1 pixels either
// way. Blending is over what the buffer already holds, which is always the
// shape's own background: screens paint back to front, widgets clear their
// bounds first.
void FrameBufferCanvas::blend(int16_t x, int16_t y, Color c, uint32_t a) {
    if (a == 0) return;
    if (clipped_ && !clip_.contains(x, y)) return;
    const int16_t px = static_cast<int16_t>(x - ox_);
    const int16_t py = static_cast<int16_t>(y - oy_);
    if (px < 0 || py < 0 || px >= w_ || py >= h_) return;
    Color& d = px_[py * stride_ + px];
    d = a >= 15 ? c : blend565(c, d, a);
}

void FrameBufferCanvas::visible(int& x0, int& y0, int& x1, int& y1) const {
    x0 = ox_; y0 = oy_; x1 = ox_ + w_; y1 = oy_ + h_;
    if (clipped_) {
        if (clip_.x > x0) x0 = clip_.x;
        if (clip_.y > y0) y0 = clip_.y;
        if (clip_.right() < x1) x1 = clip_.right();
        if (clip_.bottom() < y1) y1 = clip_.bottom();
    }
}

void FrameBufferCanvas::draw_aa_glyph(const AaFont& font, const AaGlyph& g, int16_t cx,
                                      int16_t cy, Color c, const Rect& vis) {
    if (g.w == 0 || g.h == 0) return;
    const Rect ink{static_cast<int16_t>(cx + g.x), static_cast<int16_t>(cy + g.y),
                   g.w, g.h};
    const Rect r = ink.clipped_to(vis);
    if (r.empty()) return;
    const int row_bytes = (g.w + 1) / 2;
    const uint8_t* data = font.data + g.offset;
    // Text sits on a plain background nearly always, so each edge pixel's
    // blend (nine multiplies) is remembered for the background it was made
    // over: one blend per coverage level per background, not per pixel.
    Color lut[16];
    uint32_t have = 0;      // bit a: lut[a] is c over lut_bg at coverage a
    Color lut_bg = 0;
    const int stride = stride_;
    const int x0 = r.x, x1 = r.right(), ink_x = ink.x;
    for (int y = r.y; y < r.bottom(); ++y) {
        const uint8_t* row = data + (y - ink.y) * row_bytes;
        Color* out = px_ + (y - oy_) * stride - ox_;
        for (int x = x0; x < x1; ++x) {
            const int i = x - ink_x;
            const uint8_t b = row[i >> 1];
            const uint32_t a = (i & 1) ? (b & 0x0F) : (b >> 4);
            if (a == 0) continue;
            if (a == 15) { out[x] = c; continue; }
            const Color bg = out[x];
            if (bg != lut_bg) { lut_bg = bg; have = 0; }
            if (!(have & (1u << a))) { lut[a] = blend565(c, bg, a); have |= 1u << a; }
            out[x] = lut[a];
        }
    }
}

void FrameBufferCanvas::put(int16_t x, int16_t y, Color c) {
    if (clipped_ && !clip_.contains(x, y)) return;
    const int16_t px = static_cast<int16_t>(x - ox_);
    const int16_t py = static_cast<int16_t>(y - oy_);
    // Everything clips here, once. A widget that draws two pixels outside
    // its bounds is a cosmetic bug; a widget that writes two pixels outside
    // the buffer is a reboot.
    if (px < 0 || py < 0 || px >= w_ || py >= h_) return;
    px_[py * stride_ + px] = c;
}

Color FrameBufferCanvas::pixel(int16_t x, int16_t y) const {
    const int16_t px = static_cast<int16_t>(x - ox_);
    const int16_t py = static_cast<int16_t>(y - oy_);
    if (px < 0 || py < 0 || px >= w_ || py >= h_) return 0;
    return px_[py * stride_ + px];
}

void FrameBufferCanvas::fill(Color c) {
    c = theme::palette_color(c, palette_);
    fill_rows(px_, stride_, 0, 0, w_, h_, c);
}

void FrameBufferCanvas::fill_rect(const Rect& r, Color c) {
    c = theme::palette_color(c, palette_);
    if (r.empty()) return;
    // The clip is applied here as well as in put(), because draw_text at any
    // scale above 1 draws its pixels as rectangles and would otherwise walk
    // straight through it.
    int16_t rx = r.x, ry = r.y, rr = r.right(), rb = r.bottom();
    if (clipped_) {
        if (rx < clip_.x) rx = clip_.x;
        if (ry < clip_.y) ry = clip_.y;
        if (rr > clip_.right()) rr = clip_.right();
        if (rb > clip_.bottom()) rb = clip_.bottom();
        if (rx >= rr || ry >= rb) return;
    }
    const int16_t x0 = clamp16(rx - ox_, 0, w_);
    const int16_t y0 = clamp16(ry - oy_, 0, h_);
    const int16_t x1 = clamp16(rr - ox_, 0, w_);
    const int16_t y1 = clamp16(rb - oy_, 0, h_);
    fill_rows(px_, stride_, x0, y0, x1, y1, c);
}

void FrameBufferCanvas::draw_rect(const Rect& r, Color c) {
    c = theme::palette_color(c, palette_);
    if (r.empty()) return;
    fill_rect(Rect{r.x, r.y, r.w, 1}, c);
    fill_rect(Rect{r.x, static_cast<int16_t>(r.bottom() - 1), r.w, 1}, c);
    fill_rect(Rect{r.x, r.y, 1, r.h}, c);
    fill_rect(Rect{static_cast<int16_t>(r.right() - 1), r.y, 1, r.h}, c);
}

namespace {
// Quarter-circle offsets: for each row of a corner, how far in the arc is.
// Computed rather than tabulated so any radius works.
inline int16_t corner_dx(int16_t radius, int16_t dy) {
    const int r2 = radius * radius - dy * dy;
    if (r2 <= 0) return radius;
    int dx = 0;
    while ((dx + 1) * (dx + 1) <= r2) ++dx;
    return static_cast<int16_t>(radius - dx);
}
}  // namespace

void FrameBufferCanvas::draw_round_rect(const Rect& r, int16_t radius, Color c) {
    c = theme::palette_color(c, palette_);
    if (r.empty()) return;
    const int16_t max_r = (r.w < r.h ? r.w : r.h) / 2;
    if (radius > max_r) radius = max_r;
    if (radius <= 0) { draw_rect(r, c); return; }

    // Straight runs first, then the four corners a row at a time.
    fill_rect(Rect{static_cast<int16_t>(r.x + radius), r.y,
                   static_cast<int16_t>(r.w - 2 * radius), 1}, c);
    fill_rect(Rect{static_cast<int16_t>(r.x + radius),
                   static_cast<int16_t>(r.bottom() - 1),
                   static_cast<int16_t>(r.w - 2 * radius), 1}, c);
    fill_rect(Rect{r.x, static_cast<int16_t>(r.y + radius), 1,
                   static_cast<int16_t>(r.h - 2 * radius)}, c);
    fill_rect(Rect{static_cast<int16_t>(r.right() - 1),
                   static_cast<int16_t>(r.y + radius), 1,
                   static_cast<int16_t>(r.h - 2 * radius)}, c);

    if (smooth_ && radius >= kSmoothMinRadius) {
        // As draw_circle smoothed: a full-strength core where a pixel's centre
        // is within half a pixel of the corner's curve, a fringe up to half
        // strength beside it. The curve's centre is `radius` - 1/2 in from
        // both edges, so it meets the straight runs exactly.
        const float cr = radius - 0.5f;
        for (int16_t j = 0; j < radius; ++j) {
            const int16_t top = static_cast<int16_t>(r.y + j);
            const int16_t bot = static_cast<int16_t>(r.bottom() - 1 - j);
            for (int16_t i = 0; i < radius; ++i) {
                const float dx = cr - i, dy = cr - j;
                const float e = std::fabs(std::sqrt(dx * dx + dy * dy) - cr);
                const uint32_t a = e <= 0.5f ? 15u : cov15(1.0f - e);
                if (!a) continue;
                const int16_t xl = static_cast<int16_t>(r.x + i);
                const int16_t xr = static_cast<int16_t>(r.right() - 1 - i);
                blend(xl, top, c, a);
                blend(xr, top, c, a);
                if (bot != top) { blend(xl, bot, c, a); blend(xr, bot, c, a); }
            }
        }
        return;
    }
    // Crisp: each corner row is a run, from where the curve is on this row
    // to where it was on the row before, so the curve has no holes where it
    // runs nearly flat (it moves more than a pixel a row there), and the top
    // row reaches the straight run.
    int16_t prev = radius;
    for (int16_t dy = 0; dy < radius; ++dy) {
        const int16_t dx = corner_dx(radius, static_cast<int16_t>(radius - dy - 1));
        const int16_t end = static_cast<int16_t>(prev - 1 > dx ? prev - 1 : dx);
        const int16_t w = static_cast<int16_t>(end - dx + 1);
        const int16_t top = static_cast<int16_t>(r.y + dy);
        const int16_t bot = static_cast<int16_t>(r.bottom() - 1 - dy);
        fill_rect(Rect{static_cast<int16_t>(r.x + dx), top, w, 1}, c);
        fill_rect(Rect{static_cast<int16_t>(r.right() - 1 - end), top, w, 1}, c);
        fill_rect(Rect{static_cast<int16_t>(r.x + dx), bot, w, 1}, c);
        fill_rect(Rect{static_cast<int16_t>(r.right() - 1 - end), bot, w, 1}, c);
        prev = dx;
    }
}

void FrameBufferCanvas::fill_round_rect(const Rect& r, int16_t radius, Color c) {
    c = theme::palette_color(c, palette_);
    if (r.empty()) return;
    const int16_t max_r = (r.w < r.h ? r.w : r.h) / 2;
    if (radius > max_r) radius = max_r;
    if (radius <= 0) { fill_rect(r, c); return; }

    fill_rect(Rect{r.x, static_cast<int16_t>(r.y + radius), r.w,
                   static_cast<int16_t>(r.h - 2 * radius)}, c);
    if (smooth_ && radius >= kSmoothMinRadius) {
        // Each corner is a quarter circle of `radius` whose centre sits
        // `radius` in from both edges; a pixel's coverage is how far inside
        // that circle its centre is, plus half a pixel.
        const float cr = radius - 0.5f;
        for (int16_t j = 0; j < radius; ++j) {
            const int16_t top = static_cast<int16_t>(r.y + j);
            const int16_t bot = static_cast<int16_t>(r.bottom() - 1 - j);
            int16_t full = radius;   // the first column, from the edge, that is wholly in
            for (int16_t i = 0; i < radius; ++i) {
                const float dx = cr - i, dy = cr - j;
                const uint32_t a = cov15(radius + 0.5f - std::sqrt(dx * dx + dy * dy));
                if (a >= 15) { full = i; break; }
                const int16_t xl = static_cast<int16_t>(r.x + i);
                const int16_t xr = static_cast<int16_t>(r.right() - 1 - i);
                blend(xl, top, c, a);
                blend(xr, top, c, a);
                if (bot != top) { blend(xl, bot, c, a); blend(xr, bot, c, a); }
            }
            const int16_t w = static_cast<int16_t>(r.w - 2 * full);
            if (w > 0) {
                fill_rect(Rect{static_cast<int16_t>(r.x + full), top, w, 1}, c);
                if (bot != top) fill_rect(Rect{static_cast<int16_t>(r.x + full), bot, w, 1}, c);
            }
        }
        return;
    }
    for (int16_t dy = 0; dy < radius; ++dy) {
        const int16_t dx = corner_dx(radius, static_cast<int16_t>(radius - dy - 1));
        const int16_t w = static_cast<int16_t>(r.w - 2 * dx);
        fill_rect(Rect{static_cast<int16_t>(r.x + dx),
                       static_cast<int16_t>(r.y + dy), w, 1}, c);
        fill_rect(Rect{static_cast<int16_t>(r.x + dx),
                       static_cast<int16_t>(r.bottom() - 1 - dy), w, 1}, c);
    }
}

void FrameBufferCanvas::fill_triangle(int16_t x0, int16_t y0, int16_t x1,
                                      int16_t y1, int16_t x2, int16_t y2,
                                      Color c) {
    c = theme::palette_color(c, palette_);
    const int16_t xs[3] = {x0, x1, x2}, ys[3] = {y0, y1, y2};
    if (smooth_ && fill_convex_smooth(xs, ys, 3, c)) return;
    fill_triangle_crisp(x0, y0, x1, y1, x2, y2, c);
}

void FrameBufferCanvas::fill_quad(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                                  int16_t x2, int16_t y2, int16_t x3, int16_t y3, Color c) {
    c = theme::palette_color(c, palette_);
    const int16_t xs[4] = {x0, x1, x2, x3}, ys[4] = {y0, y1, y2, y3};
    if (smooth_ && fill_convex_smooth(xs, ys, 4, c)) return;
    // Crisp, two triangles meet without a seam.
    fill_triangle_crisp(x0, y0, x1, y1, x2, y2, c);
    fill_triangle_crisp(x0, y0, x2, y2, x3, y3, c);
}

bool FrameBufferCanvas::fill_convex_smooth(const int16_t* xs, const int16_t* ys, int n, Color c) {
    // Twice the signed area: its sign says which side of each edge is in.
    float area2 = 0.0f;
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        area2 += static_cast<float>(xs[i]) * ys[j] - static_cast<float>(xs[j]) * ys[i];
    }
    if (std::fabs(area2) < 1.0f) return false;
    const float sgn = area2 > 0.0f ? 1.0f : -1.0f;
    // Each edge as a*x + b*y + k >= 0 inside, scaled to pixels of distance.
    float ea[4], eb[4], ek[4];
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        const float ex = static_cast<float>(xs[j] - xs[i]), ey = static_cast<float>(ys[j] - ys[i]);
        const float len = std::sqrt(ex * ex + ey * ey);
        if (len < 0.5f) return false;
        // Screen y runs down, so the inside of a positively wound edge is
        // to the right of its direction: (-ey, ex) scaled by the winding.
        ea[i] = -sgn * ey / len;
        eb[i] = sgn * ex / len;
        ek[i] = -(ea[i] * xs[i] + eb[i] * ys[i]);
    }
    // The narrowest width: for each edge, the farthest corner from it.
    float width = 1e9f;
    for (int i = 0; i < n; ++i) {
        float far = 0.0f;
        for (int k = 0; k < n; ++k) {
            const float d = ea[i] * xs[k] + eb[i] * ys[k] + ek[i];
            if (d > far) far = d;
        }
        if (far < width) width = far;
    }
    if (width < kSmoothMinWidth) return false;

    int vx0, vy0, vx1, vy1;
    visible(vx0, vy0, vx1, vy1);
    int bx0 = xs[0], bx1 = xs[0], by0 = ys[0], by1 = ys[0];
    for (int i = 1; i < n; ++i) {
        if (xs[i] < bx0) bx0 = xs[i];
        if (xs[i] > bx1) bx1 = xs[i];
        if (ys[i] < by0) by0 = ys[i];
        if (ys[i] > by1) by1 = ys[i];
    }
    const int x_lo = bx0 - 1 > vx0 ? bx0 - 1 : vx0, x_hi = bx1 + 2 < vx1 ? bx1 + 2 : vx1;
    const int y_lo = by0 - 1 > vy0 ? by0 - 1 : vy0, y_hi = by1 + 2 < vy1 ? by1 + 2 : vy1;
    for (int y = y_lo; y < y_hi; ++y) {
        for (int x = x_lo; x < x_hi; ++x) {
            float d = 1e9f;
            for (int i = 0; i < n; ++i) {
                const float e = ea[i] * x + eb[i] * y + ek[i];
                if (e < d) d = e;
            }
            // The edge through a pixel's centre covers half of it.
            const uint32_t a = cov15(d + 0.5f);
            if (a) blend(static_cast<int16_t>(x), static_cast<int16_t>(y), c, a);
        }
    }
    return true;
}

void FrameBufferCanvas::fill_triangle_crisp(int16_t x0, int16_t y0, int16_t x1,
                                            int16_t y1, int16_t x2, int16_t y2,
                                            Color c) {
    // Scanline fill. Used for the angled cut across the tach bar, where a
    // rectangle would look like a mistake.
    int16_t min_y = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    int16_t max_y = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);

    for (int16_t y = min_y; y <= max_y; ++y) {
        float xs[3];
        int n = 0;
        const int16_t px[3] = {x0, x1, x2};
        const int16_t py[3] = {y0, y1, y2};
        for (int i = 0; i < 3; ++i) {
            const int j = (i + 1) % 3;
            const int16_t ya = py[i], yb = py[j];
            if ((y >= ya && y < yb) || (y >= yb && y < ya)) {
                const float t = static_cast<float>(y - ya) / static_cast<float>(yb - ya);
                xs[n++] = px[i] + t * (px[j] - px[i]);
            }
        }
        if (n < 2) continue;
        float lo = xs[0], hi = xs[1];
        if (lo > hi) { const float t = lo; lo = hi; hi = t; }
        fill_rect(Rect{static_cast<int16_t>(lo), y,
                       static_cast<int16_t>(hi - lo + 1), 1}, c);
    }
}

void FrameBufferCanvas::fill_arc(int16_t cx, int16_t cy, int16_t r_outer,
                                 int16_t r_inner, float start_deg,
                                 float end_deg, Color c) {
    c = theme::palette_color(c, palette_);
    if (r_outer <= 0 || end_deg <= start_deg) return;
    if (r_inner < 0) r_inner = 0;
    const bool wide = r_inner == 0 ? r_outer >= kSmoothMinRadius : r_outer - r_inner >= kSmoothMinBand;
    if (smooth_ && wide) {
        fill_arc_smooth(cx, cy, r_outer, r_inner, start_deg, end_deg, c);
        return;
    }

    // Only the rows and columns that can land: the window intersected with
    // the clip. The old version walked the whole bounding box and called
    // atan2 for every pixel of it, for every strip a widget was drawn in --
    // the lean gauge alone was ~45k atan2 a render, and a full repaint of the
    // speed screen ~15 ms on a desktop CPU. Sides of the sector are now
    // tested with cross products against its two edge directions.
    int vx0 = ox_, vy0 = oy_, vx1 = ox_ + w_, vy1 = oy_ + h_;
    if (clipped_) {
        if (clip_.x > vx0) vx0 = clip_.x;
        if (clip_.y > vy0) vy0 = clip_.y;
        if (clip_.right() < vx1) vx1 = clip_.right();
        if (clip_.bottom() < vy1) vy1 = clip_.bottom();
    }
    const int y_lo = cy - r_outer > vy0 ? cy - r_outer : vy0;
    const int y_hi = cy + r_outer + 1 < vy1 ? cy + r_outer + 1 : vy1;
    const int x_lo = cx - r_outer > vx0 ? cx - r_outer : vx0;
    const int x_hi = cx + r_outer + 1 < vx1 ? cx + r_outer + 1 : vx1;
    if (y_lo >= y_hi || x_lo >= x_hi) return;

    // Also handles a sector crossing north from the left (end_deg > 360),
    // which the old wrap test missed: the lean marker lost its right half
    // between -7 and 0 degrees.
    //
    // Angles are degrees clockwise from north; a pixel offset (dx, dy) is the
    // vector v = (dx, -dy) in (east, north). With u = (sin a, cos a),
    // cross(u, v) = u.x*v.y - u.y*v.x is <= 0 when v is clockwise of u.
    // sin/cos of a clockwise-from-north angle. Multiples of 45 degrees are
    // snapped to exact values so pixels exactly on an axis or diagonal ray
    // are decided by exact zeros, not by which side float rounding fell on.
    const Dir ds = dir_of(start_deg), de = dir_of(end_deg);
    const float sx = ds.x, sy = ds.y, ex = de.x, ey = de.y;
    const bool full = end_deg - start_deg >= 360.0f;
    const bool reflex = end_deg - start_deg > 180.0f;

    const int ro2 = r_outer * r_outer;
    const int ri2 = r_inner * r_inner;
    for (int y = y_lo; y < y_hi; ++y) {
        const int dy = y - cy;
        const int rem = ro2 - dy * dy;               // > 0 for |dy| <= r_outer
        if (rem < 0) continue;
        int xo = static_cast<int>(std::sqrt(static_cast<float>(rem)));
        while ((xo + 1) * (xo + 1) <= rem) ++xo;     // exact integer floor sqrt
        while (xo * xo > rem) --xo;
        const int a = cx - xo > x_lo ? cx - xo : x_lo;
        const int b = cx + xo + 1 < x_hi ? cx + xo + 1 : x_hi;
        const float vy = static_cast<float>(-dy);
        Color* row = px_ + (y - oy_) * stride_ - ox_;
        for (int x = a; x < b; ++x) {
            const int dx = x - cx;
            if (dx * dx + dy * dy < ri2) continue;
            if (!full) {
                const float vx = static_cast<float>(dx);
                const float cs = sx * vy - sy * vx;
                const float ce = ex * vy - ey * vx;
                const bool in = reflex ? !(cs > 0.0f && ce < 0.0f)
                                       : (cs <= 0.0f && ce >= 0.0f);
                if (!in) continue;
            }
            row[x] = c;
        }
    }
}

void FrameBufferCanvas::fill_arc_smooth(int16_t cx, int16_t cy, int16_t r_outer,
                                        int16_t r_inner, float start_deg, float end_deg,
                                        Color c) {
    int vx0, vy0, vx1, vy1;
    visible(vx0, vy0, vx1, vy1);
    const int reach = r_outer + 1;
    const int y_lo = cy - reach > vy0 ? cy - reach : vy0;
    const int y_hi = cy + reach + 1 < vy1 ? cy + reach + 1 : vy1;
    const int x_lo = cx - reach > vx0 ? cx - reach : vx0;
    const int x_hi = cx + reach + 1 < vx1 ? cx + reach + 1 : vx1;
    if (y_lo >= y_hi || x_lo >= x_hi) return;

    const Dir ds = dir_of(start_deg), de = dir_of(end_deg);
    const bool full = end_deg - start_deg >= 360.0f;
    const bool reflex = end_deg - start_deg > 180.0f;
    // The band's edges, as the crisp arc's extent: outer at r_outer + 1/2,
    // inner at r_inner - 1/2. Squared, for the pixels that need no sqrt.
    const float ro = r_outer + 0.5f, ri = r_inner > 0 ? r_inner - 0.5f : -1.0f;
    const float ro_in2 = (ro - 1.0f) * (ro - 1.0f);           // wholly inside the outer edge
    const float ro_out2 = ro * ro;                            // wholly outside it
    const float ri_in2 = ri > 0.0f ? (ri + 1.0f) * (ri + 1.0f) : 0.0f;
    const float ri_out2 = ri > 0.0f ? ri * ri : -1.0f;
    for (int y = y_lo; y < y_hi; ++y) {
        const float dy = static_cast<float>(y - cy);
        Color* row = px_ + (y - oy_) * stride_ - ox_;
        // Only the ring's own span of this row, not the circle's whole
        // bounding square: a gauge's thin band was a few percent of the
        // pixels tested. One pixel of margin each way, so float rounding
        // never skips a pixel the tests below would draw.
        const float out2 = ro_out2 - dy * dy;
        if (out2 <= 0.0f) continue;
        const int half = static_cast<int>(std::sqrt(out2)) + 1;
        const int row_lo = cx - half > x_lo ? cx - half : x_lo;
        const int row_hi = cx + half + 1 < x_hi ? cx + half + 1 : x_hi;
        const float in2 = ri_out2 - dy * dy;
        const int hole = in2 > 0.0f ? static_cast<int>(std::sqrt(in2)) - 1 : -1;
        for (int x = row_lo; x < row_hi; ++x) {
            if (hole > 0 && x == cx - hole + 1) x = cx + hole;   // the hole: all skipped below
            const float dx = static_cast<float>(x - cx);
            const float d2 = dx * dx + dy * dy;
            if (d2 >= ro_out2 || d2 <= ri_out2) continue;
            float cov = 1.0f;
            if (d2 > ro_in2 || d2 < ri_in2) {
                const float d = std::sqrt(d2);
                cov = clamp01(ro - d);
                if (ri > 0.0f) {
                    const float ci = clamp01(d - ri);
                    if (ci < cov) cov = ci;
                }
            }
            if (!full) {
                // Signed distances to the two rays, inside positive.
                const float cs = ds.x * -dy - ds.y * dx;
                const float ce = de.x * -dy - de.y * dx;
                const float a_s = clamp01(0.5f - cs), a_e = clamp01(0.5f + ce);
                const float ang = reflex ? (a_s > a_e ? a_s : a_e) : (a_s < a_e ? a_s : a_e);
                if (ang < cov) cov = ang;
            }
            const uint32_t a = cov15(cov);
            if (a == 0) continue;
            row[x] = a >= 15 ? c : blend565(c, row[x], a);
        }
    }
}

void FrameBufferCanvas::draw_line(int16_t x0, int16_t y0, int16_t x1,
                                  int16_t y1, Color c) {
    c = theme::palette_color(c, palette_);
    {
        const int adx = x1 > x0 ? x1 - x0 : x0 - x1;
        const int ady = y1 > y0 ? y1 - y0 : y0 - y1;
        // Straight and 45-degree lines are already as smooth as a pixel grid
        // allows; anything else keeps its 1-pixel core at full strength and
        // gains a fringe on the side the true line lies, up to half strength.
        // So a smoothed line is never fainter than a crisp one, only less
        // stepped: a tick mark stays a tick mark in sunlight.
        if (smooth_ && adx && ady && adx != ady) {
            const bool xmajor = adx > ady;
            const int n = xmajor ? adx : ady;
            const int step = (xmajor ? x1 - x0 : y1 - y0) > 0 ? 1 : -1;
            const float slope = xmajor ? static_cast<float>(y1 - y0) / (x1 - x0)
                                       : static_cast<float>(x1 - x0) / (y1 - y0);
            for (int i = 0; i <= n; ++i) {
                const int major = (xmajor ? x0 : y0) + i * step;
                const float minor = (xmajor ? y0 : x0) + slope * (i * step);
                const int core = static_cast<int>(std::floor(minor + 0.5f));
                const float f = minor - core;               // -0.5 .. 0.5
                const int side = f > 0.0f ? core + 1 : core - 1;
                const uint32_t a = cov15(f > 0.0f ? f : -f);
                if (xmajor) {
                    put(static_cast<int16_t>(major), static_cast<int16_t>(core), c);
                    blend(static_cast<int16_t>(major), static_cast<int16_t>(side), c, a);
                } else {
                    put(static_cast<int16_t>(core), static_cast<int16_t>(major), c);
                    blend(static_cast<int16_t>(side), static_cast<int16_t>(major), c, a);
                }
            }
            return;
        }
    }
    // Bresenham. Integer only — there is no FPU time to spare in a render
    // pass that redraws a track map.
    int dx = x1 - x0, dy = y1 - y0;
    const int sx = dx >= 0 ? 1 : -1;
    const int sy = dy >= 0 ? 1 : -1;
    dx = dx >= 0 ? dx : -dx;
    dy = dy >= 0 ? dy : -dy;
    int err = dx - dy;
    for (;;) {
        put(static_cast<int16_t>(x0), static_cast<int16_t>(y0), c);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = err * 2;
        if (e2 > -dy) { err -= dy; x0 = static_cast<int16_t>(x0 + sx); }
        if (e2 <  dx) { err += dx; y0 = static_cast<int16_t>(y0 + sy); }
    }
}

void FrameBufferCanvas::draw_circle(int16_t cx, int16_t cy, int16_t radius,
                                    Color c) {
    c = theme::palette_color(c, palette_);
    if (radius <= 0) return;
    if (smooth_ && radius >= kSmoothMinRadius) {
        // As a line: a full-strength core one pixel wide (centres within
        // half a pixel of the radius) and a fringe up to half strength.
        int vx0, vy0, vx1, vy1;
        visible(vx0, vy0, vx1, vy1);
        const float r = static_cast<float>(radius);
        const int out = radius + 1;
        for (int dy = -out; dy <= out; ++dy) {
            const int y = cy + dy;
            if (y < vy0 || y >= vy1) continue;
            const float o2 = (r + 1.0f) * (r + 1.0f) - static_cast<float>(dy * dy);
            if (o2 <= 0.0f) continue;
            const float i2 = (r - 1.0f) * (r - 1.0f) - static_cast<float>(dy * dy);
            const int xo = static_cast<int>(std::sqrt(o2));
            const int xi = i2 > 0.0f ? static_cast<int>(std::ceil(std::sqrt(i2))) : 0;
            for (int dx = xi; dx <= xo; ++dx) {
                const float e = std::fabs(std::sqrt(static_cast<float>(dx * dx + dy * dy)) - r);
                const uint32_t a = e <= 0.5f ? 15u : cov15(1.0f - e);
                if (!a) continue;
                blend(static_cast<int16_t>(cx + dx), static_cast<int16_t>(y), c, a);
                if (dx) blend(static_cast<int16_t>(cx - dx), static_cast<int16_t>(y), c, a);
            }
        }
        return;
    }
    int x = radius, y = 0, err = 1 - radius;
    while (x >= y) {
        put(static_cast<int16_t>(cx + x), static_cast<int16_t>(cy + y), c);
        put(static_cast<int16_t>(cx + y), static_cast<int16_t>(cy + x), c);
        put(static_cast<int16_t>(cx - y), static_cast<int16_t>(cy + x), c);
        put(static_cast<int16_t>(cx - x), static_cast<int16_t>(cy + y), c);
        put(static_cast<int16_t>(cx - x), static_cast<int16_t>(cy - y), c);
        put(static_cast<int16_t>(cx - y), static_cast<int16_t>(cy - x), c);
        put(static_cast<int16_t>(cx + y), static_cast<int16_t>(cy - x), c);
        put(static_cast<int16_t>(cx + x), static_cast<int16_t>(cy - y), c);
        ++y;
        if (err < 0) err += 2 * y + 1;
        else { --x; err += 2 * (y - x) + 1; }
    }
}

void FrameBufferCanvas::fill_circle(int16_t cx, int16_t cy, int16_t radius,
                                    Color c) {
    c = theme::palette_color(c, palette_);
    if (radius <= 0) return;
    if (smooth_ && radius >= kSmoothMinRadius) {
        // The crisp disc spans 2r+1 pixels: an edge at r + 1/2. Each row is a
        // solid run where coverage is whole, and blended pixels either end.
        int vx0, vy0, vx1, vy1;
        visible(vx0, vy0, vx1, vy1);
        const float R = radius + 0.5f;
        for (int dy = -radius - 1; dy <= radius + 1; ++dy) {
            const int y = cy + dy;
            if (y < vy0 || y >= vy1) continue;
            const float o2 = R * R - static_cast<float>(dy * dy);
            if (o2 <= 0.0f) continue;
            const float f2 = (R - 1.0f) * (R - 1.0f) - static_cast<float>(dy * dy);
            const int xf = f2 >= 0.0f ? static_cast<int>(std::sqrt(f2)) : -1;
            const int xo = static_cast<int>(std::ceil(std::sqrt(o2)));
            if (xf >= 0)
                fill_rect(Rect{static_cast<int16_t>(cx - xf), static_cast<int16_t>(y),
                               static_cast<int16_t>(2 * xf + 1), 1}, c);
            for (int dx = xf + 1; dx <= xo; ++dx) {
                const uint32_t a = cov15(R - std::sqrt(static_cast<float>(dx * dx + dy * dy)));
                if (!a) continue;
                blend(static_cast<int16_t>(cx + dx), static_cast<int16_t>(y), c, a);
                if (dx) blend(static_cast<int16_t>(cx - dx), static_cast<int16_t>(y), c, a);
            }
        }
        return;
    }
    for (int16_t dy = static_cast<int16_t>(-radius); dy <= radius; ++dy) {
        const int span = radius * radius - dy * dy;
        int dx = 0;
        while ((dx + 1) * (dx + 1) <= span) ++dx;
        fill_rect(Rect{static_cast<int16_t>(cx - dx),
                       static_cast<int16_t>(cy + dy),
                       static_cast<int16_t>(2 * dx + 1), 1}, c);
    }
}

void FrameBufferCanvas::draw_text(int16_t x, int16_t y, const char* text,
                                  Color c, uint8_t scale, Align align) {
    c = theme::palette_color(c, palette_);
    if (!text || !*text) return;
    if (scale == 0) scale = 1;
    const Font& f = font_5x7();

    const int16_t w = text_width(text, scale);
    int16_t pen = x;
    if (align == Align::Center) pen = static_cast<int16_t>(x - w / 2);
    else if (align == Align::Right) pen = static_cast<int16_t>(x - w);

    // A glyph wholly outside the window (or the clip) is skipped whole,
    // rather than as 35 pixel tests that each find nothing to draw: a strip
    // of a big number or a table goes past most of the text in the widget.
    Rect vis{ox_, oy_, w_, h_};
    if (clipped_) vis = vis.clipped_to(clip_);
    const int16_t gw = static_cast<int16_t>(f.width * scale);
    const int16_t gh = static_cast<int16_t>(f.height * scale);
    if (!vis.intersects(Rect{pen, y, static_cast<int16_t>(w > 0 ? w : 1), gh})) return;

    // The large sizes have smoothed glyphs in the same cells (ui/font_aa.hpp).
    // A character that set leaves out is drawn from the bitmap.
    const AaFont* aa = antialias_ ? aa_font(scale, smooth_small_) : nullptr;

    for (const char* ch = text; *ch; ++ch) {
        const uint8_t code = static_cast<uint8_t>(*ch);
        const AaGlyph* ag = aa ? aa->find(code) : nullptr;
        if (ag) {
            if (vis.intersects(Rect{pen, y, gw, gh})) draw_aa_glyph(*aa, *ag, pen, y, c, vis);
        } else if (code >= f.first && code <= f.last &&
            vis.intersects(Rect{pen, y, gw, gh})) {
            const uint8_t* glyph = f.glyphs + (code - f.first) * f.width;
            const Rect cell{pen, y, gw, gh};
            if (cell.x >= vis.x && cell.y >= vis.y && cell.right() <= vis.right() &&
                cell.bottom() <= vis.bottom()) {
                // Wholly visible, which is nearly every glyph: straight into
                // the buffer. Each lit dot was a clipped fill_rect call, the
                // most called function on the canvas.
                const int stride = stride_;
                Color* const origin = px_ + (y - oy_) * stride + (pen - ox_);
                for (uint8_t col = 0; col < f.width; ++col) {
                    const uint8_t bits = glyph[col];
                    for (uint8_t row = 0; row < f.height; ++row) {
                        if (!(bits & (1u << row))) continue;
                        Color* dot = origin + row * scale * stride + col * scale;
                        for (uint8_t sy = 0; sy < scale; ++sy, dot += stride)
                            for (uint8_t sx = 0; sx < scale; ++sx) dot[sx] = c;
                    }
                }
            } else {
                for (uint8_t col = 0; col < f.width; ++col) {
                    const uint8_t bits = glyph[col];
                    for (uint8_t row = 0; row < f.height; ++row) {
                        if (!(bits & (1u << row))) continue;
                        if (scale == 1) {
                            put(static_cast<int16_t>(pen + col),
                                static_cast<int16_t>(y + row), c);
                        } else {
                            fill_rect(Rect{static_cast<int16_t>(pen + col * scale),
                                           static_cast<int16_t>(y + row * scale),
                                           scale, scale}, c);
                        }
                    }
                }
            }
        }
        pen = static_cast<int16_t>(pen + f.advance * scale);
    }
}

void FrameBufferCanvas::draw_bitmap(int16_t x, int16_t y, const uint8_t* bits,
                                    int16_t w, int16_t h, Color c) {
    c = theme::palette_color(c, palette_);
    if (!bits || w <= 0 || h <= 0) return;
    // Rows are byte-aligned, so a 13-wide icon still steps two bytes a row.
    const int16_t stride = static_cast<int16_t>((w + 7) / 8);
    for (int16_t row = 0; row < h; ++row) {
        const uint8_t* line = bits + static_cast<size_t>(row) * stride;
        for (int16_t col = 0; col < w; ++col) {
            if (line[col >> 3] & (0x80u >> (col & 7))) {
                put(static_cast<int16_t>(x + col),
                    static_cast<int16_t>(y + row), c);
            }
        }
    }
}

void FrameBufferCanvas::draw_image(int16_t x, int16_t y, const uint16_t* pixels,
                                   int16_t w, int16_t h) {
    if (!pixels || w <= 0 || h <= 0) return;
    for (int16_t row = 0; row < h; ++row) {
        const uint16_t* line = pixels + static_cast<size_t>(row) * w;
        for (int16_t col = 0; col < w; ++col) {
            put(static_cast<int16_t>(x + col), static_cast<int16_t>(y + row),
                line[col]);
        }
    }
}

}  // namespace ui
