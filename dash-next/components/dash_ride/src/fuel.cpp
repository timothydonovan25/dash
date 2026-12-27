#include "fuel.h"
#include <algorithm>
#include <cmath>
#include "dash/geo.h"

namespace dash {
using namespace tune;

void Fuel::load() {
    store_.load();                    // never stored = a full tank
    used_ = double(store_.value) * 1e-6;
}
void Fuel::step(const RideInput& in, uint32_t stop) {
    const float dt = last_us_ ? std::min(float(in.now_us - last_us_) * 1e-6f, 1.f) : 0;
    last_us_ = in.now_us;
    // The accelerometer feels speed change and slope together: both cost power
    push_g_ += ((in.attitude.valid ? in.attitude.fwd_g : 0) - push_g_) * dt / (FUEL_PUSH_S + dt);
    float burn = 0;
    if (in.tach.rpm > 0) {
        const float v = in.speed.fused_valid ? in.speed.fused_mph * MPS_PER_MPH : 0;
        const float watts = (FUEL_MASS_KG * 9.81f * push_g_ + FUEL_ROLL_N + FUEL_DRAG * v * v) * v;
        const float turning = std::clamp((float(in.tach.rpm) - FUEL_IDLE_RPM) / (FUEL_TOP_RPM - FUEL_IDLE_RPM), 0.f, 1.f);
        const float load = FUEL_RPM_SHARE * turning + (1 - FUEL_RPM_SHARE) * std::clamp(watts / FUEL_FULL_W, 0.f, 1.f);
        const float idle = float(in.set.burn_idle_cgph) * 0.01f, full = std::max(idle, float(in.set.burn_full_cgph) * 0.01f);
        burn = idle + (full - idle) * load;
    }
    const double gal = double(burn) * dt / 3600;
    used_ += gal;
    session_ += gal;

    bool changed = false;
    if (in.has(RideCommand::FilledUp)) {
        used_ = 0;
        store_.put(0);
        popup(in, store_.save() ? PopupKind::TankFilled : PopupKind::SaveFailed);
        changed = true;
    }
    if (stop && stop != stop_) store_.put(uint64_t(std::llround(used_ * 1e6)));   // once per stop, not while idling
    stop_ = stop;
    store_.save_at_stop(stop);

    if (!changed && in.now_us - published_ < 1'000'000) return;
    published_ = in.now_us;
    const float tank = float(in.set.tank_cgal) * 0.01f;
    const double miles = double(in.speed.distance_mm) / 1'609'344;
    s_.valid = store_.readable;
    s_.used_gal = float(used_);
    s_.left_gal = std::max(0.f, tank - float(used_));
    s_.burn_gph = burn;
    s_.range_mi = miles >= FUEL_RANGE_MIN_MI && session_ > 0 ? float(s_.left_gal * miles / session_) : 0;
    g_fuel.publish(s_);
}
}  // namespace dash
