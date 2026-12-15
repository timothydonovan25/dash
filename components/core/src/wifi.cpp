#include "core/wifi/wifi.hpp"

namespace core::wifi {

void make_password(uint32_t r0, uint32_t r1, char* out) {
    // Four digits from each word. The modulo bias over 2^32 is under one
    // part in four hundred thousand -- nothing an attacker can use against
    // a password that lasts ten minutes.
    uint32_t a = r0 % 10000u;
    uint32_t b = r1 % 10000u;
    for (int i = 3; i >= 0; --i) { out[i] = static_cast<char>('0' + a % 10u); a /= 10u; }
    for (int i = 7; i >= 4; --i) { out[i] = static_cast<char>('0' + b % 10u); b /= 10u; }
    out[kPassLen] = '\0';
}

int32_t local_day(uint16_t year, uint8_t month, uint8_t day, uint32_t utc_ms, int tz_offset_h) {
    if (year == 0 || month < 1 || month > 12 || day < 1) return -1;
    // Days from civil (Howard Hinnant's), for the UTC date.
    const int y = static_cast<int>(year) - (month <= 2 ? 1 : 0);
    const int era = (y >= 0 ? y : y - 399) / 400;
    const int yoe = y - era * 400;
    const int mp = (month + 9) % 12;
    const int doy = (153 * mp + 2) / 5 + day - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const int32_t utc_day = era * 146097 + doe - 719468;
    // The zone moves the clock, which may cross midnight either way.
    const int64_t local_ms = static_cast<int64_t>(utc_ms) + static_cast<int64_t>(tz_offset_h) * 3600000;
    constexpr int64_t kDayMs = 86400000;
    const int32_t shift = static_cast<int32_t>(local_ms >= 0 ? local_ms / kDayMs : -((-local_ms + kDayMs - 1) / kDayMs));
    return utc_day + shift;
}

bool keep_password(bool have_stored, int32_t stored_day, int32_t today) {
    return have_stored && (today < 0 || today == stored_day);
}

bool should_stop(uint32_t now_ms, uint32_t last_use_ms, float speed_mph) {
    if (speed_mph > kMovingMph) return true;
    // Signed: a page request on the other core can stamp `last_use_ms` after
    // `now_ms` was read, and unsigned that read as 49 days idle and shut the
    // hotspot mid-upload. Signed still takes the counter's wrap.
    return static_cast<int32_t>(now_ms - last_use_ms) >= static_cast<int32_t>(kIdleOffMs);
}

uint32_t off_in_s(uint32_t now_ms, uint32_t last_use_ms) {
    const int32_t ago = static_cast<int32_t>(now_ms - last_use_ms);
    const uint32_t used = ago > 0 ? static_cast<uint32_t>(ago) : 0;
    if (used >= kIdleOffMs) return 0;
    return (kIdleOffMs - used + 999u) / 1000u;
}

namespace {
// Letters, digits, '-', '_' and exactly one '.', under 32 characters, ending
// in `ext` (".csv"), compared without case when `any_case`.
bool valid_name(const char* name, const char* ext4, bool any_case) {
    if (!name || !*name) return false;
    size_t n = 0;
    int dots = 0;
    for (const char* p = name; *p; ++p, ++n) {
        const char c = *p;
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        if (!ok) return false;
        if (c == '.') ++dots;
        if (n >= 31) return false;            // FAT long names, kept sane
    }
    if (dots != 1 || n < 5) return false;
    const char* ext = name + n - 4;
    for (int i = 0; i < 4; ++i) {
        char c = ext[i];
        if (any_case && c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (c != ext4[i]) return false;
    }
    return true;
}
}  // namespace

bool valid_log_name(const char* name) { return valid_name(name, ".csv", false); }

bool valid_game_name(const char* name) { return valid_name(name, ".wad", true); }

const char* state_name(State s) {
    switch (s) {
        case State::Off:        return "off";
        case State::Starting:   return "starting";
        case State::On:         return "on";
        case State::Failed:     return "failed";
        case State::UpdatingC6: return "updating C6";
    }
    return "?";
}

}  // namespace core::wifi
