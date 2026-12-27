// A whole bike for complete rides: it makes sparks, wheel magnets, raw IMU samples and GPS fixes, and the real code of
// dash_rt, dash_lap and dash_ride turns them into features, in the order and at the rates of the board.
#pragma once
#include <cmath>
#include <map>
#include <random>
#include <string>
#include <vector>
#include "attitude.h"
#include "dash/ride.h"
#include "dash/topics.h"
#include "gear.h"
#include "speed.h"
#include "synth/ride.h"
#include "tach.h"
#include "test.h"

namespace full {
using namespace dash;
constexpr double RAD = 0.017453292519943295, G0 = 9.80665, MPH = 0.44704;

struct Moment { double a = 0, slope = 0, tilt = 0; bool air = false; };   // m/s2 along the road; road and trick in degrees

struct Rig {
    // The truth
    static inline int64_t s_clock = 1'000'000;            // goes on from rig to rig: the ride features are static
    int64_t t = s_clock += 60'000'000;
    double v = 0, s = 0, slope = 0, tilt = 0, lean = 0, bend = 0;
    double front_v = 0, front_turn = 0, rear_turn = 0, spin = 0, spark = 0;
    const synth::Track* track = nullptr;                  // null = straight north
    double radius = 0;                                    // of the bends of synth::oval()
    double noise_g = 0.1, vib_g = 0.4, noise_dps = 1, gps_noise_m = 1, lost = 0;
    int hz = 10;
    std::mt19937 rng{1};
    std::normal_distribution<double> gauss;
    // The dash
    Attitude att;
    Speed speed;
    Gear gear;
    Tach tach;
    RideInput in{};
    std::vector<GpsState> sent;                           // fixes on their way
    uint32_t commands = 0;
    std::vector<LapEvent> events;
    std::vector<Popup> popups;
    double worst_pitch = 0, worst_mph = 0, spin_peak = 0, lock_peak = 0;
    double old_pitch = 0, old_lean = 0, old_slope = 0;

