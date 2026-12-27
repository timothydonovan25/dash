// Phase 2: everything the riding features share. All states are written by the ride task (core 0, 100 Hz)
// and read by the display and the log. Conventions as in types.h. Times of 0 = none, lengths of 0 = none.
#pragma once
#include <atomic>
#include <cstdint>
#include "dash/ring.h"
#include "dash/settings.h"
#include "dash/topic.h"
#include "dash/trace.h"
#include "dash/types.h"

namespace dash {
// ---- Laps (writer: dash_lap) ----
enum class LapPhase : uint8_t {
    NoLine,                   // no finish line here
    NoGps,                    // line set, no usable fix
    Ready,                    // armed: the next crossing starts a lap
    Timing
};
struct LapState {             // 10 Hz, and at once after a crossing
    int64_t t_us;
    LapPhase phase;
    int8_t track;             // slot of the saved track, 0-15, -1 = none
    int64_t start_us;         // crossing that started the running lap: the screen shows now - start_us
    int64_t finish_us;        // crossing that ended the last lap
    int32_t last_ms, best_ms, ideal_ms;  // this session
    int32_t record_ms;        // of this track, from the card
    bool last_is_best;        // flash it until finish_us + 5 s
    uint16_t count;           // finished laps this session
    bool delta_valid;
    int32_t delta_ms;         // running lap against the reference lap here; negative = faster
    bool splits_known;
    uint8_t sector;           // the bike is in it, 0-2
    int32_t sector_ms[3];     // newest time of each sector
    int32_t best_sector_ms[3];
    double line_lat, line_lon;   // valid unless NoLine
    float line_heading_deg;   // direction of travel across it
};
struct LapRecord {
    uint16_t number;          // first lap = 0, as in the CSV
    uint16_t top_rpm;
    int32_t ms;               // 0 = empty record
    float top_mph, lean_left_deg, lean_right_deg;   // both positive, counted above 10 mph only
};
struct LapTable {             // on each finished lap and on "clear laps"
    static constexpr int N = 20;
    uint8_t count;
    LapRecord lap[N];         // newest first
    LapRecord best;           // also when it is older than those
};
// For the ride log, in order of time. Finish: `lap` took `ms` and ended at t_us, lap + 1 starts there.
struct LapEvent {
    enum Kind : uint8_t { Start, Finish, Stop } kind;
    uint16_t lap;
    int32_t ms;               // Finish only
    int64_t t_us;
};

// ---- Riding (writer: dash_ride) ----
struct SessionState {         // 2 Hz
    float distance_mi, top_mph, avg_mph;   // avg over riding time
    uint32_t riding_s;        // wheels turning
    uint16_t jumps;
    bool alt_known;
    float alt_ft, alt_min_ft, alt_max_ft;
};
enum class PerfId : uint8_t { Z30, Z60, Ft60, Ft330, Mile8, Brake30, Brake60, Count };  // Z = 0 to mph
constexpr bool perf_is_distance(PerfId p) { return p >= PerfId::Brake30; }
struct PerfState {            // 10 Hz during a run, and on a result
    enum Phase : uint8_t { Rolling, Staged /* stood still for 1 s */, Launch, Braking } phase;
    int64_t start_us;         // of the present run
    float distance_ft;        // in the present run
    int32_t last[int(PerfId::Count)], best[int(PerfId::Count)];   // ms, or ft x10 if perf_is_distance
    float last_trap_mph, best_trap_mph;                           // Mile8
};
enum class StuntKind : uint8_t { None, Wheelie, Stoppie };
enum class StuntGrade : uint8_t { None, Smooth, Normal, Hard, LoopOut };
struct Stunt {
    StuntKind kind;
    StuntGrade grade;         // after the landing
    uint8_t chain_x10;        // multiplier, 10 = x1.0
    int32_t points, ms;
    float max_deg, distance_ft;
};
struct StuntState {           // 10 Hz during a trick, and on a result
    Stunt live;               // kind None = no trick now
    float angle_deg;          // against the road, now
    Stunt last;
    int64_t last_us;          // end of the last trick: result popup until + 3.5 s
    Stunt best_wheelie, best_stoppie;   // most points
    int32_t score;            // session
    uint16_t count;
};
struct GearCalState {         // 10 Hz while it runs
    enum Phase : uint8_t { Idle, Ready /* E starts this gear */, Measuring, GearDone /* shift, then E */, Review } phase;
    enum Wait : uint8_t { None, NoData, NotInGear, TooSlow, RpmMoves, SpeedMoves, RatioMoves } wait;  // why time stands still
    uint8_t gear;             // 1-5
    uint16_t steady_ms;       // of 10,000
    float measured[5];        // rpm per mph; 0 = skipped
    float error_pct[5];       // present setting against measured
};
struct FuelState {            // 1 Hz. An estimate: never alert on it
    bool valid;               // false = stored value unreadable
    float left_gal, used_gal, burn_gph;
    float range_mi;           // 0 = not known yet
};
struct ServiceState {         // 1 Hz
    bool enabled, due;
    float left_h;             // negative = overdue
};
struct SlipState {            // 100 Hz while it is not 0. The peak holds 0.7 s
    float spin_pct, spin_peak_pct;    // rear wheel faster than the road
    float lock_pct, lock_peak_pct;    // worse of both wheels, slower than the road, 0-100
    bool lock_front;                  // which wheel lock_peak_pct belongs to
};
enum class WaypointId : uint8_t { Start, Truck, Camp, Fuel, Mark, Count };
struct Waypoint {
    bool set;
    double lat, lon;
    float distance_m, bearing_deg;    // from the bike, true north; valid while GuideState.valid
};
struct GuideState {           // 2 Hz
    bool valid;               // fresh fix
    Waypoint w[int(WaypointId::Count)];
};

// ---- Popups: short messages for the bottom strip. The display makes the words ----
enum class PopupKind : uint8_t {      // value; arg
    BestLap,                  // ms
    LineSet, LineRefused,     // -; refused: no good fix or not moving
    TrackFound, TrackForgotten,   // slot
    LapsCleared,
    PerfBest,                 // ms or ft x10; arg PerfId
    WaypointSet, WaypointCleared, WaypointRefused,   // arg WaypointId
    GearsSaved, TankFilled, ServiceDone,
    SaveFailed,               // the card or the flash refused; what the rider set is lost at key-off
    Count
};
struct Popup { int64_t t_us; PopupKind kind; uint8_t arg; int32_t value; };

// ---- Commands from the screens ----
enum class RideCommand : uint8_t {
    // dash_lap
    SetLine, ArmLap, ClearLaps, ForgetTrack,
    // dash_ride
    ClearPerf, GearCalStart, GearCalNext /* E */, GearCalSkip, GearCalCancel, GearCalAccept, FilledUp, ServiceDone,
    DropWaypoint /* + WaypointId */, ClearWaypoint = DropWaypoint + int(WaypointId::Count) /* + WaypointId */,
    Count = ClearWaypoint + int(WaypointId::Count)
};
static_assert(int(RideCommand::Count) <= 32);

extern Topic<LapState> g_lap;
extern Topic<LapTable> g_lap_table;
extern Topic<SessionState> g_session;
extern Topic<PerfState> g_perf;
extern Topic<StuntState> g_stunt;
extern Topic<GearCalState> g_gear_cal;
extern Topic<FuelState> g_fuel;
extern Topic<ServiceState> g_service;
extern Topic<SlipState> g_slip;
extern Topic<GuideState> g_guide;
extern Trace g_lap_trace;             // dash_lap: the reference lap, or the running one while there is none
extern Trace g_trip_trace;            // dash_ride: this ride

extern Ring<Popup, 8> g_popups;       // ride task -> UI task. Full = the message is dropped
extern Ring<LapEvent, 16> g_lap_events;   // ride task -> log task
// No event earlier than this can still come. Published after the event. The log holds newer rows back, as a crossing
// is known only at the next fix. INT64_MAX = no line or no GPS: hold nothing. Never published = the same.
extern Topic<int64_t> g_lap_decided_us;
// Night limit for lamps and screen in %, 100 = day. The interrupt uses the lower of this and the setting.
extern std::atomic<int32_t> g_dim_pct;

// Bench only (console `sim lap`): above 0 the lap timer rides a synthetic oval at this many mph instead of reading GPS.
// From the first use until restart no track is read or saved.
extern std::atomic<int32_t> g_lap_sim_mph;

extern std::atomic<uint32_t> g_ride_commands;   // bit n = RideCommand n, taken by the ride task within 10 ms
inline void ride_command(RideCommand c) { g_ride_commands.fetch_or(1u << int(c)); }     // any task
inline RideCommand operator+(RideCommand c, WaypointId w) { return RideCommand(int(c) + int(w)); }

// ---- The ride task (main/ride_task.cpp) ----
struct RideInput {                    // one snapshot of phase 1
    int64_t now_us;                   // not older than any value below
    uint32_t commands;
    bool gps_new;                     // the GPS task published since the last step
    TachState tach;
    SpeedState speed;
    GearState gear;
    AttitudeState attitude;
    GpsState gps;
    ClockState clock;
    Totals totals;
    LogState log;
    Settings set;
    bool has(RideCommand c) const { return commands >> int(c) & 1; }
};
void ride_input_read(RideInput& in);  // fills it from the topics; keep the same object for the next step
void ride_start();                    // starts the task; after data_start()

// Called by the ride task only. init: allocate and load, at most 100 ms. step: every 10 ms, target 1 ms, never waits,
// except for a ride_store() write.
void lap_init();                      // dash_lap
void lap_step(const RideInput& in);
void ride_init();                     // dash_ride
void ride_step(const RideInput& in);
}  // namespace dash
