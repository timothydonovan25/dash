// core::media::cover: the phone's album cover, chunk by chunk.
#include "check.hpp"
#include "core/media/cover.hpp"
#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

using namespace core::media::cover;

namespace {
// One write: header, then `n` bytes of the picture from byte `off` (a
// multiple of kRawUnit, sent in those units), every pixel `v`.
std::vector<uint8_t> chunk(uint32_t k, size_t off, size_t n, uint16_t v) {
    const size_t u = off / kRawUnit;
    std::vector<uint8_t> c = {uint8_t(k), uint8_t(k >> 8), uint8_t(k >> 16), uint8_t(k >> 24),
                              uint8_t(u), uint8_t(u >> 8)};
    for (size_t i = 0; i < n / 2; ++i) { c.push_back(uint8_t(v)); c.push_back(uint8_t(v >> 8)); }
    return c;
}

// A whole cover in the phone's chunk size; true if the last chunk completed it.
bool send(Assembler& a, uint32_t k, uint16_t v) {
    bool done = false;
    for (size_t off = 0; off < kBytes; off += 240) {
        auto c = chunk(k, off, std::min<size_t>(240, kBytes - off), v);
        done = a.add(c.data(), c.size());
    }
    return done;
}
// A JPEG chunk: header, then bytes [off, off+n) of `file`.
std::vector<uint8_t> jchunk(uint32_t k, size_t off, const std::vector<uint8_t>& file, size_t n) {
    const size_t o = off | kJpegFlag;
    const size_t t = file.size();
    std::vector<uint8_t> c = {uint8_t(k), uint8_t(k >> 8), uint8_t(k >> 16), uint8_t(k >> 24),
                              uint8_t(o), uint8_t(o >> 8), uint8_t(t), uint8_t(t >> 8)};
    c.insert(c.end(), file.begin() + long(off), file.begin() + long(off + n));
    return c;
}

// A preview chunk (2.38.6): a JPEG chunk with bit 14 set too.
std::vector<uint8_t> pchunk(uint32_t k, size_t off, const std::vector<uint8_t>& file, size_t n) {
    auto c = jchunk(k, off, file, n);
    c[5] = uint8_t(c[5] | (kPreviewFlag >> 8));
    return c;
}

// The whole file in 244-byte chunks; true if the last chunk completed a cover.
bool send_jpeg(Assembler& a, uint32_t k, const std::vector<uint8_t>& file) {
    bool done = false;
    for (size_t off = 0; off < file.size(); off += 244) {
        auto c = jchunk(k, off, file, std::min<size_t>(244, file.size() - off));
        done = a.add(c.data(), c.size());
    }
    return done;
}

// Stands in for the P4's decoder: "decodes" a file whose first two bytes
// are a pixel value by filling the picture with it, and checks it got the
// whole file (the last byte is 0xD9, as a JPEG's EOI is).
struct FakeDecoder final : Decoder {
    int calls = 0;
    bool fail = false;
    size_t last_len = 0;
    int last_side = 0;
    bool decode(const uint8_t* jpg, size_t len, uint16_t* out, int side) override {
        ++calls;
        last_len = len;
        last_side = side;
        if (fail || len < 3 || jpg[len - 1] != 0xD9) return false;
        const uint16_t v = uint16_t(jpg[0] | (jpg[1] << 8));
        for (size_t i = 0; i < size_t(side) * size_t(side); ++i) out[i] = v;
        return true;
    }
};

std::vector<uint8_t> file_of(size_t n, uint16_t v) {
    std::vector<uint8_t> f(n, 0x55);
    f[0] = uint8_t(v);
    f[1] = uint8_t(v >> 8);
    f[n - 1] = 0xD9;
    return f;
}
}  // namespace

