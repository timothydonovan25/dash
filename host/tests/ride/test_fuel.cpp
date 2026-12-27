#include "bike.h"
#include "fuel.h"
#include "service.h"
using namespace dash;

namespace {
template <class F> struct Rig : Bike {
    F f;
    Rig() {
        popups(PopupKind::SaveFailed);
        f.load();
        each = [this] { f.step(in, stop); };
    }
};
}

TEST(fuel_burn_stays_between_the_two_rates) {
    g_store = {};
    Rig<Fuel> r;
    r.run(2);
    CHECK(r.f.state().valid && r.f.state().burn_gph == 0);
    CHECK_NEAR(r.f.state().left_gal, 1.6, 1e-6);
    r.in.tach.rpm = 1800;
    r.run(2);
    CHECK_NEAR(r.f.state().burn_gph, 0.18, 1e-3);
    r.in.tach.rpm = 5000;
    r.to_mph(40, 3);
    r.run(4);
    const float cruise = r.f.state().burn_gph;
    CHECK(cruise > 0.25f && cruise < 0.7f);
    r.in.tach.rpm = 9000;
    r.to_mph(70, 5);
    r.run(1.2, 6);
    CHECK_NEAR(r.f.state().burn_gph, 1.40, 0.01);
    r.to_mph(40, -6);
    CHECK(r.f.state().burn_gph < 0.45f);                  // closed throttle
}
TEST(fuel_uphill_costs_more) {
    g_store = {};
    Rig<Fuel> r;
    r.in.tach.rpm = 5000;
    r.to_mph(30, 3);
    r.run(4);
    const float flat = r.f.state().burn_gph;
    r.in.attitude.pitch_deg = 8;
    r.run(4);
    CHECK(r.f.state().burn_gph > flat + 0.1f);
}
TEST(fuel_is_kept_over_a_restart_and_refilled) {
    g_store = {};
    float used;
    {
        Rig<Fuel> r;
        r.in.tach.rpm = 6000;
        r.to_mph(40, 4);
        r.run(600);
        CHECK(r.f.state().range_mi > 20 && r.f.state().range_mi < 300);
        CHECK(g_store.writes == 0);                       // nothing written while riding
        r.to_mph(0, -4);
        r.run(60);
        CHECK(g_store.writes == 1);
        used = r.f.state().used_gal;
    }
    Rig<Fuel> r;
    r.run(1);
    CHECK_NEAR(r.f.state().used_gal, used, 0.01);
    r.command(RideCommand::FilledUp);
    r.step();
    CHECK(r.f.state().used_gal == 0 && g_store.v["fuel_used"] == 0 && popups(PopupKind::TankFilled) == 1);
}
TEST(fuel_empty_tank_stays_at_zero) {
    g_store = {};
    g_store.v["fuel_used"] = 1'599'900;
    Rig<Fuel> r;
    r.in.tach.rpm = 1800;
    r.run(20);
    CHECK(r.f.state().left_gal == 0 && r.f.state().used_gal > 1.6f);
}
TEST(fuel_unreadable_is_never_overwritten) {
    g_store = {};
    g_store.fail_get = true;
    Rig<Fuel> r;
    r.in.tach.rpm = 5000;
    r.to_mph(30, 4);
    r.to_mph(0, -4);
    r.run(5);
    r.command(RideCommand::FilledUp);
    r.run(2);
    CHECK(!r.f.state().valid && g_store.writes == 0 && popups(PopupKind::SaveFailed) == 1);
}
TEST(service_counts_down_and_restarts) {
    g_store = {};
    Rig<Service> r;
    r.in.totals.engine_s = 9 * 3600;
    r.run(2);
    CHECK(!r.f.state().enabled && !r.f.state().due);      // interval 0
    r.in.set.service_h = 10;
    r.run(2);
    CHECK(r.f.state().enabled && !r.f.state().due);
    CHECK_NEAR(r.f.state().left_h, 1, 1e-4);
    r.in.totals.engine_s = 11 * 3600;
    r.run(2);
    CHECK(r.f.state().due);
    CHECK_NEAR(r.f.state().left_h, -1, 1e-4);
    r.in.set.service_h = 15;                              // interval changed
    r.run(2);
    CHECK(!r.f.state().due);
    r.in.set.service_h = 10;
    r.command(RideCommand::ServiceDone);
    r.step();
    CHECK(!r.f.state().due && popups(PopupKind::ServiceDone) == 1 && g_store.v["service_s"] == 11 * 3600);
    r.in.totals.engine_s = 0;                             // totals lost: not a negative time
    r.run(2);
    CHECK_NEAR(r.f.state().left_h, 10, 1e-4);
}
TEST(service_unknown_is_never_due) {
    g_store = {};
    Rig<Service> r;
    r.in.set.service_h = 10;
    r.in.totals.engine_s = 99 * 3600;
    r.in.totals.valid = false;
    r.command(RideCommand::ServiceDone);
    r.run(2);
    CHECK(!r.f.state().due && g_store.writes == 0 && popups(PopupKind::SaveFailed) == 1);
    g_store.fail_get = true;
    Rig<Service> q;
    q.in.set.service_h = 10;
    q.in.totals.engine_s = 99 * 3600;
    q.command(RideCommand::ServiceDone);
    q.run(2);
    CHECK(!q.f.state().due && g_store.writes == 0);
}
