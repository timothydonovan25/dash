// Lean, pitch, g values and jumps from IMU samples.
//
// State: the direction "up" seen from the bike (unit vector), turned by the gyro on every sample. The
// accelerometer corrects it slowly, after the acceleration that speed explains is taken off: speed change
// forward and speed x turn rate sideways. That is why lean stays right in a corner, where the raw
// accelerometer reads no lean at all.
// Axes as in types.h: x forward, y left, z up. Rates are right-handed around them.
#pragma once
#include <cstdint>
#include "dash/types.h"

namespace dash {
struct Vec3 { float x, y, z; };
struct ImuRaw { int16_t acc[3], gyro[3]; };           // chip axes, 16 g and 2000 dps full scale

class Attitude {
public:
    void configure(int32_t lean_zero_cdeg, int32_t pitch_zero_cdeg);
    // speed_mps is only used when speed_valid
    const AttitudeState& sample(const ImuRaw& raw, int64_t t_us, float speed_mps, bool speed_valid);
    void lost(int64_t t_us);                          // IMU gone: valid = false, starts again with the next sample
    void reset_peaks();
    // Offsets that would make the present position level, averaged over the last second or so.
    // False while the bike moves or shakes.
    bool level(int32_t& lean_zero_cdeg, int32_t& pitch_zero_cdeg) const;
    const AttitudeState& state() const { return s_; }
    float accel_mps2() const { return (fast_.x - up_.x) * G; }   // forward, gravity removed
    static constexpr float G = 9.80665f;
private:
    Vec3 to_bike(Vec3 v) const;                       // takes the mounting offset off
    void jump(int64_t t, float force_g);
    float cl_ = 1, sl_ = 0, cp_ = 1, sp_ = 0;         // mounting offset
    int32_t lean_zero_ = 0, pitch_zero_ = 0;
    int64_t last_ = 0;
    int warm_ = 0;                                    // samples since the start
    Vec3 up_{0, 0, 1}, bias_{0, 0, 0};                // bias in rad/s
    Vec3 late_{0, 0, 1};                              // up_ with the delay of the gravity measurement
    Vec3 fast_{0, 0, 1}, slow_{0, 0, 1};              // specific force in g, 15 ms and 200 ms filters
    Vec3 mount_{0, 0, 1};                             // slow_ before the mounting offset
    float gyro_dev_ = 1;                              // how much the rates move, rad/s
    float still_s_ = 0;
    float turn_ = 0, tip_ = 0;                        // filtered yaw and pitch rates, rad/s
    float v_ = 0, dv_ = 0;                            // speed behind the filter; its change, m/s^2
    bool v_ok_ = false;
    int64_t light_since_ = 0, landed_ = 0;
    AttitudeState s_{};
};
}  // namespace dash
