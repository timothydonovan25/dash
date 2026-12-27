#include "tracks.h"
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include "lap_limits.h"

namespace dash::lap {
namespace {
constexpr uint16_t VERSION = 1;
CardJob s_job;                                            // one card, one job. The storage task may hold it: never destroyed
}
uint32_t checksum(const void* p, uint32_t bytes) {        // FNV-1a over words
    auto b = static_cast<const uint8_t*>(p);
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i + 4 <= bytes; i += 4) {
        uint32_t w;
        memcpy(&w, b + i, 4);
        h = (h ^ w) * 16777619u;
        h ^= h >> 15;                                     // plain FNV never brings high bits down
    }
    return h;
}
bool Tracks::good(const TrackHead& h) {
    return !memcmp(h.magic, "DTRK", 4) && h.head_bytes == sizeof h && h.sum == checksum(&h, offsetof(TrackHead, sum)) &&
           h.points <= Path::CAP && h.lat >= -90 && h.lat <= 90 && h.lon >= -180 && h.lon <= 180;
}
void Tracks::start(What w, CardJob::Op op, int slot, uint32_t bytes) {
    what_ = w;
    slot_ = slot;
    s_job.op = op;
    snprintf(s_job.path, sizeof s_job.path, "dn/track%02u.bin", unsigned(slot) % 100);
    s_job.buf = buf_;
    s_job.bytes = bytes;
    posted_ = card_job(s_job);
}
Tracks::Event Tracks::step(bool mounted) {
    if (!buf_) return Event::None;
    if (!mounted && mounted_) {
        ready_ = false;
        remove_ = 0;
        stale_ = what_ != What::Nothing;
    }
    const bool came = mounted && !mounted_;
    mounted_ = mounted;
    if (came) {
        newest_ = 0;
        std::fill_n(state_, N, Slot::Free);
    }
    if (what_ == What::Nothing) {
        if (mounted && !ready_) start(What::Scan, CardJob::Read, 0, sizeof(TrackHead));
        else if (ready_ && remove_) start(What::Remove, CardJob::Remove, __builtin_ctz(remove_), 0);
        return Event::None;
    }
    if (!posted_) {                                       // somebody else's job was running
        posted_ = card_job(s_job);
        return Event::None;
    }
    const auto r = s_job.state.load();
    if (r == CardJob::Busy) return Event::None;
    const What w = what_;
    what_ = What::Nothing;
    if (stale_) {                                         // about a card that is gone. If one is in, the next step reads its list
        stale_ = false;
        return w == What::Save ? Event::SaveFailed : w == What::Load ? Event::LoadFailed : Event::None;
    }
    const bool ok = r == CardJob::Ok;
    switch (w) {
    case What::Scan: {
        TrackHead h;
        memcpy(&h, buf_, sizeof h);
        Slot& s = state_[slot_];
        s = Slot::Free;                                   // also when it is torn
        if (r == CardJob::Failed) s = Slot::Unknown;
        else if (ok && s_job.bytes >= 6 && !memcmp(h.magic, "DTRK", 4) && h.version > VERSION) s = Slot::Unknown;
        else if (ok && s_job.bytes == sizeof h && h.version == VERSION && good(h)) {
            s = Slot::Used;
            head_[slot_] = h;
            newest_ = std::max(newest_, h.used);
        }
        if (slot_ + 1 < N) {
            start(What::Scan, CardJob::Read, slot_ + 1, sizeof(TrackHead));
            return Event::None;
        }
        ready_ = true;
        return Event::Ready;
    }
    case What::Load: {
        TrackHead h;
        memcpy(&h, buf_, sizeof h);
        return ok && s_job.bytes >= sizeof h && good(h) ? Event::Loaded : Event::LoadFailed;
    }
    case What::Save:
        if (!ok) return Event::SaveFailed;
        if (!(remove_ >> slot_ & 1)) {                    // else the rider has forgotten it meanwhile
            memcpy(&head_[slot_], buf_, sizeof(TrackHead));
            state_[slot_] = Slot::Used;
        }
        return Event::Saved;
    case What::Remove:
        remove_ &= uint16_t(~(1u << slot_));
        return ok ? Event::None : Event::RemoveFailed;
    case What::Nothing: break;
    }
    return Event::None;
}
int Tracks::near(double lat, double lon, float radius) const {
    int best = -1;
    for (int i = 0; i < N && ready_; i++) {
        if (state_[i] != Slot::Used) continue;
        const float d = geo_distance_m(geo_local(head_[i].lat, head_[i].lon, lat, lon));
        if (d <= radius) radius = d, best = i;
    }
    return best;
}
int Tracks::choose(double lat, double lon) const {
    if (!ready_) return -1;
    if (const int i = near(lat, lon, SAME_M); i >= 0) return i;
    int oldest = -1;
    for (int i = 0; i < N; i++) {
        if (state_[i] == Slot::Free) return i;
        if (state_[i] == Slot::Used && (oldest < 0 || head_[i].used < head_[oldest].used)) oldest = i;
    }
    return oldest;
}
void Tracks::load(int slot) { start(What::Load, CardJob::Read, slot, FILE_MAX); }
uint32_t Tracks::take_loaded(Course& c, Path& ref) {
    TrackHead h;
    memcpy(&h, buf_, sizeof h);
    const uint32_t bytes = h.points * uint32_t(sizeof(Point));
    c = {};
    for (int i = 0; i < 2; i++) c.split[i] = {h.split[i][0], h.split[i][1], h.split[i][2]};
    c.has_splits = h.has_splits;
    c.proven = h.proven;
    // Without its lap a record cannot be shown against anything: it starts over
    if (!ref.points() || s_job.bytes != sizeof h + bytes || h.points_sum != checksum(buf_ + sizeof h, bytes)) return 0;
    memcpy(ref.points(), buf_ + sizeof h, bytes);
    c.record_ms = h.points ? h.record_ms : 0;
    return h.points;
}
void Tracks::save(int slot, double lat, double lon, float heading, const Course& c, Path& ref) {
    TrackHead h{{'D', 'T', 'R', 'K'}, VERSION, sizeof h, lat, lon, heading, {}, c.has_splits, c.proven, uint16_t(c.record_ms ? ref.size() : 0),
                c.record_ms, ++newest_, 0, 0};
    for (int i = 0; i < 2; i++) h.split[i][0] = c.split[i].x_m, h.split[i][1] = c.split[i].y_m, h.split[i][2] = c.split[i].heading_deg;
    const uint32_t bytes = h.points * uint32_t(sizeof(Point));
    if (bytes) memcpy(buf_ + sizeof h, ref.points(), bytes);
    h.points_sum = checksum(buf_ + sizeof h, bytes);
    h.sum = checksum(&h, offsetof(TrackHead, sum));
    memcpy(buf_, &h, sizeof h);
    start(What::Save, CardJob::Write, slot, sizeof h + bytes);
}
void Tracks::forget(int slot) {
    remove_ |= uint16_t(1u << slot);
    state_[slot] = Slot::Free;
}
}  // namespace dash::lap
