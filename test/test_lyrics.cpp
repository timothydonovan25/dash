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

    CASE("at: the last line sung and the two before it, held 5 s after it ends");
    {
        const Sheet& s = cp->sheet;
        CHECK(!at(s, 999).show);                          // before the first line
        View v = at(s, 1000);
        CHECK(v.show && std::strcmp(v.cur, "Freezin'") == 0 && v.prev0[0] == '\0');
        v = at(s, 6000);                                  // in the gap: still held, never blank
        CHECK(v.show && std::strcmp(v.cur, "Freezin'") == 0);
        v = at(s, 9500);                                  // the gap is never kept
        CHECK(std::strcmp(v.cur, "rests his head on a pillow made of concrete") == 0);
        CHECK(std::strcmp(v.prev0, "Freezin'") == 0 && v.prev1[0] == '\0');
        // The last line: no marker after it, so it ends a typical line (4 s,
        // too few lines to measure) after it starts, and holds 5 s more.
        CHECK(s.line_ms == kLineDefaultMs);
        CHECK(at(s, 9000 + 4000 + 4999).show);
        CHECK(!at(s, 9000 + 4000 + 5000).show);
        CHECK(at(s, 1000).show);                          // a seek back moves it back
    }

    CASE("at: a gap marker ends the line; without one the typical line does");
    {
        static Sheet s;
        const uint32_t t[] = {0, 3000, 6000, 9000, 10000, 40000, 43000};
        const char* x[] = {"a", "b", "c", "d", "", "e", "f"};
        s.n = 7;
        for (int i = 0; i < 7; ++i) { s.t_ms[i] = t[i]; std::strcpy(s.text[i], x[i]); }
        s.line_ms = typical_line_ms(s);
        CHECK(s.line_ms == 3000);                         // median of 3, 3, 3, 1, 3
        CHECK(at(s, 14999).show && !at(s, 15000).show);   // "d" ended at its marker (10 s), +5 s
        CHECK(std::strcmp(at(s, 14999).cur, "d") == 0);
        CHECK(at(s, 40000).show);                         // singing again
        CHECK(at(s, 43000 + 3000 + 4999).show && !at(s, 43000 + 3000 + 5000).show);
        s.n = 4;                                          // no marker: "c" to "d" is one line
        CHECK(at(s, 9000 + 3000 + 4999).show && !at(s, 9000 + 3000 + 5000).show);
        s.t_ms[3] = 30000; std::strcpy(s.text[3], "d");   // a long gap with no marker
        CHECK(at(s, 6000 + 3000 + 4999).show && !at(s, 6000 + 3000 + 5000).show);
        CHECK(at(s, 30000).show);
    }

    CASE("at: the next line to preview, and a countdown through a long gap");
    {
        static Sheet s;
        const uint32_t t[] = {12000, 15000, 18000, 19000, 45000, 48000};
        const char* x[] = {"a", "b", "c", "", "d", "e"};
        s.n = 6;
        for (int i = 0; i < 6; ++i) { s.t_ms[i] = t[i]; std::strcpy(s.text[i], x[i]); }
        s.line_ms = typical_line_ms(s);
        View v = at(s, 2000);                             // the intro: 12 s to wait
        CHECK(!v.show && v.wait_ms == 10000 && v.next[0] == '\0');
        v = at(s, 12500);
        CHECK(v.wait_ms == 0 && std::strcmp(v.next, "b") == 0);
        v = at(s, 18500);                                 // "c" ends at 19 s, 26 s before "d"
        CHECK(v.next[0] == '\0' && v.wait_ms == 0);       // no preview over a long gap
        v = at(s, 30000);
        CHECK(v.wait_ms == 15000 && !v.show);
        CHECK(at(s, 19000).wait_ms == 26000 && at(s, 19000).show);   // held, and counting
        v = at(s, 45000);
        CHECK(v.wait_ms == 0 && std::strcmp(v.next, "e") == 0);
        CHECK(at(s, 48000).next[0] == '\0');              // the last line: nothing after
        const uint32_t t2[] = {3000, 8000};               // a short intro: no countdown
        s.n = 2;
        s.t_ms[0] = t2[0]; s.t_ms[1] = t2[1];
        CHECK(at(s, 1000).wait_ms == 0);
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
    CASE("a marked sheet clears at its blank line at once; the flag is filed from R");
    {
        CHECK(feed(f, "R 00000005 3 1"));
        CHECK(feed(f, "E 00000005 0 1000 a"));
        CHECK(feed(f, "E 00000005 1 3000"));
        CHECK(feed(f, "E 00000005 2 20000 b"));
        CHECK(take(*st, *cp) && cp->sheet.key == 5 && cp->sheet.marked);
        CHECK(at(cp->sheet, 2999).show);
        CHECK(!at(cp->sheet, 3000).show);                 // the blank: gone at once
        CHECK(at(cp->sheet, 3000).wait_ms == 17000);      // the countdown still runs
        CHECK(feed(f, "R 00000006 3"));                   // no flag: held as before
        CHECK(feed(f, "E 00000006 0 1000 a"));
        CHECK(feed(f, "E 00000006 1 3000"));
        CHECK(feed(f, "E 00000006 2 20000 b"));
        CHECK(take(*st, *cp) && !cp->sheet.marked);
        CHECK(at(cp->sheet, 3000 + kHoldMs - 1).show && !at(cp->sheet, 3000 + kHoldMs).show);
    }

    return check::report("lyrics");
}
