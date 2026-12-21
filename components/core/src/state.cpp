#include "core/state/slots.hpp"
#include "core/state/command.hpp"
#include "core/media/feed.hpp"

namespace core::state {

Lap to_published(const lap::State& s, int32_t delta_ms, bool delta_valid) {
    Lap out;
    out.phase           = s.phase;
    out.count           = s.count;
    out.current_ms      = s.current_ms;
    out.last_ms         = s.last_ms;
    out.best_ms         = s.best_ms;
    out.delta_ms        = delta_ms;
    out.delta_valid     = delta_valid;
    out.dist_to_line_ft = s.dist_to_line_ft;
    return out;
}

void snapshot(const Slots& s, uint32_t t_ms, Frame& f) {
    f.engine = s.engine.get();
    f.motion = s.motion.get();
    f.att    = s.attitude.get();
    f.gnss   = s.gnss.get();
    f.trip   = s.trip.get();
    f.lap    = s.lap.get();
    f.elec   = s.elec.get();
    f.battery = s.battery.get();
    f.media  = s.media.get();
    f.media.progress_pct = media::progress_pct(f.media, t_ms);
    f.tpms   = s.tpms.get();
    f.health = s.health.get();
    f.ble_diag = s.ble_diag.get();
    f.ota    = s.ota.get();
    f.wifi   = s.wifi.get();
    f.waypoint = s.waypoint.get();
    f.nav    = s.nav.get();
    f.nav.limit_delta_mph = f.nav.limit_mph ? f.motion.best_mph - f.nav.limit_mph : 0.0f;
    f.fused  = s.fused.get();
    f.gear_cal = s.gear_cal.get();
    f.session = s.session.get();
    f.perf   = s.perf.get();
    f.stunt  = s.stunt.get();
    f.notify = s.notify.get();
    f.heart  = s.heart.get();
    f.hr_recovery = s.hr_recovery.get();
    f.crash = s.crash.get();
    f.phone = s.phone.get();
    f.t_ms   = t_ms;
}

Frame snapshot(const Slots& s, uint32_t t_ms) {
    Frame f;
    snapshot(s, t_ms, f);
    return f;
}

const char* dev_name(Dev d) {
    switch (d) {
        case Dev::Imu:      return "IMU";
        case Dev::Gnss:     return "GPS";
        case Dev::LedDriver: return "LED driver";
        case Dev::McpPod:   return "MCP pod";
        case Dev::Sd:       return "SD";
        case Dev::Ecu:      return "ECU";
        case Dev::Display:  return "Display";
        case Dev::BleHost:  return "BLE host";
        case Dev::Phone:    return "Phone";
        case Dev::TpmsF:    return "TPMS front";
        case Dev::TpmsR:    return "TPMS rear";
        case Dev::FrontWheel: return "Front wheel";
        case Dev::RearWheel:  return "Rear wheel";
        case Dev::Count:    break;
    }
    return "?";
}

const char* command_name(CommandId id) {
    switch (id) {
        case CommandId::None:              return "none";
        case CommandId::LapSetLine:        return "lap.set_line";
        case CommandId::LapArm:            return "lap.arm";
        case CommandId::LapClear:          return "lap.clear";
        case CommandId::TripReset:         return "trip.reset";
        case CommandId::ConfigSet:         return "config.set";
        case CommandId::LogStart:          return "log.start";
        case CommandId::LogStop:           return "log.stop";
        case CommandId::StorageToHost:     return "storage.to_host";
        case CommandId::StorageEject:      return "storage.eject";
        case CommandId::WifiToggle:        return "wifi.toggle";
        case CommandId::NavDropWaypoint:   return "nav.drop";
        case CommandId::NavClearWaypoint:  return "nav.clear";
        case CommandId::NavGo:             return "nav.go";
        case CommandId::NavCancel:         return "nav.cancel";
        case CommandId::NavAnySpeed:       return "nav.anyspeed";
        case CommandId::NavSearch:         return "nav.search";
        case CommandId::NavSearchKey:      return "nav.key";
        case CommandId::NavSearchPick:     return "nav.pick";
        case CommandId::NavSearchGo:       return "nav.go_number";
        case CommandId::ShiftLampTest:     return "shift.lamp_test";
        case CommandId::ServiceDone:       return "service.done";
        case CommandId::OdoSet:            return "odo.set";
        case CommandId::EngHoursSet:       return "hours.set";
        case CommandId::TpmsLearnFront:    return "tpms.learn_front";
        case CommandId::TpmsLearnRear:     return "tpms.learn_rear";
        case CommandId::LayoutStock:       return "layout.stock";
        case CommandId::WifiForPhone:      return "wifi.phone";
        case CommandId::FuelFilled:        return "fuel.filled";
        case CommandId::GearCalStart:      return "gearcal.start";
        case CommandId::GearCalNext:       return "gearcal.next";
        case CommandId::GearCalSkip:       return "gearcal.skip";
        case CommandId::GearCalCancel:     return "gearcal.cancel";
        case CommandId::GearCalReset:      return "gearcal.reset";
        case CommandId::LeanPeaksReset:    return "lean.peaks_reset";
        case CommandId::PerfReset:         return "perf.reset";
        case CommandId::StuntReset:        return "stunt.reset";
        case CommandId::CrashCancel:       return "crash.cancel";
        case CommandId::CrashTest:         return "crash.test";
        case CommandId::TrackForget:       return "track.forget";
        case CommandId::ImuCalibrate:      return "imu.calibrate";
        case CommandId::ImuSetMountOffset: return "imu.set_mount_offset";
        case CommandId::MediaCtrl:         return "media.ctrl";
        case CommandId::BleForgetPhone:    return "ble.forget_phone";
        case CommandId::BlePairingMode:    return "ble.pairing_mode";
        case CommandId::OtaInstallSd:      return "ota.install_sd";
        case CommandId::OtaBootDevOnce:    return "ota.boot_dev_once";
        case CommandId::OtaPromote:        return "ota.promote";
    }
    return "?";
}

}  // namespace core::state
