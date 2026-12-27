#include "alerts.h"

namespace dash {
// Onset: long enough that cranking, a radio burst or one bad read stays silent.
static constexpr int32_t ONSET_MS[] = {2000, 500, 5000, 1000, 1000, 1000, 2000, 5000};
static constexpr int32_t CLEAR_MS = 2000;
static_assert(sizeof ONSET_MS / sizeof *ONSET_MS == int(Alert::Count));

void Alerts::update(const bool (&fault)[int(Alert::Count)], int64_t now) {
    for (int i = 0; i < int(Alert::Count); i++) {
        State& s = state_[i];
        if (fault[i] != s.raw) s.raw = fault[i], s.since_us = now;
        if (s.raw == s.on) continue;
        if (now - s.since_us < int64_t(s.raw ? ONSET_MS[i] : CLEAR_MS) * 1000) continue;
        s.on = s.raw;
        s.dismissed = false;
    }
    choose();
}
void Alerts::choose() {
    int i = 0;
    while (i < int(Alert::Count) && !(state_[i].on && !state_[i].dismissed)) i++;
    current_ = Alert(i);
}
bool Alerts::dismiss() {
    if (current_ == Alert::Count) return false;
    state_[int(current_)].dismissed = true;
    choose();
    return true;
}
}  // namespace dash
