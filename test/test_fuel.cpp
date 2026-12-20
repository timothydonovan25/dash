#include "check.hpp"
#include "core/fuel/fuel.hpp"
#include <cmath>
#include <cstring>

using namespace core::fuel;

namespace {

struct Ride {
    Tank tank;
    core::trip::FuelModel model;
    Config cfg;
    uint32_t t = 0;
    double odo = 100.0;

    Ride() { step(false, 0.0f, 0, 0.0f, 0.0f); }   // the timebase

    // One 20 ms pass.
    void step(bool ecu, float rpm, uint16_t inj, float mph, float tps = 20.0f,
              bool engine = true) {
        Input in;
        in.t_ms = t;
        in.odo_mi = odo;
        in.engine_on = engine;
        in.tps_pct = tps;
        in.ecu_fresh = ecu;
        in.ecu_rpm = rpm;
        in.inj_raw = inj;
        tank.update(in, model, cfg);
        t += 20;
        odo += mph * (20.0 / 3600000.0);
    }
    void ride_s(int s, bool ecu, float rpm, uint16_t inj, float mph, float tps = 20.0f) {
        for (int i = 0; i < s * 50; ++i) step(ecu, rpm, inj, mph, tps);
    }
};

}  // namespace

int main() {
    CASE("counts: pulse x injections, one every two revs");
    {
        CHECK_NEAR(counts_for(1000, 1200.0f, 1.0), 1000.0 * 10.0, 1e-6);
        CHECK_NEAR(counts_for(0, 6000.0f, 1.0), 0.0, 1e-12);       // fuel cut
        CHECK_NEAR(counts_for(500, 0.0f, 1.0), 0.0, 1e-12);
    }

    CASE("uncalibrated: the throttle model counts, the ECU counts are collected");
    {
        Ride r;
        r.ride_s(3600, true, 3000.0f, 1000, 40.0f, 50.0f);   // an hour at half throttle
        const State s = r.tank.state(r.cfg);
        CHECK(!s.calibrated);
        CHECK(!s.measuring);
        CHECK_NEAR(s.used_gal, r.model.gph_at(50.0f), 0.01);
        CHECK(r.tank.persist().counts > 0.0);
        CHECK_NEAR(s.tank_mi, 40.0, 0.05);
        CHECK(s.ecu_pct == 100);
        CHECK(!s.low);                       // never low while uncalibrated
    }

    CASE("a fill-up with gallons pumped calibrates gal_per_count");
    {
        Ride r;
        r.ride_s(1800, true, 3000.0f, 1000, 40.0f);   // 20 mi
        const double counts = r.tank.persist().counts;
        const Fill f = r.tank.refuel(0.40f, r.t);
        CHECK(f.calibrated);
        CHECK(!f.rejected);
        CHECK_NEAR(f.gpc_after, 0.40 / counts, 1e-12);
        CHECK_NEAR(f.mpg, 20.0f / 0.40f, 0.2);
        CHECK(f.ecu_pct == 100);
        // A new tank.
        const State s = r.tank.state(r.cfg);
        CHECK(s.calibrated);
        CHECK_NEAR(s.used_gal, 0.0, 1e-9);
        CHECK_NEAR(s.tank_mi, 0.0, 1e-9);
        // The same riding now counts the same 0.40 gal from the ECU.
        r.ride_s(1800, true, 3000.0f, 1000, 40.0f);
        CHECK(r.tank.state(r.cfg).measuring);
        CHECK_NEAR(r.tank.state(r.cfg).used_gal, 0.40, 0.002);
    }

    CASE("ECU gaps are modelled, and taken out before calibrating");
    {
        Ride r;
        r.ride_s(1800, true, 3000.0f, 1000, 40.0f);
        r.ride_s(60, false, 0.0f, 0, 40.0f, 20.0f);    // a minute unheard
        const double counts = r.tank.persist().counts;
        const double gap = r.tank.persist().gap_gal;
        CHECK_NEAR(gap, r.model.gph_at(20.0f) / 60.0, 1e-4);
        const Fill f = r.tank.refuel(0.42f, r.t);
        CHECK(f.calibrated);
        CHECK_NEAR(f.gpc_after, (0.42 - gap) / counts, 1e-12);
    }

    CASE("too little ECU data, or no gallons pumped: no calibration");
    {
        Ride r;
        r.ride_s(100, true, 3000.0f, 1000, 40.0f);
        r.ride_s(400, false, 0.0f, 0, 40.0f);          // 20% ECU
        Fill f = r.tank.refuel(0.3f, r.t);
        CHECK(!f.calibrated);
        CHECK(f.ecu_pct == 20);
        CHECK(!r.tank.state(r.cfg).calibrated);

        r.ride_s(600, true, 3000.0f, 1000, 40.0f);
        f = r.tank.refuel(0.0f, r.t);                  // amount not known
        CHECK(!f.calibrated);
        CHECK(f.pumped_gal == 0.0f);
    }

    CASE("later fill-ups blend in; a wild one is rejected");
    {
        Ride r;
        r.ride_s(1800, true, 3000.0f, 1000, 40.0f);
        const double c = r.tank.persist().counts;
        Fill f = r.tank.refuel(0.40f, r.t);
        const double k1 = f.gpc_after;
        r.ride_s(1800, true, 3000.0f, 1000, 40.0f);
        f = r.tank.refuel(0.44f, r.t);                 // 10% more
        CHECK(f.calibrated);
        CHECK_NEAR(f.gpc_after, (k1 * 1.0 + 0.44 / c) / 2.0, 1e-12);
        const double k2 = f.gpc_after;
        r.ride_s(1800, true, 3000.0f, 1000, 40.0f);
        f = r.tank.refuel(4.0f, r.t);                  // a typo: ten times
        CHECK(f.rejected);
        CHECK(!f.calibrated);
        CHECK_NEAR(f.gpc_after, k2, 1e-15);
    }

    CASE("range: this tank's mpg after 10 mi, else the last fill-up's");
    {
        Ride r;
        r.ride_s(1800, true, 3000.0f, 1000, 40.0f);   // 20 mi, calibrates
        r.tank.refuel(0.40f, r.t);                     // 50 mpg
        State s = r.tank.state(r.cfg);
        CHECK(s.range_known);
        CHECK_NEAR(s.range_mi, 1.60f * 50.0f, 1.0);    // a full tank at the last mpg
        // 0.2 gal over 5 mi: too early for this tank's own mpg.
        r.ride_s(450, true, 3000.0f, 1000, 40.0f);
        s = r.tank.state(r.cfg);
        CHECK(s.tank_mi < 10.0f);
        CHECK_NEAR(s.range_mi, s.left_gal * 50.0f, 0.5);
    }

    CASE("no fill-up yet and too few miles: range is not known");
    {
        Ride r;
        r.ride_s(60, true, 3000.0f, 1000, 40.0f);
        const State s = r.tank.state(r.cfg);
        CHECK(!s.range_known);
        CHECK(s.range_mi == 0.0f);
    }

    CASE("low fuel below the reserve, with hysteresis; off at 0 and after a fill");
    {
        Ride r;
        r.cfg.tank_gal = 0.45f;
        r.ride_s(1800, true, 3000.0f, 1000, 40.0f);
        r.tank.refuel(0.40f, r.t);                     // 50 mpg, 0.45 gal: 22.5 mi
        CHECK(!r.tank.state(r.cfg).low);
        // Ride until under 10 mi of range: 12.5+ mi.
        int n = 0;
        while (!r.tank.state(r.cfg).low && n < 50 * 3600) { r.step(true, 3000.0f, 1000, 40.0f); ++n; }
        const State s = r.tank.state(r.cfg);
        CHECK(s.low);
        CHECK(s.range_mi < 10.0f);
        CHECK(s.range_mi > 9.5f);
        r.ride_s(20, true, 3000.0f, 1000, 40.0f);      // well into the reserve
        // Turning the reserve off clears it.
        Config off = r.cfg;
        off.low_mi = 0.0f;
        r.tank.update(Input{r.t, r.odo, false, 0, true, 0, 0}, r.model, off);
        CHECK(!r.tank.state(off).low);
        r.tank.update(Input{r.t + 20, r.odo, false, 0, true, 0, 0}, r.model, r.cfg);
        CHECK(r.tank.state(r.cfg).low);
        r.tank.refuel(0.3f, r.t + 40);
        CHECK(!r.tank.state(r.cfg).low);
    }

    CASE("an odometer jump is not distance; a long gap is not fuel");
    {
        Ride r;
        r.odo += 500.0;                                // console `odo`
        r.step(true, 3000.0f, 1000, 0.0f);
        CHECK_NEAR(r.tank.state(r.cfg).tank_mi, 0.0, 1e-9);
        const double before = r.tank.persist().counts;
        r.t += 5000;                                   // a 5 s stall in logic
        r.step(true, 3000.0f, 1000, 0.0f);
        CHECK_NEAR(r.tank.persist().counts, before, 1e-9);
    }

    CASE("engine off: no fuel, no running time");
    {
        Ride r;
        for (int i = 0; i < 500; ++i) r.step(true, 0.0f, 0, 0.0f, 0.0f, false);
        CHECK_NEAR(r.tank.persist().used_gal, 0.0, 1e-12);
        CHECK_NEAR(r.tank.persist().run_s, 0.0, 1e-12);
    }

    CASE("restore carries the tank across key-off");
    {
        Ride r;
        r.ride_s(1800, true, 3000.0f, 1000, 40.0f);
        r.tank.refuel(0.40f, r.t);
        r.ride_s(900, true, 3000.0f, 1000, 40.0f);
        const Persist p = r.tank.persist();
        Tank t2;
        t2.restore(p);
        const State a = r.tank.state(r.cfg), b = t2.state(r.cfg);
        CHECK_NEAR(a.used_gal, b.used_gal, 1e-9);
        CHECK_NEAR(a.tank_mi, b.tank_mi, 1e-9);
        CHECK(b.calibrated);
    }

    CASE("pack and unpack for NVS; a corrupt field starts empty");
    {
        Persist p;
        p.used_gal = 0.7; p.tank_mi = 31.5; p.counts = 1.5e6; p.gap_gal = 0.02;
        p.run_s = 3000; p.ecu_s = 2900; p.gal_per_count = 2.6e-7; p.cal_n = 3;
        p.last_mpg = 47.5f;
        double d[kPersistF64]; float f[kPersistF32];
        pack(p, d, f);
        const Persist q = unpack(d, f);
        CHECK(q.used_gal == p.used_gal && q.tank_mi == p.tank_mi && q.counts == p.counts);
        CHECK(q.gap_gal == p.gap_gal && q.run_s == p.run_s && q.ecu_s == p.ecu_s);
        CHECK(q.gal_per_count == p.gal_per_count && q.cal_n == 3 && q.last_mpg == 47.5f);
        d[0] = -1.0; d[6] = std::nan(""); f[0] = -4.0f;
        const Persist r = unpack(d, f);
        CHECK(r.used_gal == 0.0 && r.gal_per_count == 0.0 && r.cal_n == 0);
        CHECK(r.tank_mi == p.tank_mi);
    }

    CASE("the fuel log line");
    {
        char buf[160];
        CHECK(fill_csv_header(buf, sizeof buf) > 0);
        CHECK(std::strncmp(buf, "Time,OdoMi,", 11) == 0);
        Fill f;
        f.t_ms = 1234; f.odo_mi = 812.25; f.tank_mi = 61.0f; f.counted_gal = 1.2f;
        f.pumped_gal = 1.25f; f.mpg = 48.8f; f.ecu_pct = 97; f.gpc_after = 2.5e-7;
        f.calibrated = true;
        const size_t n = fill_csv_line(f, buf, sizeof buf);
        CHECK(n > 0);
        CHECK(std::strcmp(buf, "1234,812.2,61.0,1.200,1.250,48.8,97,2.500000e-07,1\n") == 0 ||
              std::strcmp(buf, "1234,812.3,61.0,1.200,1.250,48.8,97,2.500000e-07,1\n") == 0);
        CHECK(fill_csv_line(f, buf, 8) == 0);
    }

    return check::report("fuel");
}
