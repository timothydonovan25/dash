// A card in memory for CardJob: it can be pulled out, fail, or lose power after any number of steps.
#pragma once
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "../../components/dash_data/src/card_file.h"

namespace synth {
using namespace dash;
struct Card {
    std::map<std::string, std::vector<uint8_t>> file;
    int steps_left = 1 << 30;                             // then the power is gone: every step fails
    int reads = 0, writes = 0, removes = 0;
    bool step() { return steps_left > 0 && steps_left--; }

    Found find(const char* p) { return !step() ? Found::Error : file.count(p) ? Found::Yes : Found::No; }
    bool read(const char* p, void* buf, uint32_t& bytes) {
        if (!step()) return false;
        const auto& f = file[p];
        bytes = std::min<uint32_t>(bytes, uint32_t(f.size()));
        memcpy(buf, f.data(), bytes);
        reads++;
        return true;
    }
    bool write(const char* p, const void* buf, uint32_t bytes) {
        auto b = static_cast<const uint8_t*>(buf);
        if (!step()) return false;
        file[p].clear();                                  // created
        if (!step()) return false;
        file[p].assign(b, b + bytes / 2);                 // torn
        if (!step()) return false;
        file[p].assign(b, b + bytes);
        writes++;
        return true;
    }
    bool remove(const char* p) { return step() && (removes += int(file.erase(p)), true); }
    bool rename(const char* a, const char* b) {
        if (!step() || !file.count(a) || file.count(b)) return false;      // FatFs refuses an existing target
        file[b] = file[a];
        file.erase(a);
        return true;
    }
};
}  // namespace synth
