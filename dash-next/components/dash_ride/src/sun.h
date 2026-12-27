// Night dimming by the height of the sun.
#pragma once
#include "common.h"

namespace dash {
// Degrees above the horizon, without refraction. Good to about 0.1 degree, this century.
float sun_height_deg(double lat_deg, double lon_deg, int64_t utc_s);

class Night {
public:
    void step(const RideInput& in);               // writes g_dim_pct
private:
    bool placed_ = false;                         // the last good fix stays good enough without GPS
    double lat_ = 0, lon_ = 0;
    float pct_ = 100;
    int64_t last_us_ = 0;
};
}  // namespace dash
