#include "course.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include "lap_limits.h"

namespace dash::lap {
void Path::begin(Local at) {
    n_ = 0;
    step_m_ = POINT_STEP_M;
    push(at, 0);
}
void Path::push(Local at, int32_t ms) {
    if (!p_) return;
    if (n_ == CAP) {
        n_ = CAP / 2;
        for (uint32_t i = 1; i < n_; i++) p_[i] = p_[2 * i];
        step_m_ *= 2;
    }
    p_[n_++] = {at.x_m, at.y_m, ms};
}
void Path::add(Local at, int32_t ms) {
    if (n_ && std::hypot(at.x_m - p_[n_ - 1].x_m, at.y_m - p_[n_ - 1].y_m) >= step_m_) push(at, ms);
}
void Path::end(Local at, int32_t ms) { push(at, ms); }
Line Path::split(float part, int32_t& ms) const {
    const auto length = [this](uint32_t i) { return std::hypot(p_[i].x_m - p_[i - 1].x_m, p_[i].y_m - p_[i - 1].y_m); };
    float all = 0;
    for (uint32_t i = 1; i < n_; i++) all += length(i);
    float left = all * part;
    uint32_t i = 1;
    while (i + 1 < n_ && left > length(i)) left -= length(i++);
    const Point &a = p_[i - 1], &b = p_[i];
    const float f = std::clamp(left / std::max(length(i), 0.01f), 0.f, 1.f);
    ms = a.ms + int32_t(f * float(b.ms - a.ms));
    return {a.x_m + f * (b.x_m - a.x_m), a.y_m + f * (b.y_m - a.y_m), geo_bearing_deg({b.x_m - a.x_m, b.y_m - a.y_m})};
}

bool Matcher::match(const Path& ref, Local from, Local to, int32_t& ref_ms) {
    if (ref.size() < MIN_POINTS) return false;
    const float mx = to.x_m - from.x_m, my = to.y_m - from.y_m, moved = std::hypot(mx, my);
    way_m_ += moved;
    const auto length = [&](uint32_t i) { return std::hypot(ref[i + 1].x_m - ref[i].x_m, ref[i + 1].y_m - ref[i].y_m); };
    uint32_t i = seg_;
    float left = way_m_ * 1.5f + MATCH_AHEAD_M;
    for (float back = 0; i && back < MATCH_BACK_M; left += length(i)) back += length(--i);
    float best = MATCH_M * MATCH_M;
    bool found = false;
    for (; i + 1 < ref.size() && left > 0; left -= length(i++)) {
        const Point &a = ref[i], &b = ref[i + 1];
        const float x = b.x_m - a.x_m, y = b.y_m - a.y_m, len2 = x * x + y * y;
        if (moved > 0.5f && x * mx + y * my < 0) continue;          // the other side of a hairpin
        const float f = len2 > 0 ? std::clamp(((to.x_m - a.x_m) * x + (to.y_m - a.y_m) * y) / len2, 0.f, 1.f) : 0;
        const float dx = a.x_m + f * x - to.x_m, dy = a.y_m + f * y - to.y_m, d2 = dx * dx + dy * dy;
        if (d2 >= best) continue;
        best = d2;
        found = true;
        seg_ = i;
        ref_ms = a.ms + int32_t(f * float(b.ms - a.ms));
    }
    if (found) way_m_ = 0;
    return found;
}

void LapRun::new_line() {
    stop();
    ref_.clear();
    run_.clear();
    course_ = {};
    sectors_ = {};
    missed_ = 0;
}
void LapRun::known(const Course& c, uint32_t points) {
    new_line();
    course_ = c;
    ref_.loaded(points);
}
void LapRun::sector(int i, int64_t from, int64_t to) {
    if (!from || !to) return;
    const int32_t ms = int32_t((to - from + 500) / 1000);
    sectors_.ms[i] = ms;
    if (!sectors_.best_ms[i] || ms < sectors_.best_ms[i]) sectors_.best_ms[i] = ms;
}
void LapRun::place_splits() {
    int32_t at[2];
    for (int i = 0; i < 2; i++) course_.split[i] = ref_.split(float(i + 1) / 3, at[i]);
    course_.has_splits = true;
    course_.proven = false;
    const int32_t end = course_.record_ms, ms[3] = {at[0], at[1] - at[0], end - at[1]};
    for (int i = 0; i < 3; i++) sectors_.ms[i] = sectors_.best_ms[i] = ms[i];
}
void LapRun::learn(int32_t ms) {
    std::swap(ref_, run_);
    course_.record_ms = ms;
}
LapRun::Verdict LapRun::fix(const LapTimer& t, const Result& r, float half_m) {
    Verdict v{};
    const Fix &a = t.before(), &b = t.now();
    const bool gap = a.t_us && b.t_us - a.t_us > MAX_GAP_US;
    if (running_ && a.t_us) {
        gap_ |= gap;
        for (int i = 0; i < 2 && course_.has_splits && !gap; i++) {
            if (split_us_[i] || (i == 1 && !split_us_[0] && !gap_)) continue;    // in order, unless the first was lost in a gap
            const int64_t at = cross(course_.split[i], std::max(half_m, SPLIT_HALF_M), a, b).t_us;
            if (!at || at <= start_us_ || (r.kind == Result::Finish && at >= r.t_us)) continue;
            split_us_[i] = at;
            sectors_.now = uint8_t(i + 1);
            sector(i, i ? split_us_[0] : start_us_, at);
        }
    }
    if (r.kind == Result::Stop) stop();
    if (r.kind == Result::Finish && running_) {
        run_.end(r.p, r.ms);
        const bool clean = !gap_ && run_.size() >= MIN_POINTS;
        const bool passed = split_us_[0] && split_us_[1];
        v.counts = !course_.has_splits || passed;
        if (passed) {
            sector(2, split_us_[1], r.t_us);
            missed_ = 0;
            v.changed = !course_.proven;
            course_.proven = true;
        } else if (course_.has_splits && clean && !course_.proven && ++missed_ >= RELEARN_LAPS) {
            course_.has_splits = false;
            course_.record_ms = 0;
            missed_ = 0;
            v.counts = v.relearnt = true;
        }
        if (clean && v.counts && (!course_.record_ms || r.ms < course_.record_ms)) {
            learn(r.ms);
            v.changed = v.new_reference = true;
            if (!course_.has_splits) place_splits();
        }
    }
    if (r.kind == Result::Start || r.kind == Result::Finish) {
        running_ = true;
        gap_ = false;
        start_us_ = r.t_us;
        split_us_[0] = split_us_[1] = 0;
        sectors_.now = 0;
        run_.begin(r.p);
        matcher_.restart();
    }
    delta_valid_ = false;
    if (running_ && a.t_us) {
        const int32_t ms = int32_t((b.t_us - start_us_) / 1000);
        run_.add(b.p, ms);
        const bool from_line = r.kind == Result::Start || r.kind == Result::Finish;
        int32_t ref_ms;
        if (course_.record_ms && matcher_.match(ref_, from_line ? r.p : a.p, b.p, ref_ms)) {
            delta_valid_ = true;
            delta_ms_ = ms - ref_ms;
        }
    }
    return v;
}
}  // namespace dash::lap
