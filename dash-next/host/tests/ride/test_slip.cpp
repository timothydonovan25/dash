#include "bike.h"
#include "slip.h"
using namespace dash;

namespace {
struct Rig : Bike {
    Slip s;
    float tilt = 0, front = 0, rear = 0;
    Rig() {
        each = [this] { in.speed.front_slip_pct = front; in.speed.rear_slip_pct = rear; s.step(in, tilt); };
        to_mph(30, 5);
    }
};
}

TEST(slip_shows_spin_and_holds_the_peak) {
    Rig r;
    r.rear = 5;
    r.run(1);
    CHECK(!r.s.state().spin_pct);                         // noise
    r.rear = 40;
    r.run(0.1);
    r.rear = 0;
    r.run(0.6);
    CHECK(r.s.state().spin_pct == 0 && r.s.state().spin_peak_pct == 40);
    r.run(0.2);
    CHECK(r.s.state().spin_peak_pct == 0 && g_slip.get().spin_peak_pct == 0);
    const uint32_t seq = g_slip.seq();
    r.run(1);
    CHECK(g_slip.seq() == seq);                           // nothing to say, nothing published
}
TEST(slip_lock_is_the_worse_wheel) {
    Rig r;
    r.front = -30, r.rear = -100;
    r.run(0.1);
    CHECK(r.s.state().lock_peak_pct == 100 && !r.s.state().lock_front);
    r.rear = 0;
    r.run(0.8);
    CHECK(r.s.state().lock_peak_pct == 30 && r.s.state().lock_front && r.s.state().spin_pct == 0);
}
TEST(slip_is_zero_when_it_means_nothing) {
    Rig r;
    r.front = r.rear = -50;
    r.in.attitude.airborne = true;
    r.run(1);
    CHECK(!r.s.state().lock_pct);
    r.in.attitude.airborne = false;
    r.in.speed.front.alive = r.in.speed.rear.alive = false;
    r.run(1);
    CHECK(!r.s.state().lock_pct);
    r.in.speed.front.alive = true;
    r.tilt = 30;                                          // wheelie
    r.run(1);
    CHECK(!r.s.state().lock_pct);
    r.tilt = 0;
    r.run(0.1);
    CHECK(!r.s.state().lock_pct);                         // the front wheel spins up after the landing
    r.run(0.6);
    CHECK(r.s.state().lock_pct == 50);
    r.to_mph(3, -9);
    r.run(1);
    CHECK(!r.s.state().lock_pct && !r.s.state().lock_peak_pct);
}
