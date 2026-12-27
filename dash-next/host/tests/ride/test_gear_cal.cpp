#include "bike.h"
#include "gear_cal.h"
using namespace dash;
using S = GearCalState;

namespace {
constexpr float TRUE_RATIO[5] = {430, 295, 210, 167, 131};
struct Rig : Bike {
    GearCal* cal = nullptr;
    int gear = 1;
    float rpm_noise = 0, wrong = 1;
    Rig() { settings_load(Settings{}); g_store = {}; g_test_used = false; popups(PopupKind::GearsSaved); boot(); }
    ~Rig() { delete cal; settings_load(Settings{}); }
    void boot() {
        delete cal;
        cal = new GearCal;
        cal->load();
        each = [this] {
            in.set = g_settings.get();
            in.tach.t_us = in.now_us;
            in.tach.rpm = int32_t(v / MPS_PER_MPH * TRUE_RATIO[gear - 1] * wrong * (1 + noise(rpm_noise)));
            in.gear.gear = v > 1 ? int8_t(gear) : int8_t(-1);
            cal->step(in, stop);
        };
    }
    void press(RideCommand c) { command(c); step(); }
    const S& s() const { return cal->state(); }
    int32_t set(int g) const { return g_settings.get().*SETTING[int(SetId::gear1) + g].field; }
    // eight steady stretches of `g` and a stop
    void votes(int g, int n = 8) {
        gear = g;
        for (int i = 0; i < n; i++) {
            to_mph(20, 4);
            run(6);
            to_mph(14, -3);
            run(28, 0.02);
        }
        to_mph(0, -5);
        run(2);
    }
};
}

