#include "bike.h"
#include "waypoints.h"
using namespace dash;

namespace {
constexpr auto START = WaypointId::Start, CAMP = WaypointId::Camp;
struct Rig : Bike {
    Waypoints* w = nullptr;
    Rig() { g_store = {}; hz = 1; popups(PopupKind::SaveFailed); boot(); }
    ~Rig() { delete w; }
    void boot() { delete w; w = new Waypoints; w->load(); each = [this] { w->step(in, stop); }; }
    // The same bike some hours later
    void later(double hours) { in.now_us += int64_t(hours * 3.6e9); in.gps = {}; boot(); }
    const Waypoint& at(WaypointId i) const { return w->state().w[int(i)]; }
};
}

TEST(waypoint_start_sets_itself_once) {
    Rig r;
    r.run(3);
    CHECK(r.at(START).set);
    CHECK_NEAR(r.at(START).lat, 45, 1e-6);
    CHECK(g_store.writes == 2);
    r.to_mph(30, 4);
    r.run(100);
    CHECK_NEAR(r.at(START).distance_m, r.d, 16);          // north of it, so it lies south
    CHECK_NEAR(r.at(START).bearing_deg, 180, 0.1);
    r.later(2);                                           // a break on the same day
    r.run(5);
    CHECK_NEAR(r.at(START).lat, 45, 1e-6);
    r.later(6.1);
    r.run(5);
    CHECK_NEAR(r.at(START).lat, r.lat, 1e-3);
}
TEST(waypoint_start_is_new_on_a_new_local_day) {
    Rig r;
    // 2027-01-15 08:00 UTC + now. Local midnight falls 1 h after the first start
    r.in.set.utc_offset_min = 15 * 60;
    r.run(3);
    r.to_mph(30, 4);
    r.run(100);
    r.in.gps = {};
    r.later(2);
    r.run(3);
    CHECK_NEAR(r.at(START).lat, r.lat, 1e-3);
}
TEST(waypoint_start_waits_for_a_good_fix_and_a_time) {
    Rig r;
    r.each = [&] { r.in.gps.hdop = 12; r.w->step(r.in, r.stop); };
    r.run(5);
    CHECK(!r.at(START).set);
    r.each = [&] { r.in.gps.utc_ms = 0; r.w->step(r.in, r.stop); };
    r.run(5);
    CHECK(!r.at(START).set);
}
TEST(waypoint_drop_clear_and_restart) {
    Rig r;
    r.command(RideCommand::DropWaypoint + CAMP);
    r.step();
    CHECK(popups(PopupKind::WaypointRefused, int(CAMP)) == 1 && !r.at(CAMP).set);
    r.lat = -33.5, r.lon = 179.9999;
    r.run(2);
    r.to_mph(20, 4);
    r.command(RideCommand::DropWaypoint + CAMP);          // while riding: written at once
    r.step();
    CHECK(popups(PopupKind::WaypointSet, int(CAMP)) == 1);
    r.boot();
    CHECK(r.at(CAMP).set);
    CHECK_NEAR(r.at(CAMP).lat, r.lat, 2e-4);
    CHECK_NEAR(r.at(CAMP).lon, 179.9999, 1e-6);
    r.command(RideCommand::ClearWaypoint + CAMP);
    r.step();
    CHECK(popups(PopupKind::WaypointCleared, int(CAMP)) == 1 && !r.at(CAMP).set);
    r.boot();
    CHECK(!r.at(CAMP).set);
}
TEST(waypoint_store_failures) {
    Rig r;
    r.run(2);
    g_store.fail_set = true;
    r.command(RideCommand::DropWaypoint + CAMP);
    r.step();
    CHECK(r.at(CAMP).set && popups(PopupKind::SaveFailed) == 1);
    g_store.fail_set = false;
    r.to_mph(20, 4);
    r.to_mph(0, -4);
    r.run(2);
    CHECK(g_store.v.count("wp_camp"));                    // second try at the next stop
    g_store.fail_get = true;
    r.boot();
    g_store.writes = 0;
    r.command(RideCommand::DropWaypoint + CAMP);
    r.run(3);
    CHECK(g_store.writes == 0 && r.at(CAMP).set && popups(PopupKind::SaveFailed) == 1);
    r.in.gps.fix = false;
    r.hz = 0;
    r.run(1);
    CHECK(!r.w->state().valid);
}
