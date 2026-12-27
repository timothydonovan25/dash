// Values exchanged between the parts. Units are in the names. Times are now_us().
// Axes (motorcycle): X forward, Y left, Z up. Lean > 0 = right. Pitch > 0 = nose up.
// Yaw rate > 0 = turning left. g values: level standstill gives fwd 0, lat 0, vert 1.
// lat_g > 0 = pushed towards the rider's left. Unknown is `valid == false`, never a magic number.
#pragma once
#include <cstdint>

namespace dash {

struct TachState {            // writer: real-time interrupt, each spark and each 1 ms tick on change
    int64_t t_us;             // when this value was computed
    int64_t edge_us;          // accepted spark behind it, 0 = none yet
    int32_t rpm;              // smoothed; 0 = engine stopped (a valid value)
    int32_t rpm_raw;          // last interval, unsmoothed
    uint32_t sparks, rejected, missed;  // counters since boot
};

struct LampState {            // writer: real-time interrupt
    uint8_t pwm[8];           // 0-254 BEFORE the USB cap and brightness: the screen copies this
    uint8_t lit;              // lamps at full, 0-8 (CSV column ShiftLamps)
    bool flashing;
};
struct LampFaults {           // writer: real-time interrupt, 1 Hz. Reported, never acted on
    int64_t t_us;             // 0 = not read yet
    uint16_t open_mask, short_mask;  // bit n = OUTn, 0-7 lamps, 8-10 backlight
    bool overtemp;
};

struct Wheel {
    float mph;                // 0 when stopped
    int64_t edge_us;          // last accepted magnet, 0 = never
    uint32_t edges;
    bool alive;               // false = judged dead or quiet: do not use mph
};
enum class SpeedSource : uint8_t { None, Front, Fused, Rear, Gps };
struct SpeedState {           // writer: RT task, 1 kHz
    int64_t t_us;
    int64_t input_us;         // time of the edge or fix behind the newest change (latency probe)
    Wheel front, rear;
    float fused_mph, fused_sigma_mph;
    bool fused_valid;
    float shown_mph;          // what the rider sees; valid when shown_source != None
    SpeedSource shown_source;
    float front_slip_pct, rear_slip_pct;  // + = wheel faster than the road; 0 when unknown
    uint64_t distance_mm;     // road distance since boot, monotonic: totals add its increments
};

struct GearState {            // writer: RT task
    int8_t gear;              // 1-5, 0 = neutral, -1 = unknown (shown as --)
    bool neutral;             // the switch
};

struct AttitudeState {        // writer: RT task, every IMU sample (~1.9 kHz)
    int64_t sample_us;        // P4 time of the data-ready edge
    bool valid;
    float lean_deg, pitch_deg, yaw_dps;
    float fwd_g, lat_g, vert_g;
    bool airborne;
    uint32_t airtime_ms;      // running while airborne, then the last jump
    float landing_g;
    // Session peaks
    float max_lean_left_deg, max_lean_right_deg, max_fwd_g, max_brake_g, max_lat_g;
    uint32_t best_airtime_ms;
};

struct GpsState {             // writer: GPS task, once per completed epoch and on loss
    int64_t rx_us;            // P4 time when the last byte of the sentence arrived
    int64_t fix_us;           // P4 time at which this position was true (mapped from UTC), 0 = unknown
    bool fix;                 // readers must also test gps_fresh()
    double lat_deg, lon_deg;
    float speed_mph, course_deg, alt_ft, hdop;
    uint8_t sats;
    int64_t utc_ms;           // Unix time of the epoch, 0 = unknown
    uint32_t sentences, bad_checksums, baud;
    uint8_t rate_hz;
};
inline constexpr int64_t GPS_MAX_AGE_US = 2'500'000;
inline bool gps_fresh(const GpsState& g, int64_t now) { return g.fix && now - g.rx_us <= GPS_MAX_AGE_US; }

struct ClockState {           // writer: GPS task
    int64_t utc_offset_us;    // utc_us = now_us() + utc_offset_us
    bool valid;               // stays true through a GPS loss: the P4 crystal carries on
};

enum class SupplyKind : uint8_t { Unknown, Usb, Bike };
enum class BatteryVerdict : uint8_t { Unknown, Good, Weak, Bad, NotCharging, Overcharging };
struct PowerState {           // writer: power task, 10 Hz
    SupplyKind kind;
    float volts;              // battery side: diode trim already added
    float rest_v, crank_min_v, charge_v;  // 0 = not seen this session
    BatteryVerdict verdict;
};

struct Totals {               // writer: storage task, 2 Hz and after commands
    bool valid;               // false = NVS read failed: show --, never write back
    uint64_t odo_mm, trip_a_mm, trip_b_mm;
    uint32_t engine_s;
    float top_mph;            // since the last trip A reset
};

struct LogState {             // writer: storage task
    bool card_in, mounted, recording;
    uint32_t session, rows, dropped_rows, tune_dropped, card_errors;
    uint64_t free_mb;
};

struct SystemState {          // writer: storage task, 1 Hz
    float chip_c, imu_c;
    uint32_t free_internal, min_free_internal, free_psram;
    uint8_t reset_reason;     // esp_reset_reason_t of this boot
    uint8_t core_load_pct[2];
};

struct BusErrors {            // writer: RT task, 1 Hz
    uint32_t lamp_i2c, pod_i2c, pod_resets, imu_spi, imu_missed;
};

// Tuning log record, 20 bytes. v[] by type:
//   Imu: ax ay az gx gy gz temp (chip axes, raw counts)   Tach: interval_us lo/hi, accepted
//   WheelF/WheelR: interval_us lo/hi, accepted            Speed: front rear fused gps, mph x100
//   Event: EventId, argument
enum class TuneType : uint8_t { Imu, Tach, WheelF, WheelR, Speed, Event };
struct TuneRecord {
    uint32_t t_us;            // low half of now_us(); wraps every 71 min, the host tool unwraps
    TuneType type;
    uint8_t reserved;
    int16_t v[7];
};
static_assert(sizeof(TuneRecord) == 20);
// v[0] of an Event record; v[1] is the argument
enum class EventId : int16_t {
    Takeoff = 1, Landing /* airtime ms */, Gear /* gear */, LampErrors, PodErrors, ImuErrors /* new count */
};

enum class Button : uint8_t { A, B, C, D, E };
enum class ButtonAction : uint8_t { Press, Repeat, Long, Release };
struct ButtonEvent {
    int64_t t_us;             // earliest sample that saw the change
    Button button;
    ButtonAction action;      // after a Long, the Release still comes: the screen must ignore it for E
};

}  // namespace dash
