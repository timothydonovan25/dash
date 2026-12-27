#include <chrono>
#include "tach.h"
#include "test.h"
using namespace dash;

namespace {
struct Run {                       // plays edges with the 1 kHz tick in between
    Tach t;
    int64_t now = 1'000'000, s_last = 0;
    int32_t low = 1 << 30, high = 0;
    explicit Run(int turns = 1, int smooth = 5) { t.configure(turns, smooth); }
    void watch() { const int r = t.state().rpm; if (r < low) low = r; if (r > high) high = r; }
    void reset() { low = 1 << 30; high = 0; }
    void to(int64_t until) { while (now / 1000 < until / 1000) { now += 1000 - now % 1000; t.tick(now); watch(); } now = until; }
    void spark(int64_t at) { to(at); CHECK(t.edge(at) || at - s_last < Tach::REFRACTORY_US); s_last = at; watch(); }
    void sparks(int n, int64_t period) { for (int i = 0; i < n; i++) spark(now + period); }
    int rpm() const { return t.state().rpm; }
};
}
TEST(tach_steady_all_speeds) {
    for (int turns = 1; turns <= 2; turns++)
        for (int rpm = 1000; rpm <= 15000; rpm += 500) {
            Run r(turns);
            const int64_t p = 60'000'000LL * turns / rpm;
            r.sparks(5, p);
            r.reset();
            r.sparks(100, p);
            CHECK_NEAR(r.low, rpm, rpm * 0.002 + 2);
            CHECK_NEAR(r.high, rpm, rpm * 0.002 + 2);
            CHECK(r.t.state().rejected == 0 && r.t.state().missed == 0);
        }
}
TEST(tach_second_edge_and_ringing) {
    Run r;
    for (int i = 0; i < 100; i++) {
        const int64_t s = r.now + 6667 - (i ? 1500 + 0 : 0);
        r.spark(s);
        for (int k = 1; k < 9; k++) r.t.edge(s + k * 20);
        if (i == 10) r.reset();
        r.spark(s + 1500);
    }
    CHECK_NEAR(r.low, 9000, 20);
    CHECK_NEAR(r.high, 9000, 20);
    CHECK(r.t.state().rejected == 900);
}
TEST(tach_one_missed_spark) {
    for (int turns = 1; turns <= 2; turns++) {
        Run r(turns);
        const int64_t p = 60'000'000LL * turns / 9000;
        r.sparks(20, p);
        r.reset();
        r.to(r.now + 2 * p - 1);
        CHECK(r.low < 6500 && r.low >= 4500);   // sinks while late, never below half
        r.now -= 2 * p - 1;
        r.spark(r.now + 2 * p);
        CHECK_NEAR(r.rpm(), 9000, 20);
        CHECK(r.t.state().missed == 1);
        r.sparks(3, p);
        CHECK_NEAR(r.rpm(), 9000, 20);
    }
}
TEST(tach_half_speed_is_believed) {             // every second spark lost for good
    Run r;
    r.sparks(20, 10000);
    r.sparks(3, 20000);
    CHECK_NEAR(r.rpm(), 3000, 10);
}
TEST(tach_extra_spark) {
    for (int at = 4000; at < 14900; at += 500) {
        Run r;
        r.sparks(20, 20000);                    // 3000 rpm
        r.reset();
        const int64_t s = r.now;
        r.spark(s + at);
        r.spark(s + 20000);
        CHECK_NEAR(r.rpm(), 3000, 10);
        r.sparks(3, 20000);
        CHECK_NEAR(r.rpm(), 3000, 10);
        CHECK(r.high < 3010);
        CHECK(r.t.state().rejected == 1);
    }
}
TEST(tach_extra_spark_just_before_the_real_one) {   // the real one then comes within the refractory time of the extra one
    for (int rpm : {7000, 9000, 11000})
        for (int64_t at = Tach::REFRACTORY_US + 50, p = 60'000'000 / rpm; at < p * 3 / 4; at += 100) {
            Run r;
            r.sparks(20, p);
            r.reset();
            const int64_t s = r.now;
            r.spark(s + at);
            r.spark(s + p);
            r.sparks(5, p);
            CHECK_NEAR(r.low, rpm, 20);
            CHECK_NEAR(r.high, rpm, 20);
        }
}
TEST(tach_setting_changed_then_signal_lost) {
    Run r;
    r.sparks(20, 10000);
    r.t.configure(2, 5);
    r.to(r.now + 1'000'000);
    CHECK(r.rpm() == 0);
}
TEST(tach_sudden_real_jump) {                   // two alike periods are believed
    Run r;
    r.sparks(10, 40000);
    r.sparks(2, 15000);
    CHECK_NEAR(r.rpm(), 4000, 10);
}
TEST(tach_rev_from_idle_follows) {
    Run r;
    double rpm = 1300;
    r.sparks(10, int64_t(60e6 / rpm));
    double worst = 0;
    while (rpm < 9000) {
        const double dt = 60 / rpm;             // 15,000 rpm/s
        rpm += 15000 * dt;
        r.spark(r.now + int64_t(dt * 1e6));
        if (rpm > 4000) worst = std::fmax(worst, std::fabs(r.rpm() - rpm) / rpm);
    }
    CHECK(worst < 0.12);
}
TEST(tach_stop_reaches_zero_within_four_turns) {
    for (int rpm : {1300, 5000, 9000, 15000}) {
        Run r;
        const int64_t p = 60'000'000 / rpm;
        r.sparks(20, p);
        const int64_t last = r.now;
        r.to(last + 4 * p + 1000);
        CHECK(r.rpm() == 0 && r.t.state().rpm_raw == 0);
        r.sparks(1, 100000);                    // one stray edge later shows nothing
        CHECK(r.rpm() == 0);
        r.sparks(2, p);
        CHECK_NEAR(r.rpm(), rpm, rpm * 0.002 + 2);
    }
    Run r(2);                                   // one spark in two turns: 4.5 turns
    r.sparks(20, 13333);
    r.to(r.now + 13333 * 9 / 4 + 1001);
    CHECK(r.rpm() == 0);
}
TEST(tach_wrap_of_32_bit_microseconds) {
    Run r;
    r.now = (1LL << 32) - 50000;
    r.sparks(5, 6667);
    r.reset();
    r.sparks(20, 6667);
    CHECK(r.now > 1LL << 32);
    CHECK_NEAR(r.low, 9000, 10);
    CHECK_NEAR(r.high, 9000, 10);
}
TEST(tach_smoothing_reduces_jitter) {
    auto spread = [](int ms) {
        Run r(1, ms);
        r.sparks(20, 7000);
        r.reset();
        for (int i = 0; i < 200; i++) r.spark(r.now + (i & 1 ? 6860 : 7140));
        return r.high - r.low;
    };
    CHECK(spread(0) > 300 && spread(5) < spread(0) && spread(50) < 60);
}
TEST(tach_lead_time) {
    Run r(1, 0);
    double rpm = 5000;
    r.sparks(20, 12000);
    CHECK_NEAR(r.t.rpm_ahead(300), r.rpm(), 1);
    while (rpm < 9000) { const double dt = 60 / rpm; rpm += 5000 * dt; r.spark(r.now + int64_t(dt * 1e6)); }
    CHECK_NEAR(r.t.rpm_ahead(100) - r.rpm(), 500, 60);   // 5000 rpm/s for 100 ms
}
TEST(tach_cost) {
    Run r;
    const auto a = std::chrono::steady_clock::now();
    int64_t t = 1'000'000;
    for (int i = 0; i < 1'000'000; i++) { t += 6000 + (i & 255); r.t.edge(t); }
    const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - a).count() / 1e6;
    printf("measured on the host: Tach::edge %.0f ns\n", ns);
}
