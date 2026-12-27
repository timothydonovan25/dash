// Pod samples to button events. A press needs two samples in a row that see it (the driver reads the second one
// at once), a release needs 8 ms without contact. So a bounce can neither delay a press nor make two.
#pragma once
#include <cstdint>
#include "dash/types.h"

namespace dash {
class Buttons {
public:
    static constexpr int COUNT = 5;
    static constexpr int64_t RELEASE_US = 8'000, LONG_US = 600'000;
    static constexpr int64_t REPEAT_FIRST_US = 400'000, REPEAT_US = 100'000;
    static constexpr int64_t STUCK_US = 20'000'000;
    struct Events { ButtonEvent e[COUNT]; int n = 0; };

    // down: bit n = button n has contact. t = just before the sample was taken.
    Events sample(uint8_t down, int64_t t);
    bool wants_confirm() const { return confirm_; }   // read again now, not in 1 ms
    void lost();                                       // pod gone: forget everything, no events
    bool stuck() const { return stuck_; }

    // Port values with the chip set up as in pod.cpp. False = the chip has lost its set-up: drop it.
    static bool decode(uint8_t port_a, uint8_t port_b, uint8_t& down);
    static constexpr uint8_t IPOL_B = 0x5a;            // unused port B then reads as a signature

private:
    struct One {
        int64_t seen, high_since, next;                // first contact; first sample without; next repeat or long
        int64_t down_since;
        bool down, ignored;
    };
    One b_[COUNT]{};
    bool confirm_ = false, stuck_ = false;
};
}  // namespace dash
