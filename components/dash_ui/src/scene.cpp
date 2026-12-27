#include "scene.h"
#include <algorithm>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace dash {
void Damage::remove(int i) {
    std::copy(d_ + i + 1, d_ + n_, d_ + i);
    n_--;
}
void Damage::add(const Rect& in, uint8_t tags) {
    Dirty a{intersect(in, SCREEN), tags};
    if (a.r.empty()) return;
    int at = n_;                                    // a merged rectangle keeps the older place
    for (int i = 0; i < n_;) {
        const Rect u = unite(a.r, d_[i].r);
        if (u.area() <= a.r.area() + d_[i].r.area() + WINDOW_PX) {
            a = {u, uint8_t(a.tags | d_[i].tags)};
            at = std::min(at, i);
            remove(i);
            i = 0;                                  // it grew: look at the others again
        } else {
            i++;
        }
    }
    if (n_ == MAX) {                                // rare; correct, only more pixels
        a = {unite(a.r, d_[MAX - 1].r), uint8_t(a.tags | d_[MAX - 1].tags)};
        remove(MAX - 1);
    }
    at = std::min(at, n_);
    for (int i = n_++; i > at; i--) d_[i] = d_[i - 1];
    d_[at] = a;
}
bool Damage::pop(Dirty& d) {
    if (!n_) return false;
    // Rpm, then speed, then the oldest: a popup or a gear digit takes milliseconds. Both are small and rare enough to starve nothing
    int at = 0;
    for (const uint8_t tag : {TAG_SPEED, TAG_RPM})
        for (int i = n_ - 1; i >= 0; i--)
            if (d_[i].tags & tag) at = i;
    d = d_[at];
    remove(at);
    return true;
}

Item* Scene::next(Item::Kind k, uint8_t tag, Color c) {
    assert(n_ < MAX);
    if (n_ == MAX) return nullptr;                  // asserts are off on the board: draw without it
    Item* i = &item_[n_++];
    i->kind = k, i->tag = tag, i->color = c;
    i->x = i->y = i->x1 = i->y1 = 0, i->ref = nullptr, i->count = i->version = 0, i->s[0] = 0;
    return i;
}
void Scene::fill(const Rect& r, Color c, uint8_t tag) {
    if (Item* i = next(Item::Kind::Fill, tag, c)) i->r = r;
}
void Scene::text(const Font& f, int x, int y, Align a, Color c, const char* s, uint8_t tag) {
    Item* i = next(Item::Kind::Text, tag, c);
    if (!i) return;
    snprintf(i->s, sizeof i->s, "%s", s);
    const int w = text_width(f, i->s);
    x -= a == Align::Right ? w : a == Align::Center ? w / 2 : 0;
    i->x = int16_t(x), i->y = int16_t(y), i->ref = &f;
    i->r = w ? box(x - FONT_OVERHANG, y + f.top, w + 2 * FONT_OVERHANG, f.bottom - f.top) : Rect{};
}
void Scene::textf(const Font& f, int x, int y, Align a, Color c, const char* fmt, ...) {
    char s[sizeof(Item::s)];
    va_list v;
    va_start(v, fmt);
    vsnprintf(s, sizeof s, fmt, v);
    va_end(v);
    text(f, x, y, a, c, s);
}
void Scene::sweep(const Sweep& g, int x, int y, int h, Color c) {
    Item* i = next(Item::Kind::Sweep, TAG_NONE, c);
    if (!i) return;
    i->r = box(x, y, Sweep::N, h), i->ref = &g, i->count = g.count;
}
// Everything a line with this half width can touch.
static Rect around(int x0, int y0, int x1, int y1, int half) {
    return {int16_t(std::min(x0, x1) - half), int16_t(std::min(y0, y1) - half), int16_t(std::max(x0, x1) + half + 1),
            int16_t(std::max(y0, y1) + half + 1)};
}
void Scene::line(int x0, int y0, int x1, int y1, int half, Color c) {
    Item* i = next(Item::Kind::Line, TAG_NONE, c);
    if (!i) return;
    i->r = around(x0, y0, x1, y1, half), i->count = uint32_t(half);
    i->x = int16_t(x0), i->y = int16_t(y0), i->x1 = int16_t(x1), i->y1 = int16_t(y1);
}
void Scene::map(const MapView& m, Color c) {
    Item* i = next(Item::Kind::Map, TAG_NONE, c);
    if (!i) return;
    i->r = MapView::AREA, i->ref = &m, i->count = m.count(), i->version = m.version();
}

