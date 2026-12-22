// The phone link's traffic policy (docs/ble-protocol.md): what the dash asks
// of the connection, what it sends on Ctrl and in what order, when it asks
// for an album cover, and how hard it looks for the watch. No NimBLE here;
// `ble` makes the radio calls and asks this what to do.
//
// The goals, in order: the link stays up; a button press or a new title
// gets through at once; nothing is sent that the other end already has.
#pragma once
#include <cstddef>
#include <cstdint>

namespace core::ble {

// --- connection ---------------------------------------------------------

// Asked of the phone once per link, after encryption. 30-50 ms is Android's
// own "balanced" setting: a press or a title rides the next event, well
// under the 100 ms a rider notices, without the phone's radio awake every
// 7.5 ms. The phone may ask for faster while it sends a cover (its
// requestConnectionPriority HIGH) and back after; the dash does not ask
// again, so the two never fight over it. Was 100-200 ms (to 2.35): a cover
// of 120 writes took seconds, and every title queued behind it.
inline constexpr uint16_t kItvlMin     = 24;    // 1.25 ms units: 30 ms
inline constexpr uint16_t kItvlMax     = 40;    // 50 ms
inline constexpr uint16_t kLatency     = 0;     // every event: a press is never held back
inline constexpr uint16_t kSupervision = 400;   // 10 ms units: 4 s

// LE Data Length Extension: up to 251 bytes in one link-layer packet. A
// 246-byte cover chunk then goes as one packet, not ten of 27.
inline constexpr uint16_t kDataLenOctets = 251;
inline constexpr uint16_t kDataLenTimeUs = 2120;

// The 1M PHY is kept: the dash's antenna is weak (features §24, -90 dBm
// beside it) and 2M gives up about 3 dB of range for speed the link does
// not need once DLE is on.

// --- Ctrl, dash to phone --------------------------------------------------

// The order lines go out in. A press and the SOS first; then state the
// phone acts on; then the ride summary, which only fills a screen.
enum class Prio : uint8_t { Urgent = 0, State = 1, Bulk = 2 };

// Ctrl lines waiting for the link. A notify that fails (no buffer while
// the phone floods the link) stays queued and goes on a later pass,
// instead of being lost as it was. A State or Bulk line replaces a queued
// one with the same tag (its first byte): only the newest `F` or `R`
// matters. Urgent lines are never merged: each press counts.
class Outbox {
public:
    static constexpr size_t kCap = 8;
    static constexpr size_t kLineMax = 96;

    // False if `n` is 0 or too long. When full, the oldest lowest-priority
    // line makes room; an Urgent line is only ever pushed out by another
    // Urgent one, and that is counted.
    bool push(Prio p, const char* line, size_t n);

    // The next line to send, or null. Stays queued until pop().
    const char* front(size_t& n) const;
    void pop();

    void clear();   // the link is gone: nothing queued belongs to the next
    size_t size() const { return n_; }
    uint32_t dropped() const { return dropped_; }

private:
    struct Item {
        Prio     prio = Prio::Bulk;
        uint8_t  len = 0;
        uint32_t seq = 0;
        char     line[kLineMax] = {};
    };
    int best() const;   // index of the next to send, -1 none
    Item     items_[kCap];
    size_t   n_ = 0;
    uint32_t seq_ = 0;
    uint32_t dropped_ = 0;
};

// The protocol version the dash speaks, sent once per link on Ctrl as
// `V <n>` when the phone subscribes. A phone that knows `V 2` waits for
// `A` before sending a cover (docs/ble-protocol.md). Version 3 adds JPEG
// covers (§5.1), and is sent only when the dash's JPEG decoder started.
inline constexpr uint8_t kProtocolVersion = 2;
inline constexpr uint8_t kProtocolJpeg = 3;
// 4 (2.38): 3, and the track's whole lyric sheet (core/media/lyrics.hpp).
inline constexpr uint8_t kProtocolLyrics = 4;
// 5: cover previews too (2.38.6, ble-protocol §5.3).
inline constexpr uint8_t kProtocolPreview = 5;
size_t version_line(char* out, size_t cap, uint8_t version = kProtocolVersion);

// --- album covers, pulled ---------------------------------------------------

// Which cover the dash asks for, on Ctrl as `A <key, 8 hex digits>`:
//   * on an album change, `A 00000000` at once: whatever cover the phone is
//     sending is not wanted any more;
//   * once the album has stayed for kCoverSettleMs, `A <key>` if the dash
//     does not hold that cover. With 0, that is the pass after the change;
//   * if the cover has not come kCoverRetryMs after asking, ask again, at
//     most kCoverTries times in all;
//   * the same line is never sent twice in a row except as a retry.
// 0 since 2.37.5 (700 to 2.37.3, 200 in 2.37.4): a skip mid-cover drops the
// old cover cleanly (the phone purges its queue on the next `A`), and a JPEG
// cover is about 42 writes, so asking at once costs little. Bench: 15-30
// albums skipped through, every cover came.
inline constexpr uint32_t kCoverSettleMs = 0;
inline constexpr uint32_t kCoverRetryMs  = 4000;
inline constexpr uint8_t  kCoverTries    = 2;

class CoverAsk {
public:
    // Every pass. `album_key` is cover::key of the album shown now (0 none),
    // `held_key` the key of the cover the dash holds (0 none). True with a
    // line in `out` when one is to be sent now.
    bool update(uint32_t album_key, uint32_t held_key, uint32_t now_ms,
                char* out, size_t cap, size_t& n);
    // A new link: the phone has been told nothing.
    void reset();
    // Whether a cover for the album is still to come: from the album change
    // (the settle included) until it is held, or the last ask's kCoverRetryMs
    // has run out. As of the last update().
    bool waiting(uint32_t now_ms) const;

private:
    bool     started_ = false;
    uint32_t album_ = 0;
    uint32_t held_ = 0;          // held_key at the last update
    uint32_t since_ms_ = 0;      // the album has been this since
    uint32_t asked_ = 0;         // last key sent in an `A`, 0 for `A 0`
    bool     said_ = false;      // anything sent this link
    uint32_t asked_ms_ = 0;
    uint8_t  tries_ = 0;
};

size_t cover_line(uint32_t key, char* out, size_t cap);

// --- the watch search ---------------------------------------------------

// How long to wait before the next scan for the watch after `empty` scans
// in a row heard nothing to connect to. The first two follow at once (a
// watch just switched on is found fast); then the gaps grow to a minute,
// so a watch left at home does not keep half the radio scanning for the
// whole ride. Any find, a lost watch, or turning the setting on starts
// again from 0.
uint32_t watch_scan_gap_ms(uint32_t empty);

}  // namespace core::ble
