#include "map.h"
#include <algorithm>
#include <cmath>
#include "dash/parts.h"

namespace dash {
static constexpr float MIN_SPAN_M = 100;            // GPS noise at standstill must not fill the screen
static constexpr float ROOM = 1.25f;                // so that a growing line does not need a new scale at once

void MapView::init() {
    world_ = static_cast<TracePoint*>(big_alloc(Trace::CAP * sizeof(TracePoint)));
    px_ = static_cast<TracePoint*>(big_alloc(Trace::CAP * sizeof(TracePoint)));
}
TracePoint MapView::project(float x, float y) const {
    const auto px = [](float v) { return int16_t(std::lround(std::clamp(v, -4000.f, 4000.f))); };
    return {px(float(AREA.x0 + AREA.x1) / 2 + (x - cx_) * scale_), px(float(AREA.y0 + AREA.y1) / 2 - (y - cy_) * scale_)};
}
void MapView::fit() {
    cx_ = float(x0_ + x1_) / 2, cy_ = float(y0_ + y1_) / 2;
    const float least = MIN_SPAN_M / view_.unit_m;
    scale_ = std::min(float(AREA.w()) / std::max(float(x1_ - x0_) * ROOM, least), float(AREA.h()) / std::max(float(y1_ - y0_) * ROOM, least));
    done_ = count_ = 0;
    version_++;
}
void MapView::update(const Trace& t, int64_t now) {
    if (!world_ || !px_) return;
    const uint32_t generation = view_.generation;
    if (source_ != &t) source_ = &t, view_ = {}, scale_ = 0;
    const bool ok = t.copy(world_, view_);
    if (!ok || view_.generation != generation) scale_ = 0;      // other points, maybe another origin
    if (scale_ == 0 && count_) count_ = 0, version_++;
    if (!ok || !view_.count) return;
    if (scale_ == 0) {
        x0_ = x1_ = world_[0].x, y0_ = y1_ = world_[0].y;
        done_ = 0;
    }
    for (uint32_t i = done_; i < view_.count; i++) {
        x0_ = std::min(x0_, int(world_[i].x)), x1_ = std::max(x1_, int(world_[i].x));
        y0_ = std::min(y0_, int(world_[i].y)), y1_ = std::max(y1_, int(world_[i].y));
    }
    if (scale_ == 0 || (outside_ && now >= next_fit_us_)) {
        fit();
        outside_ = false;
        next_fit_us_ = now + 1'000'000;
    }
    for (; done_ < view_.count; done_++) {
        const TracePoint p = project(world_[done_].x, world_[done_].y);
        outside_ |= p.x < AREA.x0 + HALF || p.x >= AREA.x1 - HALF || p.y < AREA.y0 + HALF || p.y >= AREA.y1 - HALF;
        if (!count_ || p.x != px_[count_ - 1].x || p.y != px_[count_ - 1].y) px_[count_++] = p;
    }
}
bool MapView::place(double lat, double lon, int& x, int& y) const {
    if (scale_ == 0) return false;
    const Local at = geo_local(view_.lat0, view_.lon0, lat, lon);
    const TracePoint p = project(at.x_m / view_.unit_m, at.y_m / view_.unit_m);
    x = p.x, y = p.y;
    return x >= AREA.x0 && x < AREA.x1 && y >= AREA.y0 && y < AREA.y1;
}
}  // namespace dash
