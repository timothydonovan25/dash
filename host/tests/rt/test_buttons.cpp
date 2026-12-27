#include <vector>
#include "buttons.h"
#include "test.h"
using namespace dash;

namespace {
struct Pod {                                    // plays the pod task: 1 kHz, second read at once
    Buttons b;
    int64_t t = 1'000'000;
    std::vector<ButtonEvent> ev;
    void one(uint8_t down) { auto o = b.sample(down, t); for (int i = 0; i < o.n; i++) ev.push_back(o.e[i]); }
    void ms(int n, uint8_t down) {
        for (int i = 0; i < n; i++) { one(down); if (b.wants_confirm()) { t += 300; one(down); t -= 300; } t += 1000; }
    }
    int count(ButtonAction a) const { int n = 0; for (auto& e : ev) n += e.action == a; return n; }
};
constexpr uint8_t A = 1, B = 2, C = 4, D = 8, E = 16;
}
TEST(buttons_press_at_first_contact) {
    Pod p;
    p.ms(10, 0);
    const int64_t t = p.t;
    p.ms(1, A);
    CHECK(p.ev.size() == 1 && p.ev[0].button == Button::A && p.ev[0].action == ButtonAction::Press && p.ev[0].t_us == t);
    p.ms(50, A);
    p.ms(8, 0);
    CHECK(p.ev.size() == 1);
    p.ms(1, 0);
    CHECK(p.ev.size() == 2 && p.ev[1].action == ButtonAction::Release);
}
TEST(buttons_bounce_gives_one_press) {
    Pod p;
    for (int i = 0; i < 6; i++) { p.ms(1, E); p.ms(1, 0); }   // press bounces
    p.ms(30, E);
    for (int i = 0; i < 6; i++) { p.ms(2, 0); p.ms(1, E); }   // release bounces
    p.ms(20, 0);
    CHECK(p.count(ButtonAction::Press) == 1 && p.count(ButtonAction::Release) == 1);
}
TEST(buttons_one_sample_glitch) {
    Pod p;
    p.one(A);
    CHECK(p.b.wants_confirm());
    p.t += 300;
    p.one(0);
    p.ms(100, 0);
    CHECK(p.ev.empty());
}
TEST(buttons_long_while_held_once) {
    for (uint8_t m : {A, B, E}) {
        Pod p;
        p.ms(600, m);
        CHECK(p.count(ButtonAction::Long) == 0);
        p.ms(1, m);
        CHECK(p.count(ButtonAction::Long) == 1);
        p.ms(2000, m);
        CHECK(p.count(ButtonAction::Long) == 1 && p.count(ButtonAction::Repeat) == 0);
        p.ms(10, 0);
        CHECK(p.ev.back().action == ButtonAction::Release);
    }
}
TEST(buttons_c_and_d_repeat) {
    for (uint8_t m : {C, D}) {
        Pod p;
        p.ms(1001, m);
        CHECK(p.count(ButtonAction::Press) == 1 && p.count(ButtonAction::Repeat) == 7 && p.count(ButtonAction::Long) == 0);
        p.ms(20, 0);
        p.ms(500, 0);
        CHECK(p.count(ButtonAction::Repeat) == 7);
    }
}
TEST(buttons_two_at_once) {
    Pod p;
    p.ms(20, A);
    p.ms(20, A | D);
    p.ms(20, D);
    p.ms(20, 0);
    CHECK(p.ev.size() == 4);
    CHECK(p.ev[1].button == Button::D && p.ev[1].action == ButtonAction::Press);
    CHECK(p.ev[2].button == Button::A && p.ev[2].action == ButtonAction::Release);
}
TEST(buttons_stuck_one_leaves_the_others) {
    Pod p;
    p.ms(20'100, C);
    CHECK(p.b.stuck() && p.ev.back().action == ButtonAction::Release);
    const size_t n = p.ev.size();
    p.ms(1000, C);
    CHECK(p.ev.size() == n);
    p.ms(5, C | A);
    CHECK(p.ev.size() == n + 1 && p.ev.back().button == Button::A);
    p.ms(20, 0);
    CHECK(!p.b.stuck());
    p.ms(5, C);                                  // works again
    CHECK(p.ev.back().button == Button::C && p.ev.back().action == ButtonAction::Press);
}
TEST(buttons_signature) {
    uint8_t d = 0;
    CHECK(Buttons::decode(0xff, 0xa5, d) && d == 0);
    CHECK(Buttons::decode(uint8_t(~(1 << 3)), 0xa5, d) && d == A);
    CHECK(Buttons::decode(uint8_t(~(1 << 5)), 0xa5, d) && d == B);
    CHECK(Buttons::decode(uint8_t(~(1 << 7)), 0x25, d) && d == C);
    CHECK(Buttons::decode(uint8_t(~(1 << 4)), 0xa5, d) && d == D);
    CHECK(Buttons::decode(uint8_t(~(1 << 6)), 0xa5, d) && d == E);
    CHECK(!Buttons::decode(0x00, 0x00, d) && !Buttons::decode(0x00, 0xff, d));   // chip after a dip
}
TEST(buttons_lost_pod_is_silent) {
    Pod p;
    p.ms(50, E);
    p.b.lost();
    p.ms(50, 0);
    CHECK(p.ev.size() == 1);
    p.ms(5, E);
    CHECK(p.ev.size() == 2);
}
