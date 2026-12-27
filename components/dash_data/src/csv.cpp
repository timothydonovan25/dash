#include "csv.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace dash {
const char CSV_HEADER[] =
    "# RaceRender Data\n"
    "Time,Latitude,Longitude,MPH,RPM,X,Y,Lap,Heading,Gear,Lean,Pitch,GVert,LapTime,Sats,Flags,FrontMPH,RearMPH,GpsMPH,HDOP,"
    "GpsUtc,FusedMPH,FusedSigma,AltFt,HR,NavTurnFt,NavDestMi,LimitMPH,Volts,ShiftLamps,SlipPct,ThrottlePct,MapKpa,EngineTempF,"
    "IntakeTempF,InjRaw,FrontPsi,RearPsi,GpsPhone\n";

namespace {
// printf("%f") allocates and needs 64-bit software floats for every digit; this is integer after one multiplication.
struct Writer {
    char* p;
    void integer(uint64_t v, int min_digits = 1) {
        char b[20];
        int n = 0;
        do b[n++] = char('0' + v % 10); while (v /= 10);
        while (n < min_digits) b[n++] = '0';
        while (n) *p++ = b[--n];
    }
    void fixed(double v, int decimals) {                  // rounds; a value that is not a number becomes 0
        static constexpr int64_t P10[] = {1, 10, 100, 1000, 10'000, 100'000, 1'000'000, 10'000'000};
        const double scaled = v * double(P10[decimals]);
        scaled_int(std::fabs(scaled) < 9e17 ? std::llround(scaled) : 0, decimals, P10[decimals]);
    }
    void scaled_int(int64_t x, int decimals, int64_t p10) {
        if (x < 0) *p++ = '-', x = -x;
        integer(uint64_t(x / p10));
        if (decimals) *p++ = '.', integer(uint64_t(x % p10), decimals);
    }
    void comma() { *p++ = ','; }
};
}  // namespace

int csv_row(char* out, const RowInput& r, const RowLap& lap) {
    Writer w{out};
    const auto num = [&w](double v, int decimals) { w.comma(); w.fixed(v, decimals); };
    const bool fix = gps_fresh(r.gps, r.t_us);
    // Topics of a task that stopped must not repeat their last value
    const bool moving_data = r.speed.t_us && r.t_us - r.speed.t_us < 200'000;
    const bool imu = r.attitude.valid && r.t_us - r.attitude.sample_us < 200'000;
    const auto gps = [&](double v) { return fix ? v : 0; };
    const auto att = [&](float v) { return imu ? double(v) : 0; };
    const Wheel none{};
    const Wheel& f = moving_data && r.speed.front.alive ? r.speed.front : none;
    const Wheel& b = moving_data && r.speed.rear.alive ? r.speed.rear : none;
    const bool shown = moving_data && r.speed.shown_source != SpeedSource::None;
    const bool fused = moving_data && r.speed.fused_valid;

    w.scaled_int(r.t_us / 1000, 3, 1000);                 // Time
    num(gps(r.gps.lat_deg), 7);
    num(gps(r.gps.lon_deg), 7);
    num(shown ? double(r.speed.shown_mph) : 0, 2);        // MPH
    num(r.tach.rpm, 0);
    num(att(r.attitude.fwd_g), 3);                        // X
    num(att(r.attitude.lat_g), 3);                        // Y
    num(lap.timing ? lap.lap : 0, 0);
    num(gps(double(r.gps.course_deg)), 1);
    num(r.gear.gear > 0 ? r.gear.gear : 0, 0);
    num(att(r.attitude.lean_deg), 1);
    num(att(r.attitude.pitch_deg), 1);
    num(att(r.attitude.vert_g), 3);
    w.comma();                                            // LapTime: seconds since the crossing
    lap.timing ? w.scaled_int((r.t_us - lap.start_us) / 1000, 3, 1000) : w.integer(0);
    num(fix ? r.gps.sats : 0, 0);
    num((r.gear.neutral ? 1 : 0) | (imu && r.attitude.airborne ? 2 : 0) | (fix ? 4 : 0) | (lap.timing ? 8 : 0), 0);
    num(double(f.mph), 2);
    num(double(b.mph), 2);
    num(gps(double(r.gps.speed_mph)), 2);
    num(gps(double(r.gps.hdop)), 1);
    w.comma();
    w.scaled_int(fix ? r.gps.utc_ms : 0, 3, 1000);        // GpsUtc: Unix seconds
    num(fused ? double(r.speed.fused_mph) : 0, 2);
    num(fused ? double(r.speed.fused_sigma_mph) : 0, 2);
    num(gps(double(r.gps.alt_ft)), 1);
    for (int i = 0; i < 4; i++) num(0, 0);                // HR, NavTurnFt, NavDestMi, LimitMPH
    num(r.power.kind == SupplyKind::Unknown ? 0 : double(r.power.volts), 2);
    num(r.lamps.lit, 0);
    num(moving_data ? double(r.speed.rear_slip_pct) : 0, 1);
    for (int i = 0; i < 8; i++) num(0, 0);                // ThrottlePct ... GpsPhone
    *w.p++ = '\n';
    return int(w.p - out);
}

int csv_lap(char* out, uint16_t lap, int32_t ms) {
    const unsigned cs = unsigned(ms + 5) / 10;
    return snprintf(out, CSV_ROW_MAX, "# Lap %u: %02u:%02u:%02u.%02u\n", lap, cs / 360'000, cs / 6000 % 60, cs / 100 % 60, cs % 100);
}

int64_t RowClock::due(int64_t now, int32_t hz, uint32_t& skipped) {
    skipped = 0;
    if (hz <= 0) {
        next_ = 0;
        hz_ = 0;
        return 0;
    }
    const int64_t period = 1'000'000 / hz;
    if (hz != hz_) {
        hz_ = hz;
        next_ = (now / period + 1) * period;
    }
    if (now < next_) return 0;
    const int64_t late = (now - next_) / period;          // whole rows missed
    skipped = uint32_t(late);
    const int64_t t = next_ + late * period;
    next_ = t + period;
    return t;
}

// Days since 1970 to a date (Howard Hinnant's civil_from_days, public domain)
static void civil(int64_t days, int& y, unsigned& m, unsigned& d) {
    days += 719468;
    const int64_t era = days / 146097;
    const unsigned doe = unsigned(days - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y = int(yoe + era * 400) + (m <= 2);
}
void log_path(char* out, uint32_t cap, uint32_t session, int64_t utc_ms, int32_t offset_min, const char* ext) {
    if (!utc_ms) {
        snprintf(out, cap, "logs/s%03u.%s", unsigned(session), ext);
        return;
    }
    int y;
    unsigned m, d;
    civil((utc_ms / 1000 + offset_min * 60) / 86400, y, m, d);
    snprintf(out, cap, "logs/%04d-%02u-%02u_s%03u.%s", y, m, d, unsigned(session), ext);
}
uint32_t session_of(const char* s) {
    int y, m, d, used = 0;
    if (sscanf(s, "%4d-%2d-%2d_%n", &y, &m, &d, &used) == 3 && used == 11) s += used;
    unsigned n;
    char ext[4];
    if ((*s != 's' && *s != 'S') || s[1] < '0' || s[1] > '9' || sscanf(s + 1, "%9u.%3s", &n, ext) != 2) return 0;
    return n;
}
}  // namespace dash
