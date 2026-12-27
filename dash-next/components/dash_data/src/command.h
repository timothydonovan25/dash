// Console command words -> typed requests. The driver is hw/console.cpp.
#pragma once
#include <cstdint>
#include "dash/parts.h"
#include "dash/settings.h"

namespace dash {
struct Words {
    static constexpr int MAX = 8;
    int n = 0;
    const char* v[MAX]{};
};
Words split_words(char* line);                            // cuts the line in place
bool parse_int(const char* s, int32_t& v);                // whole word, decimal
bool parse_sim(const Words& w, TestSignal& s);            // sim off | sim [sweep <rpm>] <rpm> [second] [front mph] [rear mph]
bool parse_sim_lap(const Words& w, int32_t& mph);          // sim lap <mph>, 0 = off
bool parse_btn(const Words& w, Button& b, uint32_t& hold_ms);   // btn <A-E> [hold ms]
bool parse_set(const Words& w, SetId& id, int32_t& v);    // set <key> <value>
}  // namespace dash
