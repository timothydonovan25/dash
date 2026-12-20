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
    CHECK(!take(*store, *copy));

    CASE("a whole cover is shown and taken once");
    CHECK(send(a, 7, 0xF800));
    CHECK(take(*store, *copy));
    CHECK(copy->key == 7);
    CHECK(copy->px[0] == 0xF800 && copy->px[kPixels - 1] == 0xF800);
    CHECK(!take(*store, *copy));

    CASE("the next cover replaces it");
    CHECK(send(a, 9, 0x07E0));
    CHECK(take(*store, *copy));
    CHECK(copy->key == 9 && copy->px[100] == 0x07E0);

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
        CHECK(!take(*store, *copy));
        CHECK(copy->key == 9);
        CHECK(send(a, 11, 1));
        CHECK(take(*store, *copy) && copy->key == 11);
    }

    CASE("a restart mid-cover begins again");
    {
        auto c = chunk(12, 0, 240, 2);
        a.add(c.data(), c.size());
        CHECK(send(a, 13, 3));
        CHECK(take(*store, *copy) && copy->key == 13 && copy->px[0] == 3);
    }

    CASE("an album change drops the old album's chunks and keeps the new cover");
    {
        Store st;
        Copy cp;
        Assembler b(st);
        b.want(21);
        // The phone is still mid-way through album 20's cover when the
        // rider skips: every one of its chunks is dropped on arrival.
        for (size_t off = 0; off < kBytes; off += 240) {
            auto c = chunk(20, off, 240, 5);
            CHECK(!b.add(c.data(), c.size()));
        }
        CHECK(!take(st, cp));
        CHECK(b.stale() == kBytes / 240);
        CHECK(send(b, 21, 6));
        CHECK(take(st, cp) && cp.key == 21 && cp.px[0] == 6);
    }

    CASE("a skip mid-cover abandons it; a stale chunk inside the new one is ignored");
    {
        Store st;
        Copy cp;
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
            auto c = chunk(31, off, 240, 2);
            done = b.add(c.data(), c.size());
            if (off == 2400) {                      // one more stale one, mid-way
                auto s2 = chunk(30, 720, 240, 1);
                CHECK(!b.add(s2.data(), s2.size()));
            }
        }
        CHECK(done);
        CHECK(take(st, cp) && cp.key == 31 && cp.px[kPixels - 1] == 2);
    }

    CASE("no album known (a new link): any cover, and another key mid-way is ignored");
    {
        Store st;
        Copy cp;
        Assembler b(st);
        b.want(40);
        b.want(0);
        auto c0 = chunk(41, 0, 240, 3);
        CHECK(!b.add(c0.data(), c0.size()));
        auto other = chunk(42, 240, 240, 3);
        CHECK(!b.add(other.data(), other.size()));   // not a gap in 41's
        bool done = false;
        for (size_t off = 240; off < kBytes; off += 240) {
            auto c = chunk(41, off, 240, 3);
            done = b.add(c.data(), c.size());
        }
        CHECK(done);
        CHECK(take(st, cp) && cp.key == 41);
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
