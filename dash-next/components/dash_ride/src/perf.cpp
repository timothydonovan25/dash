#include "perf.h"
#include <algorithm>
#include <cmath>
#include "dash/geo.h"

namespace dash {
using namespace tune;
static constexpr float G = 9.80665f;

void Perf::result(const RideInput& in, PerfId id, double value) {
    const int i = int(id);
    const int32_t v = int32_t(std::lround(value));
    s_.last[i] = v;
    if (id == PerfId::Mile8 && s_.last_trap_mph > s_.best_trap_mph) s_.best_trap_mph = s_.last_trap_mph;
    if (!s_.best[i] || v < s_.best[i]) {
        s_.best[i] = v;
        popup(in, PopupKind::PerfBest, v, uint8_t(i));
    }
    changed_ = true;
}

// Adds up the forward push. It falls back to 0 while there is none, so onset_ is the start of the last real one.
void Perf::push(const RideInput& in, float dt) {
    const AttitudeState& a = in.attitude;
    const float g = a.valid ? a.fwd_g - std::sin(a.pitch_deg * RAD_PER_DEG) : 0;
    push_mps_ = std::max(0.f, push_mps_ + (g - ONSET_G) * G * dt);
    push_m_ += push_mps_ * dt;
    if (push_mps_ == 0) { onset_ = last_.t; push_m_ = 0; }
}

void Perf::launch(const RideInput& in, const Sample& a, const Sample& b) {
    if (staged_ && b.mph >= STAND_MPH) {
        staged_ = false;
        running_ = true;
        const bool felt = push_mps_ > 0 && b.t - onset_ <= ONSET_MAX_US;
        from_ = {felt ? onset_ : a.t, 0, a.mm};
        moved_ = b.t;
        caught_ = !felt;
        unseen_m_ = run_ft_ = top_mph_ = 0;
        done_ = 0;
    }
    if (!running_) return;
    const float seen_m = float(b.mm - from_.mm) * 1e-3f;
    if (!caught_) {
        unseen_m_ = std::clamp(push_m_ - seen_m, 0.f, UNSEEN_MAX_M);
        caught_ = b.mph * MPS_PER_MPH >= 0.95f * push_mps_ || b.t - moved_ > CATCH_MAX_US;
    }
    const float was_ft = run_ft_, ft = (seen_m + unseen_m_) / M_PER_FT;
    run_ft_ = ft;
    top_mph_ = std::max(top_mph_, b.mph);
    const auto mark = [&](PerfId id, float x0, float x1, float limit) {
        if (done_ >> int(id) & 1 || x0 >= limit || x1 < limit) return;
        done_ |= 1u << int(id);
        const float f = (limit - x0) / (x1 - x0);
        if (id == PerfId::Mile8) s_.last_trap_mph = a.mph + f * (b.mph - a.mph);
        result(in, id, (double(a.t - from_.t) + double(f) * double(b.t - a.t)) * 1e-3);
    };
    mark(PerfId::Z30, a.mph, b.mph, 30);
    mark(PerfId::Z60, a.mph, b.mph, 60);
    mark(PerfId::Ft60, was_ft, ft, 60);
    mark(PerfId::Ft330, was_ft, ft, 330);
    mark(PerfId::Mile8, was_ft, ft, 660);
    if (done_ == 0x1f || b.mph < STAND_MPH || b.mph < top_mph_ - LAUNCH_DROP_MPH || b.t - from_.t > LAUNCH_MAX_US) running_ = false;
}

void Perf::brake(const RideInput& in, const Sample& a, const Sample& b) {
    for (int i = 0; i < 2; i++) {
        Brake& r = brake_[i];
        const float limit = i ? 60 : 30;
        if (b.mph > limit) { r.on = false; continue; }
        if (a.mph > limit) {
            const double f = (a.mph - limit) / (a.mph - b.mph);
            r = {true, a.t + int64_t(f * double(b.t - a.t)), double(a.mm) + f * double(b.mm - a.mm)};
        }
        if (!r.on) continue;
        const double m = (double(b.mm) - r.mm) * 1e-3;
        const float v = limit * MPS_PER_MPH;
        if (m > v * v / (2 * BRAKE_MIN_G * G)) r.on = false;
        else if (b.mph < STAND_MPH) {
            r.on = false;
            result(in, i ? PerfId::Brake60 : PerfId::Brake30, m / M_PER_FT * 10);
        }
    }
}

void Perf::step(const RideInput& in, bool standing) {
    const SpeedState& v = in.speed;
    if (in.has(RideCommand::ClearPerf)) {
        for (int i = 0; i < int(PerfId::Count); i++) s_.last[i] = s_.best[i] = 0;
        s_.last_trap_mph = s_.best_trap_mph = 0;
        changed_ = true;
    }
    if (v.t_us > last_.t) {
        const Sample a = last_, b{v.t_us, v.fused_mph, v.distance_mm};
        last_ = b;
        const uint8_t alive = uint8_t(v.front.alive | v.rear.alive << 1);
        const bool died = alive_ & ~alive;
        alive_ = alive;
        if (!a.t || b.t - a.t > SAMPLE_GAP_US || !v.fused_valid || !alive || died) {
            staged_ = running_ = false;
            brake_[0].on = brake_[1].on = false;
            push_mps_ = 0;
        } else {
            if (standing && !staged_) staged_ = true, push_mps_ = 0;   // forget the last run's push
            if (staged_ || running_) push(in, float(b.t - a.t) * 1e-6f);
            launch(in, a, b);
            brake(in, a, b);
        }
    }
    const Brake* br = brake_[1].on ? &brake_[1] : brake_[0].on ? &brake_[0] : nullptr;
    const PerfState::Phase phase = br ? PerfState::Braking : running_ ? PerfState::Launch : staged_ ? PerfState::Staged : PerfState::Rolling;
    changed_ |= phase != s_.phase;
    s_.phase = phase;
    if (!changed_ && !((br || running_) && in.now_us - published_ >= 100'000)) return;
    s_.start_us = br ? br->t : running_ ? from_.t : 0;
    s_.distance_ft = br ? float((double(last_.mm) - br->mm) * 1e-3) / M_PER_FT : running_ ? run_ft_ : 0;
    g_perf.publish(s_);
    published_ = in.now_us;
    changed_ = false;
}
}  // namespace dash
