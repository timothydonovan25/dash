#include "popups.h"
#include "test.h"
using namespace dash;

static void send(PopupKind k, int64_t t) { CHECK(g_popups.push({t, k, 0, 0})); }
static int kind(const Popups& p) { return p.current() ? int(p.current()->kind) : -1; }

TEST(popups_come_one_after_the_other_in_order) {
    Popups p;
    int64_t t = 1'000'000;
    p.update(t, true, false); CHECK(kind(p) == -1);
    send(PopupKind::LineSet, t), send(PopupKind::BestLap, t);
    p.update(t, true, false); CHECK(kind(p) == int(PopupKind::LineSet));
    p.update(t + 3'499'000, true, false); CHECK(kind(p) == int(PopupKind::LineSet));
    p.update(t + 3'500'000, true, false); CHECK(kind(p) == int(PopupKind::BestLap));
    p.update(t + 7'000'000, true, false); CHECK(kind(p) == -1);
}
TEST(popup_waits_for_an_alert_but_not_for_ever) {
    Popups p;
    int64_t t = 1'000'000;
    send(PopupKind::LineSet, t);
    p.update(t, true, true); CHECK(kind(p) == -1);
    p.update(t + 5'000'000, true, false); CHECK(kind(p) == int(PopupKind::LineSet));
    t += 20'000'000;
    for (int i = 0; i < 100; i++, t += 2'000'000) {         // a long alert: the ring must not fill up with old ones
        send(PopupKind::TankFilled, t);
        p.update(t, true, true);
    }
    CHECK(kind(p) == -1);
    p.update(t + 20'000'000, true, false); CHECK(kind(p) == -1);
}
TEST(popups_off_still_empties_the_ring) {
    Popups p;
    for (int i = 0; i < 100; i++) {
        send(PopupKind::LineSet, i);
        p.update(i, false, i & 1);
        CHECK(kind(p) == -1);
    }
    p.update(200, true, false); CHECK(kind(p) == -1);
}
