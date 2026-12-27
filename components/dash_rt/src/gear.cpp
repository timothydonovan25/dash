#include "gear.h"

namespace dash {
const GearState& Gear::update(int64_t now, bool sw, int32_t rpm, const Wheel& rear, const Settings& s) {
    if (sw != sw_) { sw_ = sw; sw_since_ = now; }
    if (now - sw_since_ >= 20'000) s_.neutral = sw_;

    int8_t g = -1;
    if (rear.alive && rear.mph > 2 && rpm > 500) {
        const float ratio = float(rpm) / rear.mph;
        const int32_t table[5] = {s.gear1, s.gear2, s.gear3, s.gear4, s.gear5};
        float best = 1.10f;                       // the closest pair of gears is 27 % apart
        for (int i = 0; i < 5; i++) {
            const float q = ratio > float(table[i]) ? ratio / float(table[i]) : float(table[i]) / ratio;
            if (q < best) { best = q; g = int8_t(i + 1); }
        }
    }
    if (g != cand_) { cand_ = g; cand_since_ = now; }
    // A gear must fit for 0.15 s, because a slipping clutch passes through others. Lose it more slowly.
    if (g != s_.gear && now - cand_since_ >= (g > 0 ? 150'000 : 300'000)) s_.gear = g;
    if (s_.neutral) s_.gear = 0;
    else if (s_.gear == 0) s_.gear = -1;
    return s_;
}
}  // namespace dash
