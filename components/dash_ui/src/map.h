// The display's copy of a Trace, scaled to pixels. North is up. UI task only.
#pragma once
#include "canvas.h"
#include "dash/trace.h"

namespace dash {
class MapView {
public:
    static constexpr Rect AREA{3, 12, 343, 274};    // between the slip bar and the bottom strip
    static constexpr int HALF = 1;                  // the line is 3 pixels wide
    void init();                                    // allocates; without memory the map stays empty
    // Copies what is new. If the line has left the area, the scale changes, at most once per second.
    void update(const Trace& t, int64_t now_us);
    // Pixels of a place. False = no map, or outside the area.
    bool place(double lat, double lon, int& x, int& y) const;

    // For Scene: px() only grows while version() stays the same.
    const TracePoint* px() const { return px_; }
    uint32_t count() const { return count_; }
    uint32_t version() const { return version_; }
private:
    void fit();
    TracePoint project(float x, float y) const;
    const Trace* source_ = nullptr;
    Trace::View view_{};
    TracePoint *world_ = nullptr, *px_ = nullptr;
    uint32_t done_ = 0, count_ = 0, version_ = 0;   // points of view_ in px_; entries of px_
    int x0_ = 0, x1_ = 0, y0_ = 0, y1_ = 0;         // around all points, in trace units
    float cx_ = 0, cy_ = 0, scale_ = 0;             // middle of the area; pixels per unit, 0 = no scale yet
    bool outside_ = false;
    int64_t next_fit_us_ = 0;
};
}  // namespace dash
