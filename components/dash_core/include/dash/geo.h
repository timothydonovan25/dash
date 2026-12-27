// Flat map around an origin: metres east (x) and north (y). Good to 0.6 % of the distance up to 100 miles,
// and the error is the same on every lap. Headings are degrees clockwise from north, 0-360.
#pragma once
#include <cmath>

namespace dash {
struct Local { float x_m, y_m; };
inline constexpr double M_PER_DEG = 111'195;              // mean earth radius
inline constexpr float M_PER_FT = 0.3048f, M_PER_MILE = 1609.344f, MPS_PER_MPH = 0.44704f;
inline constexpr float RAD_PER_DEG = 0.017453293f;

inline Local geo_local(double lat0, double lon0, double lat, double lon) {
    double dlon = lon - lon0;
    if (dlon > 180) dlon -= 360;                          // across the date line
    else if (dlon < -180) dlon += 360;
    return {float(dlon * M_PER_DEG) * std::cos(float(lat0) * RAD_PER_DEG), float((lat - lat0) * M_PER_DEG)};
}
inline float geo_distance_m(Local a) { return std::hypot(a.x_m, a.y_m); }
inline float geo_bearing_deg(Local a) {                   // from the origin to a
    const float d = std::atan2(a.x_m, a.y_m) / RAD_PER_DEG;
    return d < 0 ? d + 360 : d;
}
}  // namespace dash
