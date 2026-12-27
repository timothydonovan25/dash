#include "popups.h"

namespace dash {
void Popups::update(int64_t now, bool enabled, bool blocked) {
    if (!enabled) {
        while (g_popups.pop(next_)) {}
        waiting_ = false, shown_until_us_ = 0;
        return;
    }
    if (now >= shown_until_us_) shown_until_us_ = 0;
    while (waiting_ || (waiting_ = g_popups.pop(next_))) {
        if (now - next_.t_us < STALE_US) {
            if (blocked || shown_until_us_) return;
            shown_ = next_, shown_until_us_ = now + SHOW_US;
        }
        waiting_ = false;
    }
}
}  // namespace dash
