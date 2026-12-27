// Ride log rows wait here until it is certain in which lap they are: a crossing is known only at the next GPS fix.
// Then they become text, with the lap lines between the right two rows. Log task only.
#pragma once
#include <cstdint>
#include "csv.h"
#include "dash/ride.h"

namespace dash {
class LapRows {
public:
    static constexpr uint32_t ROWS = 160;                 // 2.5 s at 50 Hz, and some
    static constexpr int64_t HOLD_US = 2'500'000;         // never longer: what is held is lost at a power cut

    void init(RowInput* mem) { mem_ = mem; }              // ROWS of them; null = one row fits, none is held
    // Next text that is ready, 0 = none now. Call it until it returns 0, always before add(), so that add() has room.
    // decided_us: g_lap_decided_us, read before the events were taken.
    int next(char* out, int64_t now_us, int64_t decided_us);   // out holds CSV_ROW_MAX
    bool next_is_row() const { return was_row_; }         // the text of the last next() was a row, not a lap line
    void add(const RowInput& r);
    bool wants_event() const { return events_ < EVENTS; }
    void event(const LapEvent& e) { event_[events_++] = e; }
    void no_rows();                                       // the log is off: keep the lap up to date, without lines
private:
    static constexpr uint32_t EVENTS = 16;
    int apply(char* out);                                 // the first event; the length of its line
    RowInput* mem_ = nullptr;
    RowInput one_{};
    uint32_t first_ = 0, count_ = 0, events_ = 0;
    LapEvent event_[EVENTS]{};
    RowLap lap_{};
    bool was_row_ = false;
};
}  // namespace dash
