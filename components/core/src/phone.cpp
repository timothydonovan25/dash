#include "core/phone/phone.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace core::phone {
namespace {

// Splits "X a b c" into its tag and up to `max` numbers. False on a wrong
// tag, a wrong count, or anything that is not a number.
template <size_t N>
bool numbers(const uint8_t* data, size_t len, char tag, double (&out)[N]) {
    if (!data || len < 3 || len > 120 || data[0] != static_cast<uint8_t>(tag) || data[1] != ' ') return false;
    char buf[128];
    std::memcpy(buf, data + 2, len - 2);
    buf[len - 2] = '\0';
    char* p = buf;
    for (size_t i = 0; i < N; ++i) {
        while (*p == ' ') ++p;
        char* end = nullptr;
        out[i] = std::strtod(p, &end);
        if (end == p) return false;
        p = end;
    }
    while (*p == ' ' || *p == '\n' || *p == '\r') ++p;
    return *p == '\0';
}

// 2000-01-01 .. 2200-01-01: a phone clock outside this is wrong, not news.
bool plausible(double unix_ms) { return unix_ms >= 946684800000.0 && unix_ms < 7258118400000.0; }

}  // namespace

bool apply_time(state::PhoneFix& p, const uint8_t* data, size_t len, uint32_t now_ms) {
    double v[1];
    if (!numbers(data, len, 'U', v) || !plausible(v[0])) return false;
    p.unix_ms = static_cast<int64_t>(v[0]);
    p.unix_rx_ms = now_ms;
    return true;
}

bool apply_fix(state::PhoneFix& p, const uint8_t* data, size_t len, uint32_t now_ms) {
    double v[7];
    if (!numbers(data, len, 'Q', v) || !plausible(v[0])) return false;
    if (v[1] < -90 || v[1] > 90 || v[2] < -180 || v[2] > 180 || v[4] < 0 || v[6] < 0) return false;
    p.has_pos = true;
    p.pos_unix_ms = static_cast<int64_t>(v[0]);
    p.lat = v[1];
    p.lon = v[2];
    p.alt_m = static_cast<float>(v[3]);
    p.speed_mph = static_cast<float>(v[4] * 2.2369362920544);
    p.course_deg = static_cast<float>(v[5]);
    p.acc_m = static_cast<float>(v[6]);
    p.pos_rx_ms = now_ms;
    // The fix's time is the phone's clock too.
    p.unix_ms = p.pos_unix_ms;
    p.unix_rx_ms = now_ms;
    return true;
}

bool apply_status(state::PhoneStat& st, const uint8_t* data, size_t len, uint32_t now_ms) {
    double v[3];
    if (!numbers(data, len, 'H', v)) return false;
    if (v[0] < 0 || v[0] > 100 || (v[1] != 0 && v[1] != 1) || v[2] < 0 || v[2] > 4) return false;
    st.battery_pct = static_cast<uint8_t>(v[0]);
    st.charging = v[1] == 1;
    st.signal_bars = static_cast<uint8_t>(v[2]);
    st.updated_ms = now_ms != 0 ? now_ms : 1;
    return true;
}

