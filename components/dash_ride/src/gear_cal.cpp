#include "gear_cal.h"
#include <algorithm>
#include <cmath>

namespace dash {
using namespace tune;
using S = GearCalState;
static constexpr SetId GEAR_ID[5] = {SetId::gear1, SetId::gear2, SetId::gear3, SetId::gear4, SetId::gear5};

S::Wait Steady::update(const RideInput& in, float dt) {
    const float rpm = float(in.tach.rpm), mph = in.speed.rear.mph;
    S::Wait w = S::None;
    if (!in.speed.rear.alive || !in.speed.t_us || !in.tach.t_us || rpm <= 0) w = S::NoData;
    else if (in.gear.neutral) w = S::NotInGear;
    else if (mph < CAL_MIN_MPH || rpm < CAL_MIN_RPM) w = S::TooSlow;
    if (w != S::None) {
        since_ = 0;
        return w;
    }
    const float x[3] = {rpm, mph, rpm / mph};
    float* const avg[3] = {rpm_, mph_, ratio_};
    if (!since_) {
        since_ = in.now_us;
        for (int i = 0; i < 3; i++) avg[i][0] = avg[i][1] = x[i];
    }
    for (int i = 0; i < 3; i++) {
        avg[i][0] += (x[i] - avg[i][0]) * dt / (CAL_FAST_S + dt);
        avg[i][1] += (x[i] - avg[i][1]) * dt / (CAL_SLOW_S + dt);
    }
    const auto moves = [&](int i, float limit) { return std::fabs(avg[i][0] - avg[i][1]) > limit * avg[i][1]; };
    // Far off: the slow averages would need seconds to come back, so start them again
    if (moves(0, 3 * CAL_RPM_MOVE) || moves(1, 3 * CAL_MPH_MOVE) || moves(2, 3 * CAL_RATIO_MOVE)) since_ = 0;
    if (moves(2, CAL_RATIO_MOVE)) return S::RatioMoves;
    if (moves(0, CAL_RPM_MOVE)) return S::RpmMoves;
    if (moves(1, CAL_MPH_MOVE)) return S::SpeedMoves;
    return in.now_us - since_ < CAL_SETTLE_US ? S::RpmMoves : S::None;
}

uint64_t GearCal::pack(const Gears& g) {
    uint64_t v = 0;
    for (int i = 0; i < 5; i++) v |= uint64_t(g.v[i] & 0x3ff) << (10 * i);   // settings go up to 900
    return v;
}
GearCal::Gears GearCal::unpack(uint64_t v) {
    Gears g;
    for (int i = 0; i < 5; i++) g.v[i] = int32_t(v >> (10 * i) & 0x3ff);
    return g;
}
void GearCal::load() {
    // All three or none: with one of them missing nobody can tell who changed a setting. Missing = first start.
    const KvResult r[3] = {cal_store_.load(), auto_store_.load(), before_store_.load()};
    known_ = r[0] != KvResult::Error && r[1] != KvResult::Error && r[2] != KvResult::Error;
    cal_ = unpack(cal_store_.value);
    auto_ = unpack(auto_store_.value);
    before_ = unpack(before_store_.value);
}

// A value that none of our writes explains is the rider's.
void GearCal::settings_changed(const RideInput& in) {
    bool changed = false;
    for (int i = 0; i < 5; i++) {
        const int32_t v = in.set.*SETTING[int(GEAR_ID[i])].field;
        if (!started_) start_.v[i] = v;
        if (v == cal_.v[i] || v == auto_.v[i] || v == before_.v[i]) continue;
        cal_.v[i] = auto_.v[i] = before_.v[i] = start_.v[i] = v;
        votes_[i] = {};
        changed = true;
    }
    started_ = true;
    if (!changed) return;
    cal_store_.put(pack(cal_));
    auto_store_.put(pack(auto_));
    before_store_.put(pack(before_));
}

void GearCal::next_gear() {
    steady_us_ = other_us_ = 0;
    turns_ = road_ = 0;
    s_.steady_ms = 0;
    s_.wait = S::None;
    if (s_.gear >= 5) s_.phase = S::Review;
    else { s_.gear++; s_.phase = S::Ready; }
}
void GearCal::guided(const RideInput& in, float dt) {
    const S::Phase was = s_.phase;
    if (was != S::Idle && in.has(RideCommand::GearCalCancel)) s_ = {};
    else if (was == S::Idle) {
        if (in.has(RideCommand::GearCalStart)) { s_ = {}; next_gear(); }
    } else if (was == S::Review) {
        if (in.has(RideCommand::GearCalAccept)) {
            bool any = false;
            for (int i = 0; i < 5; i++) {
                if (s_.measured[i] <= 0) continue;
                any = true;
                const int32_t v = setting_valid(GEAR_ID[i], int32_t(std::lround(s_.measured[i])));
                settings_set(GEAR_ID[i], v);
                cal_.v[i] = auto_.v[i] = before_.v[i] = start_.v[i] = v;
                votes_[i] = {};
            }
            if (any) {
                cal_store_.put(pack(cal_));
                auto_store_.put(pack(auto_));
                before_store_.put(pack(before_));
                // A failed write does no harm: at the next start the settings differ from the store and count as the rider's.
                // Not all three readable: automatic is off, so nobody needs them.
                if (known_) cal_store_.save(), auto_store_.save(), before_store_.save();
                popup(in, PopupKind::GearsSaved);
            }
            s_ = {};
        }
    } else if (in.has(RideCommand::GearCalSkip)) {
        // After a finished gear the rider is asked to shift, so skip means the gear to come
        if (was == S::GearDone) s_.gear++;
        s_.measured[s_.gear - 1] = 0;
        next_gear();
    } else if (was != S::Measuring && in.has(RideCommand::GearCalNext)) {
        if (was == S::GearDone) next_gear();
        s_.phase = S::Measuring;
        steady_.restart();
    }

    if (s_.phase == S::Measuring) {
        s_.wait = steady_.update(in, dt);
        if (s_.wait == S::None) {
            const float r = steady_.ratio(), so_far = road_ > 0 ? float(turns_ / road_) : r;
            if (std::fabs(r - so_far) > CAL_OTHER_RATIO * so_far) {      // another gear than before
                s_.wait = S::RatioMoves;
                other_us_ += int64_t(dt * 1e6f);
                if (other_us_ > CAL_OTHER_US) { turns_ = road_ = 0; steady_us_ = other_us_ = 0; }
            } else {
                other_us_ = 0;
                turns_ += double(in.tach.rpm) * dt;
                road_ += double(in.speed.rear.mph) * dt;
                steady_us_ += int64_t(dt * 1e6f);
            }
        }
        s_.steady_ms = uint16_t(std::min(steady_us_, CAL_NEED_US) / 1000);
        if (steady_us_ >= CAL_NEED_US) {
            const int i = s_.gear - 1;
            s_.measured[i] = float(turns_ / road_);
            s_.error_pct[i] = (float(in.set.*SETTING[int(GEAR_ID[i])].field) / s_.measured[i] - 1) * 100;
            s_.wait = S::None;
            if (s_.gear == 5) next_gear();
            else s_.phase = S::GearDone;
        }
    }
    if (s_.phase != was || (s_.phase != S::Idle && in.now_us - published_ >= 100'000)) {
        g_gear_cal.publish(s_);
        published_ = in.now_us;
    }
}

// Automatic: steady stretches vote. Eight that agree give the new value, which waits for the next stop.
void GearCal::collect(const RideInput& in, float dt) {
    const int8_t gear = in.gear.gear;
    const bool still = steady_.update(in, dt) == S::None && gear >= 1 && gear <= 5;
    if (!still || gear != gear_) {
        gear_ = still ? gear : int8_t(-1);
        stretch_us_ = 0;
        stretch_rpm_ = stretch_mph_ = 0;
        return;
    }
    stretch_us_ += int64_t(dt * 1e6f);
    stretch_rpm_ += in.tach.rpm;
    stretch_mph_ += in.speed.rear.mph;
    if (stretch_us_ < AUTO_STRETCH_US) return;
    const float ratio = float(stretch_rpm_ / stretch_mph_);
    gear_ = -1;
    Votes& v = votes_[gear - 1];
    if (v.last_us && in.now_us - v.last_us < AUTO_APART_US) return;
    v.last_us = in.now_us;
    if (v.n && std::fabs(ratio * float(v.n) - v.sum) > AUTO_AGREE * v.sum) v.n = 0, v.sum = 0;
    v.n++;
    v.sum += ratio;
    if (v.n < AUTO_STRETCHES) return;
    const auto near = [](float x, int32_t base, float share) {
        const float most = std::floor(float(base) * share);
        return std::clamp(x, float(base) - most, float(base) + most);
    };
    const int i = gear - 1;
    v.want = int32_t(std::lround(near(near(v.sum / float(v.n), start_.v[i], AUTO_CYCLE), cal_.v[i], AUTO_TOTAL)));
    v.n = 0;
    v.sum = 0;
}
void GearCal::apply(uint32_t stop) {
    if (!stop || stop == applied_stop_) return;
    applied_stop_ = stop;
    const Settings now = g_settings.get();
    Gears next = auto_, old = before_;
    bool any = false;
    for (int i = 0; i < 5; i++) {
        const int32_t v = now.*SETTING[int(GEAR_ID[i])].field;
        if (!votes_[i].want || votes_[i].want == v) { votes_[i].want = 0; continue; }
        old.v[i] = v;
        next.v[i] = votes_[i].want;
        any = true;
    }
    if (!any) return;
    before_store_.put(pack(old));
    if (!before_store_.save()) return;                  // the votes stay for the next stop
    before_ = old;
    auto_store_.put(pack(next));
    if (!auto_store_.save()) return;
    auto_ = next;
    for (int i = 0; i < 5; i++) {
        if (votes_[i].want) settings_set(GEAR_ID[i], next.v[i]);
        votes_[i].want = 0;
    }
}

void GearCal::step(const RideInput& in, uint32_t stop) {
    const float dt = last_us_ ? std::min(float(in.now_us - last_us_) * 1e-6f, 0.1f) : 0;
    last_us_ = in.now_us;
    settings_changed(in);
    guided(in, dt);
    if (!known_ || s_.phase != S::Idle || !in.set.gear_auto || rt_test_used()) {
        gear_ = -1;
        return;
    }
    cal_store_.save_at_stop(stop);
    auto_store_.save_at_stop(stop);
    before_store_.save_at_stop(stop);
    collect(in, dt);
    apply(stop);
}
}  // namespace dash
