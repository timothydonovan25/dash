#include "dash/health.h"
#include <atomic>

namespace dash {
static std::atomic<uint32_t> s_health[int(Dev::Count)];  // state | reason << 8 | faults << 16

void health_set(Dev d, DevState s, Reason r) {
    auto& w = s_health[int(d)];
    uint32_t old = w.load(std::memory_order_relaxed), neu;
    do {
        uint32_t faults = old >> 16;
        if (s == DevState::Fault && DevState(old & 0xff) != DevState::Fault && faults < 0xffff) faults++;
        neu = uint32_t(s) | uint32_t(r) << 8 | faults << 16;
        if (neu == old) return;
    } while (!w.compare_exchange_weak(old, neu, std::memory_order_relaxed));
}
Health health_get(Dev d) {
    const uint32_t w = s_health[int(d)].load(std::memory_order_relaxed);
    return {DevState(w & 0xff), Reason(w >> 8 & 0xff), uint16_t(w >> 16)};
}
const char* dev_name(Dev d) {
    static const char* const N[] = {"LAMPS", "IMU", "FRONT WHEEL", "REAR WHEEL", "BUTTONS",
                                    "GPS", "CARD", "SUPPLY", "TOTALS", "TACH"};
    static_assert(sizeof N / sizeof *N == int(Dev::Count));
    return N[int(d)];
}
const char* reason_text(Reason r) {
    static const char* const N[] = {"", "no reply", "wrong chip", "bus error", "timeout", "quiet", "stuck",
                                    "chip reset", "bad data", "full", "read failed", "write failed"};
    static_assert(sizeof N / sizeof *N == int(Reason::Count));
    return N[int(r)];
}
}  // namespace dash
