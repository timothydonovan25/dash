// A screen as a list of things to draw. Screen code describes the whole screen for the present state,
// every time. Comparing the new list with the one on the panel gives the damaged rectangles, so no
// widget has to remember what it drew. The list is also the frozen state from which strips are drawn.
#pragma once
#include "canvas.h"
#include "map.h"

namespace dash {
// What a changed item shows, for the latency probes.
enum Tag : uint8_t { TAG_NONE = 0, TAG_RPM = 1, TAG_SPEED = 2, TAG_BUTTON = 4 };

struct Dirty { Rect r; uint8_t tags; };

// Rectangles still to be sent: rpm first, then speed, then the oldest. Close ones are merged when that costs less wire time.
class Damage {
public:
    void add(const Rect& r, uint8_t tags = TAG_NONE);
    bool pop(Dirty& d);
    bool empty() const { return n_ == 0; }
    int size() const { return n_; }
    const Dirty& operator[](int i) const { return d_[i]; }
private:
    static constexpr int MAX = 24;
    static constexpr int WINDOW_PX = 300;   // a new panel window costs ~24 us, as much as 300 pixels
    void remove(int i);
    Dirty d_[MAX];
    int n_ = 0;
};

// Bars that are written left to right and wrap, so that a new sample changes only a few columns.
struct Sweep {
    static constexpr int N = 456, GAP = 8;
    uint8_t height[N]{};
    uint32_t count = 0;       // samples since the start; the next one goes to column count % N
    void push(int h) { height[count++ % N] = uint8_t(h); }
};

enum class Align : uint8_t { Left, Center, Right };

struct Item {
    enum class Kind : uint8_t { Fill, Text, Sweep, Line, Map } kind;
    uint8_t tag;
    Color color;
    Rect r;                   // everything the item can touch
    int16_t x, y;             // text: start of the first glyph, top of capitals. Line: start
    int16_t x1, y1;           // Line: end
    const void* ref;          // Font, Sweep or MapView
    uint32_t count;           // Sweep::count or MapView::count when recorded. Line: half width
    uint32_t version;         // MapView::version when recorded
    char s[48];
};

class Scene {
public:
    void clear() { n_ = 0; }
    void fill(const Rect& r, Color c, uint8_t tag = TAG_NONE);
    void text(const Font& f, int x, int y, Align a, Color c, const char* s, uint8_t tag = TAG_NONE);
    void textf(const Font& f, int x, int y, Align a, Color c, const char* fmt, ...)
        __attribute__((format(printf, 7, 8)));
    void sweep(const Sweep& g, int x, int y, int h, Color c);
    void line(int x0, int y0, int x1, int y1, int half, Color c);
    void map(const MapView& m, Color c);
    void render(Canvas& c) const;
    static void diff(const Scene& before, const Scene& after, Damage& out);
    int size() const { return n_; }
    const Item& operator[](int i) const { return item_[i]; }
    static constexpr int MAX = 144;
private:
    Item* next(Item::Kind k, uint8_t tag, Color c);
    Item item_[MAX];
    int n_ = 0;
};
inline constexpr Color BLACK = 0;
}  // namespace dash
