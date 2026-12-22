#include "core/media/lyrics.hpp"
#include "core/media/feed.hpp"
#include <atomic>
#include <cstring>

namespace core::media::lyrics {

uint32_t key(const char* title, const char* album) {
    if (!title || !*title) return 0;
    uint32_t h = 2166136261u;
    auto mix = [&](const char* s) {
        for (const auto* p = reinterpret_cast<const uint8_t*>(s); p && *p; ++p) h = (h ^ *p) * 16777619u;
    };
    mix(title);
    h = (h ^ 0x1Fu) * 16777619u;
    mix(album);
    return h ? h : 1;
}

namespace {

// A decimal or hex number, then one space (or the end). Advances `p`.
bool num(const uint8_t*& p, const uint8_t* end, uint32_t& out, int base) {
    uint64_t v = 0;
    int digits = 0;
    while (p < end && *p != ' ') {
        int d;
        const uint8_t c = *p;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (base == 16 && c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (base == 16 && c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return false;
        v = v * static_cast<uint64_t>(base) + static_cast<uint64_t>(d);
        if (v > 0xFFFFFFFFu || ++digits > 10) return false;
        ++p;
    }
    if (digits == 0) return false;
    if (p < end) ++p;   // the space
    out = static_cast<uint32_t>(v);
    return true;
}

}  // namespace

bool Filer::line(const uint8_t* data, size_t len) {
    while (len > 0 && (data[len - 1] == '\n' || data[len - 1] == '\r')) --len;
    if (!data || len < 2 || (data[0] != 'R' && data[0] != 'E') || data[1] != ' ') return false;
    const uint8_t* p = data + 2;
    const uint8_t* end = data + len;
    uint32_t k = 0;
    if (!num(p, end, k, 16) || k == 0) {
        ++dropped_;
        return true;
    }
    if (data[0] == 'R') {
        uint32_t count = 0;
        if (!num(p, end, count, 10)) {
            ++dropped_;
            return true;
        }
        uint32_t flags = 0;   // absent from a phone before 2.38.4
        if (!num(p, end, flags, 10)) flags = 0;
        key_ = k;
        want_ = static_cast<uint16_t>(count < static_cast<uint32_t>(kMaxLines) ? count : kMaxLines);
        Sheet& b = s_.buf[filling_];
        b.key = 0;
        b.n = 0;
        b.marked = (flags & 1u) != 0;
        if (want_ == 0) publish();   // a track with no lyrics: an empty sheet
        return true;
    }
    uint32_t i = 0, ms = 0;
    Sheet& b = s_.buf[filling_];
    if (k != key_ || !num(p, end, i, 10) || !num(p, end, ms, 10) || i != b.n) {
        // Another track's (skipped past), or a gap: this sheet is lost
        // until the phone starts another.
        if (k == key_) key_ = 0;
        ++dropped_;
        return true;
    }
    b.t_ms[b.n] = ms;
    copy_field(b.text[b.n], kTextCap, p, static_cast<size_t>(end - p));
    ++b.n;
    if (b.n == want_) publish();
    return true;
}

void Filer::publish() {
    Sheet& b = s_.buf[filling_];
    b.line_ms = typical_line_ms(b);
    b.key = key_;
    s_.shown.publish(Shown{key_, filling_});
    filling_ ^= 1u;
    key_ = 0;
    ++sheets_;
}

bool take(const Store& s, Copy& out) {
    const uint32_t gen = s.shown.generation();
    if (gen == out.gen) return false;
    const Shown sh = s.shown.get();
    std::memcpy(&out.sheet, &s.buf[sh.buf & 1u], sizeof out.sheet);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (s.shown.generation() != gen) {   // filed over mid-copy
        out.sheet.key = 0;
        return false;                    // out.gen unchanged: again next call
    }
    out.gen = gen;
    return true;
}

uint32_t typical_line_ms(const Sheet& s) {
    uint32_t gap[kMaxLines];
    int k = 0;
    for (int i = 0; i + 1 < s.n; ++i) {
        if (s.text[i][0] == '\0' || s.t_ms[i + 1] <= s.t_ms[i]) continue;
        // Insertion sort: at most 160, once per sheet.
        const uint32_t g = s.t_ms[i + 1] - s.t_ms[i];
        int j = k++;
        while (j > 0 && gap[j - 1] > g) { gap[j] = gap[j - 1]; --j; }
        gap[j] = g;
    }
    if (k < 3) return kLineDefaultMs;
    const uint32_t m = gap[k / 2];
    return m < kLineMinMs ? kLineMinMs : m > kLineMaxMs ? kLineMaxMs : m;
}

View at(const Sheet& s, uint32_t played_ms, uint32_t hold_ms) {
    View v;
    int lo = 0, hi = static_cast<int>(s.n) - 1, idx = -1;
    while (lo <= hi) {   // the last line begun by now
        const int mid = (lo + hi) / 2;
        if (s.t_ms[mid] <= played_ms) { idx = mid; lo = mid + 1; }
        else hi = mid - 1;
    }
    int sung = idx;   // the last line with words: a blank one is a gap
    while (sung >= 0 && s.text[sung][0] == '\0') --sung;
    int nxt = idx + 1;   // the next line with words
    while (nxt < s.n && s.text[nxt][0] == '\0') ++nxt;
    if (sung < 0) {   // the intro
        if (nxt < s.n && s.t_ms[nxt] >= kGapMs) v.wait_ms = s.t_ms[nxt] - played_ms;
        return v;
    }
    uint32_t end;
    if (sung != idx) {
        end = s.t_ms[sung + 1];   // the gap marker after it: singing stopped
    } else {
        const uint32_t line = s.line_ms ? s.line_ms : kLineDefaultMs;
        const uint32_t to_next = idx + 1 < s.n ? s.t_ms[idx + 1] - s.t_ms[idx] : line;
        end = s.t_ms[idx] + (to_next < line ? to_next : line);
    }
    v.cur = s.text[sung];
    int found = 0;
    for (int i = sung - 1; i >= 0 && found < 2; --i) {
        if (s.text[i][0] == '\0') continue;
        (found == 0 ? v.prev0 : v.prev1) = s.text[i];
        ++found;
    }
    v.show = played_ms < end + hold_ms;
    if (s.marked && sung != idx) v.show = false;   // the file's own silence: clear at once
    if (nxt < s.n) {
        if (s.t_ms[nxt] - end >= kGapMs) {
            if (played_ms >= end) v.wait_ms = s.t_ms[nxt] - played_ms;
        } else {
            v.next = s.text[nxt];
        }
    }
    return v;
}

}  // namespace core::media::lyrics
