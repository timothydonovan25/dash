// The strip at the bottom: short messages, one after the other, and the trick that is going on. Alerts go first.
#pragma once
#include "dash/ride.h"

namespace dash {
class Popups {
public:
    static constexpr int64_t SHOW_US = 3'500'000;
    static constexpr int64_t STALE_US = 10'000'000;     // a message that had to wait longer says nothing useful
    // Empties g_popups. blocked = something more important has the strip: no new message starts.
    void update(int64_t now_us, bool enabled, bool blocked);
    const Popup* current() const { return shown_until_us_ ? &shown_ : nullptr; }
private:
    Popup shown_{}, next_{};
    int64_t shown_until_us_ = 0;                        // 0 = none
    bool waiting_ = false;                              // next_ holds a message
};
}  // namespace dash