TEST(gear_cal_guides_through_five_gears) {
    Rig r;
    r.rpm_noise = 0.02f;
    r.noise_mph = 0.15f;
    r.press(RideCommand::GearCalStart);
    CHECK(r.s().phase == S::Ready && r.s().gear == 1);
    for (int g = 1; g <= 5; g++) {
        r.gear = g;
        r.to_mph(5 + 6 * g, 3);
        r.press(RideCommand::GearCalNext);
        CHECK(r.s().phase == S::Measuring && r.s().gear == g);
        r.run(12);
        CHECK(r.s().phase == (g < 5 ? S::GearDone : S::Review));
    }
    for (int i = 0; i < 5; i++) CHECK_NEAR(r.s().measured[i], TRUE_RATIO[i], TRUE_RATIO[i] * 0.005);
    CHECK_NEAR(r.s().error_pct[0], (420. / 430 - 1) * 100, 0.6);
    CHECK(r.set(0) == 420);                               // nothing changes before the rider accepts
    r.press(RideCommand::GearCalAccept);
    CHECK(r.s().phase == S::Idle && popups(PopupKind::GearsSaved) == 1);
    for (int i = 0; i < 5; i++) CHECK_NEAR(r.set(i), TRUE_RATIO[i], 2);
    CHECK(g_store.v.count("gear_cal") == 1);
}
TEST(gear_cal_time_stands_still_and_says_why) {
    Rig r;
    r.press(RideCommand::GearCalStart);
    r.press(RideCommand::GearCalNext);
    r.run(1);
    CHECK(r.s().wait == S::NoData && !r.s().steady_ms);   // no rpm
    r.to_mph(3, 3);
    CHECK(r.s().wait == S::TooSlow);
    r.to_mph(15, 3);
    r.run(6);
    const int ms = r.s().steady_ms;
    CHECK_NEAR(ms, 5500, 700);
    r.in.gear.neutral = true;
    r.run(1);
    CHECK(r.s().wait == S::NotInGear);
    r.in.gear.neutral = false;
    r.run(0.5);
    r.run(3, 2.5);
    CHECK(r.s().wait == S::RpmMoves || r.s().wait == S::SpeedMoves);
    CHECK_NEAR(r.s().steady_ms, ms, 300);
    r.in.speed.rear.alive = false;
    r.run(1);
    CHECK(r.s().wait == S::NoData);
}
TEST(gear_cal_starts_again_in_another_gear) {
    Rig r;
    r.gear = 2;                                           // the rider forgot to shift down
    r.to_mph(15, 3);
    r.press(RideCommand::GearCalStart);
    r.press(RideCommand::GearCalNext);
    r.run(6);
    r.gear = 1;
    r.run(16);
    CHECK_NEAR(r.s().measured[0], 430, 2);
}
TEST(gear_cal_skip_and_cancel) {
    Rig r;
    r.to_mph(20, 3);
    r.press(RideCommand::GearCalStart);
    r.press(RideCommand::GearCalSkip);
    CHECK(r.s().phase == S::Ready && r.s().gear == 2);
    r.gear = 2;
    r.press(RideCommand::GearCalNext);
    r.run(12);
    CHECK(r.s().phase == S::GearDone);
    r.press(RideCommand::GearCalSkip);                    // skips the gear to come
    CHECK(r.s().phase == S::Ready && r.s().gear == 4);
    r.press(RideCommand::GearCalSkip);
    r.press(RideCommand::GearCalSkip);
    CHECK(r.s().phase == S::Review && !r.s().measured[0] && r.s().measured[1] > 0);
    r.press(RideCommand::GearCalAccept);
    CHECK(r.set(0) == 420);
    CHECK_NEAR(r.set(1), 295, 1);
    r.press(RideCommand::GearCalStart);
    r.press(RideCommand::GearCalNext);
    r.press(RideCommand::GearCalCancel);
    CHECK(r.s().phase == S::Idle && g_gear_cal.get().phase == S::Idle);
}
TEST(gear_auto_moves_one_percent_per_power_cycle_and_five_in_all) {
    Rig r;
    r.wrong = 1.05f;                                      // gear 3: 220.5 against 215
    r.votes(3, 7);
    CHECK(r.set(2) == 215);
    r.votes(3, 1);
    CHECK(r.set(2) == 217);                               // 1 % of 215 is 2.15
    r.votes(3);
    CHECK(r.set(2) == 217);
    r.wrong = 1.09f;                                      // 229
    for (int i = 0; i < 6; i++) { r.boot(); r.votes(3); }
    CHECK(r.set(2) == 225);                               // 215 + 5 %
    CHECK(r.set(1) == 290);
}
TEST(gear_auto_needs_agreement_and_can_be_off) {
    Rig r;
    for (int i = 0; i < 12; i++) { r.wrong = i % 2 ? 1.0f : 1.03f; r.votes(3, 1); }
    CHECK(r.set(2) == 215);
    settings_set(SetId::gear_auto, 0);
    r.wrong = 1.05f;
    r.votes(3);
    CHECK(r.set(2) == 215);
    settings_set(SetId::gear_auto, 1);
    g_test_used = true;
    r.votes(3);
    CHECK(r.set(2) == 215);
    g_test_used = false;
}
TEST(gear_auto_takes_the_riders_value_as_the_new_base) {
    Rig r;
    r.votes(3);                                           // 210 against 215: down to 213
    CHECK(r.set(2) == 213);
    settings_set(SetId::gear3, 230);
    r.run(0.1);
    r.boot();
    r.run(2);
    CHECK((g_store.v["gear_cal"] >> 20 & 0x3ff) == 230);
    r.votes(3);
    CHECK(r.set(2) == 228);
}
TEST(gear_auto_power_cut_between_the_writes_is_not_the_rider) {
    Rig r;
    r.votes(3);
    CHECK(r.set(2) == 213);
    settings_set(SetId::gear3, 215);                      // the storage task had not written 213
    r.boot();
    r.run(2);
    CHECK((g_store.v["gear_cal"] >> 20 & 0x3ff) == 215);
    r.votes(3);
    CHECK(r.set(2) == 213);
}
TEST(gear_auto_failed_store) {
    Rig r;
    g_store.fail_set = true;
    r.votes(3);
    CHECK(r.set(2) == 215);                               // not applied without the record of it
    g_store.fail_set = false;
    r.to_mph(10, 3);
    r.to_mph(0, -5);
    r.run(2);
    CHECK(r.set(2) == 213);
    g_store.fail_get = true;
    r.boot();
    g_store.writes = 0;
    r.votes(3);
    CHECK(g_store.writes == 0 && r.set(2) == 213);
}
