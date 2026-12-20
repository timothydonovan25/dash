#include "core/telltale/telltale.hpp"
#include "core/input/input.hpp"
#include <cmath>

namespace core::telltale {

namespace {

bool button_pin(uint8_t p) {
    for (uint8_t b = 0; b < core::input::kButtonCount; ++b) {
        if (core::input::kPodPin[b] == p) return true;
    }
    return false;
}

constexpr float kMphToMps = 0.44704f;

}  // namespace

const char* name(Signal s) {
    switch (s) {
        case Signal::TurnLeft:   return "turn left";
        case Signal::TurnRight:  return "turn right";
        case Signal::HighBeam:   return "high beam";
        case Signal::BrakeFront: return "front brake";
        case Signal::BrakeRear:  return "rear brake";
        case Signal::Horn:       return "horn";
        case Signal::SideStand:  return "side stand";
        default:                 return "?";
    }
}

bool valid(const Wiring& w) {
    uint16_t used = 0;
    for (uint8_t i = 0; i < kCount; ++i) {
        const uint8_t p = w.pin[i];
        if (p == kNoPin) continue;
        if (p >= kPinCount || button_pin(p)) return false;
        const uint16_t bit = static_cast<uint16_t>(1u << p);
        if (used & bit) return false;
        used |= bit;
    }
    return true;
}

bool any_wired(const Wiring& w) {
    for (uint8_t i = 0; i < kCount; ++i) if (w.pin[i] != kNoPin) return true;
    return false;
}

bool port_b_used(const Wiring& w) {
    for (uint8_t i = 0; i < kCount; ++i) {
        if (w.pin[i] != kNoPin && w.pin[i] >= 8 && w.pin[i] < kPinCount) return true;
    }
    return false;
}

PortB port_config(const Wiring& w) {
    PortB b;
    for (uint8_t i = 0; i < kCount; ++i) {
        const uint8_t p = w.pin[i];
        if (p == kNoPin || p < 8 || p >= kPinCount) continue;
        b.gppu = static_cast<uint8_t>(b.gppu | (1u << (p - 8)));
    }
    return b;
}

void Reader::rewire(const Wiring& w) {
    w_ = w;
    s_ = State{};
    for (uint8_t i = 0; i < kCount; ++i) { raw_[i] = false; agree_[i] = 0; cand_[i] = false; }
    for (int t = 0; t < 2; ++t) { lit_ms_[t] = 0; edge_ms_[t] = 0; had_edge_[t] = false; }
}

const State& Reader::update(uint16_t lv, uint32_t now_ms) {
    const bool ok = valid(w_);
    for (uint8_t i = 0; i < kCount; ++i) {
        const uint8_t p = w_.pin[i];
        const bool wired = ok && p != kNoPin;
        s_.wired[i] = wired;
        if (!wired) { s_.on[i] = false; raw_[i] = false; continue; }

        const bool high = (lv >> p) & 1u;
        const bool active = w_.active_low[i] ? !high : high;
        // Debounce: the same reading kDebounceReads times in a row.
        if (active == cand_[i]) {
            if (agree_[i] < kDebounceReads) ++agree_[i];
        } else {
            cand_[i] = active;
            agree_[i] = 1;
        }
        const bool was = raw_[i];
        if (agree_[i] >= kDebounceReads) raw_[i] = cand_[i];

        const bool turn = i == static_cast<uint8_t>(Signal::TurnLeft) ||
                          i == static_cast<uint8_t>(Signal::TurnRight);
        if (!turn) { s_.on[i] = raw_[i]; continue; }

        const int t = i == static_cast<uint8_t>(Signal::TurnLeft) ? 0 : 1;
        if (raw_[i]) {
            if (!was) {
                // A dark-to-lit edge: the flash rate from the one before.
                if (had_edge_[t] && now_ms - lit_ms_[t] <= kFlashHoldMs + 100) {
                    const uint32_t period = now_ms - edge_ms_[t];
                    s_.flash_per_min[t] = period > 0
                        ? static_cast<uint16_t>(60000u / period) : 0;
                } else {
                    s_.flash_per_min[t] = 0;
                }
                edge_ms_[t] = now_ms;
                had_edge_[t] = true;
            }
            lit_ms_[t] = now_ms;
        }
        const bool held = had_edge_[t] && now_ms - lit_ms_[t] <= kFlashHoldMs;
        s_.on[i] = raw_[i] || held;
        if (!s_.on[i]) { s_.flash_per_min[t] = 0; had_edge_[t] = false; }
        const uint16_t r = s_.flash_per_min[t];
        s_.flash_odd[t] = r != 0 && (r < kFlashMinPerMin || r > kFlashMaxPerMin);
    }
    s_.hazard = s_.is(Signal::TurnLeft) && s_.is(Signal::TurnRight);
    return s_;
}

Why SignalReminder::update(bool left, bool right, float speed_mph, float yaw_dps,
                           uint32_t now_ms) {
    const int8_t side = (left && right) ? 0 : left ? -1 : right ? 1 : 0;
    if (side != side_) {
        // Switched on, off, across or to hazards: start again.
        side_ = side;
        dist_m_ = 0.0f;
        yaw_deg_ = 0.0f;
        turned_ = false;
        after_m_ = 0.0f;
        moving_ms_ = 0;
        why_ = Why::None;
    }
    uint32_t dt_ms = started_ ? now_ms - last_ms_ : 0;
    started_ = true;
    last_ms_ = now_ms;
    if (dt_ms > 1000) dt_ms = 0;          // a stalled pass invents nothing
    if (side_ == 0) return why_;

    const float dt = dt_ms / 1000.0f;
    const float mph = speed_mph > 0.0f ? speed_mph : 0.0f;
    const float step = mph * kMphToMps * dt;
    dist_m_ += step;
    yaw_deg_ += yaw_dps * dt;
    if (turned_) after_m_ += step;
    if (!turned_ && std::fabs(yaw_deg_) >= c_.turn_deg) turned_ = true;
    if (mph >= c_.moving_mph) moving_ms_ += dt_ms;

    if (why_ == Why::None) {
        if (turned_ && after_m_ >= c_.turn_done_m)     why_ = Why::AfterTurn;
        else if (!turned_ && dist_m_ >= c_.lane_m)      why_ = Why::LaneChange;
        else if (moving_ms_ >= c_.moving_ms)            why_ = Why::Time;
    }
    return why_;
}

}  // namespace core::telltale
