#include "core/fuel/fuel.hpp"
#include <cmath>
#include <cstdio>

namespace core::fuel {

namespace {

float clamp_pct(double share) {
    if (!(share > 0.0)) return 0.0f;
    if (share > 1.0) share = 1.0;
    return static_cast<float>(share * 100.0);
}

// Range from what is left and the best mpg known: this tank's once it has
// enough miles behind it, else the last fill-up's.
void range_of(const Persist& p, const Config& cfg, float& left_gal, float& mpg_tank,
              float& range_mi, bool& known) {
    left_gal = static_cast<float>(cfg.tank_gal - p.used_gal);
    if (left_gal < 0.0f) left_gal = 0.0f;
    mpg_tank = 0.0f;
    if (p.tank_mi >= 1.0 && p.used_gal >= 0.05) {
        mpg_tank = static_cast<float>(p.tank_mi / p.used_gal);
    }
    float mpg = 0.0f;
    if (p.tank_mi >= kTankMpgMinMi && p.used_gal >= kTankMpgMinGal) mpg = mpg_tank;
    else if (p.last_mpg > 0.0f) mpg = p.last_mpg;
    known = mpg > 0.0f;
    range_mi = known ? left_gal * mpg : 0.0f;
}

}  // namespace

void pack(const Persist& p, double f64[kPersistF64], float f32[kPersistF32]) {
    f64[0] = p.used_gal;  f64[1] = p.tank_mi;  f64[2] = p.counts;
    f64[3] = p.gap_gal;   f64[4] = p.run_s;    f64[5] = p.ecu_s;
    f64[6] = p.gal_per_count;
    f32[0] = static_cast<float>(p.cal_n);
    f32[1] = p.last_mpg;
}

Persist unpack(const double f64[kPersistF64], const float f32[kPersistF32]) {
    // Anything negative or not a number is a corrupt key: that field
    // starts again from empty rather than poisoning the tank.
    const auto pos = [](double v) { return v >= 0.0 && v < 1e12 ? v : 0.0; };
    Persist p;
    p.used_gal = pos(f64[0]);  p.tank_mi = pos(f64[1]);  p.counts = pos(f64[2]);
    p.gap_gal = pos(f64[3]);   p.run_s = pos(f64[4]);    p.ecu_s = pos(f64[5]);
    p.gal_per_count = pos(f64[6]);
    const float n = f32[0];
    p.cal_n = (n >= 0.0f && n < 65535.0f) ? static_cast<uint16_t>(n) : 0;
    p.last_mpg = (f32[1] >= 0.0f && f32[1] < 1000.0f) ? f32[1] : 0.0f;
    if (p.ecu_s > p.run_s) p.ecu_s = p.run_s;
    return p;
}

double counts_for(uint16_t inj_raw, float rpm, double dt_s) {
    if (inj_raw == 0 || !(rpm > 0.0f) || !(dt_s > 0.0)) return 0.0;
    return static_cast<double>(inj_raw) * (static_cast<double>(rpm) / 120.0) * dt_s;
}

void Tank::update(const Input& in, const trip::FuelModel& model, const Config& cfg) {
    if (!started_) {
        started_ = true;
        last_ms_ = in.t_ms;
        last_odo_ = in.odo_mi;
        return;
    }
    const uint32_t dt_ms = in.t_ms - last_ms_;
    last_ms_ = in.t_ms;
    // A pass missed by more than a second costs fuel rather than inventing
    // it, as the trip computer does for distance.
    const double dt_s = dt_ms > 1000 ? 0.0 : dt_ms / 1000.0;

    const double step = in.odo_mi - last_odo_;
    last_odo_ = in.odo_mi;
    if (step > 0.0 && step <= kMaxStepMi) p_.tank_mi += step;

    measuring_ = false;
    if (in.engine_on && dt_s > 0.0) {
        p_.run_s += dt_s;
        const bool ecu = in.ecu_fresh && in.ecu_rpm > 0.0f;
        const double model_gal = static_cast<double>(model.gph_at(in.tps_pct)) * (dt_s / 3600.0);
        if (ecu) {
            p_.ecu_s += dt_s;
            const double c = counts_for(in.inj_raw, in.ecu_rpm, dt_s);
            p_.counts += c;
            if (p_.gal_per_count > 0.0) {
                p_.used_gal += c * p_.gal_per_count;
                measuring_ = true;
            } else {
                p_.used_gal += model_gal;
            }
        } else {
            p_.gap_gal += model_gal;
            p_.used_gal += model_gal;
        }
    }

    // Low fuel: only from a calibrated count, and only with a range.
    float left = 0.0f, mpg = 0.0f, range = 0.0f;
    bool known = false;
    range_of(p_, cfg, left, mpg, range, known);
    if (!(p_.gal_per_count > 0.0) || !known || !(cfg.low_mi > 0.0f)) {
        low_ = false;
    } else if (!low_ && range < cfg.low_mi) {
        low_ = true;
    } else if (low_ && range > cfg.low_mi + kLowHysteresisMi) {
        low_ = false;
    }
}

Fill Tank::refuel(float pumped_gal, uint32_t t_ms) {
    Fill f;
    f.t_ms = t_ms;
    f.odo_mi = last_odo_;
    f.tank_mi = static_cast<float>(p_.tank_mi);
    f.counted_gal = static_cast<float>(p_.used_gal);
    f.pumped_gal = pumped_gal > 0.0f ? pumped_gal : 0.0f;
    const double share = p_.run_s > 0.0 ? p_.ecu_s / p_.run_s : 0.0;
    f.ecu_pct = static_cast<uint8_t>(std::lround(clamp_pct(share)));
    f.gpc_before = p_.gal_per_count;

    const double gal = f.pumped_gal >= kCalMinPumpedGal ? f.pumped_gal : p_.used_gal;
    if (p_.tank_mi >= 1.0 && gal >= 0.05) f.mpg = static_cast<float>(p_.tank_mi / gal);

    // Calibrate: the gallons pumped, less what was modelled in the ECU's
    // gaps, over the counts.
    if (f.pumped_gal >= kCalMinPumpedGal && p_.counts > 0.0 && share >= kCalMinEcuShare) {
        const double ecu_gal = static_cast<double>(f.pumped_gal) - p_.gap_gal;
        const double k = ecu_gal / p_.counts;
        if (k > 0.0) {
            if (p_.gal_per_count > 0.0) {
                const double ratio = k / p_.gal_per_count;
                if (ratio <= kCalMaxStep && ratio >= 1.0 / kCalMaxStep) {
                    const double n = p_.cal_n < kCalMaxN ? p_.cal_n : kCalMaxN;
                    p_.gal_per_count = (p_.gal_per_count * n + k) / (n + 1.0);
                    if (p_.cal_n < 0xFFFF) ++p_.cal_n;
                    f.calibrated = true;
                } else {
                    f.rejected = true;
                }
            } else {
                p_.gal_per_count = k;
                p_.cal_n = 1;
                f.calibrated = true;
            }
        }
    }
    f.gpc_after = p_.gal_per_count;

    if (f.mpg > 0.0f && f.tank_mi >= kTankMpgMinMi) p_.last_mpg = f.mpg;
    p_.used_gal = 0.0;
    p_.tank_mi = 0.0;
    p_.counts = 0.0;
    p_.gap_gal = 0.0;
    p_.run_s = 0.0;
    p_.ecu_s = 0.0;
    low_ = false;
    return f;
}

State Tank::state(const Config& cfg) const {
    State s;
    s.used_gal = static_cast<float>(p_.used_gal);
    s.tank_mi = static_cast<float>(p_.tank_mi);
    range_of(p_, cfg, s.left_gal, s.mpg, s.range_mi, s.range_known);
    s.low = low_;
    s.calibrated = p_.gal_per_count > 0.0;
    s.measuring = measuring_;
    const double share = p_.run_s > 0.0 ? p_.ecu_s / p_.run_s : 0.0;
    s.ecu_pct = static_cast<uint8_t>(std::lround(clamp_pct(share)));
    return s;
}

size_t fill_csv_header(char* buf, size_t n) {
    const int w = std::snprintf(buf, n,
        "Time,OdoMi,TankMi,CountedGal,PumpedGal,MPG,EcuPct,GalPerCount,Calibrated\n");
    return (w < 0 || static_cast<size_t>(w) >= n) ? 0 : static_cast<size_t>(w);
}

size_t fill_csv_line(const Fill& f, char* buf, size_t n) {
    const int w = std::snprintf(buf, n, "%lu,%.1f,%.1f,%.3f,%.3f,%.1f,%u,%.6e,%d\n",
                                static_cast<unsigned long>(f.t_ms), f.odo_mi,
                                static_cast<double>(f.tank_mi),
                                static_cast<double>(f.counted_gal),
                                static_cast<double>(f.pumped_gal),
                                static_cast<double>(f.mpg),
                                static_cast<unsigned>(f.ecu_pct), f.gpc_after,
                                f.calibrated ? 1 : 0);
    return (w < 0 || static_cast<size_t>(w) >= n) ? 0 : static_cast<size_t>(w);
}

}  // namespace core::fuel