    explicit Rig(uint32_t seed = 1) : rng(seed) {
        in.set = Settings{};
        speed.configure(in.set);
        tach.configure(1, 5);
        in.totals.valid = true;
        in.clock = {1'798'000'000'000'000, true};
        LapEvent e;
        Popup p;
        while (g_lap_events.pop(e)) {}
        while (g_popups.pop(p)) {}
        lap_init();
        static const bool once = (ride_init(), true);
        (void)once;
    }
    void command(RideCommand c) { commands |= 1u << int(c); }
    static int16_t q(double x) { return int16_t(std::lround(std::clamp(x, -32768.0, 32767.0))); }

    void tick(const Moment& m) {                          // 0.5 ms
        constexpr double dt = 0.0005;
        t += 500;
        const double v1 = std::max(0.0, v + m.a * dt), a = (v1 - v) / dt;
        v = v1;
        s += v * dt;
        slope = m.slope, tilt = m.tilt;
        double want_bend = 0;                             // 1/m, left > 0
        if (track) {
            const auto p = track->at(s), q2 = track->at(s + 0.5);
            want_bend = -std::remainder(q2.heading_deg - p.heading_deg, 360) * RAD / 0.5;
        }
        bend += (want_bend - bend) * dt / (0.15 + dt);
        lean = -std::atan(v * v * bend / G0) / RAD;
        const double pitch = slope + tilt, P = pitch * RAD, F = lean * RAD, T = slope * RAD;
        const double dP = (pitch - old_pitch) * RAD / dt, dF = (lean - old_lean) * RAD / dt, dT = (slope - old_slope) * RAD / dt;
        old_pitch = pitch, old_lean = lean, old_slope = slope;
        double A = (a * std::cos(T) - v * dT * std::sin(T)) / G0, U = 1 + (a * std::sin(T) + v * dT * std::cos(T)) / G0;
        const double Y = v * v * bend / G0, yaw = v * bend;
        if (m.air) A = 0, U = 0;
        const double x = A * std::cos(P) + U * std::sin(P), z = -A * std::sin(P) + U * std::cos(P);
        const double shake = v > 0.1 ? vib_g * std::sin(2 * M_PI * 130 * double(t) * 1e-6) : 0;
        const double f[3] = {x + shake, Y * std::cos(F) + z * std::sin(F), -Y * std::sin(F) + z * std::cos(F) + shake};
        const double w[3] = {dF + yaw * std::sin(P), -dP * std::cos(F) + yaw * std::cos(P) * std::sin(F),
                             dP * std::sin(F) + yaw * std::cos(P) * std::cos(F)};
        const auto n = [&](double sd) { return sd * gauss(rng); };
        ImuRaw r;                                         // forward = chip z, left = chip x, up = chip y
        r.acc[2] = q((f[0] + n(noise_g)) * 2048), r.acc[0] = q((f[1] + n(noise_g)) * 2048), r.acc[1] = q((f[2] + n(noise_g)) * 2048);
        r.gyro[2] = q((w[0] / RAD + n(noise_dps)) * 16.4), r.gyro[0] = q((w[1] / RAD + n(noise_dps)) * 16.4);
        r.gyro[1] = q((w[2] / RAD + n(noise_dps)) * 16.4);
        in.attitude = att.sample(r, t, in.speed.fused_mph / 2.236936f, in.speed.fused_valid);

        // Wheels: the front one turns freely while it is up, the rear one may spin
        front_v = tilt > 3 || m.air ? std::max(0.0, front_v - 1.0 * dt) : v;
        const double rear_v = tilt < -3 ? 0 : v * (1 + spin);
        front_turn += front_v * dt / 2.130 * 6;
        rear_turn += rear_v * dt / 2.050 * 4;
        if (front_turn >= 1) front_turn -= 1, speed.edge(false, t);
        if (rear_turn >= 1) rear_turn -= 1, speed.edge(true, t);
        const double mph = rear_v / MPH, RATIO[] = {420, 290, 215, 165, 130};
        int g = 0;
        while (g < 4 && mph * RATIO[g] > 8000) g++;
        spark += std::max(1800.0, mph * RATIO[g]) / 60 * dt;
        if (spark >= 1) spark -= 1, tach.edge(t);
        s_clock = t;
        if (t % 1000) return;
        tach.tick(t);
        in.tach = tach.state();
        while (!sent.empty() && sent.front().rx_us <= t) {
            in.gps = sent.front(), in.gps_new = true;
            speed.gps(in.gps);
            sent.erase(sent.begin());
        }
        const AttitudeState& o = att.state();
        in.speed = speed.step(t, {o.valid, att.accel_mps2(), o.pitch_deg});
        in.gear = gear.update(t, false, in.tach.rpm, in.speed.rear, in.set);
        worst_pitch = std::max(worst_pitch, std::fabs(o.pitch_deg - pitch));
        worst_mph = std::max(worst_mph, std::fabs(in.speed.fused_mph - v / MPH));
        if (hz && t % (1'000'000 / hz) == 0) fix();
        if (t % 10'000) return;
        in.now_us = t + 100;
        in.commands = commands, commands = 0;
        lap_step(in);
        ride_step(in);
        in.gps_new = false;
        LapEvent e;
        Popup p;
        while (g_lap_events.pop(e)) events.push_back(e);
        while (g_popups.pop(p)) popups.push_back(p);
        spin_peak = std::max(spin_peak, double(g_slip.get().spin_pct));
        lock_peak = std::max(lock_peak, double(g_slip.get().lock_pct));
    }
    void fix() {
        const auto p = track ? track->at(s) : synth::Track::At{0, s, 0};
        const double nx = gauss(rng) * gps_noise_m, ny = gauss(rng) * gps_noise_m;
        const bool gone = std::uniform_real_distribution<double>()(rng) < lost;
        if (gone) return;
        GpsState f{};
        f.fix = true, f.fix_us = t, f.rx_us = t + 120'000 + int64_t(rng() % 20'000);
        f.lat_deg = 45 + (p.y + ny) / M_PER_DEG;
        f.lon_deg = 7 + (p.x + nx) / M_PER_DEG / std::cos(45 * RAD);
        f.speed_mph = float(std::max(0.0, v + gauss(rng) * 0.1) / MPH), f.course_deg = float(p.heading_deg);
        f.hdop = 0.9f, f.sats = 12, f.rate_hz = uint8_t(hz);
        f.utc_ms = (t + in.clock.utc_offset_us) / 1000;
        sent.push_back(f);
    }
    // `secs` with m(0..1)
    template <class F> void go(double secs, F m) { for (int i = 0, n = int(std::lround(secs * 2000)); i < n; i++) tick(m(double(i) / n)); }
    void ride(double secs, double a = 0) { go(secs, [&](double) { return Moment{a, slope, 0}; }); }
    void to_mph(double mph, double a) { while (a > 0 ? v < mph * MPH : v > mph * MPH) tick({a, slope, 0}); }
    static double mix(double a, double b, double u) { return a + (b - a) * (1 - std::cos(M_PI * u)) / 2; }
    void hill(double to, double secs) { const double from = slope; go(secs, [&](double u) { return Moment{0, mix(from, to, u), 0}; }); }
    void tip(double to, double secs, double a = 0) { const double from = tilt; go(secs, [&](double u) { return Moment{a, slope, mix(from, to, u)}; }); }
    void balance(double secs, double a = 0) {             // +-4 degrees
        const double mid = tilt;
        go(secs, [&](double u) { return Moment{a, slope, mid + 4 * std::sin(u * secs * 4)}; });
        tip(mid, 0.05, a);
    }
    void wheelie(double deg, double secs, double down = 0.6) { tip(deg, 0.8, 1); balance(secs); tip(0, down); }
    // Up a ramp, `air` seconds of flight with the nose falling, a hard landing
    void jump(double ramp, double air) {
        const double road = slope;
        hill(road + ramp, 0.25);
        go(air, [&](double u) { return Moment{0, mix(road + ramp, road - 5, u), 0, true}; });
        go(0.12, [&](double u) { return Moment{0, mix(road - 5, road, u), 0}; });
    }
    int count(PopupKind k) const { int n = 0; for (auto& p : popups) n += p.kind == k; return n; }
};
}  // namespace full
