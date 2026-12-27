#include "dash/trace.h"
#include <algorithm>
#include <cstring>

namespace dash {
void Trace::restart(double lat, double lon) {
    const uint32_t g = generation_.load(std::memory_order_relaxed);
    generation_.store(g + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    lat0_ = lat, lon0_ = lon;
    step_m_ = first_step_m_;
    count_.store(0, std::memory_order_relaxed);
    generation_.store(g + 2, std::memory_order_release);
}
void Trace::add(double lat, double lon) {
    if (!buf_) return;
    uint32_t n = count_.load(std::memory_order_relaxed);
    const Local p = geo_local(lat0_, lon0_, lat, lon);
    const auto grid = [this](float m) { return int16_t(std::lround(std::clamp(m / unit_m_, -32767.f, 32767.f))); };
    const TracePoint q{grid(p.x_m), grid(p.y_m)};
    if (n) {
        const TracePoint last = buf_[n - 1];
        if (std::hypot(float(q.x - last.x), float(q.y - last.y)) * unit_m_ < step_m_) return;
    }
    if (n == CAP) {
        const uint32_t g = generation_.load(std::memory_order_relaxed);
        generation_.store(g + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        n = CAP / 2;
        for (uint32_t i = 0; i < n; i++) buf_[i] = buf_[2 * i];
        step_m_ *= 2;
        count_.store(n, std::memory_order_relaxed);
        generation_.store(g + 2, std::memory_order_release);
    }
    buf_[n] = q;
    count_.store(n + 1, std::memory_order_release);
}
bool Trace::copy(TracePoint* out, View& v) const {
    const uint32_t g = generation_.load(std::memory_order_acquire);
    if (g != v.generation) v = {0, 0, unit_m_, 0, g};
    if (!(g & 1)) {
        v.lat0 = lat0_, v.lon0 = lon0_, v.unit_m = unit_m_;
        const uint32_t n = count_.load(std::memory_order_acquire);
        if (n > v.count) memcpy(out + v.count, buf_ + v.count, (n - v.count) * sizeof *out);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (generation_.load(std::memory_order_relaxed) == g) {
            v.count = n;
            return true;
        }
    }
    v.count = 0;
    v.generation = 1;                 // odd: never equal to a finished one, so the next call copies everything
    return false;
}
}  // namespace dash
