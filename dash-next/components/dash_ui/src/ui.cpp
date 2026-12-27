#include "ui.h"
#include "dash/parts.h"
#include "widgets.h"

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
        model.service.enabled && model.service.due,
    };
    alerts.update(fault, model.now);
}

// Splash and start sweep, both off by default. They change the picture only, and the first real value ends them.
void Ui::intro() {
    static constexpr int64_t PART_US = 1'000'000;
    const Settings& set = model.set;
    if (intro_ == Intro::Done && !model.splash) return;
    if (intro_ == Intro::Done) {                                    // a button ended it
    } else if (model.tach.rpm > 0 || (model.speed_known && model.speed.shown_mph > 0)) {
        intro_ = Intro::Done;
    } else if (intro_ == Intro::Waiting) {
        if (!g_settings.seq()) return;
        intro_ = set.splash ? Intro::Splash : set.start_sweep ? Intro::Sweep : Intro::Done;
        intro_us_ = model.now;
    } else if (model.now - intro_us_ >= PART_US) {
        intro_ = intro_ == Intro::Splash && set.start_sweep ? Intro::Sweep : Intro::Done;
        intro_us_ = model.now;
    }
    all_ |= model.splash != (intro_ == Intro::Splash);
    model.splash = intro_ == Intro::Splash;
    if (intro_ != Intro::Sweep) return;
    const int half = int(PART_US / 2), t = int(model.now - intro_us_), up = t < half ? t : 2 * half - t;   // there and back
    model.rpm_px = int(int64_t(Model::BAR_W) * up / half);
    for (int i = 0; i < 8; i++) model.lamps.pwm[i] = up * 9 / half > i ? 254 : 0;
}

void Ui::calibration_button(NavResult::Kind k, GearCalState::Phase p) {
    const bool review = p == GearCalState::Review;
    if (k == NavResult::TapE) ride_command(review ? RideCommand::GearCalAccept : RideCommand::GearCalNext);
    if (k == NavResult::LongE && !review) ride_command(RideCommand::GearCalSkip);
    if (k == NavResult::Cancel) ride_command(RideCommand::GearCalCancel);
}

void Ui::button(const ButtonEvent& e) {
    const ScreenId screen = nav.screen;
    const bool menu = nav.menu;
    forced_ = true;
    pressed_us_ = e.t_us;
    intro_ = Intro::Done;
    if (nav.e_accepts(e) && !nav.menu && alerts.dismiss()) {   // E answers the alert, not the screen below
        nav.forget_e();
        return;
    }
    const GearCalState::Phase cal = g_gear_cal.get().phase;      // now, not at the last look
    nav.overlay = cal != GearCalState::Idle;
    const NavResult r = nav.button(e);
    if (nav.overlay) return calibration_button(r.kind, cal);
    switch (r.kind) {
    case NavResult::Step: {
        const SetId id = cfg_row(nav.screen, nav.row).set;
        settings_set(id, setting_step(id, g_settings.get().*SETTING[int(id)].field, r.steps));
        break;
    }
    case NavResult::Run:
        switch (r.action) {
        case CfgAction::LampTest: rt_command(RtCommand::LampTest); break;
        case CfgAction::CalibrateLevel: rt_command(RtCommand::CalibrateLevel); break;
        case CfgAction::ResetTripB: data_command(DataCommand::ResetTripB); break;
        case CfgAction::SetLine: ride_command(RideCommand::SetLine); break;
        case CfgAction::ClearLaps: ride_command(RideCommand::ClearLaps); break;
        case CfgAction::ForgetTrack: ride_command(RideCommand::ForgetTrack); break;
        case CfgAction::CalibrateGears: ride_command(RideCommand::GearCalStart); break;
        case CfgAction::FilledUp: ride_command(RideCommand::FilledUp); break;
        case CfgAction::ServiceDone: ride_command(RideCommand::ServiceDone); break;
        case CfgAction::None: break;
        }
        break;
    case NavResult::TapE:
        if (nav.screen == ScreenId::Race || nav.screen == ScreenId::Lap) ride_command(RideCommand::ArmLap);
        if (nav.screen == ScreenId::Waypoints) ride_command(RideCommand::DropWaypoint + WaypointId(nav.row));
        if (nav.screen == ScreenId::Perf) ride_command(RideCommand::ClearPerf);
        break;
    case NavResult::LongE:
        if (nav.screen == ScreenId::Race || nav.screen == ScreenId::Lap) ride_command(RideCommand::SetLine);
        if (nav.screen == ScreenId::Waypoints) ride_command(RideCommand::ClearWaypoint + WaypointId(nav.row));
        if (nav.screen == ScreenId::Trip) data_command(DataCommand::ResetTripA);
        if (nav.screen == ScreenId::Imu) rt_command(RtCommand::ResetPeaks);
        break;
    case NavResult::Cancel:
    case NavResult::None: break;
    }
    all_ |= nav.screen != screen || nav.menu != menu;
}

void Ui::update(int64_t now) {
    const bool was_calibrating = model.calibrating();
    model.read(now);
    all_ |= model.calibrating() != was_calibrating;
    const bool rpm_was_faked = rpm_faked_;
    intro();
    rpm_faked_ = intro_ == Intro::Sweep;
    check_alerts();
    const bool trick = model.stunt.live.kind != StuntKind::None || stunt_result_shown(model);
    popups.update(now, model.set.popups, trick || alerts.current() != Alert::Count);
    model.popup = popups.current();
    const bool slow = SCREEN_INFO[int(nav.screen)].mode == Mode::Diag && !nav.menu && !model.calibrating();
    if (slow && !forced_ && !all_ && now < next_slow_us_) return;   // numbers that churn cannot be read
    if (slow) next_slow_us_ = now + 250'000;
    forced_ = false;
    if (!nav.menu && nav.screen == ScreenId::LapMap) model.map.update(g_lap_trace, now);
    if (!nav.menu && nav.screen == ScreenId::TripMap) model.map.update(g_trip_trace, now);

    Scene& next = scene_[front_ ^ 1];
    next.clear();
    build_screen(next, model, nav, alerts);
    Damage fresh;
    if (all_) fresh.add(SCREEN);
    else Scene::diff(scene_[front_], next, fresh);
    front_ ^= 1;
    all_ = false;
    uint8_t press = TAG_NONE;                                       // stays so if the button changed nothing
    if (pressed_us_ && !fresh.empty()) press = TAG_BUTTON, button_us = pressed_us_;
    pressed_us_ = 0;
    for (int i = 0; i < fresh.size(); i++) {
        uint8_t tags = fresh[i].tags;
        if (rpm_faked_ || rpm_was_faked) tags &= ~TAG_RPM;          // no spark is behind this change
        if (tags & TAG_RPM) rpm_us = model.tach.t_us;
        if (tags & TAG_SPEED) speed_us = model.speed.t_us;
        damage.add(fresh[i].r, uint8_t(tags | press));
        press = TAG_NONE;                                           // one sample per press
    }
}
}  // namespace dash
