// The slot table and the per-frame snapshot of it.
//
// This is the whole shared-state surface of the firmware. If a task needs a
// number from another task, it comes from here and from nowhere else. There
// is no `extern` anywhere in this codebase, and this file is why.
#pragma once
#include "core/state/published.hpp"
#include "core/state/vehicle.hpp"
#include "core/crash/crash.hpp"
#include "core/fuel/fuel.hpp"

namespace core::state {

// One writer each. The comment on each slot names its owner; that is the
// contract, and it is the only thing keeping the seqlock honest.
struct Slots {
    Published<Engine>   engine;     // ctrl
    Published<Motion>   motion;     // ctrl
    Published<Attitude> attitude;   // imu
    Published<Gnss>     gnss;       // gnss
    Published<Trip>     trip;       // logic
    Published<Lap>      lap;        // logic
    Published<Elec>     elec;       // keeper
    Published<Battery>  battery;    // power
    Published<Media>    media;      // ble
    Published<Tpms>     tpms;       // ble
    Published<Health>   health;     // keeper
    Published<BleDiag>  ble_diag;   // ble
    Published<Waypoints> waypoint;  // logic
    Published<Nav>      nav;        // logic
    Published<PhoneDest> phone_dest; // ble; not in Frame, `logic` reads it
    Published<PhoneSearch> phone_search; // ble; not in Frame, `logic` reads it
    Published<PhoneFix>  phone_fix;  // ble; not in Frame, `gnss` merges it
    Published<PhoneStat> phone;      // ble
    Published<Fused>    fused;      // logic
    Published<GearCal>  gear_cal;   // logic
    Published<Session>  session;    // logic
    Published<Perf>     perf;       // logic
    Published<Stunt>    stunt;      // logic
    Published<Notify>   notify;     // ble
    Published<Heart>    heart;      // ble
    Published<HrRecovery> hr_recovery;  // logic
    Published<core::crash::State> crash; // logic (core::crash)
    // Not in Frame: nothing on screen reads it, only whichever task owns
    // the radio. See core::state::MediaCtrl.
    Published<MediaCtrl> media_ctrl;  // logic
    Published<BleRequest> ble_request; // logic, for the same reason
    Published<Ota>        ota;         // ota
    Published<OtaRequest> ota_request; // logic, like ble_request
    Published<ImuRequest> imu_request; // logic, like ble_request
    Published<StorageRequest> storage_request; // logic, like ble_request
    Published<Wifi>        wifi;          // wifi
    Published<WifiRequest> wifi_request;  // logic, like ble_request
    Published<OtaUpload>   ota_upload;    // wifi or the USB console, whichever holds Deps::ota_feeding
    // Not in Frame: the fuel log's totals (core::fuel::Persist), for keeper
    // to save while still and power at key-off. Trip carries what is shown.
    Published<core::fuel::Persist> fuel_persist;  // logic
};

// One coherent read of everything, taken once per frame. Screens get this
// and never touch a slot themselves — that is rule 4, and it is what makes
// a screen a pure function you can test with a literal.
struct Frame {
    Engine   engine;
    Motion   motion;
    Attitude att;
    Gnss     gnss;
    Trip     trip;
    Lap      lap;
    Elec     elec;
    Battery  battery;
    Media    media;
    Tpms     tpms;
    Health   health;
    BleDiag  ble_diag;
    Ota      ota;
    Wifi     wifi;
    Waypoints waypoint;
    Nav      nav;
    Fused    fused;
    GearCal  gear_cal;
    Session  session;
    Perf     perf;
    Stunt    stunt;
    Notify   notify;
    Heart    heart;
    HrRecovery hr_recovery;
    core::crash::State crash;
    PhoneStat phone;
    uint32_t t_ms = 0;
};

// One read per slot. Each slot is internally consistent; the frame as a
// whole is not an instant, and does not need to be — the newest lean angle
// and a 40 ms old lap time on the same screen is not a bug.
Frame snapshot(const Slots& s, uint32_t t_ms);
// The same, into `out`: for a task whose stack cannot hold a 2.6 kB Frame
// temporary (the web server's /api/values fills a PSRAM one). Each slot's
// copy is still a temporary, the largest Nav at ~1 kB.
void snapshot(const Slots& s, uint32_t t_ms, Frame& out);

}  // namespace core::state
