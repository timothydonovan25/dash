// A line on a map that grows while the display reads it. One writer context (the ride task), any reader.
// Points are at least `step` apart. When the buffer is full, every second point goes and the step doubles,
// so a ride of any length fits. The reader copies only what is new and never waits.
#pragma once
#include <atomic>
#include <cstdint>
#include "dash/geo.h"

namespace dash {
struct TracePoint { int16_t x, y; };                      // east, north of the origin, in units of unit_m

class Trace {
public:
    static constexpr uint32_t CAP = 2048;                 // 8 kB
    // What a reader's copy holds. Start with {}; if `generation` changed, older points changed too.
    struct View { double lat0, lon0; float unit_m; uint32_t count, generation; };

    // buf: CAP points (big_alloc), null = the trace stays empty. unit_m limits the range: 1 m = +-32 km.
    void init(TracePoint* buf, float unit_m, float step_m) { buf_ = buf, unit_m_ = unit_m, first_step_m_ = step_m; }
    void restart(double lat, double lon);                 // empty, with a new origin
    void add(double lat, double lon);                     // ignored if closer than the step to the last point

    // Brings `out` (CAP points) up to date. False = being rebuilt just now: the copy is empty, try again next time.
    bool copy(TracePoint* out, View& v) const;
private:
    TracePoint* buf_ = nullptr;
    float unit_m_ = 1, first_step_m_ = 5, step_m_ = 5;
    double lat0_ = 0, lon0_ = 0;
    std::atomic<uint32_t> count_{0}, generation_{0};      // generation is odd while old points change
};
}  // namespace dash
