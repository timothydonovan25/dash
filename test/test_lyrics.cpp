// core::media::lyrics: the phone's whole lyric sheet, filed line by line.
#include "check.hpp"
#include "core/media/lyrics.hpp"
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

using namespace core::media::lyrics;

namespace {
bool feed(Filer& f, const std::string& s) {
    return f.line(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}
std::string hex(uint32_t k) {
    char b[12];
    std::snprintf(b, sizeof b, "%08x", static_cast<unsigned>(k));
    return b;
}
}  // namespace

int main() {
    auto st = std::make_unique<Store>();
    auto cp = std::make_unique<Copy>();
    Filer f(*st);
    const uint32_t k = key("Even Flow", "Ten");

    CASE("key: title and album, as the dash holds them; 0 without a title");
    {
        CHECK(k != 0);
        CHECK(k == 0x1ccfa5afu);   // backpack LyricSheetTest pins the same
        CHECK(key("Even Flow", "Ten") == k);
        CHECK(key("Even Flow", "Vs.") != k);
        CHECK(key("", "Ten") == 0 && key(nullptr, "Ten") == 0);
        CHECK(key("Even Flow", "") != 0);
    }

    CASE("a sheet is filed in order and published whole; other lines are not ours");
    {
        CHECK(!feed(f, "T Even Flow"));
        CHECK(!feed(f, "Y a line"));
        CHECK(feed(f, "R " + hex(k) + " 3"));
        CHECK(feed(f, "E " + hex(k) + " 0 1000 Freezin'"));
        CHECK(!take(*st, *cp) || cp->sheet.key != k);   // not whole yet
        CHECK(feed(f, "E " + hex(k) + " 1 5000"));        // a gap: no text
        CHECK(feed(f, "E " + hex(k) + " 2 9000 rests his head on a pillow made of concrete\r\n"));
        CHECK(take(*st, *cp));
        CHECK(cp->sheet.key == k && cp->sheet.n == 3);
        CHECK(cp->sheet.t_ms[2] == 9000);
        CHECK(std::strcmp(cp->sheet.text[0], "Freezin'") == 0);
        CHECK(cp->sheet.text[1][0] == '\0');
        CHECK(std::strcmp(cp->sheet.text[2], "rests his head on a pillow made of concrete") == 0);
        CHECK(!take(*st, *cp));                           // nothing new
        CHECK(f.sheets() == 1);
    }

    CASE("at: the line due at the song's position, the two before it, the 15 s rule");
    {
        const Sheet& s = cp->sheet;
        CHECK(!at(s, 999, 15000).show);                   // before the first line
        View v = at(s, 1000, 15000);
        CHECK(v.show && std::strcmp(v.cur, "Freezin'") == 0 && v.prev0[0] == '\0');
        v = at(s, 6000, 15000);                           // the gap: blank, Freezin' above
        CHECK(v.show && v.cur[0] == '\0' && std::strcmp(v.prev0, "Freezin'") == 0);
        v = at(s, 9500, 15000);                           // the gap is never kept
        CHECK(std::strcmp(v.prev0, "Freezin'") == 0 && v.prev1[0] == '\0');
        CHECK(at(s, 9000 + 14999, 15000).show);
        CHECK(!at(s, 9000 + 15000, 15000).show);          // long past the last line
        CHECK(at(s, 1000, 15000).show);                   // a seek back moves it back
    }

    CASE("a line out of order, or another track's, drops the sheet until the next R");
    {
        const uint32_t k2 = key("Alive", "Ten");
        CHECK(feed(f, "R " + hex(k2) + " 2"));
        CHECK(feed(f, "E " + hex(k) + " 0 1 stale"));     // the track skipped past
        CHECK(feed(f, "E " + hex(k2) + " 1 2000 out of order"));
        CHECK(feed(f, "E " + hex(k2) + " 0 1000 too late"));
        CHECK(!take(*st, *cp) && cp->sheet.key == k);     // still the old whole one
        CHECK(f.dropped() == 3);
        CHECK(feed(f, "R " + hex(k2) + " 2"));
        CHECK(feed(f, "E " + hex(k2) + " 0 1000 Son"));
        CHECK(feed(f, "E " + hex(k2) + " 1 2000 she said"));
        CHECK(take(*st, *cp) && cp->sheet.key == k2 && cp->sheet.n == 2);
    }

    CASE("no lyrics: R with 0 is an empty sheet for that track; junk is refused");
    {
        const uint32_t k3 = key("Black", "Ten");
        CHECK(feed(f, "R " + hex(k3) + " 0"));
        CHECK(take(*st, *cp) && cp->sheet.key == k3 && cp->sheet.n == 0);
        CHECK(!at(cp->sheet, 5000, 15000).show);
        const uint32_t before = f.dropped();
        CHECK(feed(f, "R zz 3"));
        CHECK(feed(f, "R 00000000 3"));
        CHECK(feed(f, "E " + hex(k3) + " x 1 a"));
        CHECK(f.dropped() == before + 3);
        CHECK(!feed(f, "Rx"));                            // not an R line
    }

    CASE("more lines than kept: the first kMaxLines, then whole");
    {
        const uint32_t k4 = key("Long", "Song");
        CHECK(feed(f, "R " + hex(k4) + " 500"));
        for (int i = 0; i < kMaxLines; ++i) {
            feed(f, "E " + hex(k4) + " " + std::to_string(i) + " " + std::to_string(i * 1000) + " l");
        }
        CHECK(take(*st, *cp) && cp->sheet.key == k4 && cp->sheet.n == kMaxLines);
    }

    CASE("a sheet filed while render copies is not taken torn");
    {
        // Two sheets in a row: the second goes into the buffer the first was
        // not, so the one render last saw is never written under it.
        const uint32_t a = key("A", "x"), b = key("B", "x");
        feed(f, "R " + hex(a) + " 0");
        feed(f, "R " + hex(b) + " 0");
        CHECK(take(*st, *cp) && cp->sheet.key == b);
    }
    return check::report("lyrics");
}
