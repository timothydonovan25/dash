// `logic`'s half of the fuel log: the tank counted every pass into the Trip
// slot, Filled up through the command queue, and the totals offered to
// keeper. The tank's own rules are test_fuel.
#include "check.hpp"
#include "services/logic_tick.hpp"
#include <deque>

namespace {

class Queue final : public services::ICommandSource {
public:
    bool take(core::state::Command& out) override {
        if (q.empty()) return false;
        out = q.front();
        q.pop_front();
        return true;
    }
    std::deque<core::state::Command> q;
};

struct Rig {
    core::state::Slots slots;
    core::config::Settings settings;
    services::Deps deps;
    services::LogicState s;
    Queue q;
    uint32_t t = 1000;

    Rig() {
        deps.slots = &slots;
        deps.settings = &settings;
    }
    void ride(int seconds, float mph, bool ecu) {
        core::state::Engine e;
        e.rpm = 3000.0f;
        e.tps_pct = 20.0f;
        e.ecu_online = ecu;
        e.ecu_rpm = ecu ? 3000.0f : 0.0f;
        e.inj_raw = ecu ? 1000 : 0;
        slots.engine.publish(e);
        core::state::Motion m;
        m.best_mph = mph;
        slots.motion.publish(m);
        for (int i = 0; i < seconds * 50; ++i) {
            services::logic_tick(deps, s, q, t);
            t += 20;
        }
    }
};

}  // namespace

int main() {
    CASE("the tank is counted into the Trip slot and offered to keeper");
    {
        Rig r;
        r.ride(600, 60.0f, true);                 // 10 mi with the ECU heard
        const core::state::Trip t = r.slots.trip.get();
        CHECK(!t.fuel_calibrated);                // the throttle model until a fill-up
        CHECK(t.fuel_used_gal > 0.0f);
        CHECK_NEAR(t.fuel_tank_mi, 10.0, 0.1);
        CHECK(t.fuel_ecu_pct == 100);
        CHECK_NEAR(t.fuel_left_gal, r.settings.fuel_tank_gal - t.fuel_used_gal, 1e-4);
        CHECK(r.slots.fuel_persist.generation() != 0);
        CHECK(r.slots.fuel_persist.get().counts > 0.0);
    }

    CASE("Filled up with Pumped calibrates, starts a new tank and clears Pumped");
    {
        Rig r;
        r.ride(660, 60.0f, true);   // 11 mi
        r.settings.fuel_pumped_gal = 0.20f;
        r.q.q.push_back(core::state::Command(core::state::CommandId::FuelFilled));
        r.ride(1, 0.0f, true);
        core::state::Trip t = r.slots.trip.get();
        CHECK(t.fuel_calibrated);
        CHECK(r.settings.fuel_pumped_gal == 0.0f);
        CHECK(t.fuel_tank_mi < 0.01f);
        CHECK(r.slots.fuel_persist.get().cal_n == 1);
        CHECK_NEAR(r.slots.fuel_persist.get().last_mpg, 11.0 / 0.20, 0.5);
        // The same ride again now counts the 0.20 gal from the ECU.
        r.ride(660, 60.0f, true);
        t = r.slots.trip.get();
        CHECK(t.fuel_measuring);
        CHECK_NEAR(t.fuel_used_gal, 0.20, 0.01);
        CHECK(t.fuel_range_known);
        CHECK_NEAR(t.fuel_mpg, 55.0, 2.0);
    }

    CASE("restored from saved totals after key-off");
    {
        Rig r;
        r.ride(600, 60.0f, true);
        const core::fuel::Persist saved = r.slots.fuel_persist.get();
        Rig after;
        after.s.tank.restore(saved);
        after.ride(1, 0.0f, true);
        CHECK_NEAR(after.slots.trip.get().fuel_used_gal, saved.used_gal, 0.001);
    }

    return check::report("logic_fuel");
}
