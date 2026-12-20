#include "core/media/feed.hpp"
#include "core/media/cover.hpp"
#include <atomic>

#include <cstring>

namespace core::media {
namespace {

// §11.1's `D` and `P` are decimal ASCII milliseconds. Stops at the first
// non-digit and saturates rather than wrapping, so a garbage value draws a
// wrong number and never a negative-looking one.
uint32_t parse_ms(const uint8_t* s, size_t len) {
    uint64_t v = 0;
    for (size_t i = 0; i < len; ++i) {
        if (s[i] < '0' || s[i] > '9') break;
        v = v * 10 + static_cast<uint64_t>(s[i] - '0');
        if (v > UINT32_MAX) return UINT32_MAX;
    }
    return static_cast<uint32_t>(v);
}

// Elapsed play time folded into the anchor. Guarded against a clock that
// appears to run backwards, which an anchor set before a reboot would.
void fold_elapsed(state::Media& m, uint32_t now_ms) {
    if (now_ms >= m.position_at_ms) m.position_ms += now_ms - m.position_at_ms;
    m.position_at_ms = now_ms;
}

}  // namespace

uint32_t elapsed_ms(const state::Media& m, uint32_t now_ms) {
    uint32_t elapsed = m.position_ms;
    if (m.state == 1 && now_ms >= m.position_at_ms) elapsed += now_ms - m.position_at_ms;
    if (m.duration_ms > 0 && elapsed > m.duration_ms) elapsed = m.duration_ms;
    return elapsed;
}

float progress_pct(const state::Media& m, uint32_t now_ms) {
    if (m.duration_ms == 0) return 0.0f;
    return 100.0f * static_cast<float>(elapsed_ms(m, now_ms)) / static_cast<float>(m.duration_ms);
}

size_t copy_field(char* dst, size_t cap, const uint8_t* src, size_t len) {
    if (cap == 0) return 0;
    size_t n = len < cap - 1 ? len : cap - 1;
    // Cut short: walk back off any continuation bytes, then off the lead
    // byte that started them, unless the whole sequence fits.
    if (n < len) {
        size_t start = n;
        while (start > 0 && (src[start] & 0xC0) == 0x80) --start;
        n = start;
    }
    // A NUL from the phone ends the string here rather than leaving a field
    // whose strlen disagrees with what was written.
    const void* nul = std::memchr(src, 0, n);
    if (nul) n = static_cast<size_t>(static_cast<const uint8_t*>(nul) - src);
    std::memcpy(dst, src, n);
    dst[n] = '\0';
    return n;
}

char apply_line(state::Media& m, const uint8_t* data, size_t len,
                uint32_t now_ms) {
    // The end of the write is the end of the line; a newline is optional.
    while (len > 0 && (data[len - 1] == '\n' || data[len - 1] == '\r')) --len;
    if (len == 0) return 0;

    const char tag = static_cast<char>(data[0]);
    const uint8_t* v = data + 1;
    size_t vlen = len - 1;
    // "T Foo" and "TFoo" read the same: one separating space is optional.
    if (vlen > 0 && v[0] == ' ') { ++v; --vlen; }

    switch (tag) {
        case 'T': {
            char buf[sizeof(m.title)];
            copy_field(buf, sizeof(buf), v, vlen);
            // A new track restarts the clock and clears the lyric here,
            // rather than trusting a `P`, `D` and `Y` to follow: they are
            // separate writes with no ordering guarantee, and a stale anchor
            // surviving a skip is a progress ring that climbs straight
            // through the change of song.
            if (std::strcmp(buf, m.title) != 0) {
                m.position_ms = 0;
                m.duration_ms = 0;
                m.position_at_ms = now_ms;
                m.lyric[0] = '\0';
            }
            std::memcpy(m.title, buf, sizeof(buf));
            break;
        }
        case 'A': copy_field(m.artist, sizeof(m.artist), v, vlen); break;
        case 'L': copy_field(m.album,  sizeof(m.album),  v, vlen); break;
        case 'Y': copy_field(m.lyric,  sizeof(m.lyric),  v, vlen); break;
        case 'S': {
            if (vlen == 0 || v[0] < '0' || v[0] > '2') return 0;
            const uint8_t s = static_cast<uint8_t>(v[0] - '0');
            // Leaving play freezes the extrapolated position where it is;
            // entering play restarts the anchor so paused time is not
            // counted as played.
            if (m.state == 1 && s != 1) fold_elapsed(m, now_ms);
            if (s == 1 && m.state != 1) m.position_at_ms = now_ms;
            m.state = s;
            break;
        }
        case 'D': m.duration_ms = parse_ms(v, vlen); break;
        case 'P':
            m.position_ms = parse_ms(v, vlen);
            m.position_at_ms = now_ms;
            break;
        default:
            return 0;
    }
    m.src = kSrcPhone;
    m.updated_ms = now_ms != 0 ? now_ms : 1;   // 0 means "no media at all"
    return tag;
}

namespace {
// Drawn text must not hold control bytes: the font has no glyph for them.
void blank_controls(char* s) {
    for (; *s; ++s) {
        if (static_cast<uint8_t>(*s) < 0x20 || *s == 0x7F) *s = ' ';
    }
}
}  // namespace

bool apply_notify(state::Notify& n, const uint8_t* data, size_t len, uint32_t now_ms) {
    while (len > 0 && (data[len - 1] == '\n' || data[len - 1] == '\r')) --len;
    if (len < 2 || data[0] != 'N') return false;
    const char kind = static_cast<char>(data[1]);
    if (kind != 'C' && kind != 'E' && kind != 'X' && kind != 'M' && kind != 'O') return false;
    if (kind == 'E') {
        n.ringing = false;
        return true;
    }
    const uint8_t* v = data + 2;
    size_t vlen = len - 2;
    if (vlen > 0 && v[0] == ' ') { ++v; --vlen; }
    const void* us = std::memchr(v, 0x1F, vlen);
    const size_t who_len = us ? static_cast<size_t>(static_cast<const uint8_t*>(us) - v) : vlen;
    copy_field(n.who, sizeof n.who, v, who_len);
    if (us) {
        copy_field(n.text, sizeof n.text, v + who_len + 1, vlen - who_len - 1);
    } else {
        n.text[0] = '\0';
    }
    blank_controls(n.who);
    blank_controls(n.text);
    n.kind = kind;
    n.ringing = kind == 'C';
    n.at_ms = now_ms != 0 ? now_ms : 1;
    ++n.seq;
    if (n.seq == 0) n.seq = 1;
    return true;
}

bool ringing(const state::Notify& n, uint32_t now_ms) {
    // Signed: the call can land after the frame's clock was read, a few ms
    // ahead of `now_ms`; unsigned, the toast dropped for that frame.
    return n.ringing && static_cast<int32_t>(now_ms - n.at_ms) < static_cast<int32_t>(kRingTimeoutMs);
}

bool album_line_key(const uint8_t* data, size_t len, uint32_t& k) {
    // Exactly apply_line()'s reading of an `L`: the same trim, the same
    // optional space, the same cut, so the key matches Media::album's.
    if (!data) return false;
    while (len > 0 && (data[len - 1] == '\n' || data[len - 1] == '\r')) --len;
    if (len == 0 || data[0] != 'L') return false;
    const uint8_t* v = data + 1;
    size_t vlen = len - 1;
    if (vlen > 0 && v[0] == ' ') { ++v; --vlen; }
    char buf[sizeof(state::Media::album)];
    copy_field(buf, sizeof buf, v, vlen);
    k = cover::key(buf);
    return true;
}

bool parse_button(const uint8_t* data, size_t len, nav::InputEvent& e) {
    // A trailing newline is allowed, as on every Feed line.
    if (len == 4 && data[3] == '\n') len = 3;
    if (len != 3 || data[0] != 'B' || data[1] != ' ') return false;
    const uint8_t c = data[2];
    if (c >= 'A' && c <= 'E') e = {static_cast<nav::Button>(c - 'A'), nav::Press::Short};
    else if (c >= 'a' && c <= 'e') e = {static_cast<nav::Button>(c - 'a'), nav::Press::Long};
    else return false;
    return true;
}

size_t ctrl_line(uint8_t cmd, uint8_t out[3]) {
    if (cmd > 2) return 0;
    out[0] = 'C';
    out[1] = ' ';
    out[2] = static_cast<uint8_t>('0' + cmd);
    return 3;
}

}  // namespace core::media

