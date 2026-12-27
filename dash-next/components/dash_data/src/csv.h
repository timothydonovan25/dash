// The RaceRender ride log: text only, no files. The format is fixed by BRIEF 5.6.
#pragma once
#include <cstdint>
#include "dash/types.h"

namespace dash {
extern const char CSV_HEADER[];                           // lines 1 and 2 with line ends
inline constexpr int CSV_ROW_MAX = 512;

struct RowInput {                                         // one snapshot of the topics
    int64_t t_us;                                         // planned time of the row
    TachState tach;
    LampState lamps;
    SpeedState speed;
    GearState gear;
    AttitudeState attitude;
    GpsState gps;
    PowerState power;
};
struct RowLap { bool timing; uint16_t lap; int64_t start_us; };         // the lap that the row is in
int csv_row(char* out, const RowInput& r, const RowLap& lap = {});      // out holds CSV_ROW_MAX; returns the length
int csv_lap(char* out, uint16_t lap, int32_t ms);         // the line of a finished lap, the same

// Plans evenly spaced rows. Times are multiples of the period since boot, so they are exact milliseconds.
class RowClock {
public:
    // The time of the row that is due, or 0. `skipped` counts rows whose time passed unused.
    int64_t due(int64_t now_us, int32_t hz, uint32_t& skipped);
    int64_t next_us() const { return next_; }             // 0 = off
private:
    int64_t next_ = 0;
    int32_t hz_ = 0;
};

// "logs/s012.csv", or "logs/2026-12-27_s012.csv" when utc_ms != 0. The date is local time.
void log_path(char* out, uint32_t cap, uint32_t session, int64_t utc_ms, int32_t offset_min, const char* ext);
uint32_t session_of(const char* file_name);               // the number in a log file name, 0 = not one

// Tuning log: a file of 20-byte records. This one opens every file and comes back once a minute, so that the
// 32-bit times of the others can be unwrapped and a reader can start anywhere. tools/tune2csv.py knows the layout.
inline constexpr uint8_t TUNE_VERSION = 1;
struct __attribute__((packed)) TuneMark {
    uint32_t t_us;                                        // low half of full_us, where every record has its time
    uint8_t type;                                         // 0xFF, where the others have their TuneType
    uint8_t version;
    char magic[4];                                        // "DTUN"
    uint16_t record_bytes;
    int64_t full_us;
};
static_assert(sizeof(TuneMark) == sizeof(TuneRecord));
constexpr TuneMark tune_mark(int64_t now_us) {
    return {uint32_t(now_us), 0xFF, TUNE_VERSION, {'D', 'T', 'U', 'N'}, sizeof(TuneRecord), now_us};
}
}  // namespace dash
