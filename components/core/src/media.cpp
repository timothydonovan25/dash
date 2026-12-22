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
                m.lyric_prev[0][0] = '\0';
                m.lyric_prev[1][0] = '\0';
                m.title_at_ms = now_ms != 0 ? now_ms : 1;
            }
            std::memcpy(m.title, buf, sizeof(buf));
            break;
        }
        case 'A': copy_field(m.artist, sizeof(m.artist), v, vlen); break;
        case 'L': copy_field(m.album,  sizeof(m.album),  v, vlen); break;
        case 'Y': {
            char buf[sizeof(m.lyric)];
            copy_field(buf, sizeof(buf), v, vlen);
            // Every `Y` is a new line, the same words too (a chorus line sung
            // twice): the phone sends one only when the .lrc moves on. The one
            // showing goes up into the history; a blank (a gap in the song)
            // is shown blank but never kept there.
            if (m.lyric[0] != '\0') {
                std::memcpy(m.lyric_prev[1], m.lyric_prev[0], sizeof(m.lyric_prev[1]));
                std::memcpy(m.lyric_prev[0], m.lyric, sizeof(m.lyric_prev[0]));
            }
            m.lyric_pos_ms = elapsed_ms(m, now_ms);
            std::memcpy(m.lyric, buf, sizeof(buf));
            break;
        }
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
        case 'O': {
            if (vlen == 0 || v[0] < '0' || v[0] > '9') return 0;
            uint32_t pct = parse_ms(v, vlen);
            if (pct > 100) pct = 100;
            if (m.volume_pct != 0xFF && m.volume_pct != pct) m.volume_at_ms = now_ms != 0 ? now_ms : 1;
            m.volume_pct = static_cast<uint8_t>(pct);
            break;
        }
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
        publish_loading();
    }
}

bool holds(const Index& ix, uint32_t k) {
    if (k == 0) return false;
    for (uint32_t h : ix.key) {
        if (h == k) return true;
    }
    return false;
}

int Assembler::claim(uint32_t k) {
    // The slot already holding this album (a resend), else the oldest.
    Index ix = s_.index.get();
    int slot = -1;
    for (int i = 0; i < kSlots; ++i) {
        if (ix.key[i] == k) slot = i;
    }
    if (slot < 0) {
        slot = next_;
        next_ = (next_ + 1) % kSlots;
    }
    if (ix.key[slot] != 0) {
        // Out of the index before a pixel changes, so no reader takes it.
        if (ix.newest == ix.key[slot]) ix.newest = 0;
        ix.key[slot] = 0;
        s_.index.publish(ix);
    }
    return slot;
}

bool Assembler::commit() {
    Index ix = s_.index.get();
    ix.key[slot_] = key_;
    ix.newest = key_;
    s_.index.publish(ix);
    key_ = 0;
    got_ = 0;
    total_ = 0;
    return true;
}

bool Assembler::add(const uint8_t* data, size_t len) {
    const bool done = add_chunk(data, len);
    publish_loading();
    return done;
}

void Assembler::publish_loading() {
    Loading l;
    const size_t total = total_ ? total_ : kBytes;
    if (key_ != 0 && got_ > 0) {
        l.key = key_;
        l.permille = static_cast<uint16_t>(got_ * 1000 / total);
    }
    if (l.key == shown_.key && l.permille == shown_.permille) return;
    shown_ = l;
    s_.loading.publish(l);
}

bool Assembler::add_chunk(const uint8_t* data, size_t len) {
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
        if (raw_off & kPreviewFlag) {
            return add_preview(k, raw_off & ~static_cast<size_t>(kJpegFlag | kPreviewFlag), total,
                               data + kJpegHeader, len - kJpegHeader);
        }
        return add_jpeg(k, raw_off & ~static_cast<size_t>(kJpegFlag), total, data + kJpegHeader,
                        len - kJpegHeader);
    }
    const size_t off = raw_off * kRawUnit;
    const size_t n = len - kHeader;
    if (n & 1u || off + n > kBytes) return false;
    if (off == 0) {
        slot_ = claim(k);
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
    std::memcpy(reinterpret_cast<uint8_t*>(s_.px[slot_]) + off, data + kHeader, n);
    got_ += n;
    if (got_ < kBytes) return false;
    return commit();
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
    // Whole: only now does it take a cache slot, so a broken file costs none.
    slot_ = claim(key_);
    if (!j_.dec->decode(j_.buf, total_, s_.px[slot_], kSide)) {
        key_ = 0;
        got_ = 0;
        total_ = 0;
        ++bad_;
        return false;
    }
    ++decoded_;
    return commit();
}