void civil(int64_t unix_ms, uint32_t& utc_ms, uint16_t& year, uint8_t& month,
           uint8_t& day, uint16_t& day_of_year) {
    int64_t days = unix_ms / 86400000;
    int64_t rem = unix_ms % 86400000;
    if (rem < 0) { rem += 86400000; --days; }
    utc_ms = static_cast<uint32_t>(rem);
    // Howard Hinnant's days_from_civil, inverted.
    const int64_t z = days + 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const int64_t doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153;
    const int64_t d = doy - (153 * mp + 2) / 5 + 1;
    const int64_t m = mp < 10 ? mp + 3 : mp - 9;
    const int64_t y = yoe + era * 400 + (m <= 2 ? 1 : 0);
    year = static_cast<uint16_t>(y);
    month = static_cast<uint8_t>(m);
    day = static_cast<uint8_t>(d);
    static const uint16_t kBefore[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    day_of_year = static_cast<uint16_t>(kBefore[m - 1] + d + (leap && m > 2 ? 1 : 0));
}

state::Gnss merge(const state::Gnss& rx, const state::PhoneFix& p, uint32_t now_ms) {
    state::Gnss g = rx;
    g.src = state::kGnssReceiver;
    if (rx.fix) return g;
    if (p.has_pos && now_ms - p.pos_rx_ms <= kFixMaxAgeMs) {
        g.fix = true;
        g.quality = 1;
        g.lat = p.lat;
        g.lon = p.lon;
        g.alt_m = p.alt_m;
        g.speed_mph = p.speed_mph;
        g.course_deg = p.course_deg;
        // HDOP is unitless; at a receiver's ~5 m per unit the phone's
        // accuracy reads as the same kind of number, which is all fusion asks.
        g.hdop = p.acc_m / 5.0f > 0.5f ? p.acc_m / 5.0f : 0.5f;
        civil(p.pos_unix_ms, g.utc_ms, g.year, g.month, g.day, g.day_of_year);
        g.rx_ms = p.pos_rx_ms;
        g.src = state::kGnssPhone;
        return g;
    }
    const bool rx_has_time = rx.utc_ms != 0 || rx.year != 0;
    if (!rx_has_time && p.unix_ms != 0 && now_ms - p.unix_rx_ms <= kTimeMaxAgeMs) {
        civil(p.unix_ms + static_cast<int64_t>(now_ms - p.unix_rx_ms), g.utc_ms, g.year, g.month,
              g.day, g.day_of_year);
        g.src = state::kGnssPhoneTime;
    }
    return g;
}

bool Need::update(bool receiver_fix, uint32_t now_ms) {
    if (!started_ || receiver_fix != last_fix_) {
        started_ = true;
        last_fix_ = receiver_fix;
        since_ms_ = now_ms;
    }
    const uint32_t held = now_ms - since_ms_;
    if (!receiver_fix && held >= kNeedAfterMs) wanted_ = true;
    if (receiver_fix && held >= kDoneAfterMs) wanted_ = false;
    return wanted_;
}

size_t need_line(bool want, char* buf, size_t n) {
    if (n < 4) return 0;
    buf[0] = 'F';
    buf[1] = ' ';
    buf[2] = want ? '1' : '0';
    buf[3] = '\0';
    return 3;
}

bool parse_wifi(const uint8_t* data, size_t len, bool& on) {
    while (len > 0 && (data[len - 1] == '\n' || data[len - 1] == '\r')) --len;
    if (!data || len != 3 || data[0] != 'W' || data[1] != ' ') return false;
    if (data[2] != '0' && data[2] != '1') return false;
    on = data[2] == '1';
    return true;
}

size_t wifi_line(const char* pass, char* buf, size_t n) {
    const int k = std::snprintf(buf, n, "W %s", pass ? pass : "");
    return k > 0 && static_cast<size_t>(k) < n ? static_cast<size_t>(k) : 0;
}

size_t ride_line(const state::Session& s, float lean_l_deg, float lean_r_deg, char* buf, size_t n) {
    const int k = std::snprintf(buf, n, "R %.2f %u %u %.1f %.1f %u %u %.0f %.0f",
                                static_cast<double>(s.dist_mi), static_cast<unsigned>(s.moving_s),
                                static_cast<unsigned>(s.engine_s), static_cast<double>(s.top_mph),
                                static_cast<double>(s.avg_mph), static_cast<unsigned>(s.jumps),
                                static_cast<unsigned>(s.best_air_ms), static_cast<double>(lean_l_deg),
                                static_cast<double>(lean_r_deg));
    return k > 0 && static_cast<size_t>(k) < n ? static_cast<size_t>(k) : 0;
}

}  // namespace core::phone
