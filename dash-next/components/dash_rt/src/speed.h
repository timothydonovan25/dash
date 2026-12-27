// Road speed from both wheels, forward acceleration and GPS.
//
// State: speed v and its variance P (a Kalman filter with one state). Acceleration moves v, and each MAGNET EDGE
// and each GPS fix corrects it. The rules that make it robust:
//  1. Silence is not a measurement of 0. An edge proves motion; no edge only limits v, and only when
//     neither wheel gives edges. So a dead sensor cannot hold v at 0 while the other one turns.
//  2. When both wheels turn but disagree, physics decides which one is slipping (see suspect()).
//  3. GPS fixes that show motion after both wheels fell silent prove that both sensors are dead.
#pragma once
#include <cstdint>
#include "dash/settings.h"
#include "dash/types.h"

namespace dash {
struct Motion {              // from the attitude filter; valid = false without an IMU
    bool valid;
    float accel_mps2;        // forward, gravity removed
    float pitch_deg;
};
class Speed {
public:
    void configure(const Settings& s);
    void edge(bool rear, int64_t t_us);
    void gps(const GpsState& g);                  // once per new fix
    const SpeedState& step(int64_t now_us, const Motion& m);   // any interval, normally 1 ms
private:
    static constexpr int EDGES = 32;              // more than one turn of any sensible wheel
    struct W {
        float pitch_m = 0.3f;                     // road per magnet
        int per_turn = 1;
        int64_t t[EDGES]{};                       // newest edges
        uint32_t n = 0;                           // edges in t[] since the last standstill
        uint32_t total = 0;
        bool alive = true;
        int outliers = 0, revive = 0;
        float quiet_s = 0;                        // silent although the bike moves
        int64_t last() const { return total ? t[(total - 1) % EDGES] : 0; }
        float speed(int64_t now) const;           // m/s, averaged, limited by the time since the last edge
        float limit(int64_t now) const;           // m/s that the silence still allows
        bool silent(int64_t now, float v) const;
    };
    bool suspect(bool rear, int64_t now) const;
    void correct(float innovation, float r);
    float past_v(int64_t t) const;

    W w_[2];                                      // front, rear
    float v_ = 0, p_ = 0.25f;
    Motion m_{};
    int64_t now_ = 0;
    GpsState gps_{};
    int gps_moving_ = 0;                          // fixes in a row that show motion while both wheels are silent
    int64_t gps_moving_since_ = 0;
    static constexpr int HIST = 64;
    static constexpr int64_t HIST_US = 32'768;
    float hist_[HIST]{};                          // v every 33 ms: a fix is compared with the v of its own time
    int64_t hist_n_ = 0;
    double dist_mm_ = 0;
    bool show_front_ = true;
    int64_t agree_since_ = 0;
    int64_t lifted_ = 0;                          // last time the front was up, until it turns with the road again
    SpeedState s_{};
};
}  // namespace dash
