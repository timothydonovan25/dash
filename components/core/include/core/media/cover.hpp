// Album covers from the phone (§11.1.2, the Cover characteristic).
//
// The phone sends the current album's cover as raw RGB565 pixels, already
// cut to the MEDIA screen's 208x208 tile, so the dash decodes nothing. Each
// write is one chunk:
//
//     key  u32 LE   key() of the album the cover belongs to
//     off  u16 LE   offset of these pixels in the picture, in 4-byte units
//                   (2.37.1: 86,528 bytes would not fit under bit 15)
//     px   ...      RGB565 pixels, little-endian, row-major
//
// A cover is whole when its 86,528 bytes have arrived in order. One out of
// order (a write lost to a full buffer) drops that cover until the phone
// starts another at offset 0; the album then shows none.
//
// The key ties a picture to the album text the dash already holds (`L`), so
// a cover still arriving for the last album is never shown under the new one.
//
// JPEG covers (protocol 3, docs/ble-protocol.md §5.1). Bit 15 of `off` set
// marks a JPEG chunk, which carries one more field:
//
//     key  u32 LE
//     off  u16 LE   0x8000 | byte offset in the JPEG file
//     len  u16 LE   the whole file's size
//     data ...      the file's bytes
//
// The file is gathered in a buffer the caller owns (DMA-capable on the P4)
// and handed to a Decoder when whole: the P4's hardware JPEG decoder on the
// device (services/src/cover_jpeg.cpp), a fake in the host tests. The decode
// runs on the task that calls add(), so the Store keeps its one writer. A
// JPEG that does not decode is dropped like a cover with a gap. With no
// Decoder, JPEG chunks are refused and the dash advertises protocol 2.
//
// Previews (protocol 5, 2.38.6, docs/ble-protocol.md §5.3). Bits 15 and 14
// of `off` both set mark a chunk of the same cover at kPreviewSide x
// kPreviewSide, raw RGB565 (512 bytes, 3 writes), sent first so MEDIA shows
// the album's colours long before the full picture. Same fields as a JPEG
// chunk (`off` a byte offset, `len` 512). Raw, not JPEG: the P4's decoder
// timed out on a 32 px file. Gathered straight into its own two-buffer
// slot, not the cache.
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

// A multiple of 8, or the P4's JPEG decoder refuses the picture (2.37.2).
inline constexpr int    kSide   = 208;                 // MEDIA's art tile, drawn 1:1
inline constexpr size_t kPixels = static_cast<size_t>(kSide) * kSide;
inline constexpr size_t kBytes  = kPixels * 2;         // 86,528
inline constexpr size_t kRawUnit = 4;                  // raw `off` counts these
inline constexpr size_t kHeader = 6;
inline constexpr size_t kJpegHeader = 8;
inline constexpr uint16_t kJpegFlag = 0x8000;
inline constexpr size_t kJpegMax = 16384;              // the phone's limit
inline constexpr uint16_t kPreviewFlag = 0x4000;       // with kJpegFlag
inline constexpr int    kPreviewSide = 16;
inline constexpr size_t kPreviewPixels = static_cast<size_t>(kPreviewSide) * kPreviewSide;
inline constexpr size_t kPreviewBytes = kPreviewPixels * 2;   // 512

// FNV-1a over the album's bytes as `Media::album` holds them. 0 is "no
// cover" and is what an empty album gets; a hash of 0 becomes 1.
uint32_t key(const char* album);

// Covers kept, so an album played again shows its cover at once and the
// phone, told by a read of Cover which keys are here, does not send it again.
// 62 x 86.5 kB = 5.4 MB of PSRAM. 62 keys and the newest make a 252-byte
// read, one ATT response at the 256 MTU (255 bytes): a 484-byte long read
// took the phone 11 s, and its writes queued behind it.
inline constexpr int kSlots = 62;

// Which key each slot holds (0: empty, or being filled), and the newest whole
// cover. Also exactly the Cover read's bytes, little-endian.
struct Index {
    uint32_t newest = 0;
    uint32_t key[kSlots] = {};
};
// Whether the cache holds a whole cover for album key k (0: never).
bool holds(const Index& ix, uint32_t k);
static_assert(sizeof(Index) <= 255 - 3, "the Cover read must fit one ATT response at MTU 256");

// The cached pictures, in PSRAM (main/wiring.cpp). One writer, through
// Assembler: the NimBLE host task, which runs the Cover write callback. It
// publishes a slot's key as 0 before it writes there, so a reader that sees
// the index change during its copy knows the copy may be torn (take()).
// The cover coming in now (2.37.3): MEDIA's loading bar. key 0: none.
struct Loading {
    uint32_t key = 0;
    uint16_t permille = 0;   // of the cover's bytes, in order so far
};

