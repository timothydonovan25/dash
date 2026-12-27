#include "dash/latency.h"

namespace dash {
const ProbeInfo PROBE[int(Probe::Count)] = {
#define X(id, name, target) {name, target},
    DASH_PROBES(X)
#undef X
};
LatencyHist g_latency[int(Probe::Count)];

LatencyHist::Summary LatencyHist::summary() const {
    uint32_t n[BUCKETS];
    uint64_t total = 0;
    for (int i = 0; i < BUCKETS; i++) total += n[i] = n_[i].load(std::memory_order_relaxed);
    const uint32_t max = max_.load(std::memory_order_relaxed);
    auto pct = [&](uint32_t p) -> uint32_t {
        const uint64_t rank = (total * p + 99) / 100;    // 1-based, rounded up
        uint64_t seen = 0;
        for (int i = 0; i < BUCKETS; i++) {
            seen += n[i];
            if (rank && seen >= rank) {
                const uint32_t u = i == BUCKETS - 1 ? max : upper_us(i);
                return u < max ? u : max;
            }
        }
        return 0;
    };
    return {uint32_t(total), pct(50), pct(99), max};
}
void LatencyHist::reset() {
    for (auto& b : n_) b.store(0, std::memory_order_relaxed);
    max_.store(0, std::memory_order_relaxed);
}
}  // namespace dash
