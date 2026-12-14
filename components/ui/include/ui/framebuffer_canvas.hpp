// A Canvas over a plain RGB565 buffer.
//
// No ESP headers: this is the same code on the device and on the host. On
// the device the buffer is a band in PSRAM that the render task hands to the
// panel driver; in the tests it is an array, which is how a screen's layout
// can be asserted without a screen.
#pragma once
#include "ui/blit_plan.hpp"
#include "ui/canvas.hpp"
#include <cstddef>

namespace ui {

struct AaFont;
struct AaGlyph;

class FrameBufferCanvas final : public Canvas {
public:
    // Does not own the buffer. `stride` is in pixels, and defaults to `w`.
    FrameBufferCanvas(Color* pixels, int16_t w, int16_t h, int16_t stride = 0)
        : px_(pixels), w_(w), h_(h), stride_(stride > 0 ? stride : w),
          capacity_(static_cast<size_t>(w) * h) {}

    int16_t width() const override { return w_; }
    int16_t height() const override { return h_; }

    void fill(Color c) override;
    void fill_rect(const Rect& r, Color c) override;
    void draw_rect(const Rect& r, Color c) override;
    void draw_round_rect(const Rect& r, int16_t radius, Color c) override;
    void fill_round_rect(const Rect& r, int16_t radius, Color c) override;
    void fill_triangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                       int16_t x2, int16_t y2, Color c) override;
    void fill_quad(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                   int16_t x2, int16_t y2, int16_t x3, int16_t y3, Color c) override;
    void fill_arc(int16_t cx, int16_t cy, int16_t r_outer, int16_t r_inner,
                  float start_deg, float end_deg, Color c) override;
    void draw_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, Color c) override;
    void fill_circle(int16_t cx, int16_t cy, int16_t radius, Color c) override;
    void draw_circle(int16_t cx, int16_t cy, int16_t radius, Color c) override;
    void draw_text(int16_t x, int16_t y, const char* text, Color c,
                   uint8_t scale, Align align) override;
    void draw_bitmap(int16_t x, int16_t y, const uint8_t* bits, int16_t w,
                     int16_t h, Color c) override;
    void draw_image(int16_t x, int16_t y, const uint16_t* pixels, int16_t w,
                    int16_t h) override;

    void set_clip(const Rect& r) override { clip_ = r; clipped_ = true; }
    void clear_clip() override { clipped_ = false; }
    bool intersects(const Rect& r) const override {
        return Rect{ox_, oy_, w_, h_}.intersects(r);
    }

    // The band this canvas represents within the full screen. The render
    // task sets it so a screen can draw in whole-screen coordinates while
    // only one band exists in memory (§7.6: a full frame is 307 kB).
    void set_origin(int16_t x, int16_t y) { ox_ = x; oy_ = y; }

    // Point the buffer at an arbitrary rectangle of the screen, for updating
    // one region rather than a whole band. The same buffer is reused for
    // every region, so w*h must fit what was allocated; it silently refuses
    // rather than writing past the end.
    bool set_window(int16_t x, int16_t y, int16_t w, int16_t h) {
        if (w <= 0 || h <= 0) return false;
        if (static_cast<size_t>(w) * h > capacity_) return false;
        ox_ = x; oy_ = y; w_ = w; h_ = h; stride_ = w;
        return true;
    }

    // How many rows of a `w`-wide region fit in the buffer at once. The
    // arithmetic is in blit_plan.hpp because the wire-cost model needs the
    // same answer without holding a canvas.
    int16_t rows_for(int16_t w) const { return ui::rows_for(w, capacity_); }

    Color pixel(int16_t x, int16_t y) const;

    // Smoothed glyphs for the large scales (ui/font_aa.hpp); on unless a
    // caller wants the bitmap everywhere, to compare.
    void set_antialias(bool on) { antialias_ = on; }
    void set_smooth_small(bool on) override { smooth_small_ = on; }
    void set_palette(uint8_t p) override { palette_ = p; }
    void set_smooth_shapes(bool on) override { smooth_ = on; }
    bool smooth_shapes() const { return smooth_; }

    // Below these a shape is drawn crisp, smoothing or not: a 3-pixel dot, a
    // 2-pixel ring or a hairline needle reads better hard-edged in sunlight
    // than as a soft smudge.
    static constexpr int   kSmoothMinRadius = 4;     // discs, panel corners
    static constexpr int   kSmoothMinBand   = 3;     // a ring's or arc's thickness
    static constexpr float kSmoothMinWidth  = 3.0f;  // a triangle's or quad's narrowest width

private:
    void put(int16_t x, int16_t y, Color c);
    // `c` over the pixel at coverage a/15, clipped like put().
    void blend(int16_t x, int16_t y, Color c, uint32_t a);
    // The screen area that can land: the window, intersected with the clip.
    void visible(int& x0, int& y0, int& x1, int& y1) const;
    // A convex polygon, smoothed; false if it is too narrow or degenerate
    // and the caller should draw it crisp.
    bool fill_convex_smooth(const int16_t* xs, const int16_t* ys, int n, Color c);
    void fill_arc_smooth(int16_t cx, int16_t cy, int16_t r_outer, int16_t r_inner,
                         float start_deg, float end_deg, Color c);
    void fill_triangle_crisp(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                             int16_t x2, int16_t y2, Color c);
    // One smoothed glyph, its cell's corner at (cx, cy), blended over the
    // buffer inside `vis` (the window, clipped).
    void draw_aa_glyph(const AaFont& font, const AaGlyph& g, int16_t cx,
                       int16_t cy, Color c, const Rect& vis);
    bool    antialias_ = true;
    bool    smooth_small_ = false;
    bool    smooth_ = true;
    uint8_t palette_ = 0;

    Color*  px_;
    int16_t w_;
    int16_t h_;
    int16_t stride_;
    size_t  capacity_;
    int16_t ox_ = 0;
    int16_t oy_ = 0;
    Rect    clip_{};
    bool    clipped_ = false;
};

}  // namespace ui
