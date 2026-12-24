#include "check.hpp"
#include "core/route/follow.hpp"

using namespace core::route;

namespace {

// 1 km east, then 1 km north, a point every 100 m, a left cue at the corner.
constexpr int32_t kLat0 = 360000000, kLon0 = -941600000;
constexpr int32_t kLat100m = 8993;          // 100 m of latitude, e7
constexpr int32_t kLon100m = 11116;         // 100 m of longitude at 36 N, e7

RouteStorage<64, 8> mem;

Route make_route() {
    Route r = mem.make();
    for (int i = 0; i <= 20; ++i) {
        RoutePoint& p = r.pts[r.n_pts++];
        p = RoutePoint{};
        p.p = i <= 10 ? Point{kLat0, kLon0 + i * kLon100m}
                      : Point{kLat0 + (i - 10) * kLat100m, kLon0 + 10 * kLon100m};
        p.dist_dm = uint32_t(i * 1000);
        p.time_ds = uint32_t(i * 100);       // 10 s per 100 m
        p.name_off = i < 10 ? 1 : 2;
        p.mph = i < 10 ? 45 : 0;
        p.flags = i < 10 ? 0 : kAttrDirt;
    }
    r.cues[r.n_cues++] = Cue{10, 10000, 2, -90, CueKind::Left, kAttrDirt};
    r.cues[r.n_cues++] = Cue{20, 20000, 2, 0, CueKind::Arrive, 0};
    r.total_dm = 20000;
    r.total_ds = 2000;
    return r;
}

Point east(int m, int north_m = 0) {
    return {kLat0 + north_m * kLat100m / 100, kLon0 + m * kLon100m / 100};
}

}  // namespace

