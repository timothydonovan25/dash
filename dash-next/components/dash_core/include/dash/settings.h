// Every setting, once. All are int32 so that storage, CONFIG and defaults need no cases.
// Flow: CONFIG calls settings_set(). The new copy is published at once; everybody reads
// g_settings when they use it. The storage task sees the new sequence number and writes NVS
// (namespace dn_cfg, key = field name) at once if stationary, else at the next stop.
#pragma once
#include <cstdint>
#include "dash/topic.h"

namespace dash {
enum class SetGroup : uint8_t { Engine, Lamps, Speed, Gears, Attitude, Log, System, Track, Fuel, Extras };

// X(field = NVS key <= 15 chars, group, label, unit, default, min, max, step)
#define DASH_SETTINGS(X) \
    X(turns_per_spark, Engine, "Turns per spark", "", 1, 1, 2, 1) \
    X(tach_smooth_ms, Engine, "RPM smoothing", "ms", 5, 0, 50, 1) \
    X(first_lamp_rpm, Lamps, "First lamp", "rpm", 6000, 1000, 14000, 100) \
    X(lamp_span_rpm, Lamps, "Span", "rpm", 2400, 200, 8000, 100) \
    X(lamp_hyst_rpm, Lamps, "Hysteresis", "rpm", 120, 0, 500, 10) \
    X(flash_rpm, Lamps, "Flash above", "rpm", 8800, 1000, 15000, 100) \
    X(peak_hold_ms, Lamps, "Peak hold", "ms", 500, 0, 2000, 50) \
    X(lead_ms, Lamps, "Lead time", "ms", 0, 0, 300, 10) \
    X(lamp_pct, Lamps, "Lamp brightness", "%", 100, 5, 100, 5) \
    X(backlight_pct, System, "Screen brightness", "%", 100, 5, 100, 5) \
    X(front_circ_mm, Speed, "Front wheel", "mm", 2130, 1000, 3000, 5) \
    X(rear_circ_mm, Speed, "Rear wheel", "mm", 2050, 1000, 3000, 5) \
    X(front_magnets, Speed, "Front magnets", "", 6, 1, 32, 1) \
    X(rear_magnets, Speed, "Rear magnets", "", 4, 1, 32, 1) \
    X(gear1, Gears, "Gear 1", "rpm/mph", 420, 20, 900, 1) \
    X(gear2, Gears, "Gear 2", "rpm/mph", 290, 20, 900, 1) \
    X(gear3, Gears, "Gear 3", "rpm/mph", 215, 20, 900, 1) \
    X(gear4, Gears, "Gear 4", "rpm/mph", 165, 20, 900, 1) \
    X(gear5, Gears, "Gear 5", "rpm/mph", 130, 20, 900, 1) \
    X(lean_zero_cdeg, Attitude, "Lean offset", "deg/100", 0, -4500, 4500, 10) \
    X(pitch_zero_cdeg, Attitude, "Pitch offset", "deg/100", 0, -4500, 4500, 10) \
    X(log_hz, Log, "Ride log rate", "Hz", 10, 0, 50, 1) \
    X(tune_log, Log, "Tuning log", "", 0, 0, 1, 1) \
    X(utc_offset_min, System, "Clock offset", "min", 0, -720, 840, 15) \
    X(diode_mv, System, "Input diode", "mV", 350, 0, 1000, 10) \
    X(batt_low_mv, System, "Battery low", "mV", 11800, 9000, 13000, 100) \
    X(batt_high_mv, System, "Battery high", "mV", 15200, 14000, 17000, 100) \
    X(line_half_ft, Track, "Finish line half", "ft", 50, 10, 200, 5) \
    X(lap_arm_mph, Track, "Arming speed", "mph", 10, 0, 60, 1) \
    X(lap_min_s, Track, "Minimum lap", "s", 10, 2, 600, 1) \
    X(gear_auto, Gears, "Automatic", "", 1, 0, 1, 1) \
    X(tank_cgal, Fuel, "Tank", "gal/100", 160, 20, 1000, 5) \
    X(burn_idle_cgph, Fuel, "Burn at idle", "gal/h/100", 18, 1, 200, 1) \
    X(burn_full_cgph, Fuel, "Burn at full", "gal/h/100", 140, 10, 1000, 5) \
    X(service_h, Fuel, "Service every", "h", 0, 0, 500, 5) \
    X(slip_bar, Extras, "Slip bar", "", 1, 0, 1, 1) \
    X(popups, Extras, "Popups", "", 1, 0, 1, 1) \
    X(night_dim, Extras, "Night dimming", "", 0, 0, 1, 1) \
    X(night_pct, Extras, "Night brightness", "%", 30, 5, 100, 5) \
    X(start_sweep, Extras, "Start sweep", "", 0, 0, 1, 1) \
    X(splash, Extras, "Splash", "", 0, 0, 1, 1)

struct Settings {
#define X(f, g, l, u, d, lo, hi, st) int32_t f = d;
    DASH_SETTINGS(X)
#undef X
};
enum class SetId : uint8_t {
#define X(f, g, l, u, d, lo, hi, st) f,
    DASH_SETTINGS(X)
#undef X
    Count
};
struct SettingInfo {
    const char *key, *label, *unit;
    SetGroup group;
    int32_t def, min, max, step;
    int32_t Settings::*field;
};
extern const SettingInfo SETTING[int(SetId::Count)];

extern Topic<Settings> g_settings;   // holds the defaults before main starts

// Tasks only (takes a lock). Out of range is clamped; log_hz snaps to 0,1,5,10,25,50.
void settings_set(SetId id, int32_t value);
void settings_load(const Settings& s);              // storage task at boot, after validation
int32_t setting_valid(SetId id, int32_t value);     // the clamp and snap by themselves
int32_t setting_step(SetId id, int32_t value, int steps);  // the value `steps` presses away
}  // namespace dash
