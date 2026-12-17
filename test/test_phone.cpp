// core::phone: the phone's clock, GPS and state (§11.1 U, Q, H; Ctrl F).
#include "check.hpp"
#include "core/phone/phone.hpp"
#include <cstring>

using namespace core::phone;
using core::state::Gnss;
using core::state::PhoneFix;
using core::state::PhoneStat;

namespace {
const uint8_t* b(const char* s) { return reinterpret_cast<const uint8_t*>(s); }
size_t n(const char* s) { return std::strlen(s); }
}  // namespace

int main() {
    CASE("civil: a known instant");
    {
        uint32_t ms; uint16_t y, doy; uint8_t m, d;
        civil(1797379200123LL, ms, y, m, d, doy);   // 2026-12-16 00:00:00.123 UTC
        CHECK(y == 2026 && m == 12 && d == 16 && ms == 123 && doy == 350);
        civil(951782400000LL, ms, y, m, d, doy);    // 2000-02-29
        CHECK(y == 2000 && m == 2 && d == 29 && doy == 60);
    }

    CASE("U sets the clock; junk does not");
    {
        PhoneFix p;
        CHECK(apply_time(p, b("U 1797379200000"), n("U 1797379200000"), 500));
        CHECK(p.unix_ms == 1797379200000LL && p.unix_rx_ms == 500);
        CHECK(!apply_time(p, b("U 12"), n("U 12"), 600));          // 1970: wrong clock
        CHECK(!apply_time(p, b("U x"), n("U x"), 600));
        CHECK(!apply_time(p, b("T 1797379200000"), n("T 1797379200000"), 600));
        CHECK(p.unix_rx_ms == 500);
    }

    CASE("Q is a fix, in mph");
    {
        PhoneFix p;
        const char* q = "Q 1797379200000 36.0626 -94.1574 400.5 10 90 6";
        CHECK(apply_fix(p, b(q), n(q), 1000));
        CHECK(p.has_pos && p.pos_rx_ms == 1000);
        CHECK_NEAR(p.speed_mph, 22.37, 0.01);
        CHECK_NEAR(p.lat, 36.0626, 1e-9);
        CHECK(!apply_fix(p, b("Q 1797379200000 99 0 0 0 0 5"), n("Q 1797379200000 99 0 0 0 0 5"), 0));
        CHECK(!apply_fix(p, b("Q 1797379200000 1 2 3"), n("Q 1797379200000 1 2 3"), 0));
    }

    CASE("H is the phone's state");
    {
        PhoneStat st;
        CHECK(apply_status(st, b("H 64 1 3"), n("H 64 1 3"), 9));
        CHECK(st.battery_pct == 64 && st.charging && st.signal_bars == 3 && st.updated_ms == 9);
        CHECK(!apply_status(st, b("H 101 0 3"), n("H 101 0 3"), 9));
        CHECK(!apply_status(st, b("H 50 2 3"), n("H 50 2 3"), 9));
    }

    CASE("merge: the receiver's fix wins");
    {
        Gnss rx; rx.fix = true; rx.lat = 1.0;
        PhoneFix p; apply_fix(p, b("Q 1797379200000 36 -94 0 0 0 5"), n("Q 1797379200000 36 -94 0 0 0 5"), 100);
        const Gnss g = merge(rx, p, 200);
        CHECK(g.lat == 1.0 && g.src == core::state::kGnssReceiver);
    }

    CASE("merge: no receiver fix, a fresh phone fix fills in; a stale one does not");
    {
        Gnss rx;
        PhoneFix p; apply_fix(p, b("Q 1797379200000 36 -94 0 0 0 5"), n("Q 1797379200000 36 -94 0 0 0 5"), 100);
        Gnss g = merge(rx, p, 2000);
        CHECK(g.fix && g.lat == 36.0 && g.src == core::state::kGnssPhone && g.rx_ms == 100);
        CHECK(g.year == 2026 && g.month == 12 && g.day == 16);
        g = merge(rx, p, 100 + kFixMaxAgeMs + 1);
        CHECK(!g.fix);
        // ...but its clock still runs on: time of day from the phone.
        CHECK(g.src == core::state::kGnssPhoneTime && g.utc_ms == kFixMaxAgeMs + 1);
    }

    CASE("merge: the receiver's own time beats the phone's");
    {
        Gnss rx; rx.utc_ms = 5000; rx.year = 2026;
        PhoneFix p; apply_time(p, b("U 1797379200000"), n("U 1797379200000"), 0);
        const Gnss g = merge(rx, p, 10);
        CHECK(g.utc_ms == 5000 && g.src == core::state::kGnssReceiver);
    }

    CASE("need: ask after 10 s without a fix, stop 5 s after it returns");
    {
        Need need;
        CHECK(!need.update(false, 0));
        CHECK(!need.update(false, kNeedAfterMs - 1));
        CHECK(need.update(false, kNeedAfterMs));
        CHECK(need.update(true, kNeedAfterMs + 100));
        CHECK(need.update(true, kNeedAfterMs + 100 + kDoneAfterMs - 1));
        CHECK(!need.update(true, kNeedAfterMs + 100 + kDoneAfterMs));
        char line[8];
        CHECK(need_line(true, line, sizeof line) == 3 && std::strcmp(line, "F 1") == 0);
    }
    CASE("W: the phone's log fetch, and the password back");
    {
        bool on = false;
        CHECK(parse_wifi(b("W 1"), 3, on) && on);
        CHECK(parse_wifi(b("W 0\n"), 4, on) && !on);
        CHECK(!parse_wifi(b("W 2"), 3, on));
        CHECK(!parse_wifi(b("W 1 x"), 5, on));
        char line[16];
        CHECK(wifi_line("12345678", line, sizeof line) == 10 && std::strcmp(line, "W 12345678") == 0);
        CHECK(wifi_line("12345678", line, 8) == 0);   // does not fit: nothing
    }

    CASE("R: the ride so far");
    {
        core::state::Session s;
        s.dist_mi = 23.456f; s.moving_s = 3120; s.engine_s = 3500; s.top_mph = 61.24f;
        s.avg_mph = 27.0f; s.jumps = 3; s.best_air_ms = 840;
        char line[96];
        const size_t k = ride_line(s, 41.4f, 38.6f, line, sizeof line);
        CHECK(k > 0 && std::strcmp(line, "R 23.46 3120 3500 61.2 27.0 3 840 41 39") == 0);
    }
    return check::report("phone");
}
