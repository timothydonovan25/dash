// Album covers from the phone (§11.1.2, the Cover characteristic).
//
// The phone sends the current album's cover as raw RGB565 pixels, already
// cut to the MEDIA screen's 120x120 tile, so the dash decodes nothing. Each
// write is one chunk:
//
//     key  u32 LE   key() of the album the cover belongs to
//     off  u16 LE   byte offset of these pixels in the picture, even
//     px   ...      RGB565 pixels, little-endian, row-major
//
// A cover is whole when its 28,800 bytes have arrived in order. One out of
// order (a write lost to a full buffer) drops that cover until the phone
// starts another at offset 0; the album then shows its baked-in cover or none.
//
// The key ties a picture to the album text the dash already holds (`L`), so
// a cover still arriving for the last album is never shown under the new one.
//
// The wanted key (Assembler::want). Each Feed `L` line says which album the
// dash is on, and the NimBLE host task tells the Assembler before the line
// even reaches `ble`: Feed and Cover writes arrive on that one task in the
// order the phone sent them. From then on a chunk for any other album is
// dropped as it arrives, and one in flight for the old album is abandoned,
// so skipping tracks never completes (and shows, and copies) a stale cover,
// and a stale chunk landing in the middle of the right cover no longer
// throws the right one away.
#pragma once
#include "core/state/published.hpp"
#include <cstddef>
#include <cstdint>

namespace core::media::cover {

inline constexpr int    kSide   = 120;                 // MEDIA's art tile
inline constexpr size_t kPixels = static_cast<size_t>(kSide) * kSide;
inline constexpr size_t kBytes  = kPixels * 2;         // 28,800
inline constexpr size_t kHeader = 6;

// FNV-1a over the album's bytes as `Media::album` holds them. 0 is "no
// cover" and is what an empty album gets; a hash of 0 becomes 1.
uint32_t key(const char* album);

// Which of Store's two pictures is whole, and whose it is. key 0: none yet.
struct Shown {
    uint32_t key = 0;
    uint8_t  buf = 0;
};

// Two pictures, in PSRAM (main/wiring.cpp). One writer, through Assembler:
// the NimBLE host task, which runs the Cover write callback. It only ever
// fills the picture `shown` does not point at, so a reader copying the
// shown one is never written under, unless a second cover completes during
// the copy, which take() detects.
struct Store {
    uint16_t px[2][kPixels];
    Published<Shown> shown;
};

class Assembler {
public:
    explicit Assembler(Store& s) : s_(s) {}
    // One Cover write. True when it completed a cover, now shown.
    bool add(const uint8_t* data, size_t len);

    // The album the dash is on now: key() of Feed's `L`, 0 for none known
    // (a new link: then any cover is taken, as before). Same task as add().
    void want(uint32_t k);
    uint32_t wanted() const { return want_; }
    // Chunks dropped because they were for another album, since boot.
    uint32_t stale() const { return stale_; }

private:
    Store&   s_;
    uint32_t key_ = 0;
    size_t   got_ = 0;   // bytes in order so far; the next must start here
    uint32_t want_ = 0;
    uint32_t stale_ = 0;
};

// The reader's own copy: render's, drawn by ui::AlbumArt.
struct Copy {
    uint16_t px[kPixels];
    uint32_t key = 0;   // 0: nothing received yet
    uint32_t gen = 0;   // Store::shown's generation this was copied at
};

// Copies the newest whole cover into `out` if there is a newer one.
// False when there is not, or when one completed mid-copy (next call
// gets it). Any task; a 28.8 kB memcpy, so only on a change.
bool take(const Store& s, Copy& out);

}  // namespace core::media::cover
