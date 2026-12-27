#include <chrono>
#include <cstdlib>
#include "attitude.h"
#include "test.h"
using namespace dash;

namespace {
constexpr double R = 0.017453293, GR = 9.80665;
struct Sim {                                        // bike with lean and pitch angles, yaw rate and speed
    Attitude a;
    int64_t t = 1'000'000;
    double lean = 0, pitch = 0;                     // deg
    double yaw = 0, v = 0, acc = 0;                 // rad/s around the world's up, m/s, m/s^2
    double up_g = 0;                                // extra vertical acceleration (bumps, -1 = falling)
    double noise_g = 0, noise_dps = 0, vib_g = 0, vib_hz = 150;
    double bias[3] = {0, 0, 0};                     // dps: forward, left, up
    double m_lean = 0, m_pitch = 0;                 // mounting error
    bool speed_ok = true;
    float worst = 0;
    int period = 532;
    double lp = 0, pp = 0;
    static double rnd() { return rand() / double(RAND_MAX) * 2 - 1; }
    static int16_t q(double x) { return int16_t(std::fmax(-32768.0, std::fmin(32767.0, std::round(x)))); }
    static void tilt(double* w, double l, double p) {   // nominal axes seen by a sensor turned by l and p
        // inverse of Attitude::to_bike
        const double x = w[0] * std::cos(p) + w[2] * std::sin(p), z = -w[0] * std::sin(p) + w[2] * std::cos(p);
        const double y = w[1] * std::cos(l) + z * std::sin(l), zz = -w[1] * std::sin(l) + z * std::cos(l);
        w[0] = x; w[1] = y; w[2] = zz;
    }
    void run(double s) {
        for (int n = int(s * 1e6 / period); n--;) {
            t += period;
            const double dt = period * 1e-6, l = lean * R, p = pitch * R;
            v += acc * dt;
            // Up seen from the bike: pitch nose up, then lean right
            const double u[3] = {std::sin(p), std::cos(p) * std::sin(l), std::cos(p) * std::cos(l)};
            // Rates: change of lean around x, of pitch around -y (after lean), yaw around up
            const double dl = (l - lp) / dt, dp = (p - pp) / dt;
            lp = l; pp = p;
            double w[3] = {dl + yaw * u[0], -dp * std::cos(l) + yaw * u[1], dp * std::sin(l) + yaw * u[2]};
            const double vib = vib_g * std::sin(6.2831853 * vib_hz * double(t) * 1e-6);
            double f[3] = {u[0] * (1 + up_g) + acc / GR + vib, u[1] * (1 + up_g) + v * (w[2] - dp * std::sin(l)) / GR,
                           u[2] * (1 + up_g) - v * (w[1] + dp * std::cos(l)) / GR + vib};
            tilt(f, m_lean * R, m_pitch * R);
            for (double& x : w) x /= R;
            tilt(w, m_lean * R, m_pitch * R);
            for (int i = 0; i < 3; i++) { f[i] += noise_g * rnd(); w[i] += bias[i] + noise_dps * rnd(); }
            ImuRaw r;                               // forward = chip z, left = chip x, up = chip y
            r.acc[2] = q(f[0] * 2048); r.acc[0] = q(f[1] * 2048); r.acc[1] = q(f[2] * 2048);
            r.gyro[2] = q(w[0] * 16.4); r.gyro[0] = q(w[1] * 16.4); r.gyro[1] = q(w[2] * 16.4);
            const auto& o = a.sample(r, t, float(v), speed_ok);
            worst = std::fmax(worst, std::fmax(std::fabs(o.lean_deg - float(lean)), std::fabs(o.pitch_deg - float(pitch))));
        }
    }
    void corner(double to_deg, double s) {          // roll in with the yaw rate that balances the lean
        const double from = lean;
        for (int i = 1; i <= 100; i++) { lean = from + (to_deg - from) * i / 100; yaw = -GR * std::tan(lean * R) / v; run(s / 100); }
    }
    const AttitudeState& o() const { return a.state(); }
};
}
TEST(attitude_static_and_signs) {
    Sim s;
    s.noise_g = 0.02; s.noise_dps = 0.5;
    s.run(1);
    CHECK(s.o().valid);
    CHECK_NEAR(s.o().lean_deg, 0, 0.3);
    CHECK_NEAR(s.o().fwd_g, 0, 0.02);
    CHECK_NEAR(s.o().lat_g, 0, 0.02);
    CHECK_NEAR(s.o().vert_g, 1, 0.02);
    Sim l;                                          // standing on its side stand, nose up
    l.lean = -12; l.pitch = 5;
    l.lp = l.lean * R; l.pp = l.pitch * R;
    l.run(1);
    CHECK_NEAR(l.o().lean_deg, -12, 0.3);
    CHECK_NEAR(l.o().pitch_deg, 5, 0.3);
}
TEST(attitude_steady_corner_40_deg) {
    for (double lean : {40.0, -40.0}) {
        Sim s;
        s.bias[0] = 0.5; s.bias[2] = -0.4;
        s.noise_g = 0.1;
        s.run(5);
        s.v = 15;
        s.run(2);
        s.corner(lean, 1.0);
        s.run(3);
        CHECK_NEAR(s.o().lat_g, 0, 0.1);            // the accelerometer sees no lean
        CHECK_NEAR(s.o().vert_g, 1 / std::cos(40 * R), 0.1);
        CHECK_NEAR(s.o().lean_deg, lean, 2);
        CHECK(lean > 0 ? s.o().yaw_dps < -20 : s.o().yaw_dps > 20);
        s.worst = 0;
        s.run(60);                                  // long corner: no drift
        CHECK_NEAR(s.worst, 0, 2.5);
        s.corner(0, 1.0);
        s.run(1);
        CHECK_NEAR(s.o().lean_deg, 0, 2);
        CHECK_NEAR(lean > 0 ? s.o().max_lean_right_deg : s.o().max_lean_left_deg, 40, 2.5);
    }
}
TEST(attitude_braking_is_not_pitch) {
    Sim s;
    s.run(3);
    s.v = 25;
    s.run(1);
    s.worst = 0;
    s.acc = -7;
    s.run(3);
    CHECK_NEAR(s.worst, 0, 2.5);
    CHECK_NEAR(s.a.accel_mps2(), -7, 0.5);
    CHECK_NEAR(s.o().max_brake_g, 0.71, 0.05);
}
TEST(attitude_wheelie) {
    Sim s;
    s.run(3);
    s.v = 10;
    s.run(1);
    s.worst = 0;
    for (int i = 0; i <= 100; i++) { s.pitch = 0.4 * i; s.run(0.01); }
    s.run(5);
    CHECK_NEAR(s.o().pitch_deg, 40, 2);
    CHECK_NEAR(s.o().lean_deg, 0, 1);
}
TEST(attitude_engine_vibration) {
    Sim s;
    s.vib_g = 3; s.vib_hz = 145; s.noise_g = 0.3; s.noise_dps = 20;
    s.v = 12;
    s.run(30);
    s.worst = 0;
    s.run(10);
    CHECK_NEAR(s.worst, 0, 2);
    CHECK(!s.o().airborne && s.o().best_airtime_ms == 0);
}
TEST(attitude_bumps) {
    Sim s;
    s.run(2);
    s.v = 10;
    s.worst = 0;
    for (int i = 0; i < 40; i++) { s.up_g = 2.5; s.run(0.03); s.up_g = -0.8; s.run(0.07); s.up_g = 0; s.run(0.1); }
    CHECK_NEAR(s.worst, 0, 1.5);
    CHECK(s.o().best_airtime_ms == 0);
}
TEST(attitude_jump) {
    Sim s;
    s.v = 12;
    s.vib_g = 0.5;
    s.run(2);
    s.up_g = -1;
    s.run(0.05);
    CHECK(!s.o().airborne);
    s.run(0.55);
    CHECK(s.o().airborne);
    CHECK_NEAR(s.o().airtime_ms, 600, 30);
    s.up_g = 3;
    s.run(0.08);
    CHECK(!s.o().airborne);
    s.up_g = 0;
    s.run(1);
    CHECK_NEAR(s.o().airtime_ms, 600, 30);
    CHECK_NEAR(s.o().landing_g, 4, 0.5);
    CHECK_NEAR(s.o().best_airtime_ms, 600, 30);
    CHECK_NEAR(s.o().lean_deg, 0, 1);
    s.a.reset_peaks();
    CHECK(s.o().best_airtime_ms == 0 && s.o().max_fwd_g == 0);
}
TEST(attitude_sample_gaps) {
    Sim s;
    s.v = 15;
    s.run(2);
    for (int i = 0; i < 20; i++) { s.corner(i & 1 ? 0 : 25, 0.5); s.period = 8000; s.run(0.05); s.period = 532; }
    s.run(1);
    CHECK_NEAR(s.o().lean_deg, s.lean, 2.5);
    s.a.lost(s.t);
    CHECK(!s.o().valid);
    s.corner(0, 0.1);
    s.run(1);
    CHECK(s.o().valid);
    CHECK_NEAR(s.o().lean_deg, 0, 1);
}
TEST(attitude_handlebar_turn_at_standstill) {
    // The IMU sits on the bars: it yaws, and the raked steering axis tips it a little. Afterwards all is as before.
    Sim s;
    s.run(3);
    for (int k = 0; k < 10; k++)
        for (int i = 0; i < 200; i++) {
            const double turn = std::sin(i * 0.0314159);
            s.yaw = 1.2 * std::cos(i * 0.0314159) * (i < 200);
            s.lean = 12 * turn;
            s.run(0.01);
        }
    CHECK_NEAR(s.worst, 0, 2);
    s.yaw = 0; s.lean = 0;
    s.run(2);
    CHECK_NEAR(s.o().lean_deg, 0, 0.7);
    CHECK_NEAR(s.o().yaw_dps, 0, 0.5);
}
TEST(attitude_level_calibration) {
    Sim s;
    s.m_lean = 7; s.m_pitch = -15;
    s.noise_g = 0.02;
    s.run(3);
    int32_t l = 0, p = 0;
    CHECK(s.a.level(l, p));
    CHECK_NEAR(l, 700, 20);
    CHECK_NEAR(p, -1500, 20);
    s.a.configure(l, p);
    s.run(2);
    CHECK_NEAR(s.o().lean_deg, 0, 0.3);
    CHECK_NEAR(s.o().pitch_deg, 0, 0.3);
    CHECK_NEAR(s.o().fwd_g, 0, 0.02);
    s.v = 15;
    s.corner(35, 1);
    s.run(10);
    CHECK_NEAR(s.o().lean_deg, 35, 2);
    CHECK(!s.a.level(l, p));                        // not while riding
}
TEST(attitude_without_speed) {
    Sim s;
    s.speed_ok = false;
    s.run(2);
    s.v = 15;
    s.corner(30, 1);
    s.run(3);
    CHECK_NEAR(s.o().lean_deg, 30, 3);              // the gyro alone holds it for a while
}
TEST(attitude_cost) {
    Attitude a;
    ImuRaw r{{10, 2048, -20}, {3, -2, 5}};
    const auto b = std::chrono::steady_clock::now();
    float sum = 0;
    for (int i = 0; i < 1'000'000; i++) sum += a.sample(r, 1000 + i * 532LL, 10, true).lean_deg;
    const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - b).count() / 1e6;
    printf("measured on the host: Attitude::sample %.0f ns (%d)\n", ns, sum > 0);
}