void Scene::render(Canvas& c) const {
    c.fill(c.rect(), BLACK);
    for (int n = 0; n < n_; n++) {
        const Item& i = item_[n];
        const Rect r = intersect(i.r, c.rect());
        if (r.empty()) continue;
        switch (i.kind) {
        case Item::Kind::Fill: c.fill(i.r, i.color); break;
        case Item::Kind::Text: c.text(*static_cast<const Font*>(i.ref), i.x, i.y, i.s, i.color); break;
        case Item::Kind::Sweep: {
            const Sweep& g = *static_cast<const Sweep*>(i.ref);
            for (int x = r.x0; x < r.x1; x++) {
                const int k = x - i.r.x0;
                // Columns just ahead of the newest sample stay dark: they show where "now" is.
                if ((k + Sweep::N - int(i.count % Sweep::N)) % Sweep::N < Sweep::GAP) continue;
                c.fill({int16_t(x), int16_t(i.r.y1 - g.height[k]), int16_t(x + 1), i.r.y1}, i.color);
            }
            break;
        }
        case Item::Kind::Line: c.line(SCREEN, i.x, i.y, i.x1, i.y1, int(i.count), i.color); break;
        case Item::Kind::Map: {
            const TracePoint* p = static_cast<const MapView*>(i.ref)->px();
            for (uint32_t k = 1; k < i.count; k++) {
                const TracePoint a = p[k - 1], b = p[k];
                if (std::max(a.x, b.x) + MapView::HALF < r.x0 || std::min(a.x, b.x) - MapView::HALF >= r.x1) continue;
                c.line(i.r, a.x, a.y, b.x, b.y, MapView::HALF, i.color);
            }
            break;
        }
        }
    }
}

static bool same(const Item& a, const Item& b) {
    return a.kind == b.kind && a.color == b.color && a.r == b.r && a.x == b.x && a.y == b.y && a.ref == b.ref &&
           a.x1 == b.x1 && a.y1 == b.y1 && a.count == b.count && a.version == b.version && strcmp(a.s, b.s) == 0;
}
static void span(Damage& out, const Rect& r, int a, int b, uint8_t tag) {   // columns between a and b
    out.add({int16_t(std::min(a, b)), r.y0, int16_t(std::max(a, b)), r.y1}, tag);
}
static void diff_item(const Item& a, const Item& b, Damage& out) {
    if (same(a, b)) return;
    if (a.kind == b.kind && a.color == b.color && a.ref == b.ref) {
        const bool rows = a.r.y0 == b.r.y0 && a.r.y1 == b.r.y1;
        if (a.kind == Item::Kind::Fill && rows && !a.r.empty() && !b.r.empty() &&
            (a.r.x0 == b.r.x0 || a.r.x1 == b.r.x1)) {    // a bar that changed its length
            span(out, b.r, a.r.x0, b.r.x0, b.tag);
            span(out, b.r, a.r.x1, b.r.x1, b.tag);
            return;
        }
        if (a.kind == Item::Kind::Text && a.r == b.r && a.x == b.x && a.y == b.y) {   // only changed glyphs
            const Font& f = *static_cast<const Font*>(b.ref);
            int xa = a.x, xb = b.x;
            for (int i = 0; a.s[i] && b.s[i]; i++) {
                const Glyph *ga = f.find(a.s[i]), *gb = f.find(b.s[i]);
                const int na = xa + (ga ? ga->advance : 0), nb = xb + (gb ? gb->advance : 0);
                if (a.s[i] != b.s[i] || xa != xb)
                    span(out, b.r, std::min(xa, xb) - FONT_OVERHANG, std::max(na, nb) + FONT_OVERHANG, b.tag);
                xa = na, xb = nb;
            }
            if (strlen(a.s) == strlen(b.s)) return;
        }
        if (a.kind == Item::Kind::Sweep && a.r == b.r && b.count - a.count < uint32_t(Sweep::N / 2)) {
            const int from = int(a.count % Sweep::N), len = int(b.count - a.count) + Sweep::GAP;
            out.add(intersect(box(b.r.x0 + from, b.r.y0, len, b.r.h()), b.r));
            if (from + len > Sweep::N) out.add(box(b.r.x0, b.r.y0, from + len - Sweep::N, b.r.h()));
            return;
        }
        if (a.kind == Item::Kind::Map && a.version == b.version && b.count - a.count < 64) {   // the line grew
            const TracePoint* p = static_cast<const MapView*>(b.ref)->px();
            for (uint32_t k = std::max<uint32_t>(a.count, 1); k < b.count; k++)
                out.add(intersect(around(p[k - 1].x, p[k - 1].y, p[k].x, p[k].y, MapView::HALF), b.r));
            return;
        }
    }
    out.add(a.r, b.tag);
    out.add(b.r, b.tag);
}
void Scene::diff(const Scene& before, const Scene& after, Damage& out) {
    for (int i = 0; i < std::max(before.n_, after.n_); i++) {
        if (i >= after.n_) out.add(before.item_[i].r);
        else if (i >= before.n_) out.add(after.item_[i].r, after.item_[i].tag);
        else diff_item(before.item_[i], after.item_[i], out);
    }
}
}  // namespace dash
