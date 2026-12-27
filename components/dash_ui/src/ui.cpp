#include "ui.h"
#include "dash/parts.h"

namespace dash {
static bool lost(Dev d) {
    const DevState s = health_get(d).state;
    return s == DevState::Fault || s == DevState::Absent;
}
void Ui::check_alerts() {
    const PowerState& p = model.power;
    const Settings& set = model.set;
    const bool bike = p.kind == SupplyKind::Bike;
    // 0.2 V of hysteresis, so that a voltage at the limit gives one alert and not a series.
    const float low = float(set.batt_low_mv) / 1000 + (alerts.active(Alert::BatteryLow) ? 0.2f : 0);
    const float high = float(set.batt_high_mv) / 1000 - (alerts.active(Alert::BatteryHigh) ? 0.2f : 0);
    if (set.log_hz == 0) was_recording_ = false;
    else if (model.log.recording) was_recording_ = true;
    const bool fault[int(Alert::Count)] = {
        bike && p.volts > high, lost(Dev::Lamps), bike && p.volts < low, lost(Dev::Imu),
        health_get(Dev::WheelFront).state == DevState::Fault, health_get(Dev::WheelRear).state == DevState::Fault,
        health_get(Dev::Card).state == DevState::Fault || (was_recording_ && !model.log.recording),
    };
    alerts.update(fault, model.now);
}

void Ui::button(const ButtonEvent& e) {
    const ScreenId screen = nav.screen;
    const bool menu = nav.menu;
    forced_ = true;
    button_us = e.t_us;
    if (nav.e_accepts(e) && !nav.menu && alerts.dismiss()) {   // E answers the alert, not the screen below
        nav.forget_e();
        return;
    }
    const NavResult r = nav.button(e);
    switch (r.kind) {
    case NavResult::Step: {
        const SetId id = cfg_row(nav.screen, nav.row).set;
        settings_set(id, setting_step(id, g_settings.get().*SETTING[int(id)].field, r.steps));
        break;
    }
    case NavResult::Run:
        if (r.action == CfgAction::LampTest) rt_command(RtCommand::LampTest);
        if (r.action == CfgAction::CalibrateLevel) rt_command(RtCommand::CalibrateLevel);
        if (r.action == CfgAction::ResetTripB) data_command(DataCommand::ResetTripB);
        break;
    case NavResult::LongE:
        if (nav.screen == ScreenId::Trip) data_command(DataCommand::ResetTripA);
        if (nav.screen == ScreenId::Imu) rt_command(RtCommand::ResetPeaks);
        break;
    case NavResult::None: break;
    }
    all_ |= nav.screen != screen || nav.menu != menu;
}

void Ui::update(int64_t now) {
    model.read(now);
    check_alerts();
    const bool slow = SCREEN_INFO[int(nav.screen)].mode == Mode::Diag && !nav.menu;
    if (slow && !forced_ && !all_ && now < next_slow_us_) return;   // numbers that churn cannot be read
    if (slow) next_slow_us_ = now + 250'000;
    forced_ = false;

    Scene& next = scene_[front_ ^ 1];
    next.clear();
    build_screen(next, model, nav, alerts);
    const uint8_t press = button_us ? TAG_BUTTON : TAG_NONE;
    Damage fresh;
    if (all_) fresh.add(SCREEN);
    else Scene::diff(scene_[front_], next, fresh);
    front_ ^= 1;
    all_ = false;
    if (fresh.empty() && damage.empty()) button_us = 0;             // the button changed nothing
    for (int i = 0; i < fresh.size(); i++) {
        if (fresh[i].tags & TAG_RPM) rpm_us = model.tach.t_us;
        if (fresh[i].tags & TAG_SPEED) speed_us = model.speed.t_us;
        damage.add(fresh[i].r, fresh[i].tags | press);
    }
}
}  // namespace dash
