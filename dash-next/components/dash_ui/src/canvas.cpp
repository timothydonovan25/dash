#include "canvas.h"
#include <algorithm>

namespace dash {
Rect intersect(const Rect& a, const Rect& b) {
    return {std::max(a.x0, b.x0), std::max(a.y0, b.y0), std::min(a.x1, b.x1), std::min(a.y1, b.y1)};
}
Rect unite(const Rect& a, const Rect& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    return {std::min(a.x0, b.x0), std::min(a.y0, b.y0), std::max(a.x1, b.x1), std::max(a.y1, b.y1)};
}
int text_width(const Font& f, const char* s) {
    int w = 0;
    for (; *s; s++)
        if (const Glyph* g = f.find(*s)) w += g->advance;
    return w;
}

void Canvas::fill(const Rect& in, Color c) {
    const Rect r = intersect(in, r_);
    if (r.empty()) return;
    for (int x = r.x0; x < r.x1; x++) std::fill_n(column(x) + (r.y0 - r_.y0), r.h(), c);
}

// Red and blue in the low half, green in the high half, with room for a 4-bit factor above each.
static constexpr uint32_t SPLIT = 0x07E0F81F;
static inline uint32_t split(Color c) { return (c | uint32_t(c) << 16) & SPLIT; }
static inline void blend(Color& dst, uint32_t fg, Color c, uint32_t a) {
    if (a == 0) return;
    if (a == 15) { dst = c; return; }
    a += a >> 3;              // 0-15 -> 0-16
    const uint32_t v = (fg * a + split(dst) * (16 - a)) >> 4 & SPLIT;
    dst = Color(v | v >> 16);
}

void Canvas::text(const Font& f, int x, int y, const char* s, Color c) {
    const uint32_t fg = split(c);
    for (; *s; s++) {
        const Glyph* g = f.find(*s);
        if (!g) continue;
        const Rect r = intersect(box(x + g->dx, y + g->dy, g->w, g->h), r_);
        if (!r.empty()) {
            const int stride = (g->h + 1) / 2, top = y + g->dy;
            const uint8_t* src = f.data + g->offset + (r.x0 - x - g->dx) * stride;
            for (int px = r.x0; px < r.x1; px++, src += stride) {
                Color* dst = column(px) + (r.y0 - r_.y0);
                int i = r.y0 - top;
                const int end = r.y1 - top;
                if (i & 1) blend(*dst++, fg, c, src[i / 2] >> 4), i++;
                for (; i + 1 < end; i += 2, dst += 2) {
                    const uint8_t two = src[i / 2];
                    if (two == 0) continue;
                    if (two == 0xff) { dst[0] = dst[1] = c; continue; }
                    blend(dst[0], fg, c, two & 15);
                    blend(dst[1], fg, c, two >> 4);
                }
                if (i < end) blend(*dst, fg, c, src[i / 2] & 15);
            }
        }
        x += g->advance;
    }
}
}  // namespace dash
