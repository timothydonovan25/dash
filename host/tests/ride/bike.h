// A bike for the tests: give it an acceleration and time passes in steps of 10 ms, like the ride task.
#pragma once
#include <cmath>
#include <functional>
#include <map>
#include <random>
#include <string>
#include "common.h"
#include "dash/geo.h"
#include "dash/parts.h"
#include "test.h"

namespace dash {
struct FakeStore : KvStore {
    std::map<std::string, uint64_t> v;
    bool fail_get = false, fail_set = false;
    int writes = 0;
    KvResult get(const char* k, uint64_t& out) override {
        if (fail_get) return KvResult::Error;
        const auto i = v.find(k);
        if (i == v.end()) return KvResult::NotFound;
        out = i->second;
        return KvResult::Ok;
    }
    bool set(const char* k, uint64_t x) override {
        writes++;
        if (fail_set) return false;
        v[k] = x;
        return true;
    }
};
extern FakeStore g_store;             // behind ride_store()
extern bool g_test_used;              // behind rt_test_used()

struct Bike {
    RideInput in{};
    double v = 0, d = 0;              // m/s, m: the truth
    double lat = 45, lon = -122;
    float noise_mph = 0, noise_g = 0, course = 0;
    int hz = 0;                       // GPS rate, 0 = none
    Standing standing;
    uint32_t stop = 0;
    std::mt19937 rng{1};
    std::function<void()> each;       // called after each step

    explicit Bike(int64_t t0 = 5'000'000) {
        in.now_us = t0;
        in.speed.front.alive = in.speed.rear.alive = in.speed.fused_valid = true;
        in.speed.shown_source = SpeedSource::Fused;
        in.attitude.valid = true;
        in.attitude.vert_g = 1;
        in.gear.gear = -1;
        in.totals.valid = true;
        in.clock = {1'800'000'000'000'000, true};
    }
    float noise(float sd) { return sd ? std::normal_distribution<float>(0, sd)(rng) : 0; }
    void step(double a = 0) {
        const double dt = 0.01, v1 = std::max(0.0, v + a * dt);
        const double go = (v + v1) / 2 * dt;
        d += go;
        a = (v1 - v) / dt;
        v = v1;
        in.now_us += 10'000;
        SpeedState& s = in.speed;
        s.t_us = in.now_us - 300;     // the speed task was here a little earlier
        s.distance_mm = uint64_t(d * 1000);
        s.fused_mph = v > 0 ? std::max(0.f, float(v) / MPS_PER_MPH + noise(noise_mph)) : 0;
        s.shown_mph = s.front.mph = s.rear.mph = s.fused_mph;
        AttitudeState& t = in.attitude;
        t.sample_us = in.now_us - 200;
        t.fwd_g = float(a / 9.80665) + std::sin(t.pitch_deg * RAD_PER_DEG) + noise(noise_g);
        lat += go * std::cos(course * RAD_PER_DEG) / M_PER_DEG;
        lon += go * std::sin(course * RAD_PER_DEG) / M_PER_DEG / std::cos(lat * RAD_PER_DEG);
        in.gps_new = hz && in.now_us % (1'000'000 / hz) < 10'000;
        if (in.gps_new) {
            GpsState& g = in.gps;
            g.rx_us = g.fix_us = in.now_us;
            g.fix = true, g.sats = 9, g.hdop = 1;
            g.lat_deg = lat, g.lon_deg = lon;
            g.speed_mph = float(v) / MPS_PER_MPH;
            g.utc_ms = (in.now_us + in.clock.utc_offset_us) / 1000;
        }
        stop = standing.update(in);
        if (each) each();
        in.commands = 0;
    }
    void run(double secs, double a = 0) { for (int i = 0, n = int(std::lround(secs * 100)); i < n; i++) step(a); }
    void to_mph(double mph, double a) { while (a > 0 ? v < mph * MPS_PER_MPH : v > mph * MPS_PER_MPH) step(a); }
    void command(RideCommand c) { in.commands |= 1u << int(c); }
};
inline int popups(PopupKind k, int arg = -1) {   // empties the ring, counts one kind
    Popup p;
    int n = 0;
    while (g_popups.pop(p)) n += p.kind == k && (arg < 0 || p.arg == arg);
    return n;
}
}  // namespace dash