int main() {
    const Route r = make_route();

    CASE("on the first road: distance to the left turn and what is left");
    {
        Follower f;
        const Progress p = f.update(r, east(350), true, 0);
        CHECK(p.on && !p.off_route && !p.arrived);
        CHECK_NEAR(p.along_dm, 3500, 5);
        CHECK(p.cue == 0);
        CHECK_NEAR(p.to_cue_dm, 6500, 5);
        CHECK_NEAR(p.remain_dm, 16500, 5);
        CHECK_NEAR(p.remain_ds, 1650, 2);
        CHECK(p.name_off == 1 && p.mph == 45 && !(p.flags & kAttrDirt));
    }

    CASE("past the turn: the next cue is the arrival, and the road is the fast one");
    {
        Follower f;
        f.update(r, east(900), true, 0);
        const Progress p = f.update(r, east(1000, 300), true, 1000);
        CHECK(p.cue == 1);
        CHECK_NEAR(p.to_cue_dm, 7000, 5);
        CHECK(p.flags & kAttrDirt);
    }

    CASE("the posted limit holds 2 s before it changes: no flicker at a junction");
    {
        Follower f;
        CHECK(f.update(r, east(900), true, 0).mph == 45);          // the first reading at once
        CHECK(f.update(r, east(1000, 300), true, 500).mph == 45);  // the next road reads 0
        CHECK(f.update(r, east(900), true, 900).mph == 45);        // back: the hold starts over
        CHECK(f.update(r, east(1000, 300), true, 1000).mph == 45);
        CHECK(f.update(r, east(1000, 400), true, 2900).mph == 45); // 1.9 s on it
        CHECK(f.update(r, east(1000, 500), true, 3000).mph == 0);  // 2 s: it changes
        f.reset();
        CHECK(f.update(r, east(1000, 500), true, 3100).mph == 0);  // a new route reads at once
    }

    CASE("30 m off is still on the route; 80 m off for 5 s asks for a reroute once");
    {
        Follower f;
        CHECK(!f.update(r, east(200, -30), true, 0).off_route);
        Progress p = f.update(r, east(250, -80), true, 1000);
        CHECK(p.off_route && !p.reroute);
        CHECK_NEAR(p.xtrack_dm, 800, 10);
        p = f.update(r, east(260, -80), true, 5000);
        CHECK(!p.reroute);
        p = f.update(r, east(270, -80), true, 6000);
        CHECK(p.reroute);                       // 5 s after it left
        p = f.update(r, east(280, -80), true, 7000);
        CHECK(p.off_route && !p.reroute);       // asked once
        p = f.update(r, east(300, -10), true, 8000);
        CHECK(!p.off_route);
        f.update(r, east(310, -80), true, 9000);
        CHECK(f.update(r, east(320, -80), true, 14000).reroute);   // a new episode asks again
    }

    CASE("losing the fix holds the answer and is not leaving the route");
    {
        Follower f;
        f.update(r, east(400), true, 0);
        Progress p = f.update(r, Point{0, 0}, false, 20000);
        CHECK(!p.on && !p.reroute && !p.off_route);
        CHECK_NEAR(p.along_dm, 4000, 5);
    }

    CASE("arriving latches");
    {
        Follower f;
        f.update(r, east(1000, 500), true, 0);
        CHECK(f.update(r, east(1000, 980), true, 1000).arrived);
        CHECK(f.update(r, east(1000, 900), true, 2000).arrived);
        f.reset();
        CHECK(!f.update(r, east(1000, 900), true, 3000).arrived);
    }

    CASE("no route, no progress");
    {
        Follower f;
        Route empty = mem.make();
        CHECK(!f.update(empty, east(0), true, 0).on);
    }

    CASE("riding back against the route: wrong way, then a reroute, though still on the road");
    {
        Follower f;
        CHECK(!f.update(r, east(600), true, 0, 90.0f).wrong_way);
        Progress p = f.update(r, east(590), true, 1000, 270.0f);    // 10 m back: not yet
        CHECK(!p.wrong_way && !p.off_route);
        p = f.update(r, east(570), true, 2000, 270.0f);             // 30 m back
        CHECK(p.wrong_way && p.off_route && !p.reroute);
        CHECK(p.xtrack_dm < 10);                                    // on the line all the while
        p = f.update(r, east(450), true, 7000, 270.0f);
        CHECK(p.reroute);
        p = f.update(r, east(460), true, 8000, 90.0f);              // turned round again
        CHECK(!p.wrong_way && !p.off_route);
    }

    CASE("without a course, backwards is not known: no wrong way");
    {
        Follower f;
        f.update(r, east(600), true, 0);
        const Progress p = f.update(r, east(400), true, 1000);
        CHECK(!p.wrong_way && !p.off_route);
    }

    CASE("pointing the wrong way at the start is not wrong way: nothing to go back from");
    {
        Follower f;
        CHECK(!f.update(r, east(0), true, 0, 270.0f).wrong_way);
        CHECK(!f.update(r, east(-30), true, 1000, 270.0f).wrong_way);
    }

    CASE("a route starting behind the bike: turn back, through a stop, until it has");
    {
        Follower f;
        Progress p = f.update(r, east(-10), true, 0, 270.0f);
        CHECK(p.turn_back && p.to_cue_dm == 0);
        CHECK(f.update(r, east(-20), true, 1000).turn_back);           // stopped: no course
        p = f.update(r, east(-10), true, 2000, 90.0f);                 // turned round
        CHECK(!p.turn_back && p.to_cue_dm > 0);
        f.update(r, east(600), true, 3000, 90.0f);
        CHECK(!f.update(r, east(590), true, 4000, 270.0f).turn_back);  // under way: wrong_way's job
    }

    CASE("setting off: start holds until 20 m along, through a gap in the fix");
    {
        Follower f;
        CHECK(f.update(r, east(0), false, 0).start);                    // no fix yet
        CHECK(f.update(r, east(10), true, 1000).start);
        CHECK(f.update(r, east(10), false, 2000).start);                // a gap holds it
        CHECK(!f.update(r, east(50), true, 3000).start);
        CHECK(!f.update(r, east(10), true, 4000).start);                // gone for this route
        f.reset();
        CHECK(f.update(r, east(300), true, 5000).start == false);
    }

    CASE("start bearing: along the first road, or to its start from off it");
    {
        CHECK_NEAR(start_bearing_deg(r, east(0), false), 90.0, 1.0);    // no fix: the road's way
        CHECK_NEAR(start_bearing_deg(r, east(-10), true), 90.0, 1.0);   // within 30 m: the same
        CHECK_NEAR(start_bearing_deg(r, east(0, -100), true), 0.0, 1.0); // 100 m south: go north
        CHECK_NEAR(start_bearing_deg(r, east(100, 0), true), 270.0, 1.0); // past it: back west
    }

    CASE("a road used both ways: the course picks the side being ridden");
    {
        RouteStorage<16, 2> m2;
        Route ob = m2.make();
        for (int i = 0; i <= 10; ++i) {      // 500 m east, then back west on the same road
            RoutePoint& q = ob.pts[ob.n_pts++];
            q = RoutePoint{};
            q.p = Point{kLat0, kLon0 + (i <= 5 ? i : 10 - i) * kLon100m};
            q.dist_dm = uint32_t(i * 1000);
            q.time_ds = uint32_t(i * 100);
        }
        ob.cues[ob.n_cues++] = Cue{10, 10000, 0, 0, CueKind::Arrive, 0};
        ob.total_dm = 10000;
        ob.total_ds = 1000;
        Follower out;
        CHECK_NEAR(out.update(ob, east(200), true, 0, 90.0f).along_dm, 2000, 5);
        Follower back;
        CHECK_NEAR(back.update(ob, east(200), true, 0, 270.0f).along_dm, 8000, 5);
    }

    return check::report("route_follow");
}
