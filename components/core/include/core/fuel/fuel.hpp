// The fuel log: fuel used this tank, measured from the ECU's injector pulse
// when the K-line adapter is heard (core/ecu), and the throttle model
// (core::trip::FuelModel) when it is not. Miles per gallon, range, a
// low-fuel state, and a record of each fill-up. Pure logic: `logic` feeds
// it every pass and is its only writer.
//
// What the injector pulse means. Table 0x15's bytes 14-15 are the injector
// pulse, big-endian, scale unknown (kline-adapter/ecu-findings.md §6: they
// read 0 at the fuel cut). Fuel delivered is taken as proportional to
// pulse x injections:
//
//   counts += inj_raw x rpm / 120 x dt_s    (one injection every two revs)
//   gallons = counts x gal_per_count
//
// `gal_per_count` folds the unknown scale, the injector's flow and the fuel
// pressure into one number, learnt from fill-ups (refuel() with the gallons
// pumped). Until one fill-up has calibrated it, the tank is counted with the
// throttle model and the ECU counts are only collected. Two assumptions,
// both untested on this bike: the raw value is linear in pulse time, and the
// injector's dead time (the part of each pulse that delivers nothing) is
// small enough to ignore or roughly constant. If fill-ups disagree with
// each other by more than a few percent at different riding styles, the
// dead time is the first suspect.
//
// Distance comes from the odometer the trip computer keeps, so a speed
// source change does not change mpg. Totals that must survive key-off are
// the Persist fields; `keeper` writes them while still, `power` at key-off.
#pragma once
#include <cstddef>
#include <cstdint>
#include "core/trip/trip.hpp"

namespace core::fuel {

// A tank's burn measured mostly by the ECU: a fill-up only calibrates
// gal_per_count when at least this share of the engine's running time this
// tank had fresh ECU data. Below it, the gallons pumped say more about the
// throttle model than about the injector.
inline constexpr float kCalMinEcuShare = 0.8f;
// A later fill-up may move gal_per_count by at most this factor either way:
// a typo in the gallons pumped must not wreck a good calibration.
inline constexpr float kCalMaxStep = 2.0f;
// The newest fill-up weighs at least 1 / (kCalMaxN + 1).
inline constexpr uint16_t kCalMaxN = 4;
// Ignored as fill-up data: fewer gallons pumped than this.
inline constexpr float kCalMinPumpedGal = 0.10f;
// The odometer moving more than this in one update is a jump (console
// `odo`), not riding.
inline constexpr double kMaxStepMi = 0.5;
// This tank's mpg is used for range once the tank has this many miles and
// gallons; before that, the last fill-up's.
inline constexpr float kTankMpgMinMi  = 10.0f;
inline constexpr float kTankMpgMinGal = 0.10f;
// Low fuel clears this far above the reserve, so it does not flicker.
inline constexpr float kLowHysteresisMi = 1.0f;

struct Config {
    float tank_gal = 1.60f;
    // Range at which the tank reads low. 0: never.
    float low_mi   = 10.0f;
};

struct Input {
    uint32_t t_ms      = 0;
    double   odo_mi    = 0.0;     // core::trip::Computer::odo_mi()
    bool     engine_on = false;   // the rpm in use is above 0
    float    tps_pct   = 0.0f;    // for the throttle model
    bool     ecu_fresh = false;   // state::Engine::ecu_online
    float    ecu_rpm   = 0.0f;
    uint16_t inj_raw   = 0;
};

// What survives key-off. Plain data for NVS.
struct Persist {
    double   used_gal       = 0.0;   // this tank, as counted
    double   tank_mi        = 0.0;   // since the last fill-up
    double   counts         = 0.0;   // ECU counts this tank
    double   gap_gal        = 0.0;   // modelled while the ECU was not heard
    double   run_s          = 0.0;   // engine running time this tank
    double   ecu_s          = 0.0;   // of it, with fresh ECU data
    double   gal_per_count  = 0.0;   // 0: not calibrated
    uint16_t cal_n          = 0;     // fill-ups that calibrated it
    float    last_mpg       = 0.0f;  // the last fill-up's, 0 none
};

// Persist as NVS stores it: seven doubles, then two floats, in the field
// order above (hal::kKeyFuelBase on). A key never written reads as the
// default, which is an empty, uncalibrated tank.
inline constexpr size_t kPersistF64 = 7;
inline constexpr size_t kPersistF32 = 2;
void pack(const Persist& p, double f64[kPersistF64], float f32[kPersistF32]);
Persist unpack(const double f64[kPersistF64], const float f32[kPersistF32]);

// One fill-up, for the log.
struct Fill {
    uint32_t t_ms           = 0;
    double   odo_mi         = 0.0;
    float    tank_mi        = 0.0f;
    float    counted_gal    = 0.0f;  // what the dash counted this tank
    float    pumped_gal     = 0.0f;  // what the rider entered, 0 unknown
    float    mpg            = 0.0f;  // tank_mi over pumped, else over counted; 0 too short
    uint8_t  ecu_pct        = 0;     // share of running time with ECU data
    double   gpc_before     = 0.0;   // gal_per_count before and after
    double   gpc_after      = 0.0;
    bool     calibrated     = false; // this fill-up moved gal_per_count
    bool     rejected       = false; // it had the data but disagreed too far
};

// What the screens and the log see.
struct State {
    float   used_gal     = 0.0f;
    float   left_gal     = 0.0f;
    float   tank_mi      = 0.0f;
    float   mpg          = 0.0f;   // this tank so far, 0 too early
    float   range_mi     = 0.0f;   // 0 when not known
    bool    range_known  = false;
    bool    low          = false;
    bool    calibrated   = false;
    bool    measuring    = false;  // counting from the ECU right now
    uint8_t ecu_pct      = 0;      // this tank's running time with ECU data
};

class Tank {
public:
    void restore(const Persist& p) { p_ = p; started_ = false; }
    const Persist& persist() const { return p_; }

    // Call every logic pass. The first call only sets the timebase.
    void update(const Input& in, const trip::FuelModel& model, const Config& cfg);

    // The tank was filled to full. `pumped_gal` is what went in, 0 if not
    // known. Returns the record and starts a new tank.
    Fill refuel(float pumped_gal, uint32_t t_ms);

    State state(const Config& cfg) const;

private:
    Persist  p_{};
    double   last_odo_ = 0.0;
    uint32_t last_ms_  = 0;
    bool     started_  = false;
    bool     measuring_ = false;
    bool     low_      = false;
};

// ECU counts in `dt_s` at this pulse and rpm.
double counts_for(uint16_t inj_raw, float rpm, double dt_s);

// logs/fuel.csv: a header, and one line per fill-up. 0 if it does not fit.
size_t fill_csv_header(char* buf, size_t n);
size_t fill_csv_line(const Fill& f, char* buf, size_t n);

}  // namespace core::fuel
