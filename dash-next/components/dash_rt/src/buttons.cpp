#include "buttons.h"

namespace dash {
bool Buttons::decode(uint8_t a, uint8_t b, uint8_t& down) {
    // Bit 7 is left out: on newer chips GPB7 is an output only
    if ((b & 0x7f) != (uint8_t(~IPOL_B) & 0x7f)) return false;
    static constexpr uint8_t BIT[COUNT] = {3, 5, 7, 4, 6};   // A B C D E
    down = 0;
    for (int i = 0; i < COUNT; i++)
        if (!(a >> BIT[i] & 1)) down |= uint8_t(1 << i);
    return true;
}
void Buttons::lost() { *this = Buttons(); }

Buttons::Events Buttons::sample(uint8_t mask, int64_t t) {
    Events out;
    auto emit = [&](int i, ButtonAction a, int64_t when) { out.e[out.n++] = {when, Button(i), a}; };
    confirm_ = stuck_ = false;
    for (int i = 0; i < COUNT; i++) {
        One& b = b_[i];
        const bool contact = mask >> i & 1;
        const bool repeats = Button(i) == Button::C || Button(i) == Button::D;
        if (!b.down) {
            if (!contact) { b.seen = 0; continue; }
            if (!b.seen) { b.seen = t; confirm_ = true; continue; }
            b.down = true;
            b.ignored = false;
            b.down_since = b.seen;
            b.high_since = 0;
            b.next = b.seen + (repeats ? REPEAT_FIRST_US : LONG_US);
            emit(i, ButtonAction::Press, b.seen);
            continue;
        }
        if (contact) {
            b.high_since = 0;
        } else {
            if (!b.high_since) b.high_since = t;
            if (t - b.high_since >= RELEASE_US) {
                if (!b.ignored) emit(i, ButtonAction::Release, b.high_since);
                b.down = false;
                b.seen = 0;
                continue;
            }
        }
        if (b.ignored) { stuck_ = true; continue; }
        if (t - b.down_since >= STUCK_US) {                  // water or a broken switch: stop the repeats
            b.ignored = true;
            emit(i, ButtonAction::Release, t);
        } else if (contact && t >= b.next) {
            emit(i, repeats ? ButtonAction::Repeat : ButtonAction::Long, t);
            b.next = repeats ? t + REPEAT_US : INT64_MAX;
        }
    }
    return out;
}
}  // namespace dash
