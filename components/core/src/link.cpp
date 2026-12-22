#include "core/ble/link.hpp"
#include <cstdio>
#include <cstring>

namespace core::ble {

// --- Outbox ---------------------------------------------------------------

int Outbox::best() const {
    int b = -1;
    for (size_t i = 0; i < n_; ++i) {
        if (b < 0 || items_[i].prio < items_[b].prio ||
            (items_[i].prio == items_[b].prio && items_[i].seq < items_[b].seq)) {
            b = static_cast<int>(i);
        }
    }
    return b;
}

bool Outbox::push(Prio p, const char* line, size_t n) {
    if (!line || n == 0 || n >= kLineMax) return false;
    // Merge: the newest State or Bulk line of a tag replaces a queued one.
    if (p != Prio::Urgent) {
        for (size_t i = 0; i < n_; ++i) {
            Item& it = items_[i];
            if (it.prio == p && it.line[0] == line[0]) {
                std::memcpy(it.line, line, n);
                it.line[n] = '\0';
                it.len = static_cast<uint8_t>(n);
                it.seq = ++seq_;
                return true;
            }
        }
    }
    if (n_ == kCap) {
        // Room: the oldest of the lowest priority queued, if not above this.
        int v = -1;
        for (size_t i = 0; i < n_; ++i) {
            if (v < 0 || items_[i].prio > items_[v].prio ||
                (items_[i].prio == items_[v].prio && items_[i].seq < items_[v].seq)) {
                v = static_cast<int>(i);
            }
        }
        if (items_[v].prio < p) { ++dropped_; return false; }
        items_[v] = items_[n_ - 1];
        --n_;
        ++dropped_;
    }
    Item& it = items_[n_++];
    it.prio = p;
    std::memcpy(it.line, line, n);
    it.line[n] = '\0';
    it.len = static_cast<uint8_t>(n);
    it.seq = ++seq_;
    return true;
}

const char* Outbox::front(size_t& n) const {
    const int b = best();
    if (b < 0) { n = 0; return nullptr; }
    n = items_[b].len;
    return items_[b].line;
}

void Outbox::pop() {
    const int b = best();
    if (b < 0) return;
    items_[b] = items_[n_ - 1];
    --n_;
}

void Outbox::clear() { n_ = 0; }

size_t version_line(char* out, size_t cap, uint8_t version) {
    const int w = std::snprintf(out, cap, "V %u", static_cast<unsigned>(version));
    return (w > 0 && static_cast<size_t>(w) < cap) ? static_cast<size_t>(w) : 0;
}

// --- CoverAsk -------------------------------------------------------------

size_t cover_line(uint32_t key, char* out, size_t cap) {
    const int w = std::snprintf(out, cap, "A %08lx", static_cast<unsigned long>(key));
    return (w > 0 && static_cast<size_t>(w) < cap) ? static_cast<size_t>(w) : 0;
}

void CoverAsk::reset() {
    started_ = false;
    album_ = 0;
    asked_ = 0;
    said_ = false;
    tries_ = 0;
}

bool CoverAsk::waiting(uint32_t now_ms) const {
    if (!started_ || album_ == 0 || album_ == held_) return false;
    if (asked_ != album_) return true;   // settling: the ask is still to go
    return tries_ < kCoverTries || now_ms - asked_ms_ < kCoverRetryMs;
}

bool CoverAsk::update(uint32_t album_key, uint32_t held_key, uint32_t now_ms,
                      char* out, size_t cap, size_t& n) {
    n = 0;
    held_ = held_key;
    if (!started_ || album_key != album_) {
        const bool first = !started_;
        started_ = true;
        album_ = album_key;
        since_ms_ = now_ms;
        tries_ = 0;
        // Cancel whatever the phone is sending, at once. Not on the first
        // pass of a link: nothing has been asked yet.
        if (!first && said_ && asked_ != 0) {
            asked_ = 0;
            n = cover_line(0, out, cap);
            return n != 0;
        }
        return false;
    }
    // The album has stayed. Held, or none: nothing to ask; a pending ask
    // is withdrawn.
    if (album_ == 0 || album_ == held_key) {
        // What was asked for has come: the phone knows it is done, so
        // nothing is said. Asked for something else: withdraw it.
        if (asked_ != 0 && asked_ == held_key) {
            asked_ = 0;
        } else if (said_ && asked_ != 0) {
            asked_ = 0;
            n = cover_line(0, out, cap);
            return n != 0;
        }
        return false;
    }
    if (now_ms - since_ms_ < kCoverSettleMs) return false;
    if (asked_ == album_) {
        if (tries_ >= kCoverTries || now_ms - asked_ms_ < kCoverRetryMs) return false;
    }
    if (asked_ != album_) tries_ = 0;
    asked_ = album_;
    asked_ms_ = now_ms;
    ++tries_;
    said_ = true;
    n = cover_line(album_, out, cap);
    return n != 0;
}

// --- watch search -----------------------------------------------------------

uint32_t watch_scan_gap_ms(uint32_t empty) {
    static constexpr uint32_t kGaps[] = {0, 0, 2000, 5000, 10000, 20000, 30000, 60000};
    constexpr uint32_t kN = sizeof kGaps / sizeof kGaps[0];
    return kGaps[empty < kN ? empty : kN - 1];
}

}  // namespace core::ble
