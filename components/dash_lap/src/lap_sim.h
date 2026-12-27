// Bench only: a bike on an oval, two straights of 200 m and two half circles of 30 m radius, as 10 Hz GPS fixes.
#pragma once
#include <cmath>
#include "dash/types.h"
#include "lap_timer.h"

namespace dash::lap {
class OvalSim {
public:
    static constexpr float STRAIGHT = 200, RADIUS = 30, BEND = 3.14159265f * RADIUS, LENGTH = 2 * (STRAIGHT + BEND);
    void restart() { *this = {}; }
    bool running() const { return last_us_ != 0; }
    // True = a new fix in g. Each lap has another pace, so that delta and best lap move
    bool fix(int64_t now, float mph, GpsState& g) {
        if (last_us_ && now - last_us_ < 100'000) return false;
        const float v = mph * MPS_PER_MPH * (1 + 0.05f * float(lap_ % 3)) * (1 + 0.2f * std::sin(way_ * 6.2831853f / LENGTH));
        if (last_us_) way_ += v * float(now - last_us_) * 1e-6f;
        last_us_ = now;
        if (way_ >= LENGTH) way_ = std::fmod(way_, LENGTH), lap_++;
        const bool back = way_ >= STRAIGHT + BEND;        // the second half is the first one, turned round
        const float s = back ? way_ - STRAIGHT - BEND : way_, a = s > STRAIGHT ? (s - STRAIGHT) / RADIUS : 0;
        Local p{std::fmin(s, STRAIGHT) + RADIUS * std::sin(a), RADIUS - RADIUS * std::cos(a)};
        if (back) p = {STRAIGHT - p.x_m, 2 * RADIUS - p.y_m};
        g = {};
        g.fix = true;
        g.rx_us = now;
        g.fix_us = now - 80'000;                          // as a receiver: the line is then set ahead of the fix, and lap 0 starts
        g.lat_deg = 45, g.lon_deg = 7;
        geo_move(g.lat_deg, g.lon_deg, p);
        g.speed_mph = v / MPS_PER_MPH;
        g.course_deg = std::fmod(90 - a / RAD_PER_DEG + (back ? 180.f : 360.f), 360.f);
        g.hdop = 1, g.sats = 12, g.rate_hz = 10;
        return true;
    }
private:
    int64_t last_us_ = 0;
    float way_ = 20;                                      // the line is set here
    uint32_t lap_ = 0;
};
}  // namespace dash::lap
