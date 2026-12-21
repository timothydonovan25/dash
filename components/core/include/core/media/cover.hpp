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

// Covers kept, so an album played again shows its cover at once and the
// phone, told by a read of Cover which keys are here, does not send it again.
// 62 x 28.8 kB = 1.8 MB of PSRAM. 62 keys and the newest make a 252-byte
// read, one ATT response at the 256 MTU (255 bytes): a 484-byte long read
// took the phone 11 s, and its writes queued behind it.
inline constexpr int kSlots = 62;

// Which key each slot holds (0: empty, or being filled), and the newest whole
// cover. Also exactly the Cover read's bytes, little-endian.
struct Index {
    uint32_t newest = 0;
    uint32_t key[kSlots] = {};
};
static_assert(sizeof(Index) <= 255 - 3, "the Cover read must fit one ATT response at MTU 256");

// The cached pictures, in PSRAM (main/wiring.cpp). One writer, through
// Assembler: the NimBLE host task, which runs the Cover write callback. It
// publishes a slot's key as 0 before it writes there, so a reader that sees
// the index change during its copy knows the copy may be torn (take()).
struct Store {
    uint16_t px[kSlots][kPixels];
    Published<Index> index;
};

class Assembler {
public:
    explicit Assembler(Store& s) : s_(s) {}
    // One Cover write. True when it completed a cover, now in the cache.
    bool add(const uint8_t* data, size_t len);

private:
    Store&   s_;
    uint32_t key_ = 0;
    size_t   got_ = 0;   // bytes in order so far; the next must start here
    int      slot_ = 0;  // where the cover being received goes
    // shortcut: the oldest cover received is replaced, not the least shown;
    // with 62 slots a replaced album costs one resend from the phone.
    int      next_ = 0;
};

// The reader's own copy: render's, drawn by ui::AlbumArt.
struct Copy {
    uint16_t px[kPixels];
    // The same cover blurred and darkened, made by take(): MEDIA's backdrop
    // for the lyrics (2.35), white text readable on any cover.
    uint16_t blur[kPixels];
    uint32_t key = 0;   // 0: nothing copied yet
    uint32_t gen = 0;   // counts copies, so a widget can tell a new one
    uint32_t want = 0;        // the album key last looked for
    uint32_t index_gen = 0;   // Store::index's generation at that look
};

// Copies the cached cover for album key `want` into `out` if it is not the
// one there already. False when nothing changed, when the cache has no cover
// for `want`, or when the cache changed mid-copy (the next call tries again).
// Any task; a 28.8 kB memcpy, so only on a change.
bool take(const Store& s, uint32_t want, Copy& out);

// `src` (kSide x kSide RGB565) blurred, two box passes of radius 6 each way,
// then darkened to 40 %, into `dst`. They may not be the same buffer.
void blur(const uint16_t* src, uint16_t* dst);

}  // namespace core::media::cover
