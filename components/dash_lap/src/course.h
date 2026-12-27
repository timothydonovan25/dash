// What is known about a track beside its finish line: the best clean lap, the splits, the record. And the running
// lap measured against it. All in metres around the finish line.
#pragma once
#include <cstdint>
#include "lap_timer.h"

namespace dash::lap {
struct Point { float x_m, y_m; int32_t ms; };             // ms since the start of the lap

// A lap as a line of points. When it is full, every second point goes and the step doubles.
class Path {
public:
    static constexpr uint32_t CAP = 2048;                 // 24 kB
    void init(Point* mem) { p_ = mem; }                   // CAP points; null = always empty
    void begin(Local at);
    void add(Local at, int32_t ms);                       // ignored if closer than the step to the last one
    void end(Local at, int32_t ms);                       // the last point, always kept
    void loaded(uint32_t n) { n_ = p_ && n <= CAP ? n : 0; }     // points() was filled from the card
    void clear() { n_ = 0; }
    uint32_t size() const { return n_; }
    const Point& operator[](uint32_t i) const { return p_[i]; }
    Point* points() { return p_; }
    // The line across the lap at `part` of its length, and when it was passed
    Line split(float part, int32_t& ms) const;
private:
    void push(Local at, int32_t ms);
    Point* p_ = nullptr;
    uint32_t n_ = 0;
    float step_m_ = 1;
};

// Finds the bike on the reference lap, going forward from the last match, so that a track may cross itself
class Matcher {
public:
    void restart() { *this = {}; }
    bool match(const Path& ref, Local from, Local to, int32_t& ref_ms);    // the bike went from -> to
private:
    uint32_t seg_ = 0;
    float way_m_ = 0;                                     // since the last match
};

struct Course {
    Line split[2]{};
    bool has_splits = false;
    bool proven = false;                                  // a second lap passed both splits: they are on the track
    int32_t record_ms = 0;                                // time of the reference lap, 0 = none yet
};
struct Sectors {
    uint8_t now = 0;                                      // the bike is in it
    int32_t ms[3]{}, best_ms[3]{};                        // newest and best of this session, 0 = none
    int32_t ideal_ms() const { return best_ms[0] && best_ms[1] && best_ms[2] ? best_ms[0] + best_ms[1] + best_ms[2] : 0; }
};

class LapRun {
public:
    void init(Point* a, Point* b) { ref_.init(a), run_.init(b); }
    void new_line();                                      // nothing is known any more
    void known(const Course& c, uint32_t points);         // from the card; reference().points() holds the lap
    void stop() { running_ = false; delta_valid_ = false; }
    void clear_session() { sectors_ = {sectors_.now, {}, {}}; }

    // After each LapTimer::fix(). `r` is its result.
    struct Verdict {                                      // for Finish
        bool counts;                                      // may be the best: it passed both splits
        bool relearnt;                                    // the old splits and best times came from a wrong lap: forget them
        bool changed;                                     // the course is worth saving
        bool new_reference;
    };
    Verdict fix(const LapTimer& t, const Result& r, float half_m);

    const Course& course() const { return course_; }
    const Sectors& sectors() const { return sectors_; }
    Path& reference() { return ref_; }
    bool delta(int32_t& ms) const { ms = delta_ms_; return delta_valid_; }
private:
    void sector(int i, int64_t from_us, int64_t to_us);
    void learn(int32_t ms);                               // the running lap becomes the reference
    void place_splits();
    Path ref_, run_;
    Matcher matcher_;
    Course course_;
    Sectors sectors_;
    bool running_ = false, gap_ = false, delta_valid_ = false;
    int missed_ = 0;
    int64_t start_us_ = 0, split_us_[2]{};
    int32_t delta_ms_ = 0;
};
}  // namespace dash::lap
