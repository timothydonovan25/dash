// Tell-tales: the bike's own switch states (turn signals, high beam,
// brakes, horn, side stand), read through the handlebar pod's spare
// MCP23017 pins. BUILT, NOT WIRED: no bike has these inputs yet, nothing
// calls this, and nothing shows it. It is here so that the day the street
// harness is wired, the logic is already tested.
//
// The hardware this expects (docs/feature-ideas.md §3.1): each 12 V lamp
// wire through an optocoupler (PC817 class) to a spare pod pin. The opto's
// transistor pulls the pin to ground when the lamp is lit, against the
// MCP23017's internal pull-up, so "active low" is the usual wiring. 12 V
// never reaches the pod board.
//
// Pins are numbered as the pod has them: 0..7 are GPA0..7, 8..15 GPB0..7.
// GPA3..7 are the buttons (core::input::kPodPin) and cannot be used; that
// leaves GPA0..2 and GPB0..7, eleven pins.
//
// What turning it on will take, none of it done yet:
//   * a Wiring saved in CONFIG (which signal is on which pin);
//   * `input` reading GPIOB beside GPIOA in one burst when any pin is on
//     port B (port_b_used()), and the pod driver's refresh_config() setting
//     IODIRB, GPPUB and IPOLB from port_config();
//   * a slot for State, `logic` feeding SignalReminder, and whatever the
//     screens and the blackbox are to show.
#pragma once
#include <cstdint>

namespace core::telltale {

enum class Signal : uint8_t {
    TurnLeft = 0,
    TurnRight,
    HighBeam,
    BrakeFront,
    BrakeRear,
    Horn,
    SideStand,   // down = active; a dual-sport kit may not have the switch
    Count
};
inline constexpr uint8_t kCount = static_cast<uint8_t>(Signal::Count);
inline constexpr uint8_t kNoPin = 0xFF;
inline constexpr uint8_t kPinCount = 16;

const char* name(Signal s);

// Which signal is on which pod pin. All kNoPin: nothing wired, which is
// every bike today.
struct Wiring {
    uint8_t pin[kCount] = {kNoPin, kNoPin, kNoPin, kNoPin, kNoPin, kNoPin, kNoPin};
    // True: the input reads low when the lamp is lit (an opto to ground).
    bool active_low[kCount] = {true, true, true, true, true, true, true};
};

// Every pin is 0..15 or kNoPin, none is a button pin, and no two signals
// share one.
bool valid(const Wiring& w);
bool any_wired(const Wiring& w);
// A pin on GPB is used: `input` must read GPIOB too.
bool port_b_used(const Wiring& w);

// The MCP23017 port-B registers for the wired pins: input with pull-up,
// IPOL 0 (the polarity is handled here, in active_low, not in the chip).
// Pins not wired stay as the chip resets them (input, no pull-up).
struct PortB {
    uint8_t iodir = 0xFF;
    uint8_t gppu  = 0x00;
    uint8_t ipol  = 0x00;
};
PortB port_config(const Wiring& w);

// The pod's two ports as electrical levels, 1 = high. Port A is read with
// IPOL set to 0xFF for the buttons (drivers/pod.cpp), so it comes back
// inverted; `ipol_a` undoes that.
constexpr uint16_t levels(uint8_t gpa, uint8_t gpb, uint8_t ipol_a = 0xFF, uint8_t ipol_b = 0x00) {
    return static_cast<uint16_t>(static_cast<uint8_t>(gpa ^ ipol_a) |
                                 (static_cast<uint16_t>(static_cast<uint8_t>(gpb ^ ipol_b)) << 8));
}

// A flasher's off phase: a turn signal counts as on until it has been dark
// this long. 60 flashes a minute at a 30 % duty is 700 ms dark.
inline constexpr uint32_t kFlashHoldMs = 900;
// A read must match this many times in a row to change a steady signal (the
// pod is read at 200 Hz, so 10 ms). The same rule as the buttons.
inline constexpr uint8_t kDebounceReads = 2;
// Flash rates outside this band are worth saying: under it, a flasher
// that sticks on; over it, the "hyperflash" of a blown bulb.
inline constexpr uint16_t kFlashMinPerMin = 45;
inline constexpr uint16_t kFlashMaxPerMin = 150;

struct State {
    bool     on[kCount] = {};
    bool     wired[kCount] = {};
    bool     hazard = false;          // both turn signals on
    // Per turn signal (0 left, 1 right): flashes a minute from the last two
    // lit edges, 0 when not flashing; and whether that rate is out of band.
    uint16_t flash_per_min[2] = {};
    bool     flash_odd[2] = {};

    bool is(Signal s) const { return on[static_cast<uint8_t>(s)]; }
};

class Reader {
public:
    explicit Reader(const Wiring& w = Wiring{}) : w_(w) {}
    void rewire(const Wiring& w);

    // Every pod read: `lv` from levels(), `now_ms` its time.
    const State& update(uint16_t lv, uint32_t now_ms);
    const State& state() const { return s_; }

private:
    Wiring   w_;
    State    s_{};
    bool     raw_[kCount] = {};          // the debounced input, active = true
    uint8_t  agree_[kCount] = {};
    bool     cand_[kCount] = {};
    uint32_t lit_ms_[2] = {};            // turn signals: when last lit
    uint32_t edge_ms_[2] = {};           // and the last dark-to-lit edge
    bool     had_edge_[2] = {};
};

// "Signal left on". From the switch-on, add up the distance and the turn of
// the bike (yaw). Past kTurnDeg it was a turn: remind kTurnDoneM after the
// turn. Under it, a lane change: remind after kLaneM. Remind anyway after
// moving_ms moving with it on, for town speeds where 800 m takes minutes.
// Hazards are never a reminder. Thresholds from Zero Motorcycles' patent
// US11970179 (45 deg, 100 m, 800 m); the time limit is the Smart Turn
// System's 14 s fail-safe, made much longer because this only reminds and
// must not beat the 800 m rule at road speed. First guesses: never ridden.
struct ReminderConfig {
    float    turn_deg    = 45.0f;
    float    turn_done_m = 100.0f;
    float    lane_m      = 800.0f;
    uint32_t moving_ms   = 60000;
    float    moving_mph  = 5.0f;   // slower is not "moving": a junction queue
};

enum class Why : uint8_t { None = 0, AfterTurn, LaneChange, Time };

class SignalReminder {
public:
    explicit SignalReminder(const ReminderConfig& c = ReminderConfig{}) : c_(c) {}

    // Every logic pass. `left`/`right` from State (hazard excluded by the
    // caller or not: both on counts as hazard here too). `yaw_dps` is the
    // IMU's yaw rate, either sign.
    Why update(bool left, bool right, float speed_mph, float yaw_dps, uint32_t now_ms);
    Why why() const { return why_; }
    bool remind() const { return why_ != Why::None; }

private:
    ReminderConfig c_;
    int8_t   side_ = 0;          // -1 left, +1 right, 0 none
    bool     started_ = false;
    uint32_t last_ms_ = 0;
    float    dist_m_ = 0.0f;
    float    yaw_deg_ = 0.0f;    // signed sum since switch-on
    bool     turned_ = false;
    float    after_m_ = 0.0f;    // since the turn passed turn_deg
    uint32_t moving_ms_ = 0;
    Why      why_ = Why::None;
};

}  // namespace core::telltale
