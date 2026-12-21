#include "check.hpp"
#include "core/telltale/telltale.hpp"

using namespace core::telltale;

namespace {

// Port A as the pod reads it today: IPOL 0xFF, pull-ups, nothing pressed,
// so every pin reads 0 after the inversion. Port B with pull-ups: all high.
constexpr uint8_t kIdleA = 0x00;
constexpr uint8_t kIdleB = 0xFF;

Wiring street() {
    Wiring w;
    w.pin[static_cast<uint8_t>(Signal::TurnLeft)]   = 8;    // GPB0
    w.pin[static_cast<uint8_t>(Signal::TurnRight)]  = 9;    // GPB1
    w.pin[static_cast<uint8_t>(Signal::HighBeam)]   = 10;
    w.pin[static_cast<uint8_t>(Signal::BrakeFront)] = 0;    // GPA0
    w.pin[static_cast<uint8_t>(Signal::BrakeRear)]  = 11;
    return w;
}

// Read the pod at 200 Hz for `ms`, with pin bits pulled low (lit) in `low`.
void hold(Reader& r, uint16_t low, uint32_t& t, uint32_t ms) {
    for (uint32_t i = 0; i < ms; i += 5) {
        uint8_t gpb = static_cast<uint8_t>(kIdleB & ~(low >> 8));
        // Port A comes back inverted: a pin pulled low reads 1.
        uint8_t gpa = static_cast<uint8_t>(kIdleA | (low & 0xFF));
        r.update(levels(gpa, gpb), t);
        t += 5;
    }
}

// A flasher at `per_min`, 50 % duty, on pin `pin` for `ms`.
void flash(Reader& r, uint8_t pin, uint32_t per_min, uint32_t& t, uint32_t ms,
           uint16_t also_low = 0) {
    const uint32_t period = 60000 / per_min;
    const uint32_t end = t + ms;
    while (t < end) {
        hold(r, static_cast<uint16_t>(also_low | (1u << pin)), t, period / 2);
        hold(r, also_low, t, period / 2);
    }
}

}  // namespace

