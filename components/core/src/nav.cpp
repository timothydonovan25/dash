#include "core/nav/nav.hpp"

namespace core::nav {

State step(State s, InputEvent e, const Layout& layout, uint8_t focus_count) {
    const uint8_t mode_idx = static_cast<uint8_t>(s.mode);

    switch (e.button) {
    case Button::A:
        // Mode change always resets position. Long press is a panic exit
        // straight back to the main cruise screen — the one you want when
        // something ahead of you needs attention. Short A comes on the
        // press and long A after it, on the same hold
        // (core::input::Config::press_long_mask), so the escape lands
        // wherever the short one went.
        //
        // A cycles the riding modes only. DIAG and CONFIG used to be in the
        // loop, so STAT back to CRUISE went through both, and a stray A
        // mid-ride landed on a menu; they are in the picker now, and A from
        // either goes back to the first riding mode.
        if (e.press == Press::Long || !is_riding(layout, s.mode)) {
            s.mode = Mode::Cruise;
        } else {
            s.mode = static_cast<Mode>((mode_idx + 1) % riding_modes(layout));
        }
        s.screen = 0;
        s.focus = 0;
        break;

    case Button::B: {
        // Forward, on the press (core::input::Config::on_press_mask). Held,
        // it opens the picker, which is ui::App's: nav leaves it alone.
        if (e.press == Press::Long) break;
        const uint8_t n = layout.screens[static_cast<uint8_t>(s.mode)];
        if (n == 0) break;
        s.screen = static_cast<uint8_t>((s.screen + 1) % n);
        s.focus = 0;
        break;
    }

    case Button::C:
    case Button::D: {
        const bool down = e.button == Button::D;
        if (focus_count == 0) {
            // Nothing to focus: C and D walk the mode's screens, back and
            // forward, so "one back" is one press rather than n - 1 of B.
            // Riding modes only: DIAG's pages are reached from its menu.
            const uint8_t n = layout.screens[mode_idx];
            if (!is_riding(layout, s.mode) || n < 2) break;
            s.screen = static_cast<uint8_t>(down ? (s.screen + 1) % n : (s.screen + n - 1) % n);
            s.focus = 0;
            break;
        }
        if (down) s.focus = static_cast<uint8_t>((s.focus + 1) % focus_count);
        else s.focus = (s.focus == 0) ? static_cast<uint8_t>(focus_count - 1)
                                      : static_cast<uint8_t>(s.focus - 1);
        break;
    }

    case Button::E:
        // Short E is "accept", long E the screen's own action: both belong
        // to the screen, so nav leaves the state alone. (Long E used to
        // toggle an overlay menu nothing ever drew.)
        break;
    }

    // Never leave focus pointing past the end of the current screen.
    if (focus_count == 0) s.focus = 0;
    else if (s.focus >= focus_count) s.focus = static_cast<uint8_t>(focus_count - 1);

    return s;
}

uint8_t place_count(const Layout& l) {
    unsigned n = 2;   // DIAG, CONFIG
    for (uint8_t m = 0; m < riding_modes(l); ++m) n += l.screens[m];
    return static_cast<uint8_t>(n < 255 ? n : 255);
}

Place place_at(const Layout& l, uint8_t i) {
    for (uint8_t m = 0; m < riding_modes(l); ++m) {
        if (i < l.screens[m]) return Place{static_cast<Mode>(m), i};
        i = static_cast<uint8_t>(i - l.screens[m]);
    }
    if (i == 0) return Place{static_cast<Mode>(l.mode_count - 2), 0};
    if (i == 1) return Place{static_cast<Mode>(l.mode_count - 1), 0};
    return Place{};
}

uint8_t place_index(const Layout& l, const State& s) {
    const uint8_t mode = static_cast<uint8_t>(s.mode);
    unsigned k = 0;
    for (uint8_t m = 0; m < riding_modes(l); ++m) {
        if (m == mode) return static_cast<uint8_t>(k + (s.screen < l.screens[m] ? s.screen : 0));
        k += l.screens[m];
    }
    return static_cast<uint8_t>(is_config(l, s.mode) ? k + 1 : k);
}

const char* mode_name(Mode m) {
    switch (m) {
    case Mode::Cruise: return "CRUISE";
    case Mode::Track:  return "TRACK";
    case Mode::Stat:   return "STAT";
    case Mode::Diag:   return "DIAG";
    case Mode::Config: return "CONFIG";
    default:           return "?";
    }
}

}  // namespace core::nav
