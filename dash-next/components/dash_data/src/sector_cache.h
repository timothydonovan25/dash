// The FAT and directory sectors that FatFs reads again and again. A read can hold the shared bus for the card's whole
// access time (up to 0.9 ms), so while riding there should be none. Written sectors go to the card at once.
#pragma once
#include <cstdint>
#include <cstring>

namespace dash {
class SectorCache {
public:
    static constexpr int SECTORS = 64;                    // 32 kB; a log directory of ~250 files
    const uint8_t* find(uint32_t sector) const {
        for (int i = 0; i < SECTORS; i++)
            if (used_[i] && at_[i] == sector) return data_[i];
        return nullptr;
    }
    void keep(uint32_t sector, const uint8_t* b) {        // after a read from the card
        at_[next_] = sector;
        used_[next_] = true;
        memcpy(data_[next_], b, 512);
        next_ = (next_ + 1) % SECTORS;
    }
    void written(uint32_t sector, const uint8_t* b, uint32_t n, bool ok) {   // ok = false: nobody knows what is there now
        for (int i = 0; i < SECTORS; i++)
            if (used_[i] && at_[i] - sector < n) {
                used_[i] = ok;
                if (ok) memcpy(data_[i], b + (at_[i] - sector) * 512, 512);
            }
    }
    void clear() { memset(used_, 0, sizeof used_); }
private:
    uint32_t at_[SECTORS];
    bool used_[SECTORS];
    int next_;
    uint8_t data_[SECTORS][512];
};
}  // namespace dash
