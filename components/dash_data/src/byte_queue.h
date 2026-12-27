// Byte queue between the log task (producer) and the storage task (consumer).
// Reading and freeing are separate: bytes stay until the card has them for sure (after f_sync), so a card that
// fails or is pulled out loses nothing that still fits.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>

namespace dash {
class ByteQueue {
public:
    // size is a power of two. mem may be null: then nothing fits.
    void init(uint8_t* mem, uint32_t size) { mem_ = mem; size_ = mem ? size : 0; }
    // Producer: all or nothing.
    bool push(const void* p, uint32_t n) {
        const uint32_t h = head_.load(std::memory_order_relaxed);
        if (n > size_ - (h - tail_.load(std::memory_order_acquire))) return false;
        const uint32_t at = h & (size_ - 1), first = n < size_ - at ? n : size_ - at;
        memcpy(mem_ + at, p, first);
        memcpy(mem_, static_cast<const uint8_t*>(p) + first, n - first);
        head_.store(h + n, std::memory_order_release);
        return true;
    }
    // Consumer
    uint32_t unread() const { return head_.load(std::memory_order_acquire) - read_; }
    const uint8_t* read_ptr(uint32_t& n) const {          // the unread bytes that lie in one piece
        const uint32_t at = read_ & (size_ - 1), all = unread();
        n = all < size_ - at ? all : size_ - at;
        return mem_ + at;
    }
    void advance(uint32_t n) { read_ += n; }
    void commit() { tail_.store(read_, std::memory_order_release); }     // everything read is safe
    void rewind() { read_ = tail_.load(std::memory_order_relaxed); }     // read it again
    void clear() { read_ = head_.load(std::memory_order_acquire); commit(); }
private:
    uint8_t* mem_ = nullptr;
    uint32_t size_ = 0, read_ = 0;                        // read_: consumer only
    std::atomic<uint32_t> head_{0}, tail_{0};
};
}  // namespace dash
