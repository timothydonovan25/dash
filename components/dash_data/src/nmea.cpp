#include "nmea.h"
#include <cstdlib>
#include <cstring>

namespace dash {
static constexpr int64_t DAY_MS = 86'400'000;

void ClockMap::add(int64_t utc_us, int64_t rx_us) {
    const int64_t sample = utc_us - rx_us;                // true offset minus this sentence's delay
    if (!have_) {
        offset_ = sample;
        have_ = valid_ = true;
        far_ = 0;
    } else {
        offset_ -= (rx_us - last_rx_) / 50'000;           // 20 ppm
        const int64_t diff = sample - offset_;
        if (diff > 500'000 || diff < -800'000) {          // UTC itself changed (leap seconds arrive minutes after a cold start)
            if (++far_ >= 5) offset_ = sample, far_ = 0;
        } else {
            far_ = 0;
            if (diff > 0) offset_ = sample;
        }
    }
    last_rx_ = rx_us;
}

static int hex(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static int digits(const char* s, int n) {                 // exactly n digits, else -1
    int v = 0;
    for (; n--; s++) {
        if (*s < '0' || *s > '9') return -1;
        v = v * 10 + (*s - '0');
    }
    return v;
}
// "hhmmss.sss" -> ms of the day, -1 = none
static int32_t time_of_day(const char* s) {
    const int h = digits(s, 2), m = h < 0 ? -1 : digits(s + 2, 2), sec = m < 0 ? -1 : digits(s + 4, 2);
    if (sec < 0 || h > 23 || m > 59 || sec > 60) return -1;
    int ms = 0;
    if (s[6] == '.')
        for (int i = 0, w = 100; i < 3 && s[7 + i] >= '0' && s[7 + i] <= '9'; i++, w /= 10) ms += (s[7 + i] - '0') * w;
    return ((h * 60 + m) * 60 + sec) * 1000 + ms;
}
// "ddmm.mmmm" with a hemisphere. False = not a position
static bool angle(const char* v, const char* hemi, double limit, double& out) {
    char* end;
    const double x = strtod(v, &end);
    if (end == v || x < 0) return false;
    const int deg = int(x / 100);
    const double d = deg + (x - deg * 100) / 60;
    if (!(d <= limit) || !*hemi) return false;
    out = *hemi == 'S' || *hemi == 'W' ? -d : d;
    return true;
}
static int64_t days_from_civil(int y, int m, int d) {     // Howard Hinnant, public domain
    y -= m <= 2;
    const int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return int64_t(era) * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

bool Nmea::byte(char c, int64_t rx_us) {
    if (c == '$') { len_ = 0; return false; }
    if (len_ < 0) return false;
    if (c == '\n' || c == '\r') {
        line_[len_] = 0;
        const bool some = len_ > 0;
        len_ = -1;
        return some && sentence(rx_us);
    }
    if (len_ >= int(sizeof line_) - 1 || uint8_t(c) < ' ' || uint8_t(c) > '~') { len_ = -1; s_.bad_checksums++; return false; }
    line_[len_++] = c;
    return false;
}
bool Nmea::sentence(int64_t rx_us) {
    char* star = strchr(line_, '*');
    if (!star) { s_.bad_checksums++; return false; }
    uint8_t sum = 0;
    for (const char* p = line_; p < star; p++) sum ^= uint8_t(*p);
    if (hex(star[1]) < 0 || hex(star[2]) < 0 || star[3] || hex(star[1]) * 16 + hex(star[2]) != sum) { s_.bad_checksums++; return false; }
    s_.sentences++;
    *star = 0;
    const char* f[20];
    int n = 0;
    for (char* p = line_; n < 20;) {
        f[n++] = p;
        if (!(p = strchr(p, ','))) break;
        *p++ = 0;
    }
    if (strlen(f[0]) != 5 || f[0][0] != 'G') return false;
    const bool rmc = !strcmp(f[0] + 2, "RMC") && n >= 10, gga = !strcmp(f[0] + 2, "GGA") && n >= 10;
    if (!rmc && !gga) return false;

    const int32_t tod = time_of_day(f[1]);
    if (tod != tod_ms_ || (tod < 0 && (rmc ? have_rmc_ : have_gga_))) {   // a new epoch. An unfinished one is dropped
        next_ = {};
        tod_ms_ = tod;
        have_rmc_ = have_gga_ = done_ = rmc_fix_ = false;
    }
    if (rmc) {
        have_rmc_ = true;
        rmc_fix_ = f[2][0] == 'A' && angle(f[3], f[4], 90, next_.lat_deg) && angle(f[5], f[6], 180, next_.lon_deg);
        next_.speed_mph = float(strtod(f[7], nullptr) * 1.150779448);
        next_.course_deg = float(strtod(f[8], nullptr));
        const int d = digits(f[9], 2), m = d < 0 ? -1 : digits(f[9] + 2, 2), y = m < 0 ? -1 : digits(f[9] + 4, 2);
        // Without a fix the receiver's date is a guess (1980)
        if (rmc_fix_ && tod >= 0 && y >= 24 && y < 80 && m >= 1 && m <= 12 && d >= 1 && d <= 31)
            next_.utc_ms = days_from_civil(2000 + y, m, d) * DAY_MS + tod;
    } else {
        have_gga_ = true;
        next_.sats = uint8_t(strtol(f[7], nullptr, 10));
        next_.hdop = float(strtod(f[8], nullptr));
        next_.alt_ft = float(strtod(f[9], nullptr) * 3.280839895);
    }
    if (!have_rmc_ || !have_gga_ || done_) return false;
    done_ = true;
    return finish(rx_us);
}
bool Nmea::finish(int64_t rx_us) {
    next_.sentences = s_.sentences;
    next_.bad_checksums = s_.bad_checksums;
    next_.baud = s_.baud;
    next_.rate_hz = s_.rate_hz;
    next_.rx_us = rx_us;
    next_.fix = rmc_fix_;
    if (next_.utc_ms) {
        clock_.add(next_.utc_ms * 1000, rx_us);
        next_.fix_us = next_.utc_ms * 1000 - clock_.offset_us();
    }
    // Rate from the receiver's own time, so that a late sentence does not change it. A missed epoch keeps the last one
    const int64_t dt = tod_ms_ >= 0 && last_utc_ms_ >= 0 ? (tod_ms_ - last_utc_ms_ + DAY_MS) % DAY_MS : 0;
    if (dt >= 50 && dt <= 1000) next_.rate_hz = uint8_t((1000 + dt / 2) / dt);
    last_utc_ms_ = tod_ms_;
    s_ = next_;
    return true;
}
bool Nmea::expire(int64_t now) {
    if (!s_.fix || gps_fresh(s_, now)) return false;
    s_.fix = false;
    s_.rate_hz = 0;
    return true;
}
void Nmea::link_changed(uint32_t baud) {
    s_.baud = baud;
    len_ = -1;
    clock_.restart();
}

// ---- Receiver setup ----
static constexpr uint32_t BAUDS[] = {9600, 115200, 38400, 57600, 19200, 4800};
static constexpr int BAUD_COUNT = sizeof BAUDS / sizeof *BAUDS;
static constexpr int64_t LISTEN_US = 1'300'000;           // a 1 Hz receiver speaks once in this time
static constexpr const char* SETUP[] = {
    "$PMTK314,0,1,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0*28\r\n",   // RMC and GGA every epoch, nothing else
    "$PMTK220,100*2F\r\n",                                       // 10 Hz
};
static constexpr const char* FAST = "$PMTK251,115200*1F\r\n";

GpsLink::Action GpsLink::go(State s, int64_t now, uint32_t good, uint32_t baud, const char* send) {
    state_ = s;
    since_ = now;
    good_ = good;
    if (baud) baud_ = baud;
    return {baud, send};
}
GpsLink::Action GpsLink::step(int64_t now, uint32_t good, uint8_t rate_hz) {
    if (!started_) {
        started_ = true;
        return go(Search, now, good, BAUDS[next_]);
    }
    const uint32_t heard = good - good_;
    const int64_t dt = now - since_;
    switch (state_) {
        case Search:
            if (heard) {
                found_ = baud_;
                tries_ = setup_ = setup_rounds_ = 0;
                return go(baud_ == GPS_FAST_BAUD ? Setup : Ask, now, good);
            }
            if (dt < LISTEN_US) return {};
            next_ = (next_ + 1) % BAUD_COUNT;
            return go(Search, now, good, BAUDS[next_]);
        case Ask:
            // Not in the middle of its sentences: wait 0.1 s, then ask and listen at the new rate
            if (dt < 100'000) return {};
            tries_++;
            return go(Prove, now, good, GPS_FAST_BAUD, FAST);
        case Prove:
            if (heard >= 2) return go(Setup, now, good);
            if (dt < 2 * LISTEN_US) return {};
            return go(Back, now, good, found_);
        case Back:                                        // it did not follow: is it still at the old rate?
            if (heard) return tries_ < 3 ? go(Ask, now, good) : go(Run, now, good);
            if (dt < 2 * LISTEN_US) return {};
            return go(Search, now, good, BAUDS[next_]);
        case Setup:
            if (dt < 150'000) return {};
            if (setup_ == 2) {
                run_us_ = now;
                return go(Run, now, good);
            }
            return go(Setup, now, good, 0, SETUP[setup_++]);
        case Run:
            if (heard) {
                since_ = now;
                good_ = good;
                // The measured rate is the proof. A command that got lost is sent again
                if (baud_ == GPS_FAST_BAUD && rate_hz && rate_hz != 10 && now - run_us_ > 5'000'000 && setup_rounds_ < 3) {
                    setup_rounds_++;
                    setup_ = 0;
                    return go(Setup, now, good);
                }
                return {};
            }
            if (dt < 3'000'000) return {};
            // Silence. A receiver that lost power is back at 9600
            next_ = 0;
            return go(Search, now, good, BAUDS[0]);
    }
    return {};
}
}  // namespace dash
