// NMEA receiver, epoch assembly, clock mapping and receiver setup. Plain logic: bytes and times in, state out.
#pragma once
#include <cstdint>
#include "dash/types.h"

namespace dash {
// Maps UTC to the P4 clock. Every sentence arrives late by a delay that varies; the smallest delay seen is the
// closest to the truth. The estimate leaks 20 us per second towards later so that it can follow crystal drift.
class ClockMap {
public:
    void add(int64_t utc_us, int64_t rx_us);
    void restart() { have_ = false; }                     // other baud rate or sentences: other delay
    bool valid() const { return valid_; }
    int64_t offset_us() const { return offset_; }         // utc = now + offset
private:
    bool have_ = false, valid_ = false;
    int64_t offset_ = 0, last_rx_ = 0;
    int far_ = 0;
};

class Nmea {
public:
    // Feeds one byte that arrived at rx_us. True = a new epoch is complete: read state().
    bool byte(char c, int64_t rx_us);
    // True = the fix just became too old: publish state() without a fix.
    bool expire(int64_t now_us);
    const GpsState& state() const { return s_; }
    const ClockMap& clock() const { return clock_; }
    uint32_t good() const { return s_.sentences; }
    void link_changed(uint32_t baud);
private:
    bool sentence(int64_t rx_us);
    bool finish(int64_t rx_us);
    char line_[100];
    int len_ = -1;                                        // -1 = waiting for '$'
    GpsState s_{}, next_{};                               // published, and the epoch being collected
    ClockMap clock_;
    int32_t tod_ms_ = -1;                                 // time of day of the epoch being collected
    bool have_rmc_ = false, have_gga_ = false, done_ = false;
    bool rmc_fix_ = false;
    int64_t last_utc_ms_ = 0;
};

// Finds the receiver's baud rate, then asks for 57600 baud, RMC + GGA only, 10 Hz, and proves it by listening.
// A receiver that does not hear us stays as it is.
class GpsLink {
public:
    struct Action { uint32_t baud = 0; const char* send = nullptr; };   // send first (0 = nothing), then change baud
    Action step(int64_t now_us, uint32_t good_sentences, uint8_t rate_hz);   // call every ~50 ms
    uint32_t baud() const { return baud_; }
    bool locked() const { return state_ == Setup || state_ == Run; }
private:
    enum State : uint8_t { Search, Ask, Prove, Back, Setup, Run };
    Action go(State s, int64_t now, uint32_t good, uint32_t baud = 0, const char* send = nullptr);
    State state_ = Search;
    uint32_t baud_ = 9600, found_ = 0, good_ = 0;
    int64_t since_ = 0, run_us_ = 0;
    int next_ = 0, tries_ = 0, setup_ = 0, setup_rounds_ = 0;
    bool started_ = false;
};
// Not 115200: the module keeps its rate through our restarts, and the present firmware does not find it there.
inline constexpr uint32_t GPS_FAST_BAUD = 57600;
}  // namespace dash
