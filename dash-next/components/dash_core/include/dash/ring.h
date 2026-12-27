// Lossless queue between exactly one producer context and one consumer context.
// push() fails when full: the caller counts the loss. Safe from interrupts.
#pragma once
#include <atomic>
#include <cstdint>

namespace dash {
template <class T, uint32_t N>
class Ring {
    static_assert((N & (N - 1)) == 0, "N must be a power of two");
public:
    inline __attribute__((always_inline)) bool push(const T& v) {
        const uint32_t h = head_.load(std::memory_order_relaxed);
        if (h - tail_.load(std::memory_order_acquire) >= N) return false;
        buf_[h & (N - 1)] = v;
        head_.store(h + 1, std::memory_order_release);
        return true;
    }
    inline __attribute__((always_inline)) bool pop(T& v) {
        const uint32_t t = tail_.load(std::memory_order_relaxed);
        if (t == head_.load(std::memory_order_acquire)) return false;
        v = buf_[t & (N - 1)];
        tail_.store(t + 1, std::memory_order_release);
        return true;
    }
private:
    std::atomic<uint32_t> head_{0}, tail_{0};
    T buf_[N];
};
}  // namespace dash