int main() {
    auto store = std::make_unique<Store>();
    auto copy = std::make_unique<Copy>();
    Assembler a(*store);

    CASE("key: empty is none, the rest stable and not 0");
    CHECK(key("") == 0);
    CHECK(key(nullptr) == 0);
    CHECK(key("Fortitude") == key("Fortitude"));
    CHECK(key("Fortitude") != key("Magma"));
    CHECK(key("a") == 0xe40c292cu);   // FNV-1a, as the phone computes it

    CASE("nothing to take before a cover");
    CHECK(!take(*store, 7, *copy));
    CHECK(!take(*store, 0, *copy));

    CASE("a whole cover is cached and taken once");
    CHECK(send(a, 7, 0xF800));
    CHECK(take(*store, 7, *copy));
    CHECK(copy->key == 7);
    CHECK(copy->px[0] == 0xF800 && copy->px[kPixels - 1] == 0xF800);
    CHECK(!take(*store, 7, *copy));
    CHECK(store->index.get().newest == 7);

    CASE("a cover for another album is not taken for this one");
    CHECK(send(a, 9, 0x07E0));
    CHECK(!take(*store, 7, *copy));   // still 7's picture
    CHECK(copy->key == 7);
    CHECK(take(*store, 9, *copy));
    CHECK(copy->key == 9 && copy->px[100] == 0x07E0);

    CASE("back to an album already cached: its cover with nothing sent");
    {
        const uint32_t g = copy->gen;
        CHECK(take(*store, 7, *copy));
        CHECK(copy->key == 7 && copy->px[5] == 0xF800 && copy->gen == g + 1);
    }

    CASE("an album not cached is taken once its cover arrives");
    CHECK(!take(*store, 21, *copy));
    CHECK(!take(*store, 21, *copy));
    CHECK(send(a, 21, 0x001F));
    CHECK(take(*store, 21, *copy) && copy->px[0] == 0x001F);

    CASE("a gap drops the cover until a new start");
    {
        auto c0 = chunk(11, 0, 240, 1);
        auto c2 = chunk(11, 480, 240, 1);
        CHECK(!a.add(c0.data(), c0.size()));
        CHECK(!a.add(c2.data(), c2.size()));
        for (size_t off = 720; off < kBytes; off += 240) {
            auto c = chunk(11, off, std::min<size_t>(240, kBytes - off), 1);
            CHECK(!a.add(c.data(), c.size()));
        }
        CHECK(!take(*store, 11, *copy));
        CHECK(send(a, 11, 1));
        CHECK(take(*store, 11, *copy) && copy->key == 11);
    }

    CASE("a restart mid-cover begins again");
    {
        auto c = chunk(12, 0, 240, 2);
        a.add(c.data(), c.size());
        CHECK(send(a, 13, 3));
        CHECK(take(*store, 13, *copy) && copy->key == 13 && copy->px[0] == 3);
    }

    CASE("a resend of a cached album reuses its slot");
    {
        int before = 0;
        for (uint32_t k : store->index.get().key) before += k != 0;
        CHECK(send(a, 7, 0xF800));
        int after = 0;
        for (uint32_t k : store->index.get().key) after += k != 0;
        CHECK(after == before);
    }

    CASE("full: the oldest cover goes, the rest stay");
    {
        for (uint32_t k = 100; k < 100 + kSlots; ++k) CHECK(send(a, k, uint16_t(k)));
        const Index ix = store->index.get();
        bool has7 = false, has100 = false, hasLast = false;
        for (uint32_t k : ix.key) {
            has7 |= k == 7;
            has100 |= k == 100;
            hasLast |= k == 100 + kSlots - 1;
        }
        CHECK(!has7 && has100 && hasLast);
        CHECK(ix.newest == 100 + kSlots - 1);
        CHECK(take(*store, 150, *copy) && copy->px[0] == 150);
    }

    CASE("the read: newest first, then every key, 252 bytes");
    CHECK(sizeof(Index) == 4 + 4 * kSlots && sizeof(Index) == 252);

    CASE("a slot being refilled is out of the index until whole");
    {
        // 100 is the oldest now: the next new album takes its slot.
        auto c = chunk(999, 0, 240, 9);
        a.add(c.data(), c.size());
        bool has100 = false;
        for (uint32_t k : store->index.get().key) has100 |= k == 100;
        CHECK(!has100);
        CHECK(!take(*store, 100, *copy));
    }

    CASE("blur: a flat cover stays flat, only darker; an edge goes soft");
    {
        auto src = std::make_unique<uint16_t[]>(kPixels);
        auto dst = std::make_unique<uint16_t[]>(kPixels);
        for (size_t i = 0; i < kPixels; ++i) src[i] = 0xFFFF;
        blur(src.get(), dst.get());
        CHECK(dst[0] == dst[kPixels - 1] && dst[5000] == dst[0]);
        CHECK((dst[0] >> 11) == 31 * 3 / 5);
        // Left half black, right half white: the middle is grey now.
        for (size_t i = 0; i < kPixels; ++i) src[i] = (i % kSide) < kSide / 2 ? 0 : 0xFFFF;
        blur(src.get(), dst.get());
        const int mid = dst[60 * kSide + kSide / 2] >> 11;
        CHECK(mid > 0 && mid < 31 * 3 / 5);
        CHECK(dst[60 * kSide] == 0);   // far from the edge, still black
        CHECK(take(*store, 150, *copy) || copy->key == 150);
        CHECK(copy->blur[0] != 0);     // take() made the backdrop too
    }

    CASE("an album change drops the old album's chunks and keeps the new cover");
    {
        auto stp = std::make_unique<Store>();
        auto cpp = std::make_unique<Copy>();
        Store& st = *stp;
        Copy& cp = *cpp;
        Assembler b(st);
        b.want(21);
        // The phone is still mid-way through album 20's cover when the
        // rider skips: every one of its chunks is dropped on arrival.
        for (size_t off = 0; off < kBytes; off += 240) {
            auto c = chunk(20, off, std::min<size_t>(240, kBytes - off), 5);
            CHECK(!b.add(c.data(), c.size()));
        }
        CHECK(!take(st, 21, cp));
        CHECK(b.stale() == (kBytes + 239) / 240);
        CHECK(send(b, 21, 6));
        CHECK(take(st, 21, cp) && cp.key == 21 && cp.px[0] == 6);
    }

    CASE("a skip mid-cover abandons it; a stale chunk inside the new one is ignored");
    {
        auto stp = std::make_unique<Store>();
        auto cpp = std::make_unique<Copy>();
        Store& st = *stp;
        Copy& cp = *cpp;
        Assembler b(st);
        b.want(30);
        auto c0 = chunk(30, 0, 240, 1);
        auto c1 = chunk(30, 240, 240, 1);
        CHECK(!b.add(c0.data(), c0.size()));
        CHECK(!b.add(c1.data(), c1.size()));
        b.want(31);                                  // skipped
        auto late = chunk(30, 480, 240, 1);          // the old cover's next
        CHECK(!b.add(late.data(), late.size()));
        bool done = false;
        for (size_t off = 0; off < kBytes; off += 240) {
            auto c = chunk(31, off, std::min<size_t>(240, kBytes - off), 2);
            done = b.add(c.data(), c.size());
            if (off == 2400) {                      // one more stale one, mid-way
                auto s2 = chunk(30, 720, 240, 1);
                CHECK(!b.add(s2.data(), s2.size()));
            }
        }
        CHECK(done);
        CHECK(take(st, 31, cp) && cp.key == 31 && cp.px[kPixels - 1] == 2);
    }

    CASE("no album known (a new link): any cover, and another key mid-way is ignored");
    {
        auto stp = std::make_unique<Store>();
        auto cpp = std::make_unique<Copy>();
        Store& st = *stp;
        Copy& cp = *cpp;
        Assembler b(st);
        b.want(40);
        b.want(0);
        auto c0 = chunk(41, 0, 240, 3);
        CHECK(!b.add(c0.data(), c0.size()));
        auto other = chunk(42, 240, 240, 3);
        CHECK(!b.add(other.data(), other.size()));   // not a gap in 41's
        bool done = false;
        for (size_t off = 240; off < kBytes; off += 240) {
            auto c = chunk(41, off, std::min<size_t>(240, kBytes - off), 3);
            done = b.add(c.data(), c.size());
        }
        CHECK(done);
        CHECK(take(st, 41, cp) && cp.key == 41);
    }

    CASE("loading: how far the cover in flight is, cleared when whole or lost");
    {
        auto stp = std::make_unique<Store>();
        Store& st = *stp;
        Assembler b(st);
        CHECK(st.loading.get().key == 0);
        size_t off = 0;
        for (; off < kBytes / 2; off += 240) {
            auto c = chunk(70, off, 240, 1);
            b.add(c.data(), c.size());
        }
        Loading l = st.loading.get();
        CHECK(l.key == 70 && l.permille >= 495 && l.permille <= 505);
        for (; off < kBytes; off += 240) {
            auto c = chunk(70, off, std::min<size_t>(240, kBytes - off), 1);
            b.add(c.data(), c.size());
        }
        CHECK(st.loading.get().key == 0);             // whole: no bar
        auto c0 = chunk(71, 0, 240, 1);
        auto gap = chunk(71, 960, 240, 1);
        b.add(c0.data(), c0.size());
        CHECK(st.loading.get().key == 71 && st.loading.get().permille == 240 * 1000 / kBytes);
        b.add(gap.data(), gap.size());
        CHECK(st.loading.get().key == 0);             // lost: no bar
        b.add(c0.data(), c0.size());
        b.want(72);                                   // skipped past
        CHECK(st.loading.get().key == 0);
        auto cp = std::make_unique<Copy>();
        b.want(0);
        b.add(c0.data(), c0.size());
        take(st, 71, *cp);
        CHECK(cp->loading.key == 71);                 // take() hands it to render
    }

    CASE("junk is refused");
    {
        auto odd = chunk(14, 0, 240, 0);
        CHECK(!a.add(odd.data(), odd.size() - 1));   // half a pixel
        auto over = chunk(14, kBytes - 4, 8, 0);
        CHECK(!a.add(over.data(), over.size()));
        auto zero = chunk(0, 0, 240, 0);
        CHECK(!a.add(zero.data(), zero.size()));
        CHECK(!a.add(odd.data(), kHeader));
        CHECK(!a.add(nullptr, 0));
    }
    CASE("JPEG: refused with no decoder");
    {
        CHECK(!a.jpeg());
        auto f = file_of(1000, 0x1234);
        CHECK(!send_jpeg(a, 50, f));
        CHECK(a.bad() == 1);
    }

    CASE("JPEG: a whole file is decoded once and shown");
    {
        auto stp = std::make_unique<Store>();
        auto cpp = std::make_unique<Copy>();
        Store& st = *stp;
        Copy& cp = *cpp;
        FakeDecoder dec;
        std::vector<uint8_t> buf(kJpegMax);
        Assembler b(st, Jpeg{&dec, buf.data(), buf.size()});
        CHECK(b.jpeg());
        b.want(60);
        auto f = file_of(5000, 0xF800);
        CHECK(send_jpeg(b, 60, f));
        CHECK(dec.calls == 1 && dec.last_len == 5000);
        CHECK(b.decoded() == 1 && b.bad() == 0);
        CHECK(take(st, 60, cp) && cp.key == 60 && cp.px[0] == 0xF800 && cp.px[kPixels - 1] == 0xF800);
        CHECK(holds(st.index.get(), 60) && !holds(st.index.get(), 0));   // cached like a raw one

        CASE("JPEG: a file that does not decode leaves the old cover shown");
        dec.fail = true;
        b.want(61);
        CHECK(!send_jpeg(b, 61, file_of(3000, 0x07E0)));
        CHECK(b.bad() == 1);
        CHECK(!take(st, 61, cp) && cp.key == 60);
        dec.fail = false;

        CASE("JPEG: a raw cover still works beside it, and the next JPEG after");
        CHECK(send(b, 61, 0x001F));
        CHECK(take(st, 61, cp) && cp.key == 61 && cp.px[5] == 0x001F);
        b.want(62);
        CHECK(send_jpeg(b, 62, file_of(244 * 3, 0x0F0F)));   // ends on a chunk edge
        CHECK(take(st, 62, cp) && cp.key == 62 && cp.px[9] == 0x0F0F);
        CHECK(holds(st.index.get(), 60) && holds(st.index.get(), 61) && holds(st.index.get(), 62));

        CASE("JPEG: bigger than the buffer is refused at its first chunk");
        auto st2p = std::make_unique<Store>();
        Store& st2 = *st2p;
        std::vector<uint8_t> small(2000);
        Assembler c(st2, Jpeg{&dec, small.data(), small.size()});
        const int before = dec.calls;
        CHECK(!send_jpeg(c, 70, file_of(2001, 1)));
        CHECK(c.bad() == 1 && dec.calls == before);
        CHECK(send_jpeg(c, 70, file_of(2000, 1)));

        CASE("JPEG: a gap drops it; a skipped album's chunks are dropped");
        b.want(63);
        auto g = file_of(1000, 2);
        auto g0 = jchunk(63, 0, g, 244);
        auto g2 = jchunk(63, 488, g, 244);
        CHECK(!b.add(g0.data(), g0.size()));
        CHECK(!b.add(g2.data(), g2.size()));
        const int calls = dec.calls;
        for (size_t off = 732; off < 1000; off += 244) {
            auto x = jchunk(63, off, g, std::min<size_t>(244, 1000 - off));
            CHECK(!b.add(x.data(), x.size()));
        }
        CHECK(dec.calls == calls);
        const uint32_t stale = b.stale();
        auto old = jchunk(62, 0, g, 244);
        CHECK(!b.add(old.data(), old.size()));
        CHECK(b.stale() == stale + 1);

        CASE("JPEG: a raw chunk inside a JPEG cover does not break it");
        b.want(64);
        auto h = file_of(600, 3);
        auto h0 = jchunk(64, 0, h, 244);
        CHECK(!b.add(h0.data(), h0.size()));
        auto r = chunk(64, 240, 240, 9);
        CHECK(!b.add(r.data(), r.size()));
        auto h1 = jchunk(64, 244, h, 244);
        auto h2 = jchunk(64, 488, h, 112);
        CHECK(!b.add(h1.data(), h1.size()));
        CHECK(b.add(h2.data(), h2.size()));
        CHECK(take(st, 64, cp) && cp.key == 64 && cp.px[0] == 3);

        CASE("JPEG: a chunk that runs past its own length is refused");
        auto bad = file_of(300, 4);
        auto b0 = jchunk(65, 0, bad, 244);
        b.want(65);
        CHECK(!b.add(b0.data(), b0.size()));
        std::vector<uint8_t> past = jchunk(65, 244, bad, 56);
        past.insert(past.end(), 10, 0);              // 66 bytes where 56 are left
        CHECK(!b.add(past.data(), past.size()));
        CHECK(b.bad() == 2);
    }
    CASE("preview: 16 px raw into its own slot, never the cache, then the full one");
    {
        auto stp = std::make_unique<Store>();
        auto cpp = std::make_unique<Copy>();
        Store& st = *stp;
        Copy& cp = *cpp;
        FakeDecoder dec;
        std::vector<uint8_t> buf(kJpegMax);
        Assembler b(st, Jpeg{&dec, buf.data(), buf.size()});
        b.want(70);
        std::vector<uint8_t> pf(kPreviewBytes);
        for (size_t i = 0; i < pf.size(); i += 2) { pf[i] = 0x1F; pf[i + 1] = 0x00; }   // blue
        auto c0 = pchunk(70, 0, pf, 244), c1 = pchunk(70, 244, pf, 244), c2 = pchunk(70, 488, pf, 24);
        CHECK(!b.add(c0.data(), c0.size()) && !b.add(c1.data(), c1.size()));
        CHECK(!b.add(c2.data(), c2.size()));          // whole, but not a cover in the cache
        CHECK(dec.calls == 0 && b.previews() == 1);
        CHECK(!holds(st.index.get(), 70));
        CHECK(!take(st, 70, cp));                     // no cover yet...
        CHECK(cp.pre_key == 70 && cp.pre[0] == 0x001F && cp.pre[kPreviewPixels - 1] == 0x001F);
        CHECK(send_jpeg(b, 70, file_of(4000, 0xF800)));   // ...then the full one
        CHECK(take(st, 70, cp) && cp.px[0] == 0xF800);

        // A preview between a full JPEG's chunks leaves the full one whole.
        b.want(71);
        auto ff = file_of(1000, 0x07E0);
        auto j0 = jchunk(71, 0, ff, 244);
        CHECK(!b.add(j0.data(), j0.size()));
        for (size_t off = 0; off < kPreviewBytes; off += 244) {
            auto c = pchunk(71, off, pf, std::min<size_t>(244, kPreviewBytes - off));
            b.add(c.data(), c.size());
        }
        CHECK(b.previews() == 2);
        for (size_t off = 244; off < 1000; off += 244) {
            auto c = jchunk(71, off, ff, std::min<size_t>(244, 1000 - off));
            b.add(c.data(), c.size());
        }
        CHECK(holds(st.index.get(), 71));
        // Another album's preview is dropped like its chunks; a wrong size too.
        auto p1 = pchunk(99, 0, pf, 244);
        CHECK(!b.add(p1.data(), p1.size()));
        std::vector<uint8_t> small(100, 0);
        auto p2 = pchunk(71, 0, small, 100);
        CHECK(!b.add(p2.data(), p2.size()) && b.previews() == 2);
    }

    return check::report("cover");
}
