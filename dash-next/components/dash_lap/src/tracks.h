// The 16 tracks on the card: dn/track00.bin to dn/track15.bin, a header and the points of the best clean lap.
// The list belongs to the card that is in: it is forgotten when the card goes, and read again when one comes.
#pragma once
#include "course.h"
#include "dash/parts.h"

namespace dash::lap {
struct TrackHead {                                        // as stored, little endian
    char magic[4];                                        // "DTRK"
    uint16_t version, head_bytes;
    double lat, lon;
    float heading_deg;
    float split[2][3];                                    // x_m, y_m, heading_deg
    uint8_t has_splits, proven;
    uint16_t points;
    int32_t record_ms;
    uint32_t used;                                        // counts up over all tracks: the smallest was not used for longest
    uint32_t points_sum;
    uint32_t sum;                                         // of all before it
};
static_assert(sizeof(TrackHead) == 72 && sizeof(Point) == 12);
uint32_t checksum(const void* p, uint32_t bytes);         // whole 32-bit words

class Tracks {
public:
    static constexpr int N = 16;
    static constexpr uint32_t FILE_MAX = sizeof(TrackHead) + Path::CAP * sizeof(Point);
    enum class Event : uint8_t { None, Ready /* the list is read */, Loaded, LoadFailed, Saved, SaveFailed, RemoveFailed };

    void init(void* buf) { buf_ = static_cast<uint8_t*>(buf); }   // FILE_MAX bytes; null = no track memory
    Event step(bool mounted);                             // every pass; at most one event
    bool ready() const { return ready_; }
    bool idle() const { return ready_ && what_ == What::Nothing && !remove_; }
    int near(double lat, double lon, float radius_m) const;       // the closest saved line within the radius, -1 = none
    int choose(double lat, double lon) const;             // where a line there is saved, -1 = nowhere
    const TrackHead& head(int slot) const { return head_[slot]; }
    bool newest(int slot) const { return head_[slot].used == newest_; }
    // Only while idle(). The answer is an event.
    void load(int slot);
    void save(int slot, double lat, double lon, float heading_deg, const Course& c, Path& reference);
    void forget(int slot);                                // at any time while ready()
    uint32_t take_loaded(Course& c, Path& reference);     // right after Loaded; returns the number of points
private:
    enum class What : uint8_t { Nothing, Scan, Load, Save, Remove };
    enum class Slot : uint8_t { Free, Used, Unknown /* unreadable, or of a newer version: never touched */ };
    void start(What w, CardJob::Op op, int slot, uint32_t bytes);
    static bool good(const TrackHead& h);
    uint8_t* buf_ = nullptr;
    What what_ = What::Nothing;
    bool mounted_ = false, ready_ = false, posted_ = false;
    bool stale_ = false;                                  // the card went while the job was running
    uint16_t remove_ = 0;                                 // bit n = slot n
    int slot_ = 0;
    uint32_t newest_ = 0;
    Slot state_[N]{};
    TrackHead head_[N]{};
};
}  // namespace dash::lap
