// Latest-value mailbox. ONE writer context, any number of readers, any core, interrupts included.
// The writer never waits. A reader never waits for a writer that it has pre-empted, because the
// writer fills a slot nobody is told about until it is complete. A reader retries only if the
// writer published three more times during the copy.
#pragma once
#include <atomic>
#include <cstdint>
#include <type_traits>

namespace dash {
template <class T>
class Topic {
    static_assert(std::is_trivially_copyable_v<T>);
public:
    inline __attribute__((always_inline)) void publish(const T& v) {
        const uint32_t s = seq_.load(std::memory_order_relaxed) + 1;
        slot_[s & 3] = v;
        seq_.store(s, std::memory_order_release);
    }
    // Returns the sequence number: 0 = never published (out is then T{}).
    inline __attribute__((always_inline)) uint32_t read(T& out) const {
        for (;;) {
            const uint32_t s = seq_.load(std::memory_order_acquire);
            out = slot_[s & 3];
            std::atomic_thread_fence(std::memory_order_acquire);
            if (seq_.load(std::memory_order_relaxed) - s < 3) return s;
        }
    }
    T get() const { T v; read(v); return v; }
    uint32_t seq() const { return seq_.load(std::memory_order_acquire); }
private:
    std::atomic<uint32_t> seq_{0};
    T slot_[4]{};
};
}  // namespace dash
