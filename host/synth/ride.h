// Synthetic rides for the lap tests and host/replay.cpp: a closed track, a speed profile, a GPS receiver with faults.
// The true crossing times come with the samples.
#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <random>
#include <utility>
#include <vector>
#include "dash/geo.h"
#include "dash/ride.h"

namespace synth {
using namespace dash;

// A closed curve by distance, made from any x(u), y(u) with u in [0, 1). Metres east and north.
struct Track {
    struct P { double x, y, s; };
    std::vector<P> p;
    double length = 0;

    template <class F> explicit Track(F curve, int n = 20'000) {
        for (int i = 0; i <= n; i++) {
            const auto [x, y] = curve(double(i % n) / n);
            if (i) length += std::hypot(x - p.back().x, y - p.back().y);
            p.push_back({x, y, length});
        }
    }
    struct At { double x, y, heading_deg; };
    At at(double s) const {
        s = std::fmod(s, length);
        if (s < 0) s += length;
        size_t i = size_t(std::upper_bound(p.begin(), p.end(), s, [](double v, const P& q) { return v < q.s; }) - p.begin());
        i = std::clamp<size_t>(i, 1, p.size() - 1);
        const P &a = p[i - 1], &b = p[i];
        const double f = (s - a.s) / (b.s - a.s), h = std::atan2(b.x - a.x, b.y - a.y) * 180 / M_PI;
        return {a.x + f * (b.x - a.x), a.y + f * (b.y - a.y), h < 0 ? h + 360 : h};
    }
};
// Two straights and two half circles. s = 0 is the middle of the first straight, heading east.
inline Track oval(double straight = 300, double radius = 40) {
    const double len = 2 * straight + 2 * M_PI * radius;
    return Track([=](double u) {
        double s = u * len;
        const auto arc = [&](double x0, double a) { return std::pair{x0 + radius * std::sin(a), radius - radius * std::cos(a)}; };
        if (s < straight / 2) return std::pair{s, 0.0};
        s -= straight / 2;
        if (s < M_PI * radius) return arc(straight / 2, s / radius);
        s -= M_PI * radius;
        if (s < straight) return std::pair{straight / 2 - s, 2 * radius};
        s -= straight;
        if (s < M_PI * radius) return arc(-straight / 2, M_PI + s / radius);
        s -= M_PI * radius;
        return std::pair{-straight / 2 + s, 0.0};
    });
}
// Crosses itself in the middle. s = 0 is at the end of one loop.
inline Track eight(double size = 250) {
    return Track([=](double u) {
        const double a = 2 * M_PI * u;
        return std::pair{size * std::cos(a), size * std::sin(a) * std::cos(a)};
    });
}

struct Options {
    int hz = 10;
    double noise_m = 0;                                   // one sigma, each axis, each fix by itself
    double speed_noise_mps = 0;
    double lost = 0;                                      // part of the fixes that never come
    int64_t delay_us = 120'000, jitter_us = 0;            // fix_us is exact, rx_us = fix_us + delay + 0..jitter
    int laps = 5;
    double speed_mps = 22, swing = 0.35;                  // speed goes up and down by `swing` along the lap
    int swings = 3;
    std::vector<double> pace;                             // factor from half a lap before crossing k to half a lap after; last one repeats; empty = 1
    double line_s = 0;                                    // where the finish line is, metres along the track
    double lead_in_m = 60;                                // the ride starts this far before the line
    double lat0 = 45, lon0 = 7;
    int64_t start_us = 5'000'000;
    uint32_t seed = 1;
    std::function<bool(int64_t)> hidden;                  // true = no fix at this time since the start
};
struct Ride {
    std::vector<GpsState> gps;                            // in order of rx_us
    std::vector<int64_t> cross_us;                        // true crossings of the line: laps + 1 of them
    double line_lat, line_lon;
    float line_heading;
};
inline std::pair<double, double> to_deg(const Options& o, double x, double y) {
    double lon = o.lon0 + x / (M_PER_DEG * std::cos(o.lat0 * M_PI / 180));
    if (lon >= 180) lon -= 360;
    return {o.lat0 + y / M_PER_DEG, lon};
}
inline Ride make(const Track& t, const Options& o = {}) {
    Ride r;
    const auto line = t.at(o.line_s);
    std::tie(r.line_lat, r.line_lon) = to_deg(o, line.x, line.y);
    r.line_heading = float(line.heading_deg);
    std::mt19937 rng(o.seed);
    std::normal_distribution<double> gauss;
    std::uniform_real_distribution<double> flat;
    double d = -o.lead_in_m;                              // from the line
    const double dt = 1e-3;
    const int64_t period = 1'000'000 / o.hz;
    int64_t next_fix = 0;
    for (int64_t us = 0; d < o.laps * t.length + o.lead_in_m; us += 1000) {
        const int lap = std::max(0, int(std::floor(d / t.length + 0.5)));
        const double pace = o.pace.empty() ? 1 : o.pace[std::min(size_t(lap), o.pace.size() - 1)];
        const double v = o.speed_mps * pace * (1 + o.swing * std::sin(2 * M_PI * o.swings * d / t.length));
        if (us >= next_fix) {
            next_fix += period;
            const auto p = t.at(o.line_s + d);
            const double nx = gauss(rng) * o.noise_m, ny = gauss(rng) * o.noise_m, nv = gauss(rng) * o.speed_noise_mps;
            const bool lost = flat(rng) < o.lost;
            const int64_t jitter = int64_t(flat(rng) * double(o.jitter_us));
            if (!lost && !(o.hidden && o.hidden(us))) {
                GpsState g{};
                g.fix = true;
                g.fix_us = o.start_us + us;
                g.rx_us = g.fix_us + o.delay_us + jitter;
                std::tie(g.lat_deg, g.lon_deg) = to_deg(o, p.x + nx, p.y + ny);
                g.speed_mph = float(std::max(0.0, v + nv)) / MPS_PER_MPH;
                g.course_deg = float(p.heading_deg);
                g.hdop = 0.9f, g.sats = 12, g.rate_hz = uint8_t(o.hz);
                g.utc_ms = 1'798'000'000'000 + g.fix_us / 1000;
                r.gps.push_back(g);
            }
        }
        const double d1 = d + v * dt;
        const double k = std::ceil(d / t.length) * t.length;             // the next line crossing by distance
        if (d < k + 1e-9 && d1 >= k + 1e-9 && k >= 0) r.cross_us.push_back(o.start_us + us + int64_t((k - d) / v * 1e6));
        d = d1;
    }
    return r;
}

// Drives lap_step() as main/ride_task.cpp does: 100 passes per second, each fix when it arrives.
struct Driver {
    RideInput in{};
    uint32_t pending = 0;                                 // commands for the next step
    std::function<void()> after;                          // after each step
    void command(RideCommand c) { pending |= 1u << int(c); }
    void step() {
        in.commands = pending;
        pending = 0;
        lap_step(in);
        in.gps_new = false;
        if (after) after();
        in.now_us += 10'000;
    }
    void idle(int64_t us) { for (const int64_t end = in.now_us + us; in.now_us < end;) step(); }
    void ride(const Ride& r) {
        for (const GpsState& g : r.gps) {
            while (in.now_us < g.rx_us) step();
            in.gps = g;
            in.gps_new = true;
            in.speed.t_us = g.rx_us, in.speed.shown_mph = g.speed_mph, in.speed.shown_source = SpeedSource::Gps;
            step();
        }
    }
};
}  // namespace synth
