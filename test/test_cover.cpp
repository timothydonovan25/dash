// core::media::cover: the phone's album cover, chunk by chunk.
#include "check.hpp"
#include "core/media/cover.hpp"
#include <cstring>
#include <memory>
#include <vector>

using namespace core::media::cover;

namespace {
// One write: header, then `n` bytes of the picture from `off`, every pixel `v`.
std::vector<uint8_t> chunk(uint32_t k, size_t off, size_t n, uint16_t v) {
    std::vector<uint8_t> c = {uint8_t(k), uint8_t(k >> 8), uint8_t(k >> 16), uint8_t(k >> 24),
                              uint8_t(off), uint8_t(off >> 8)};
    for (size_t i = 0; i < n / 2; ++i) { c.push_back(uint8_t(v)); c.push_back(uint8_t(v >> 8)); }
    return c;
}

// A whole cover in the phone's chunk size; true if the last chunk completed it.
bool send(Assembler& a, uint32_t k, uint16_t v) {
    bool done = false;
    for (size_t off = 0; off < kBytes; off += 240) {
        auto c = chunk(k, off, 240, v);
        done = a.add(c.data(), c.size());
    }
    return done;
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
            auto c = chunk(11, off, 240, 1);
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
        CHECK((dst[0] >> 11) == 31 * 2 / 5);
        // Left half black, right half white: the middle is grey now.
        for (size_t i = 0; i < kPixels; ++i) src[i] = (i % kSide) < kSide / 2 ? 0 : 0xFFFF;
        blur(src.get(), dst.get());
        const int mid = dst[60 * kSide + kSide / 2] >> 11;
        CHECK(mid > 0 && mid < 31 * 2 / 5);
        CHECK(dst[60 * kSide] == 0);   // far from the edge, still black
        CHECK(take(*store, 150, *copy) || copy->key == 150);
        CHECK(copy->blur[0] != 0);     // take() made the backdrop too
    }

    CASE("junk is refused");
    {
        auto odd = chunk(14, 1, 240, 0);
        CHECK(!a.add(odd.data(), odd.size()));
        auto over = chunk(14, kBytes - 2, 4, 0);
        CHECK(!a.add(over.data(), over.size()));
        auto zero = chunk(0, 0, 240, 0);
        CHECK(!a.add(zero.data(), zero.size()));
        CHECK(!a.add(odd.data(), kHeader));
        CHECK(!a.add(nullptr, 0));
    }
    return check::report("cover");
}
