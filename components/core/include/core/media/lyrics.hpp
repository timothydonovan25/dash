// A track's whole timed lyrics from the phone (protocol 4, 2.38).
//
// Before 2.38 the phone sent only the line playing (Feed `Y`), on its own
// clock, so a pause, a seek or a skip left the dash showing whatever it was
// last told. Now the phone sends the whole sheet once per track and the dash
// picks the line itself from the song position it already keeps
// (feed.hpp elapsed_ms): a pause holds the line, a seek moves it.
//
// Two Feed lines, each one write (docs/ble-protocol.md §5.2):
//
//     R <key> <count>             a sheet of `count` lines follows; 0: none
//     E <key> <i> <ms> <text>     line i (0, 1, ... in order) at `ms`
//
// `key` is key(title, album), 8 hex digits, of the track as the `T` and `L`
// lines carry them; `ms` is decimal song time, already corrected by the
// phone's lyric offset; `text` is a field as any other (59 bytes at most,
// empty for an instrumental gap). A line out of order drops the sheet until
// the next `R`. Neither line goes through `ble`'s queue: the NimBLE host
// task files them here as they arrive (as cover chunks), so a burst of a
// hundred lines loses none to a full queue.
//
// The key, not arrival order, says which track a sheet is: one still
// arriving for the track skipped past is filed under its own key and never
// shown under the new title.
#pragma once
#include "core/state/published.hpp"
#include <cstddef>
#include <cstdint>

namespace core::media::lyrics {

inline constexpr int    kMaxLines = 160;   // a long song has about 80
inline constexpr size_t kTextCap  = 60;    // a field's 59 bytes and the NUL

// How long the last line sung stays up after it ends (2.38.1).
inline constexpr uint32_t kHoldMs = 5000;
// A .lrc gives each line's start only. Where a line ends: at a blank timed
// line after it (most files mark gaps so), else after the sheet's typical
// line, the median start-to-start time, kept between these.
inline constexpr uint32_t kLineMinMs     = 1500;
inline constexpr uint32_t kLineMaxMs     = 8000;
inline constexpr uint32_t kLineDefaultMs = 4000;   // a sheet too short to tell
// A silence this long or longer (the intro included) gets a countdown to
// the next line sung (2.38.2); a shorter one is a breath, not a wait.
inline constexpr uint32_t kGapMs = 10000;

// FNV-1a over the title's bytes, a 0x1F, then the album's, as the dash holds
// them (`Media::title`, `Media::album`). 0 for no title; a hash of 0 is 1.
uint32_t key(const char* title, const char* album);

struct Sheet {
    uint32_t key = 0;   // 0: none
    uint16_t n = 0;
    uint32_t line_ms = 0;   // its typical line, set when filed; 0 unknown
    // The .lrc marks its own silences (`R`'s flag 1, 2.38.4): a blank line
    // clears the lyrics at once. Otherwise its blanks are the phone's
    // estimates, and the last line sung holds kHoldMs past them.
    bool     marked = false;
    uint32_t t_ms[kMaxLines] = {};
    char     text[kMaxLines][kTextCap] = {};
};

// Which of Store's two sheets is whole. Its generation (Published) tells a
// reader when to copy again.
struct Shown {
    uint32_t key = 0;
    uint8_t  buf = 0;
};

// In PSRAM (main/wiring.cpp). One writer, through Filer: the NimBLE host
// task. It only ever fills the sheet not shown, then publishes it.
struct Store {
    Sheet buf[2];
    Published<Shown> shown;
};

class Filer {
public:
    explicit Filer(Store& s) : s_(s) {}
    // One Feed write. True if it was an `R` or `E` line (taken here, whether
    // filed or dropped); false for anything else, which goes on to `ble`.
    bool line(const uint8_t* data, size_t len);
    uint32_t sheets() const { return sheets_; }    // published, since boot
    uint32_t dropped() const { return dropped_; }  // lines refused, since boot

private:
    void publish();
    Store&   s_;
    uint32_t key_ = 0;      // the sheet being filed; 0 none
    uint16_t want_ = 0;     // lines it will have
    uint8_t  filling_ = 1;  // the buffer it goes in: never the shown one
    uint32_t sheets_ = 0;
    uint32_t dropped_ = 0;
};

// render's own copy, drawn by MEDIA.
struct Copy {
    Sheet    sheet;
    uint32_t gen = 0;   // Store::shown's generation copied
};

// Copies the newest whole sheet into `out` if it changed. False when nothing
// changed or the store changed mid-copy (the next call tries again). Any
// task; a 10 kB memcpy, so only on a change.
bool take(const Store& s, Copy& out);

// What MEDIA shows at `played_ms` of the song: the last line sung and the
// two before it (blank lines are gaps, never shown). `show` false before the
// first line, at once on a blank line of a `marked` sheet, and from
// `hold_ms` after the last line sung ended until the next one starts: it ended at the blank line after it if there is one,
// else at its start plus the sheet's typical line (or the next start, if
// sooner).
// `next` is the line sung after `cur`, for a preview (2.38.2), "" in a long
// gap. `wait_ms` is the time left to it while the song is in a silence of
// kGapMs or more, else 0.
struct View {
    const char* cur = "";
    const char* prev0 = "";
    const char* prev1 = "";
    const char* next = "";
    uint32_t    wait_ms = 0;
    bool        show = false;
};
View at(const Sheet& s, uint32_t played_ms, uint32_t hold_ms = kHoldMs);

// The median start-to-start time of a sheet's sung lines, clamped to
// kLineMinMs..kLineMaxMs; kLineDefaultMs with fewer than three.
uint32_t typical_line_ms(const Sheet& s);

}  // namespace core::media::lyrics