// Which preview buffer is whole, for which album (key 0: none yet).
struct PreviewShown {
    uint32_t key = 0;
    uint8_t  buf = 0;
};

struct Store {
    uint16_t px[kSlots][kPixels];
    Published<Index> index;
    Published<Loading> loading;
    // The preview (2.38.6): two pictures, one shown while the other fills.
    uint16_t pre_px[2][kPreviewPixels];
    Published<PreviewShown> preview;
};

// Turns one whole JPEG file into a `side` x `side` RGB565 picture (the same
// little-endian pixels a raw cover carries): kSide, or kPreviewSide for a
// preview. False if it cannot: wrong size, a format the decoder refuses, a
// timeout.
class Decoder {
public:
    virtual bool decode(const uint8_t* jpg, size_t len, uint16_t* out, int side) = 0;
protected:
    ~Decoder() = default;
};

// Where JPEG files are gathered. buf holds at least cap bytes; cap is at
// most kJpegMax that the phone may send. All null: raw covers only.
struct Jpeg {
    Decoder* dec = nullptr;
    uint8_t* buf = nullptr;
    size_t   cap = 0;
};

class Assembler {
public:
    explicit Assembler(Store& s, Jpeg j = {}) : s_(s), j_(j) {}
    // One Cover write. True when it completed a cover, now in the cache.
    bool add(const uint8_t* data, size_t len);

    // Whether JPEG chunks are taken (a Decoder and a buffer were given).
    bool jpeg() const { return j_.dec && j_.buf && j_.cap; }

    // The album the dash is on now: key() of Feed's `L`, 0 for none known
    // (a new link: then any cover is taken, as before). Same task as add().
    void want(uint32_t k);
    uint32_t wanted() const { return want_; }
    // Chunks dropped because they were for another album, since boot.
    uint32_t stale() const { return stale_; }
    // JPEG covers decoded, and JPEG files refused (too big, no decoder, or
    // the decoder failed), since boot.
    uint32_t decoded() const { return decoded_; }
    uint32_t bad() const { return bad_; }
    // Previews shown, since boot.
    uint32_t previews() const { return previews_; }

private:
    bool add_preview(uint32_t k, size_t off, size_t total, const uint8_t* p, size_t n);
    bool add_chunk(const uint8_t* data, size_t len);
    bool add_jpeg(uint32_t k, size_t off, size_t total, const uint8_t* p, size_t n);
    void publish_loading();   // the cover in flight, only when it moved
    Loading shown_{};
    int  claim(uint32_t k);   // the slot a cover for k goes in, out of the index
    bool commit();            // the cover in slot_ whole: into the index

    Store&   s_;
    Jpeg     j_;
    uint32_t key_ = 0;
    size_t   got_ = 0;   // bytes in order so far; the next must start here
    int      slot_ = 0;  // where the cover being received goes
    // shortcut: the oldest cover received is replaced, not the least shown;
    // with 62 slots a replaced album costs one resend from the phone.
    int      next_ = 0;
    size_t   total_ = 0; // JPEG: the file's size; 0 while the cover is raw
    uint32_t want_ = 0;
    uint32_t stale_ = 0;
    uint32_t decoded_ = 0;
    uint32_t bad_ = 0;
    uint32_t pkey_ = 0;      // the preview being gathered; 0 none
    size_t   pgot_ = 0;
    uint8_t  pfill_ = 1;     // its buffer: never the shown one
    uint32_t previews_ = 0;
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
    Loading  loading{};       // Store::loading, copied by every take()
    // The newest preview (2.38.6), whatever album: AlbumArt checks the key.
    uint16_t pre[kPreviewPixels];
    uint32_t pre_key = 0;
    uint32_t pre_gen = 0;     // Store::preview's generation copied
};

// Copies the cached cover for album key `want` into `out` if it is not the
// one there already. False when nothing changed, when the cache has no cover
// for `want`, or when the cache changed mid-copy (the next call tries again).
// Any task; a 28.8 kB memcpy, so only on a change.
bool take(const Store& s, uint32_t want, Copy& out);

// `src` (kSide x kSide RGB565) blurred, two box passes of radius 2 each way,
// then darkened to 60 % (2.37.2; radius 3 and 40 % before), into `dst`. They may not be the same buffer.
void blur(const uint16_t* src, uint16_t* dst);

}  // namespace core::media::cover
