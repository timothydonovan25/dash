#include "bike.h"
#include "stunts.h"
using namespace dash;

namespace {
struct Rig : Bike {
    Stunts s;
    float road = 0, tilt = 0;         // the truth
    float shake = 0.4f;
    bool front_free = false;
    float front_mph = 0;
    Rig(double mph = 25) {
        noise_g = 0.05f;
        each = [this] {
            in.attitude.pitch_deg = road + tilt + noise(shake);
            if (!front_free) front_mph = in.speed.fused_mph;
            in.speed.front.mph = front_mph;
            s.step(in);
        };
        to_mph(mph, 4);
        run(3);
    }
    // Pitch goes to `deg` in `secs`
    void tip(float deg, double secs, double a = 0) {
        const float from = tilt;
        const int n = std::max(1, int(secs * 100));
        for (int i = 1; i <= n; i++) { tilt = from + (deg - from) * float(i) / float(n); front_free = tilt > 3; step(a); }
    }
    // Balancing: +-4 degrees
    void hold(double secs, double a = 0) {
        const float mid = tilt;
        for (int i = 0; i < int(secs * 100); i++) { tilt = mid + 4 * std::sin(float(i) * 0.04f); step(a); }
        tilt = mid;
    }
    void wheelie(double secs, float deg = 40, double down = 0.5) { tip(deg, 0.4); hold(secs); tip(0, down); run(0.3); }
    const StuntState& st() const { return s.state(); }
};
}

TEST(stunt_wheelie_counts) {
    Rig r;
    r.tip(40, 0.4);
    r.hold(3);
    CHECK(r.st().live.kind == StuntKind::Wheelie && g_stunt.get().live.points > 0);
    r.tip(0, 0.6);
    r.run(0.3);
    CHECK(r.st().live.kind == StuntKind::None && r.st().count == 1);
    const Stunt& x = r.st().last;
    CHECK(x.kind == StuntKind::Wheelie && x.grade == StuntGrade::Normal);
    CHECK_NEAR(x.max_deg, 44, 2);
    CHECK_NEAR(x.ms, 3000 + 200 + 540, 150);
    CHECK_NEAR(x.distance_ft, x.ms * 1e-3 * 25 * 1.4667, 3);
    CHECK(r.st().score == x.points && r.st().best_wheelie.points == x.points && !r.st().best_stoppie.points);
    CHECK(g_stunt.get().last.points == x.points);
}
TEST(stunt_landing_changes_the_points) {
    int32_t points[3];
    const double down[3] = {1.5, 0.6, 0.25};
    const StuntGrade grade[3] = {StuntGrade::Smooth, StuntGrade::Normal, StuntGrade::Hard};
    for (int i = 0; i < 3; i++) {
        Rig r;
        r.wheelie(3, 40, down[i]);
        CHECK(r.st().last.grade == grade[i]);
        points[i] = r.st().last.points;
    }
    CHECK(points[0] > points[1] && points[1] > points[2]);
}
TEST(stunt_stoppie_counts) {
    Rig r(40);
    r.tip(-30, 0.3, -7);
    r.hold(0.9, -7);
    r.tip(0, 0.3, -3);
    r.run(0.3);
    CHECK(r.st().last.kind == StuntKind::Stoppie && r.st().count == 1);
    CHECK_NEAR(r.st().last.max_deg, 33, 3);
}
TEST(stunt_chain_multiplies) {
    Rig r;
    for (int i = 0; i < 8; i++) { r.wheelie(1); r.run(1); }
    CHECK(r.st().count == 8 && r.st().last.chain_x10 == 40);
    r.run(5);
    r.wheelie(1);
    CHECK(r.st().last.chain_x10 == 10);
}
TEST(stunt_short_one_scores_nothing) {
    Rig r;
    r.tip(26, 0.2);
    r.run(0.15);
    r.tip(0, 0.1);
    r.run(1);
    CHECK(r.st().count == 0 && r.st().last_us == 0);
}
TEST(stunt_loop_out_scores_nothing_and_breaks_the_chain) {
    Rig r;
    r.wheelie(1);
    const int32_t score = r.st().score;
    r.tip(80, 1);
    r.run(1);
    CHECK(r.st().last.grade == StuntGrade::LoopOut && r.st().score == score && r.st().last.points == 0);
    r.tip(0, 0.5);
    r.run(0.5);
    r.wheelie(1);
    CHECK(r.st().count == 2 && r.st().last.chain_x10 == 10);
}
TEST(stunt_hills_do_not_count) {
    Rig r;
    for (float top : {12.f, -12.f, 18.f, 0.f}) {          // roads
        const float from = r.road;
        for (int i = 0; i < 150; i++) { r.road = from + (top - from) * float(i) / 150; r.step(); }
        r.run(20);
    }
    CHECK(r.st().count == 0);
    r.wheelie(2);                                         // and still a wheelie after them
    CHECK(r.st().count == 1);
}
TEST(stunt_wall_of_a_hill_is_found_out) {
    for (double a : {0.0, 1.0}) {                         // constant speed: pitch stands still; faster: front wheel follows
        Rig r;
        for (int i = 0; i < 20; i++) { r.road = float(i) * 1.4f; r.step(); }
        if (a > 0) r.shake = 2.5f;
        r.run(6, a);
        CHECK(r.st().live.kind == StuntKind::None && r.st().count == 0);
        for (int i = 0; i < 20; i++) { r.road = float(19 - i) * 1.4f; r.step(); }   // over the top without brakes
        r.run(5);
        CHECK(r.st().count == 0);
    }
}
TEST(stunt_wheelie_uphill_is_measured_against_the_hill) {
    Rig r;
    for (int i = 0; i < 200; i++) { r.road = float(i) * 0.05f; r.step(); }
    r.run(6);
    r.wheelie(3, 35);
    CHECK_NEAR(r.st().last.max_deg, 39, 2);
}
TEST(stunt_jump_does_not_count) {
    Rig r(35);
    for (int i = 0; i < 25; i++) { r.road = float(i); r.step(); }       // ramp
    r.in.attitude.airborne = true;
    r.tip(10, 0.8);
    r.in.attitude.airborne = false;
    r.road = 0;
    r.tip(25, 0.02);                                      // rear wheel first
    r.run(0.5);
    r.tip(0, 0.3);
    r.run(3);
    CHECK(r.st().count == 0 && r.st().last_us == 0);
}
TEST(stunt_bumps_and_braking_do_not_count) {
    Rig r(45);
    r.tip(14, 0.06); r.tip(-12, 0.1); r.tip(0, 0.06);
    r.tip(-9, 0.2, -8);                                   // the fork dives
    r.run(1.6, -8);
    r.tip(0, 0.2);
    r.run(2);
    CHECK(r.st().count == 0);
}
TEST(stunt_lost_imu_forgets_the_trick) {
    Rig r;
    r.tip(40, 0.4);
    r.hold(2);
    r.in.attitude.valid = false;
    r.run(0.5);
    CHECK(r.st().live.kind == StuntKind::None && g_stunt.get().live.kind == StuntKind::None);
    r.in.attitude.valid = true;
    r.tilt = 0;
    r.run(2);
    CHECK(r.st().count == 0);
}
