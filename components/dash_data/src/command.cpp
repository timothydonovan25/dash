#include "command.h"
#include <cerrno>
#include <cstdlib>
#include <cstring>

namespace dash {
Words split_words(char* p) {
    Words w;
    for (;;) {
        while (*p && uint8_t(*p) <= ' ') *p++ = 0;
        if (!*p || w.n == Words::MAX) return w;
        w.v[w.n++] = p;
        while (uint8_t(*p) > ' ') p++;
    }
}
bool parse_int(const char* s, int32_t& v) {
    char* end;
    errno = 0;
    const long long x = strtoll(s, &end, 10);
    if (end == s || *end || errno || x != int32_t(x)) return false;
    v = int32_t(x);
    return true;
}
bool parse_sim(const Words& w, TestSignal& s) {
    s = {};
    if (w.n == 2 && !strcmp(w.v[1], "off")) return true;
    int i = 1;
    const bool sweep = w.n > 1 && !strcmp(w.v[1], "sweep");
    if (sweep) i = 2;
    if (i >= w.n || !parse_int(w.v[i++], s.rpm) || s.rpm < 0 || s.rpm > 20000) return false;
    // A sweep needs sparks at its slow end, or the next edge would never come
    if (sweep && (i >= w.n || !parse_int(w.v[i++], s.to_rpm) || s.rpm < 500 || s.to_rpm < 500 || s.to_rpm > 20000)) return false;
    if (i < w.n && !strcmp(w.v[i], "second")) s.second_edge = true, i++;
    if (i < w.n && !parse_int(w.v[i++], s.front_mph)) return false;
    if (i < w.n && !parse_int(w.v[i++], s.rear_mph)) return false;
    return i == w.n && s.front_mph >= 0 && s.front_mph <= 200 && s.rear_mph >= 0 && s.rear_mph <= 200;
}
bool parse_sim_lap(const Words& w, int32_t& mph) {
    return w.n == 3 && !strcmp(w.v[1], "lap") && parse_int(w.v[2], mph) && mph >= 0 && mph <= 200;
}
bool parse_btn(const Words& w, Button& b, uint32_t& hold_ms) {
    int32_t ms = 60;
    if (w.n < 2 || w.n > 3 || strlen(w.v[1]) != 1 || (w.n == 3 && !parse_int(w.v[2], ms)) || ms < 1 || ms > 60'000) return false;
    const char c = char(w.v[1][0] & ~0x20);
    if (c < 'A' || c > 'E') return false;
    b = Button(c - 'A');
    hold_ms = uint32_t(ms);
    return true;
}
bool parse_set(const Words& w, SetId& id, int32_t& v) {
    if (w.n != 3 || !parse_int(w.v[2], v)) return false;
    for (int i = 0; i < int(SetId::Count); i++)
        if (!strcmp(SETTING[i].key, w.v[1])) { id = SetId(i); return true; }
    return false;
}
}  // namespace dash
