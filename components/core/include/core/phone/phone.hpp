// The phone as a second clock and GPS, and its own state (§11.1 tags `U`,
// `Q`, `H`; Ctrl `F`).
//
//     U <unix_ms>                                          the phone's UTC
//     Q <unix_ms> <lat> <lon> <alt_m> <speed_mps> <course_deg> <acc_m>
//                                                          a phone fix, taken at unix_ms
//     H <battery_pct> <charging 0|1> <signal 0..4>         the phone's state
//
// The phone's GPS runs only while the dash asks (Ctrl `F 1`, stopped by
// `F 0`), which it does once the receiver has had no fix for kNeedAfterMs.
// The phone's clock is sent at each link and every few minutes regardless.
#pragma once
#include "core/state/vehicle.hpp"
#include <cstddef>
#include <cstdint>

namespace core::phone {

// A phone fix older than this is not a position any more.
inline constexpr uint32_t kFixMaxAgeMs = 3000;
// A phone clock reading is trusted, run forward on the dash clock, this long.
inline constexpr uint32_t kTimeMaxAgeMs = 6u * 3600u * 1000u;
// The receiver without a fix this long: ask for the phone's GPS.
inline constexpr uint32_t kNeedAfterMs = 10000;
// The receiver back with a fix this long: stop asking.
inline constexpr uint32_t kDoneAfterMs = 5000;

// Each true if the line was that tag and well formed, `p` or `st` updated.
bool apply_time(state::PhoneFix& p, const uint8_t* data, size_t len, uint32_t now_ms);
bool apply_fix(state::PhoneFix& p, const uint8_t* data, size_t len, uint32_t now_ms);
bool apply_status(state::PhoneStat& st, const uint8_t* data, size_t len, uint32_t now_ms);

// What the Gnss slot should say: the receiver's when it has a fix; else
// the phone's fix if fresh (src kGnssPhone); else the receiver's with the
// phone's clock if the receiver has no time of its own (kGnssPhoneTime).
state::Gnss merge(const state::Gnss& rx, const state::PhoneFix& p, uint32_t now_ms);

// UTC milliseconds since 1970 to the time of day and the date, as RMC gives them.
void civil(int64_t unix_ms, uint32_t& utc_ms, uint16_t& year, uint8_t& month,
           uint8_t& day, uint16_t& day_of_year);

// Whether to ask the phone for its GPS, with the hysteresis above.
class Need {
public:
    // `receiver_fix`: the receiver's own fix, not a merged one.
    bool update(bool receiver_fix, uint32_t now_ms);
    bool wanted() const { return wanted_; }

private:
    bool     wanted_ = false;
    bool     started_ = false;
    uint32_t since_ms_ = 0;   // when the receiver last changed between fix and none
    bool     last_fix_ = false;
};

// The Ctrl line asking for or stopping the phone's GPS: "F 1" or "F 0".
size_t need_line(bool want, char* buf, size_t n);

// §11.1 `W 1` / `W 0` on Feed: the phone wants the hotspot up to fetch the
// ride logs, or is done. True if the line was one; `on` says which.
bool parse_wifi(const uint8_t* data, size_t len, bool& on);

// The Ctrl answer once the hotspot is up: "W <password>". Only ever sent to
// the bonded phone, over the encrypted link.
size_t wifi_line(const char* pass, char* buf, size_t n);

// The ride so far, on Ctrl, for the phone's ride history (2.34):
//     R <dist_mi> <moving_s> <engine_s> <top_mph> <avg_mph> <jumps> <best_air_ms> <lean_l_deg> <lean_r_deg>
// Sent every kRideEveryMs while linked if it changed, and on each new link.
// The last one before the link goes is the ride: a session is a power-on.
inline constexpr uint32_t kRideEveryMs = 30000;
size_t ride_line(const state::Session& s, float lean_l_deg, float lean_r_deg, char* buf, size_t n);

}  // namespace core::phone
