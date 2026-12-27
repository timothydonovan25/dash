#include "lap_rows.h"
#include <algorithm>

namespace dash {
void LapRows::add(const RowInput& r) {
    if (!mem_) one_ = r, count_ = 1;
    else if (count_ < ROWS) mem_[(first_ + count_++) % ROWS] = r;
}
int LapRows::apply(char* out) {
    const LapEvent e = event_[0];
    std::copy(event_ + 1, event_ + events_--, event_);
    lap_ = {e.kind != LapEvent::Stop, uint16_t(e.lap + (e.kind == LapEvent::Finish)), e.t_us};
    return e.kind == LapEvent::Finish ? csv_lap(out, e.lap, e.ms) : 0;
}
int LapRows::next(char* out, int64_t now, int64_t decided) {
    if (!count_) return 0;
    const RowInput& r = mem_ ? mem_[first_] : one_;
    if (mem_ && count_ < ROWS && r.t_us >= decided && now - r.t_us < HOLD_US) return 0;
    while (events_ && event_[0].t_us <= r.t_us)
        if (const int n = apply(out)) {
            was_row_ = false;
            return n;
        }
    first_ = (first_ + 1) % ROWS;
    count_--;
    was_row_ = true;
    return csv_row(out, r, lap_);
}
void LapRows::no_rows() {
    char line[CSV_ROW_MAX];
    while (!count_ && events_) apply(line);
}
}  // namespace dash
