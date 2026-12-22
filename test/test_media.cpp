#include "check.hpp"
#include "core/media/feed.hpp"
#include "core/media/cover.hpp"

#include <cstring>
#include <string>

using namespace core::media;
using core::state::Media;

namespace {
char feed(Media& m, const std::string& line, uint32_t now) {
    return apply_line(m, reinterpret_cast<const uint8_t*>(line.data()),
                      line.size(), now);
}
}  // namespace

int main() {
    CASE("each text tag lands in its own field");
    {
        Media m;
        CHECK(feed(m, "T The Devil In I", 100) == 'T');
        CHECK(feed(m, "A Slipknot\n", 101) == 'A');
        CHECK(feed(m, "L .5: The Gray Chapter", 102) == 'L');
        CHECK(feed(m, "Y Undo these chains", 103) == 'Y');
        CHECK(std::strcmp(m.title, "The Devil In I") == 0);
        CHECK(std::strcmp(m.artist, "Slipknot") == 0);
        CHECK(std::strcmp(m.album, ".5: The Gray Chapter") == 0);
        CHECK(std::strcmp(m.lyric, "Undo these chains") == 0);
        CHECK(m.updated_ms == 103);
        CHECK(m.src == kSrcPhone);
    }

    CASE("a new title stamps its time; the volume's first value is no change");
    {
        Media m;
        feed(m, "T One", 500);
        CHECK(m.title_at_ms == 500);
        feed(m, "T One", 900);                 // the same title: no new stamp
        CHECK(m.title_at_ms == 500);
        feed(m, "T Two", 1200);
        CHECK(m.title_at_ms == 1200);
        CHECK(m.volume_pct == 0xFF);
        CHECK(feed(m, "O 40", 1300) == 'O');
        CHECK(m.volume_pct == 40 && m.volume_at_ms == 0);
        feed(m, "O 40", 1400);
        CHECK(m.volume_at_ms == 0);
        feed(m, "O 47", 1500);
        CHECK(m.volume_pct == 47 && m.volume_at_ms == 1500);
        feed(m, "O 250", 1600);                // clamped
        CHECK(m.volume_pct == 100);
        CHECK(feed(m, "O", 1700) == 0 && feed(m, "O x", 1700) == 0);
        CHECK(m.volume_pct == 100);
    }

    CASE("the separator space is optional and CRLF is stripped");
    {
        Media m;
        feed(m, "TFoo\r\n", 1);
        CHECK(std::strcmp(m.title, "Foo") == 0);
    }

    CASE("unknown tags and empty writes are ignored, not applied");
    {
        Media m;
        CHECK(feed(m, "Q whatever", 5) == 0);
        CHECK(feed(m, "", 5) == 0);
        CHECK(feed(m, "\n", 5) == 0);
        CHECK(m.updated_ms == 0);
        CHECK(m.src == kSrcNone);
    }

    CASE("a 300-byte title is cut to the buffer and terminated");
    {
        Media m;
        feed(m, "T " + std::string(300, 'x'), 1);
        CHECK(std::strlen(m.title) == sizeof(m.title) - 1);
    }

    CASE("a cut never ends inside a UTF-8 character");
    {
        // 58 ASCII bytes then a 3-byte character: only 1 byte of it fits.
        Media m;
        feed(m, "T " + std::string(58, 'a') + "\xE2\x82\xAC", 1);
        CHECK(std::strlen(m.title) == 58);
        // Exactly fitting is kept whole.
        Media n;
        feed(n, "T " + std::string(56, 'a') + "\xE2\x82\xAC", 1);
        CHECK(std::strlen(n.title) == 59);
    }

    CASE("an embedded NUL ends the field");
    {
        Media m;
        const uint8_t raw[] = {'A', ' ', 'a', 'b', 0, 'c'};
        apply_line(m, raw, sizeof(raw), 1);
        CHECK(std::strcmp(m.artist, "ab") == 0);
    }

    CASE("a new title resets the clock and clears the old lyric");
    {
        Media m;
        feed(m, "T One", 10);
        feed(m, "D 200000", 11);
        feed(m, "P 50000", 12);
        feed(m, "Y line of song one", 13);
        feed(m, "T Two", 500);
        CHECK(m.position_ms == 0);
        CHECK(m.duration_ms == 0);
        CHECK(m.position_at_ms == 500);
        CHECK(m.lyric[0] == '\0');
        CHECK(m.lyric_prev[0][0] == '\0');
    }

    CASE("each new lyric line pushes the last one into the history");
    {
        Media m;
        feed(m, "T One", 10);
        feed(m, "S 1", 10);
        feed(m, "P 0", 10);
        feed(m, "Y first", 1010);
        CHECK(m.lyric_pos_ms == 1000);   // a second into the song
        feed(m, "Y second", 2010);
        CHECK(std::strcmp(m.lyric_prev[0], "first") == 0 && m.lyric_prev[1][0] == '\0');
        feed(m, "Y second", 3010);   // the chorus line sung twice: both kept
        CHECK(std::strcmp(m.lyric, "second") == 0);
        CHECK(std::strcmp(m.lyric_prev[0], "second") == 0);
        CHECK(std::strcmp(m.lyric_prev[1], "first") == 0);
        CHECK(m.lyric_pos_ms == 3000);
        feed(m, "Y third", 4010);
        CHECK(std::strcmp(m.lyric_prev[0], "second") == 0);
        feed(m, "Y", 5010);          // a gap: shown blank, "third" kept
        CHECK(m.lyric[0] == '\0' && std::strcmp(m.lyric_prev[0], "third") == 0);
        feed(m, "Y fourth", 6010);   // the blank is not kept
        CHECK(std::strcmp(m.lyric_prev[0], "third") == 0);
        CHECK(std::strcmp(m.lyric_prev[1], "second") == 0);
        feed(m, "T Two", 7010);
        CHECK(m.lyric[0] == '\0' && m.lyric_prev[0][0] == '\0' && m.lyric_prev[1][0] == '\0');
    }

    CASE("the same title resent is a liveness beat, not a track change");
    {
        Media m;
        feed(m, "T One", 10);
        feed(m, "P 50000", 12);
        feed(m, "Y kept", 13);
        feed(m, "T One", 900);
        CHECK(m.position_ms == 50000);
        CHECK(m.position_at_ms == 12);
        CHECK(std::strcmp(m.lyric, "kept") == 0);
    }

    CASE("pausing folds the played time into the anchor");
    {
        Media m;
        feed(m, "S 1", 1000);
        feed(m, "P 0", 1000);
        feed(m, "S 2", 4000);
        CHECK(m.state == 2);
        CHECK(m.position_ms == 3000);
        CHECK(m.position_at_ms == 4000);
        // Resuming restarts the anchor, so the pause is not counted.
        feed(m, "S 1", 9000);
        CHECK(m.position_ms == 3000);
        CHECK(m.position_at_ms == 9000);
    }

    CASE("S 1 resent while playing does not throw away elapsed time");
    {
        Media m;
        feed(m, "S 1", 1000);
        feed(m, "P 0", 1000);
        feed(m, "S 1", 6000);
        CHECK(m.position_at_ms == 1000);
        CHECK(m.position_ms == 0);
    }

    CASE("an out-of-range state is rejected");
    {
        Media m;
        CHECK(feed(m, "S 7", 1) == 0);
        CHECK(feed(m, "S", 1) == 0);
        CHECK(m.state == 0);
    }

    CASE("D and P parse digits and saturate instead of wrapping");
    {
        Media m;
        feed(m, "D 215000ms", 1);
        CHECK(m.duration_ms == 215000);
        feed(m, "P 99999999999999", 1);
        CHECK(m.position_ms == UINT32_MAX);
        feed(m, "D junk", 1);
        CHECK(m.duration_ms == 0);
    }

    CASE("a line at t=0 still marks media as present");
    {
        Media m;
        feed(m, "T x", 0);
        CHECK(m.updated_ms != 0);
    }

    CASE("ctrl lines are C, space, digit, and nothing else is sent");
    {
        uint8_t out[3] = {};
        CHECK(ctrl_line(1, out) == 3);
        CHECK(out[0] == 'C' && out[1] == ' ' && out[2] == '1');
        CHECK(ctrl_line(2, out) == 3 && out[2] == '2');
        CHECK(ctrl_line(3, out) == 0);
        CHECK(ctrl_line(0xFF, out) == 0);
    }

    CASE("N: a message is kind, who and text, and moves seq");
    {
        core::state::Notify n;
        const char line[] = "NM Alex\x1fRunning late, start without me";
        CHECK(core::media::apply_notify(n, reinterpret_cast<const uint8_t*>(line),
                                        sizeof line - 1, 500));
        CHECK(n.kind == 'M');
        CHECK(std::strcmp(n.who, "Alex") == 0);
        CHECK(std::strcmp(n.text, "Running late, start without me") == 0);
        CHECK(n.seq == 1);
        CHECK(n.at_ms == 500);
        CHECK(!n.ringing);
        // Not media: apply_line leaves N alone, and apply_notify leaves T.
        Media m;
        CHECK(apply_line(m, reinterpret_cast<const uint8_t*>(line), sizeof line - 1, 1) == 0);
        const char t[] = "T Song";
        CHECK(!core::media::apply_notify(n, reinterpret_cast<const uint8_t*>(t), sizeof t - 1, 1));
        CHECK(n.seq == 1);
    }

    CASE("N: a call rings until E, or until the timeout");
    {
        core::state::Notify n;
        const auto put = [&](const char* s, uint32_t at) {
            return core::media::apply_notify(n, reinterpret_cast<const uint8_t*>(s),
                                             std::strlen(s), at);
        };
        CHECK(put("NC Mum", 1000));
        CHECK(n.kind == 'C' && n.ringing && n.text[0] == '\0');
        CHECK(core::media::ringing(n, 1000 + 30000));
        CHECK(!core::media::ringing(n, 1000 + core::media::kRingTimeoutMs));
        CHECK(core::media::ringing(n, 997));   // the frame's clock read just before it landed
        CHECK(put("NE", 5000));
        CHECK(!n.ringing);
        CHECK(std::strcmp(n.who, "Mum") == 0);   // still says who it was
        CHECK(n.seq == 1);                        // an end is not a new one
        CHECK(put("NX Mum", 6000));
        CHECK(n.kind == 'X' && !n.ringing && n.seq == 2);
    }

    CASE("N: unknown kinds, short lines and control bytes");
    {
        core::state::Notify n;
        const auto put = [&](const char* s, size_t len) {
            return core::media::apply_notify(n, reinterpret_cast<const uint8_t*>(s), len, 1);
        };
        CHECK(!put("NZ who", 6));
        CHECK(!put("N", 1));
        CHECK(n.seq == 0);
        const char tabs[] = "NO Gmail\x1fline one\nline two\tend\n";
        CHECK(put(tabs, sizeof tabs - 1));
        CHECK(std::strcmp(n.text, "line one line two end") == 0);
        // Cut to fit, on a character boundary: 95 bytes of text, then an é.
        char big[200] = "NM x\x1f";
        size_t k = std::strlen(big);
        for (int i = 0; i < 94; ++i) big[k++] = 'a';
        big[k++] = static_cast<char>(0xC3);
        big[k++] = static_cast<char>(0xA9);
        CHECK(put(big, k));
        CHECK(std::strlen(n.text) == 94);
        CHECK(core::media::kMaxNotifyLine == 3 + 31 + 1 + 95);
    }

    CASE("album_line_key: the key of the album exactly as apply_line stores it");
    {
        const char* lines[] = {
            "L Fortitude", "LFortitude\n", "L .5: The Gray Chapter (Special Edition)",
            "L ", "L \xC3\xA9t\xC3\xA9",
            "L 0123456789012345678901234567890123456789012345678901234567890123456789"};
        for (const char* l : lines) {
            core::state::Media m{};
            const size_t n = std::strlen(l);
            CHECK(core::media::apply_line(m, reinterpret_cast<const uint8_t*>(l), n, 1) == 'L');
            uint32_t k = 99;
            CHECK(core::media::album_line_key(reinterpret_cast<const uint8_t*>(l), n, k));
            CHECK(k == core::media::cover::key(m.album));
        }
        uint32_t k = 7;
        const char* t = "T Fortitude";
        CHECK(!core::media::album_line_key(reinterpret_cast<const uint8_t*>(t), std::strlen(t), k));
        CHECK(k == 7);
        CHECK(!core::media::album_line_key(nullptr, 0, k));
    }

    CASE("B: a pod button from the phone");
    {
        core::nav::InputEvent e{core::nav::Button::A, core::nav::Press::Short};
        const auto put = [&](const char* s) {
            return core::media::parse_button(reinterpret_cast<const uint8_t*>(s), std::strlen(s), e);
        };
        CHECK(put("B C"));
        CHECK(e.button == core::nav::Button::C && e.press == core::nav::Press::Short);
        CHECK(put("B e\n"));
        CHECK(e.button == core::nav::Button::E && e.press == core::nav::Press::Long);
        CHECK(!put("B F"));
        CHECK(!put("B"));
        CHECK(!put("B AA"));
        CHECK(!put("BA"));
        CHECK(!put("T B A"));
        CHECK(e.button == core::nav::Button::E);   // a refused line leaves it alone
    }

    CASE("progress: the anchor plus the dash's clock, as a percent");
    {
        Media m;
        CHECK(progress_pct(m, 5000) == 0.0f);          // no duration: 0, not a guess
        m.duration_ms = 200000;
        m.position_ms = 50000;
        m.position_at_ms = 1000;
        CHECK(progress_pct(m, 21000) == 25.0f);        // paused: the anchor alone
        m.state = 1;
        CHECK(progress_pct(m, 21000) == 35.0f);        // playing: plus 20 s
        CHECK(progress_pct(m, 900000) == 100.0f);      // held at the end
        CHECK(elapsed_ms(m, 500) == 50000);            // a clock behind the anchor adds nothing
    }

    return check::report("media");
}