bool Assembler::add_preview(uint32_t k, size_t off, size_t total, const uint8_t* p, size_t n) {
    if (total != kPreviewBytes) return false;
    if (off == 0) {
        pkey_ = k;
        pgot_ = 0;
    } else if (k != pkey_ || off != pgot_) {
        pkey_ = 0;   // another's, or a gap: no preview this time
        return false;
    }
    if (pkey_ == 0 || off + n > kPreviewBytes) {
        pkey_ = 0;
        return false;
    }
    std::memcpy(reinterpret_cast<uint8_t*>(s_.pre_px[pfill_]) + off, p, n);
    pgot_ += n;
    if (pgot_ < kPreviewBytes) return false;
    s_.preview.publish(PreviewShown{pkey_, pfill_});
    pfill_ ^= 1u;
    pkey_ = 0;
    ++previews_;
    return false;   // not a cover in the cache
}

bool take(const Store& s, uint32_t want, Copy& out) {
    out.loading = s.loading.get();
    // The preview: copied whenever a new one is whole.
    const uint32_t pg = s.preview.generation();
    if (pg != out.pre_gen) {
        const PreviewShown ps = s.preview.get();
        std::memcpy(out.pre, s.pre_px[ps.buf & 1u], sizeof out.pre);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (s.preview.generation() == pg) {
            out.pre_key = ps.key;
            out.pre_gen = pg;
        }
    }
    if (want == 0) return false;
    const uint32_t gen = s.index.generation();
    if (gen == out.index_gen && want == out.want) return false;   // nothing new
    out.want = want;
    out.index_gen = gen;
    if (want == out.key) return false;   // already the copy
    const Index ix = s.index.get();
    int slot = -1;
    for (int i = 0; i < kSlots; ++i) {
        if (ix.key[i] == want) slot = i;
    }
    if (slot < 0) return false;
    std::memcpy(out.px, s.px[slot], kBytes);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (s.index.generation() != gen) {   // the cache changed mid-copy
        out.index_gen = gen - 1;         // look again next call
        out.key = 0;
        return false;
    }
    blur(out.px, out.blur);
    out.key = want;
    ++out.gen;
    return true;
}

namespace {
constexpr int kRadius = 2;

// One box pass along a line of kSide pixels `stride` apart, in place; the
// edge pixel repeats past the ends.
void box_line(uint16_t* p, int stride) {
    uint16_t line[kSide];
    for (int i = 0; i < kSide; ++i) line[i] = p[i * stride];
    auto at = [&](int i) { return line[i < 0 ? 0 : i >= kSide ? kSide - 1 : i]; };
    int r = 0, g = 0, b = 0;
    for (int i = -kRadius; i <= kRadius; ++i) {
        const uint16_t v = at(i);
        r += v >> 11; g += (v >> 5) & 0x3F; b += v & 0x1F;
    }
    constexpr int n = 2 * kRadius + 1;
    for (int i = 0; i < kSide; ++i) {
        p[i * stride] = static_cast<uint16_t>(((r / n) << 11) | ((g / n) << 5) | (b / n));
        const uint16_t out = at(i - kRadius), in = at(i + kRadius + 1);
        r += (in >> 11) - (out >> 11);
        g += ((in >> 5) & 0x3F) - ((out >> 5) & 0x3F);
        b += (in & 0x1F) - (out & 0x1F);
    }
}
}  // namespace

void blur(const uint16_t* src, uint16_t* dst) {
    std::memcpy(dst, src, kBytes);
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < kSide; ++y) box_line(dst + y * kSide, 1);
        for (int x = 0; x < kSide; ++x) box_line(dst + x, kSide);
    }
    for (size_t i = 0; i < kPixels; ++i) {
        const uint16_t v = dst[i];
        const int r = (v >> 11) * 3 / 5, g = ((v >> 5) & 0x3F) * 3 / 5, b = (v & 0x1F) * 3 / 5;
        dst[i] = static_cast<uint16_t>((r << 11) | (g << 5) | b);
    }
}

}  // namespace core::media::cover
