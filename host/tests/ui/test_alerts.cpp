#include <initializer_list>
#include "alerts.h"
#include "test.h"
using namespace dash;

struct Sim {
    Alerts a;
    bool f[int(Alert::Count)]{};
    int64_t t = 1;
    void run(int ms) { for (int i = 0; i < ms; i += 50) t += 50'000, a.update(f, t); }
    void set(Alert x, bool on) { f[int(x)] = on; }
};
TEST(alert_waits_for_its_onset) {
    Sim s;
    s.set(Alert::BatteryLow, true); s.run(4000);
    CHECK(s.a.current() == Alert::Count);
    s.set(Alert::BatteryLow, false); s.run(100);          // a crank dip starts the wait again
    s.set(Alert::BatteryLow, true); s.run(4000);
    CHECK(s.a.current() == Alert::Count);
    s.run(1200);
    CHECK(s.a.current() == Alert::BatteryLow);
}
TEST(alert_clears_with_a_delay) {
    Sim s;
    s.set(Alert::ImuLost, true); s.run(1100);
    s.set(Alert::ImuLost, false); s.run(1500);
    CHECK(s.a.current() == Alert::ImuLost);
    s.run(700);
    CHECK(s.a.current() == Alert::Count);
}
TEST(more_important_alert_goes_first) {
    Sim s;
    s.set(Alert::CardStopped, true); s.run(2100);
    CHECK(s.a.current() == Alert::CardStopped);
    s.set(Alert::LampsLost, true); s.run(600);
    CHECK(s.a.current() == Alert::LampsLost);
    CHECK(s.a.dismiss());
    CHECK(s.a.current() == Alert::CardStopped);           // the next one waits its turn
}
TEST(dismissal_lasts_until_the_fault_clears) {
    Sim s;
    s.set(Alert::RearWheel, true); s.run(1100);
    CHECK(s.a.dismiss() && !s.a.dismiss());
    s.run(60'000);
    CHECK(s.a.current() == Alert::Count);
    s.set(Alert::RearWheel, false); s.run(500);
    s.set(Alert::RearWheel, true); s.run(5000);           // too short to count as cleared
    CHECK(s.a.current() == Alert::Count);
    s.set(Alert::RearWheel, false); s.run(2100);
    s.set(Alert::RearWheel, true); s.run(1100);
    CHECK(s.a.current() == Alert::RearWheel);
}
