// Gear from rpm over rear wheel speed. Unknown while the ratio fits no gear: clutch in, wheel stopped.
#pragma once
#include <cstdint>
#include "dash/settings.h"
#include "dash/types.h"

namespace dash {
class Gear {
public:
    const GearState& update(int64_t now_us, bool neutral_switch, int32_t rpm, const Wheel& rear, const Settings& s);
private:
    int8_t cand_ = -1;
    int64_t cand_since_ = 0, sw_since_ = 0;
    bool sw_ = false;
    GearState s_{-1, false};
};
}  // namespace dash