int main() {
    CASE("nothing wired: every bike today reads nothing, and needs no port B");
    {
        Wiring w;
        CHECK(valid(w));
        CHECK(!any_wired(w));
        CHECK(!port_b_used(w));
        Reader r;
        uint32_t t = 0;
        hold(r, 0xFFFF, t, 100);                 // every pin low
        for (uint8_t i = 0; i < kCount; ++i) {
            CHECK(!r.state().on[i]);
            CHECK(!r.state().wired[i]);
        }
    }

    CASE("a wiring is refused on a button pin, out of range, or shared");
    {
        Wiring w = street();
        CHECK(valid(w));
        w.pin[static_cast<uint8_t>(Signal::Horn)] = 3;       // button A
        CHECK(!valid(w));
        w.pin[static_cast<uint8_t>(Signal::Horn)] = 16;
        CHECK(!valid(w));
        w.pin[static_cast<uint8_t>(Signal::Horn)] = 9;       // the right signal's
        CHECK(!valid(w));
        // A refused wiring reads nothing at all.
        Reader r(w);
        uint32_t t = 0;
        hold(r, 0xFFFF, t, 100);
        CHECK(!r.state().is(Signal::BrakeFront));
    }

    CASE("port B: pull-ups on the wired pins only, no inversion");
    {
        const PortB b = port_config(street());
        CHECK(b.iodir == 0xFF);
        CHECK(b.gppu == 0x0F);                   // GPB0..3
        CHECK(b.ipol == 0x00);
        CHECK(port_b_used(street()));
        Wiring a;                                // port A only
        a.pin[static_cast<uint8_t>(Signal::Horn)] = 2;
        CHECK(!port_b_used(a));
        CHECK(port_config(a).gppu == 0x00);
    }

    CASE("levels() undoes port A's IPOL");
    {
        CHECK(levels(0x00, 0xFF) == 0xFFFF);
        CHECK(levels(0x01, 0xFE) == 0xFEFE);
    }

    CASE("steady signals: on while lit, after the debounce");
    {
        Reader r(street());
        uint32_t t = 0;
        hold(r, 0, t, 50);
        CHECK(!r.state().is(Signal::HighBeam));
        r.update(levels(kIdleA, static_cast<uint8_t>(kIdleB & ~0x04)), t); t += 5;
        CHECK(!r.state().is(Signal::HighBeam));  // one read is a bounce
        hold(r, 1u << 10, t, 20);
        CHECK(r.state().is(Signal::HighBeam));
        CHECK(r.state().wired[static_cast<uint8_t>(Signal::HighBeam)]);
        hold(r, 1u << 0, t, 20);                 // front brake on GPA0
        CHECK(r.state().is(Signal::BrakeFront));
        CHECK(!r.state().is(Signal::HighBeam));
        hold(r, 0, t, 20);
        CHECK(!r.state().is(Signal::BrakeFront));
    }

    CASE("an active-high input");
    {
        Wiring w;
        w.pin[static_cast<uint8_t>(Signal::SideStand)] = 12;
        w.active_low[static_cast<uint8_t>(Signal::SideStand)] = false;
        Reader r(w);
        uint32_t t = 0;
        hold(r, 0, t, 20);                       // pin high: active
        CHECK(r.state().is(Signal::SideStand));
        hold(r, 1u << 12, t, 20);
        CHECK(!r.state().is(Signal::SideStand));
    }

    CASE("a flashing turn signal reads steadily on, with its rate");
    {
        Reader r(street());
        uint32_t t = 0;
        flash(r, 8, 90, t, 3000);
        CHECK(r.state().is(Signal::TurnLeft));
        CHECK(!r.state().hazard);
        CHECK(r.state().flash_per_min[0] >= 88 && r.state().flash_per_min[0] <= 92);
        CHECK(!r.state().flash_odd[0]);
        // Through every dark phase it stayed on.
        bool always = true;
        const uint32_t end = t + 2000;
        const uint32_t period = 60000 / 90;
        while (t < end) {
            hold(r, 1u << 8, t, period / 2);
            always = always && r.state().is(Signal::TurnLeft);
            hold(r, 0, t, period / 2);
            always = always && r.state().is(Signal::TurnLeft);
        }
        CHECK(always);
        // Off: gone after the hold.
        hold(r, 0, t, kFlashHoldMs + 50);
        CHECK(!r.state().is(Signal::TurnLeft));
        CHECK(r.state().flash_per_min[0] == 0);
    }

    CASE("a blown bulb's hyperflash is out of band");
    {
        Reader r(street());
        uint32_t t = 0;
        flash(r, 9, 180, t, 2000);
        CHECK(r.state().is(Signal::TurnRight));
        CHECK(r.state().flash_per_min[1] > kFlashMaxPerMin);
        CHECK(r.state().flash_odd[1]);
    }

    CASE("both flashing is the hazards");
    {
        Reader r(street());
        uint32_t t = 0;
        const uint32_t period = 60000 / 80;
        for (int i = 0; i < 5; ++i) {
            hold(r, (1u << 8) | (1u << 9), t, period / 2);
            hold(r, 0, t, period / 2);
        }
        CHECK(r.state().hazard);
    }

    CASE("reminder: a turn, then 100 m");
    {
        SignalReminder s;
        uint32_t t = 0;
        // 20 mph, turning at 30 deg/s for 2 s: 60 deg.
        for (int i = 0; i < 100; ++i, t += 20) s.update(true, false, 20.0f, 30.0f, t);
        CHECK(!s.remind());
        // 20 mph is 8.94 m/s: 100 m in about 11.2 s.
        int n = 0;
        while (!s.remind() && n < 2000) { s.update(true, false, 20.0f, 0.0f, t); t += 20; ++n; }
        CHECK(s.why() == Why::AfterTurn);
        CHECK(n * 20 > 10500 && n * 20 < 12500);
        // Off clears it.
        s.update(false, false, 20.0f, 0.0f, t);
        CHECK(!s.remind());
    }

    CASE("reminder: no turn, so a lane change, after 800 m");
    {
        SignalReminder s;
        uint32_t t = 0;
        int n = 0;
        // 60 mph is 26.8 m/s: 800 m in about 29.8 s, before the 60 s limit.
        while (!s.remind() && n < 5000) { s.update(false, true, 60.0f, 0.5f, t); t += 20; ++n; }
        CHECK(s.why() == Why::LaneChange);
        CHECK(n * 20 > 29000 && n * 20 < 31000);
    }

    CASE("reminder: town speed, the time limit comes first");
    {
        SignalReminder s;
        uint32_t t = 0;
        int n = 0;
        while (!s.remind() && n < 10000) { s.update(true, false, 10.0f, 0.0f, t); t += 20; ++n; }
        CHECK(s.why() == Why::Time);
        CHECK(n * 20 >= 60000 && n * 20 < 60100);
    }

    CASE("reminder: waiting at a light does not count, hazards never remind");
    {
        SignalReminder s;
        uint32_t t = 0;
        for (int i = 0; i < 50 * 120; ++i, t += 20) s.update(true, false, 0.0f, 0.0f, t);
        CHECK(!s.remind());
        SignalReminder h;
        t = 0;
        for (int i = 0; i < 50 * 120; ++i, t += 20) h.update(true, true, 40.0f, 0.0f, t);
        CHECK(!h.remind());
    }

    CASE("reminder: switching sides starts again");
    {
        SignalReminder s;
        uint32_t t = 0;
        for (int i = 0; i < 50 * 25; ++i, t += 20) s.update(true, false, 60.0f, 0.0f, t);
        CHECK(!s.remind());
        for (int i = 0; i < 50 * 25; ++i, t += 20) s.update(false, true, 60.0f, 0.0f, t);
        CHECK(!s.remind());                      // 25 s each, never 800 m on one
    }

    CASE("names");
    {
        CHECK(name(Signal::HighBeam)[0] == 'h');
        CHECK(name(Signal::Count)[0] == '?');
    }

    return check::report("telltale");
}