// --- covers (core/media/cover.hpp) -----------------------------------------

namespace core::media::cover {

uint32_t key(const char* album) {
    if (!album || !*album) return 0;
    uint32_t h = 2166136261u;
    for (const auto* p = reinterpret_cast<const uint8_t*>(album); *p; ++p) {
        h = (h ^ *p) * 16777619u;
    }
    return h ? h : 1;
}

void Assembler::want(uint32_t k) {
    want_ = k;
    // A cover half in for another album is abandoned now, not finished.
    if (k != 0 && key_ != 0 && key_ != k) {
        key_ = 0;
        got_ = 0;
        total_ = 0;
    }
}

bool Assembler::show(uint8_t back) {
    Shown sh;
    sh.key = key_;
    sh.buf = back;
    s_.shown.publish(sh);
    key_ = 0;
    got_ = 0;
    total_ = 0;
    return true;
}

bool Assembler::add(const uint8_t* data, size_t len) {
    if (!data || len <= kHeader) return false;
    const uint32_t k = static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8) |
                       (static_cast<uint32_t>(data[2]) << 16) | (static_cast<uint32_t>(data[3]) << 24);
    const size_t raw_off = static_cast<size_t>(data[4]) | (static_cast<size_t>(data[5]) << 8);
    if (k == 0) return false;
    // Another album's: the phone is still sending a cover the rider has
    // skipped past. Dropped, and the cover in flight is left alone.
    if (want_ != 0 && k != want_) {
        ++stale_;
        return false;
    }
    if (raw_off & kJpegFlag) {
        if (len <= kJpegHeader) return false;
        const size_t total = static_cast<size_t>(data[6]) | (static_cast<size_t>(data[7]) << 8);
        return add_jpeg(k, raw_off & ~static_cast<size_t>(kJpegFlag), total, data + kJpegHeader,
                        len - kJpegHeader);
    }
    const size_t off = raw_off;
    const size_t n = len - kHeader;
    if ((off | n) & 1u || off + n > kBytes) return false;
    if (off == 0) {
        key_ = k;
        got_ = 0;
        total_ = 0;
    } else if (k != key_ || total_ != 0) {
        // A chunk of some other cover (no album known yet), or a raw chunk
        // in the middle of a JPEG one: not this one's gap, so it carries on.
        ++stale_;
        return false;
    } else if (off != got_) {
        key_ = 0;   // a gap: this cover is lost until the phone starts another
        return false;
    }
    const uint8_t back = static_cast<uint8_t>(s_.shown.get().buf ^ 1u);
    std::memcpy(reinterpret_cast<uint8_t*>(s_.px[back]) + off, data + kHeader, n);
    got_ += n;
    if (got_ < kBytes) return false;
    return show(back);
}

bool Assembler::add_jpeg(uint32_t k, size_t off, size_t total, const uint8_t* p, size_t n) {
    if (off == 0) {
        key_ = 0;
        got_ = 0;
        total_ = 0;
        // Refused whole at its first chunk; its other chunks then find no
        // cover to join and are dropped.
        if (!jpeg() || total == 0 || total > j_.cap) {
            ++bad_;
            return false;
        }
        key_ = k;
        total_ = total;
    } else if (k != key_ || total_ == 0 || total != total_) {
        // Another cover's, or one already refused, or a JPEG chunk in the
        // middle of a raw cover.
        if (k != key_) ++stale_;
        return false;
    } else if (off != got_) {
        key_ = 0;   // a gap
        total_ = 0;
        return false;
    }
    if (off + n > total_) {   // runs past its own length: broken
        key_ = 0;
        total_ = 0;
        ++bad_;
        return false;
    }
    std::memcpy(j_.buf + off, p, n);
    got_ += n;
    if (got_ < total_) return false;
    const uint8_t back = static_cast<uint8_t>(s_.shown.get().buf ^ 1u);
    if (!j_.dec->decode(j_.buf, total_, s_.px[back])) {
        key_ = 0;
        got_ = 0;
        total_ = 0;
        ++bad_;
        return false;
    }
    ++decoded_;
    return show(back);
}

bool take(const Store& s, Copy& out) {
    const uint32_t gen = s.shown.generation();
    if (gen == out.gen) return false;
    const Shown sh = s.shown.get();
    std::memcpy(out.px, s.px[sh.buf & 1u], kBytes);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (s.shown.generation() != gen) return false;   // overwritten mid-copy
    out.key = sh.key;
    out.gen = gen;
    return true;
}

}  // namespace core::media::cover
