#include "ui/app.hpp"
#include "core/stack.hpp"
#include "core/sweep/sweep.hpp"
#include "ui/chrome.hpp"
#include "ui/theme.hpp"
#include "core/media/feed.hpp"
#include "core/stunt/stunt.hpp"
#include "core/units/units.hpp"
#include <cstdio>
#include <cstring>
#include <new>

namespace ui {

using core::nav::Button;
using core::nav::Mode;
using core::nav::Press;

namespace {
// The alert covers the middle of the screen, not all of it: the rider should
// still be able to see their speed while deciding what to do about a tyre.
constexpr Rect kAlertBox{20, 170, 280, 120};
// Across the whole top, where the eye already goes for the tach.
constexpr Rect kSlipBar{0, 0, kScreenW, 30};
// Along the bottom, the full width: under the eye's path to the speed, and
// clear of the tach and the slip bar at the top.
constexpr Rect kToastBox{0, 266, kScreenW, 54};
// How long a finished event stays up.
constexpr uint32_t kPerfToastMs = 4000;
constexpr uint32_t kRecoveryToastMs = 6000;   // parked: time to read it
constexpr uint32_t kStuntToastMs = 3500;
constexpr uint32_t kNotifyToastMs = 8000;
// A text message waits longer, for E: a minute, or until it is cleared.
constexpr uint32_t kMessageToastMs = 60000;
constexpr uint32_t kLineToastMs = 3000;
// Riding, for whether a message's text shows (Settings::notify_text_moving).
constexpr float kMovingMph = 3.0f;
// Top-right corner: small, but on every screen.
constexpr Rect kDevTag{448, 0, 32, 11};
// Top-left corner, three digits at scale 1 (CONFIG -> Diag -> FPS counter).
constexpr Rect kFpsTag{0, 0, 44, 11};   // "999/999" at 6 px a character
// The splash's progress bar: a track that fills over kSplashMs.
constexpr int16_t kSplashBarW = 300, kSplashBarH = 8, kSplashBarY = 220;
constexpr Rect kSplashBar{static_cast<int16_t>(kScreenW / 2 - kSplashBarW / 2), kSplashBarY,
                          kSplashBarW, kSplashBarH};
// The most rectangles one widget may ask for before it is sent whole.
constexpr int kMaxPerWidget = 6;
}  // namespace

// The deck stores screens by these numbers (core::layout::Builtin): they must
// not move.
static_assert(static_cast<uint8_t>(ScreenId::Speed) == core::layout::kSpeed &&
              static_cast<uint8_t>(ScreenId::Phone) == core::layout::kPhone &&
              static_cast<uint8_t>(ScreenId::Race) == core::layout::kRace &&
              static_cast<uint8_t>(ScreenId::Session) == core::layout::kSession &&
              static_cast<uint8_t>(ScreenId::AllData) == core::layout::kAllData &&
              static_cast<uint8_t>(ScreenId::Heart) == core::layout::kHeart &&
              static_cast<uint8_t>(ScreenId::DiagMenu) == core::layout::kDiagMenu &&
              static_cast<uint8_t>(ScreenId::Update) == core::layout::kUpdate &&
              static_cast<uint8_t>(ScreenId::Config) == core::layout::kConfig &&
              static_cast<uint8_t>(ScreenId::GearCal) == core::layout::kGearCal &&
              static_cast<uint8_t>(ScreenId::Custom) == core::layout::kBuiltinEnd,
              "ui::ScreenId and core::layout::Builtin disagree");

App::App(const Context& ctx) : ctx_(ctx) {
    alert_.set_bounds(kAlertBox);
    slip_bar_.set_bounds(kSlipBar);
    toast_.set_bounds(kToastBox);
    dev_tag_.set_bounds(kDevTag);
    fps_tag_.set_bounds(kFpsTag);
}

App::~App() { destroy_active(); }

ScreenId App::screen_for(Mode m, uint8_t index, uint8_t* custom) const {
    if (deck_) {
        // The riding modes come from the deck; DIAG and CONFIG are the last
        // two whatever it holds.
        const uint8_t mi = static_cast<uint8_t>(m);
        if (core::nav::is_diag(layout_, m)) m = Mode::Diag;
        else if (core::nav::is_config(layout_, m)) m = Mode::Config;
        else if (mi < deck_->mode_count) {
            const core::layout::ModeDef& md = deck_->modes[mi];
            const uint8_t id = md.screens[index < md.count ? index : 0];
            if (id >= core::layout::kCustomBase) {
                if (custom) *custom = static_cast<uint8_t>(id - core::layout::kCustomBase);
                return ScreenId::Custom;
            }
            return static_cast<ScreenId>(id);
        }
    }
    switch (m) {
        case Mode::Cruise:
            switch (index) {
                case 0: return ScreenId::Speed;
                case 1: return ScreenId::Media;
                case 2: return ScreenId::Trip;
                case 3: return ScreenId::TripMap;
                case 4: return ScreenId::Nav;
                case 5: return ScreenId::Minimal;
                default: return ScreenId::Phone;
            }
        case Mode::Track:
            switch (index) {
                case 0: return ScreenId::Race;
                case 1: return ScreenId::Lap;
                case 2: return ScreenId::LapHistory;
                case 3: return ScreenId::TrackMap;
                default: return ScreenId::Session;
            }
        case Mode::Stat:
            switch (index) {
                case 0: return ScreenId::AllData;
                case 1: return ScreenId::Engine;
                case 2: return ScreenId::Attitude;
                case 3: return ScreenId::Perf;
                case 4: return ScreenId::Stunt;
                default: return ScreenId::Heart;
            }
        case Mode::Diag:
            switch (index) {
                case 0: return ScreenId::DiagMenu;
                case 1: return ScreenId::Sensors;
                case 2: return ScreenId::Gps;
                case 3: return ScreenId::Fusion;
                case 4: return ScreenId::System;
                case 5: return ScreenId::Power;
                case 6: return ScreenId::Bus;
                case 7: return ScreenId::Radio;
                default: return ScreenId::Update;
            }
        case Mode::Config:
        case Mode::Count:
        default:
            return cal_active_ ? ScreenId::GearCal : ScreenId::Config;
    }
}

void App::destroy_active() {
    if (!active_) return;
    if (active_id_ == ScreenId::Config) {
        config_memo_ = static_cast<ConfigScreen*>(active_)->memo();
        config_seen_ = true;
    }
    active_->leave();
    active_->~Screen();
    active_ = nullptr;
    active_id_ = ScreenId::None;
}

namespace {
template <typename T>
T* make(unsigned char* slot) {
    static_assert(sizeof(T) <= AllScreens::size && alignof(T) <= AllScreens::align,
                  "a screen missing from ui::AllScreens");
    return new (slot) T();
}
}  // namespace

void App::build(ScreenId id) {
    destroy_active();
    Screen* s = nullptr;
    switch (id) {
        case ScreenId::Speed:      s = make<SpeedScreen>(slot_); break;
        case ScreenId::Media: {
            auto* t = make<MediaScreen>(slot_);
            t->set_cover(cover_);
            t->set_lyrics(lyrics_);
            s = t;
            break;
        }
        case ScreenId::Trip:       s = make<TripScreen>(slot_); break;
        case ScreenId::TripMap: {
            auto* t = make<TripMapScreen>(slot_);
            t->set_source(trip_src_);
            t->set_route(route_src_);
            s = t;
            break;
        }
        case ScreenId::Nav: {
            auto* n = make<NavScreen>(slot_);
            n->set_source(trip_src_);
            n->set_route(route_src_);
            s = n;
            break;
        }
        case ScreenId::Minimal:    s = make<MinimalScreen>(slot_); break;
        case ScreenId::Phone:      s = make<PhoneScreen>(slot_); break;
        case ScreenId::Race:       s = make<RaceScreen>(slot_); break;
        case ScreenId::Lap:        s = make<LapScreen>(slot_); break;
        case ScreenId::Session:    s = make<SessionScreen>(slot_); break;
        case ScreenId::LapHistory: {
            auto* t = make<LapHistoryScreen>(slot_);
            t->set_history(laps_, lap_count_, best_lap_, lap_peaks_);
            s = t;
            break;
        }
        case ScreenId::TrackMap: {
            auto* t = make<TrackMapScreen>(slot_);
            t->set_source(track_src_);
            s = t;
            break;
        }
        case ScreenId::AllData:    s = make<AllDataScreen>(slot_); break;
        case ScreenId::Engine:     s = make<EngineScreen>(slot_); break;
        case ScreenId::Attitude:   s = make<AttitudeScreen>(slot_); break;
        case ScreenId::Perf:       s = make<PerfScreen>(slot_); break;
        case ScreenId::Stunt:      s = make<StuntScreen>(slot_); break;
        case ScreenId::Heart: {
            auto* t = make<HeartScreen>(slot_);
            t->set_history(hr_history_);
            s = t;
            break;
        }
        case ScreenId::DiagMenu:   s = make<DiagMenuScreen>(slot_); break;
        case ScreenId::Sensors:    s = make<SensorsScreen>(slot_); break;
        case ScreenId::Gps:        s = make<GpsScreen>(slot_); break;
        case ScreenId::Fusion:     s = make<FusionScreen>(slot_); break;
        case ScreenId::System:     s = make<SystemScreen>(slot_); break;
        case ScreenId::Power:      s = make<PowerScreen>(slot_); break;
        case ScreenId::Bus:        s = make<BusScreen>(slot_); break;
        case ScreenId::Radio:      s = make<RadioScreen>(slot_); break;
        case ScreenId::Update:     s = make<UpdateScreen>(slot_); break;
        case ScreenId::GearCal:    s = make<GearCalScreen>(slot_); break;
        case ScreenId::Custom: {
            auto* t = make<CustomScreen>(slot_);
            t->set_deck(deck_, custom_index_);
            s = t;
            break;
        }
        case ScreenId::Picker: {
            auto* t = make<PickerScreen>(slot_);
            t->set_source(this);
            s = t;
            break;
        }
        case ScreenId::Config:
        case ScreenId::None:
        default: {
            auto* t = make<ConfigScreen>(slot_);
            t->bind_settings(settings_);
            // Back where the rider left it: a section and a row, so tuning
            // one thing (ride, come back, change it again) does not walk the
            // whole menu each time. An edit in progress only comes back from
            // gear calibration, which is part of one.
            if (config_seen_) {
                ConfigScreen::Memo m = config_memo_;
                if (!config_resume_) m.editing = false;
                t->resume(m);
            }
            config_resume_ = false;
            s = t;
            id = ScreenId::Config;
            break;
        }
    }
    s->bind(ctx_);
    active_ = s;
    active_id_ = id;
}

void App::enter_current(Canvas& c) {
    uint8_t custom = 0;
    const ScreenId id = screen_for(nav_.mode, nav_.screen, &custom);
    if (active_ && active_id_ == id &&
        (id != ScreenId::Custom || custom == custom_index_)) return;
    custom_index_ = custom;
    build(id);
    active_->enter(c);
    needs_full_ = true;
}

const char* App::mode_name() const { return mode_name_of(nav_.mode); }

void App::draw_title(Canvas& c) {
    if (!current().wants_title()) return;
    // Where in its mode a riding screen is, as dots after its name: riding
    // blind, "MAP" alone does not say how many B presses home is.
    const uint8_t n = !picker_ && core::nav::is_riding(layout_, nav_.mode)
                          ? layout_.screens[static_cast<uint8_t>(nav_.mode)] : 0;
    chrome::title(c, mode_name(), current().name(), nav_.screen, n);
}

const char* App::mode_name_of(Mode mode) const {
    if (!deck_) return core::nav::mode_name(mode);
    if (core::nav::is_diag(layout_, mode)) return "DIAG";
    if (core::nav::is_config(layout_, mode)) return "CONFIG";
    const uint8_t m = static_cast<uint8_t>(mode);
    return m < deck_->mode_count ? deck_->modes[m].name : "?";
}

const char* App::screen_name_of(Mode m, uint8_t screen) const {
    uint8_t custom = 0;
    const ScreenId id = screen_for(m, screen, &custom);
    if (id == ScreenId::Custom) return deck_ && custom < deck_->screen_count ? deck_->screens[custom].name : "?";
    const char* n = core::layout::builtin_name(static_cast<uint8_t>(id));
    return n ? n : "?";
}

// --- GO TO -------------------------------------------------------------------

// Two levels: the top lists the modes (each riding mode, DIAG, CONFIG) and
// Wi-Fi; E on a riding mode with more than one screen lists its screens.
// So DIAG and CONFIG are never more than a few rows away.
uint8_t App::picker_rows() const {
    if (picker_mode_ == kPickerTop) return static_cast<uint8_t>(layout_.mode_count + 1);   // + Wi-Fi
    return layout_.screens[picker_mode_];
}

void App::picker_row(uint8_t i, char* left, size_t ln, char* right, size_t rn) const {
    if (picker_mode_ != kPickerTop) {
        const auto m = static_cast<core::nav::Mode>(picker_mode_);
        const bool here = picker_from_.mode == m && picker_from_.screen == i;
        std::snprintf(left, ln, "%s", screen_name_of(m, i));
        std::snprintf(right, rn, "%s", here ? "<" : "");
        return;
    }
    if (i >= layout_.mode_count) {
        std::snprintf(left, ln, "Wi-Fi");
        std::snprintf(right, rn, "%s", wifi_on_ ? "ON" : "off");
        return;
    }
    const auto m = static_cast<core::nav::Mode>(i);
    const char* here = picker_from_.mode == m ? "  <" : "";
    if (core::nav::is_diag(layout_, m)) {
        std::snprintf(left, ln, "DIAG");
        std::snprintf(right, rn, "pages%s", here);
    } else if (core::nav::is_config(layout_, m)) {
        std::snprintf(left, ln, "CONFIG");
        std::snprintf(right, rn, "settings%s", here);
    } else {
        const unsigned n = layout_.screens[i];
        std::snprintf(left, ln, "%s", mode_name_of(m));
        if (n > 1) std::snprintf(right, rn, "%u screens >%s", n, here);
        else std::snprintf(right, rn, "%s%s", screen_name_of(m, 0), here);
    }
}

int App::picker_wifi_row() const {
    return picker_mode_ == kPickerTop ? layout_.mode_count : -1;
}

void App::open_picker(const core::nav::State& from, Canvas& c) {
    picker_ = true;
    picker_from_ = from;
    picker_mode_ = kPickerTop;
    nav_ = from;
    build(ScreenId::Picker);
    active_->enter(c);
    static_cast<PickerScreen*>(active_)->set_cursor(static_cast<uint8_t>(from.mode));
    needs_full_ = true;
}

void App::close_picker(const core::nav::State& to, Canvas& c) {
    picker_ = false;
    nav_ = to;
    enter_current(c);   // the picker is up, so this always builds
    // A screen that came back with a cursor of its own (CONFIG, where the
    // rider left it) keeps it; the rest get nav's.
    const int f = current().focus_now();
    if (f >= 0) nav_.focus = static_cast<uint8_t>(f);
    else current().set_focus(nav_.focus);
}

bool App::picker_input(const core::nav::InputEvent& e, Canvas& c) {
    auto* pk = static_cast<PickerScreen*>(active_);
    const uint8_t rows = picker_rows();
    switch (e.button) {
        case Button::C:
        case Button::D: {
            const uint8_t k = pk->cursor();
            pk->set_cursor(static_cast<uint8_t>(e.button == Button::D ? (k + 1) % rows : (k + rows - 1) % rows));
            return true;
        }
        case Button::E: {
            if (e.press != Press::Short) return true;
            const uint8_t k = pk->cursor();
            core::nav::State to;
            if (picker_mode_ != kPickerTop) {
                to.mode = static_cast<core::nav::Mode>(picker_mode_);
                to.screen = k;
                close_picker(to, c);
            } else if (k < layout_.mode_count) {
                to.mode = static_cast<core::nav::Mode>(k);
                const bool list = layout_.screens[k] > 1 && !core::nav::is_diag(layout_, to.mode) &&
                                  !core::nav::is_config(layout_, to.mode);
                if (!list) { close_picker(to, c); return true; }
                picker_mode_ = k;   // into the mode's screens, on the one the rider was on
                pk->enter(c);       // the Wi-Fi block goes; the list takes its room
                needs_full_ = true;
                pk->set_cursor(picker_from_.mode == to.mode ? picker_from_.screen : 0);
            } else if (ctx_.commands) {
                // Wi-Fi: the same command as CONFIG's row. The picker stays
                // up, so the row shows it change.
                ctx_.commands->post(core::state::Command(core::state::CommandId::WifiToggle));
            }
            return true;
        }
        case Button::B:
            if (e.press != Press::Short) return true;   // a hold's long half: its short one acted
            if (picker_mode_ != kPickerTop) {           // up to the modes, on the one it was in
                const uint8_t m = picker_mode_;
                picker_mode_ = kPickerTop;
                pk->enter(c);
                needs_full_ = true;
                pk->set_cursor(m);
                return true;
            }
            close_picker(picker_from_, c);
            swallow_long_b_ = true;   // this hold's long half
            return true;
        case Button::A:
        default:
            close_picker(picker_from_, c);
            return false;   // and A does what A does, from there
    }
}

void App::set_deck(const core::layout::Deck* d, Canvas* c, uint16_t place) {
    deck_ = d;
    layout_ = core::nav::Layout{};
    if (d) {
        layout_.mode_count = static_cast<uint8_t>(d->mode_count + 2);
        for (uint8_t i = 0; i < d->mode_count; ++i) layout_.screens[i] = d->modes[i].count;
        layout_.screens[d->mode_count] = core::nav::kDiagScreens;
        layout_.screens[d->mode_count + 1] = 1;
    }
    nav_ = core::nav::State{};
    picker_ = false;
    resume_place(place);   // ignored, so home, when it is not in this deck
    cal_active_ = false;
    if (c && active_) {
        destroy_active();   // the screen may be a custom one from the old deck
        c->set_palette(palette_);
        c->set_smooth_shapes(smooth_);
        enter_current(*c);
    }
}

uint16_t App::place_of_custom(uint8_t index) const {
    if (!deck_) return 0;
    for (uint8_t m = 0; m < deck_->mode_count; ++m)
        for (uint8_t i = 0; i < deck_->modes[m].count; ++i)
            if (deck_->modes[m].screens[i] == core::layout::kCustomBase + index)
                return static_cast<uint16_t>((m << 8) | i);
    return 0;
}

void App::set_trip_source(const IPointSource* s) {
    trip_src_ = s;
    if (active_id_ == ScreenId::TripMap) static_cast<TripMapScreen*>(active_)->set_source(s);
}

void App::set_track_source(const IPointSource* s) {
    track_src_ = s;
    if (active_id_ == ScreenId::TrackMap) static_cast<TrackMapScreen*>(active_)->set_source(s);
}

void App::set_lap_history(const uint32_t* laps, size_t n, uint32_t best,
                          const core::state::LapPeak* peaks) {
    laps_ = laps;
    lap_count_ = n;
    best_lap_ = best;
    lap_peaks_ = peaks;
    if (active_id_ == ScreenId::LapHistory) {
        static_cast<LapHistoryScreen*>(active_)->set_history(laps, n, best, peaks);
    }
}

void App::bind_settings(core::config::Settings* s) {
    settings_ = s;
    if (active_id_ == ScreenId::Config) static_cast<ConfigScreen*>(active_)->bind_settings(s);
}

void App::begin(Canvas& c) {
    c.set_palette(palette_);
    c.set_smooth_shapes(smooth_);
    enter_current(c);
}

void App::on_input(const core::nav::InputEvent& e, Canvas& c) {
    if (!active_) return;
    c.set_palette(palette_);
    c.set_smooth_shapes(smooth_);

    // A crash countdown takes any button, and cancels: whatever the press
    // was meant for, a rider who can press one is not hurt badly enough to
    // text anyone. Once the SOS is out, E says "I'm OK" and the rest work.
    {
        using core::crash::Phase;
        const bool cancel = crash_phase_ == Phase::Countdown ||
                            (crash_phase_ == Phase::Sent && e.button == Button::E);
        if (cancel) {
            if (ctx_.commands) ctx_.commands->post(core::state::Command(core::state::CommandId::CrashCancel));
            return;
        }
    }

    // The alert owns E while it is up. A warning the rider has not seen must
    // not be dismissed by a press meant for something else, and a warning
    // they have seen must go away on the first press they make.
    if (alert_.active()) {
        if (e.button == Button::E) {
            alerter_.acknowledge();
            alert_kind_ = core::alert::Kind::None;
            alert_.dismiss();
            restore(kAlertBox);
            return;
        }
    }

    // A text message on the strip waits for E (or its minute). Short E
    // clears it and does nothing else; only while it is the one showing, so
    // a press meant for the screen is never taken by something hidden.
    if (toast_clearable_ && e.button == Button::E && e.press == Press::Short) {
        phone_event_.until_ms = 0;
        phone_event_.clearable = false;
        toast_clearable_ = false;
        toast_.hide();
        restore(kToastBox);
        return;
    }

    // GO TO. Long B opens it on the screen the hold began on: the short B
    // that started the hold has already moved one on, so it goes back.
    if (picker_ && active_id_ != ScreenId::Picker) picker_ = false;   // rebuilt under it
    const bool b_followed = b_moved_;
    b_moved_ = false;
    const bool swallow = swallow_long_b_;
    swallow_long_b_ = false;
    if (picker_) {
        if (picker_input(e, c)) return;
    } else if (e.button == Button::B && e.press == Press::Long) {
        if (!swallow) open_picker(b_followed ? b_from_ : nav_, c);
        return;
    }

    Screen& s = current();
    if (s.handle(e)) {
        const int f = s.focus_now();
        if (f >= 0) nav_.focus = static_cast<uint8_t>(f);
        return;
    }

    // DIAG is a menu, not a carousel: E on the menu opens the page under the
    // cursor, B on a page comes back to the menu with the cursor on it, and
    // B on the menu has nothing to walk to. After the page's own handle(),
    // so a page that wants E (UPDATE's actions) still has it.
    if (core::nav::is_diag(layout_, nav_.mode)) {
        using core::nav::Press;
        if (nav_.screen == 0 && e.button == Button::E && e.press == Press::Short) {
            // The row below the pages is the build's program, not a page.
            if (nav_.focus >= DiagMenuScreen::kPages) {
                if (ctx_.program) ctx_.program->launch();
                return;
            }
            go_screen(static_cast<uint8_t>(nav_.focus + 1), 0, c);
            return;
        }
        if (e.button == Button::B) {
            if (nav_.screen != 0) {
                b_from_ = nav_;
                b_moved_ = true;
                go_screen(0, static_cast<uint8_t>(nav_.screen - 1), c);
            }
            return;
        }
    }

    const uint8_t focus = s.focus_count();
    const core::nav::State before = nav_;
    nav_ = core::nav::step(nav_, e, layout_, focus);

    // Only a screen that stays is told its focus moved: one being left would
    // save the reset cursor as where it was (CONFIG's memo).
    const bool same_screen = nav_.mode == before.mode && nav_.screen == before.screen;
    if (nav_.focus != before.focus && same_screen) s.set_focus(nav_.focus);
    if (e.button == Button::B && e.press == Press::Short && !(nav_ == before)) {
        b_from_ = before;
        b_moved_ = true;
    }
    if (nav_.mode != before.mode || nav_.screen != before.screen) {
        enter_current(c);
        current().set_focus(nav_.focus);
    }
}

void App::go_screen(uint8_t screen, uint8_t focus, Canvas& c) {
    nav_.screen = screen;
    nav_.focus = focus;
    enter_current(c);
    current().set_focus(focus);
}

bool App::show(ScreenId id, Canvas& c) {
    for (uint8_t i = 0; i < core::nav::place_count(layout_); ++i) {
        const core::nav::Place p = core::nav::place_at(layout_, i);
        if (screen_for(p.mode, p.screen) != id) continue;
        nav_.mode = p.mode;
        nav_.screen = p.screen;
        nav_.focus = 0;
        enter_current(c);
        current().set_focus(0);
        return true;
    }
    return false;
}

bool App::update_crash(const core::state::Frame& f) {
    using core::crash::Phase;
    using core::crash::Ack;
    const core::crash::State& cr = f.crash;
    const Phase was = crash_phase_;
    crash_phase_ = cr.phase;
    if (cr.phase == Phase::Idle) {
        if (was != Phase::Idle) {
            alert_.dismiss();
            restore(kAlertBox);
            alert_kind_ = core::alert::Kind::None;   // an alert under it comes back
        }
        return false;
    }
    char big[28];
    const char* hint = "E: I'm OK (texts them that too)";
    if (cr.phase == Phase::Countdown) {
        std::snprintf(big, sizeof big, "CRASH? SOS IN %us", static_cast<unsigned>(cr.countdown_s));
        hint = "Any button cancels";
    } else {
        const bool answered = f.ble_diag.sos_ack_id == cr.sos_id;
        const auto ack = static_cast<Ack>(answered ? f.ble_diag.sos_ack : 0);
        const char* what = ack == Ack::Texted ? "SOS TEXTED"
                         : ack == Ack::Off    ? "SOS OFF ON PHONE"
                         : ack == Ack::Failed ? "SOS FAILED, RETRY"
                         : f.ble_diag.ctrl_subscribed ? "SOS SENDING" : "SOS: NO PHONE";
        std::snprintf(big, sizeof big, "%s", what);
    }
    alert_.show(big, color::kAlarm, hint);
    return true;
}

void App::update_alert(const core::state::Frame& f) {
    using core::alert::Kind;
    const Kind k = alerter_.update(f);
    // Nothing is drawn over the name card or the gauge sweep, and the
    // alerter has kept its clock meanwhile, so a fault present at key-on is
    // shown the moment the dash is.
    if (splash_on_ || !sweep_done_) return;
    if (update_crash(f)) return;
    if (k == alert_kind_) return;
    alert_kind_ = k;
    if (k == Kind::None) {
        // Whatever it covered has to be painted back: that box, not the
        // whole screen.
        alert_.dismiss();
        restore(kAlertBox);
    } else {
        const bool grave = k == Kind::NoPulse || k == Kind::BikeDown || k == Kind::BatteryHigh;
        alert_.show(core::alert::text(k), grave ? color::kAlarm : color::kWarn);
    }
}

void App::update_slip(const core::state::Frame& f) {
    core::slip::Reading r;
    const bool on = !ctx_.settings || ctx_.settings->slip_bar;
    // Not over the name card or the sweep, which own the whole screen.
    if (on && !splash_on_ && sweep_done_) {
        const bool fused = f.fused.speed_valid;
        const float road = fused ? f.fused.speed_mph : f.gnss.speed_mph;
        // A wheel sensor the firmware has faulted reads 0; leave it out
        // rather than call it a lock (core::slip::Meter::update).
        const bool front_ok = f.health[core::state::Dev::FrontWheel].state !=
                              core::state::DevState::Fault;
        const bool rear_ok = f.health[core::state::Dev::RearWheel].state !=
                             core::state::DevState::Fault;
        r = slip_meter_.update(f.motion.front_mph, front_ok, f.motion.rear_mph,
                               rear_ok, road, fused || f.gnss.fix, f.t_ms,
                               core::slip::Config{});
    }
    const bool was = slip_bar_.active();
    slip_bar_.set(r.kind, r.pct);
    // The bar covered the top of the screen, which is title and chrome, not
    // only widgets: put that strip back, from the ground up. On a dirt bike
    // this happens every time a spin or a lock ends, so a whole frame (two
    // frame periods of wire) each time was a stutter the rider could see.
    if (was && !slip_bar_.active()) restore(kSlipBar);
}

namespace {

// `src` into `dst`, cut to fit on a UTF-8 boundary, ending "..." when cut:
// the toast is one line of a fixed width, and the font cuts nothing itself.
void clip(char* dst, size_t cap, const char* src) {
    size_t len = std::strlen(src);
    if (len < cap) {
        std::memcpy(dst, src, len + 1);
        return;
    }
    size_t n = cap > 4 ? cap - 4 : 0;
    while (n > 0 && (static_cast<unsigned char>(src[n]) & 0xC0) == 0x80) --n;
    std::memcpy(dst, src, n);
    std::memcpy(dst + n, "...", 4);
}

void fmt_secs(char* buf, size_t n, uint32_t ms, int places) {
    core::units::fmt_float(buf, n, ms / 1000.0f, places);
}

}  // namespace

void App::ToastEvent::set(const char* b, const char* s, Color c, uint32_t until) {
    clip(big, sizeof big, b);
    clip(small, sizeof small, s);
    color = c;
    until_ms = until ? until : 1;
}

bool App::ToastEvent::live(uint32_t now) const {
    return until_ms != 0 && static_cast<int32_t>(until_ms - now) > 0;
}

void App::update_toast(const core::state::Frame& f) {
    namespace st = core::stunt;
    using P = core::state::Perf;
    const core::config::Settings* cfg = ctx_.settings;
    const bool popups = !cfg || cfg->popups;
    const bool notify_on = !cfg || cfg->notify_on;
    const uint32_t now = f.t_ms;

    // Whatever was already there at the first frame is history, not news;
    // and a counter back at 0 (a source that started over) is nothing new.
    if (!toast_seen_init_) {
        toast_seen_init_ = true;
        seen_perf_ = f.perf.seq;
        seen_hrr_ = f.hr_recovery.seq;
        seen_stunt_ = f.stunt.seq;
        seen_notify_ = f.notify.seq;
        seen_line_refused_ = f.lap.line_refused_seq;
    }

    char big[40], small[64], a[16], b[16];
    const bool metric = cfg && cfg->unit_system ==
                                   static_cast<uint8_t>(core::units::System::Metric);
    const char* dunit = metric ? "km/h" : "mph";

    // Heart-rate recovery, parked after a ride: the minute's fall, and the
    // second minute's if it stayed parked. HEART shows it itself.
    if (f.hr_recovery.seq != seen_hrr_) {
        seen_hrr_ = f.hr_recovery.seq;
        const core::state::HrRecovery& r = f.hr_recovery;
        if (r.has_drop2) {
            std::snprintf(big, sizeof big, "HR RECOVERY %+d", -static_cast<int>(r.drop2));
            std::snprintf(small, sizeof small, "bpm in 2 min, from %u", static_cast<unsigned>(r.from_bpm));
        } else {
            std::snprintf(big, sizeof big, "HR RECOVERY %+d", -static_cast<int>(r.drop1));
            std::snprintf(small, sizeof small, "bpm in 1 min, from %u%s",
                          static_cast<unsigned>(r.from_bpm),
                          r.count > 1 && r.drop1 >= r.best_drop1 ? "   BEST TODAY" : "");
        }
        if (popups && r.seq != 0 && active_id_ != ScreenId::Heart) {
            game_event_.set(big, small, color::kGood, now + kRecoveryToastMs);
        }
    }

    if (f.perf.seq != seen_perf_) {
        seen_perf_ = f.perf.seq;
        const uint8_t m = f.perf.event;
        const P::Result& r = f.perf.last[m < P::kCount ? m : 0];
        const bool best = f.perf.event_best;
        if (m == P::Brake1 || m == P::Brake2) {
            const float d = metric ? r.x * 0.3048f : r.x;
            core::units::fmt_float(a, sizeof a, d, 0);
            fmt_secs(b, sizeof b, r.ms, 2);
            std::snprintf(big, sizeof big, "%s %s %s", perf_metric_name(m, metric), a, metric ? "M" : "FT");
            std::snprintf(small, sizeof small, "%s s%s", b, best ? "   NEW BEST" : "");
        } else {
            fmt_secs(a, sizeof a, r.ms, 2);
            std::snprintf(big, sizeof big, "%s %ss", perf_metric_name(m, metric), a);
            if (m >= P::Ft60) {
                const float trap = metric ? r.x * 1.609344f : r.x;
                core::units::fmt_float(b, sizeof b, trap, 0);
                std::snprintf(small, sizeof small, "trap %s %s%s", b, dunit, best ? "   NEW BEST" : "");
            } else {
                std::snprintf(small, sizeof small, "%s", best ? "NEW BEST" : "");
            }
        }
        // Only a new best: every pull-away from a stop is a run, and a
        // toast for each would be noise. PERF lists them all, and shows them
        // there itself.
        if (popups && f.perf.seq != 0 && best && active_id_ != ScreenId::Perf) {
            game_event_.set(big, small, color::kWarn, now + kPerfToastMs);
        }
    }

    // STUNT shows the trick itself, bigger; the strip would only cover its
    // records. SPEED shows it in the lean gauge's place, as it does a jump.
    const bool stunt_toasts = popups && active_id_ != ScreenId::Stunt &&
                              active_id_ != ScreenId::Speed;
    if (f.stunt.seq != seen_stunt_) {
        seen_stunt_ = f.stunt.seq;
        const core::state::Stunt& s = f.stunt;
        if (s.kind == st::Looped) {
            std::snprintf(big, sizeof big, "LOOPED OUT!");
            std::snprintf(small, sizeof small, "no points, combo lost");
            if (stunt_toasts && s.seq != 0) game_event_.set(big, small, color::kAlarm, now + kStuntToastMs);
        } else {
            std::snprintf(big, sizeof big, "%s! +%u", st::grade_name(s.kind, s.grade),
                          static_cast<unsigned>(s.points));
            fmt_secs(a, sizeof a, s.ms, 1);
            const char* land = st::landing_name(s.landing);
            core::units::fmt_float(b, sizeof b, metric ? s.ft * 0.3048f : s.ft, 0);
            int k = std::snprintf(small, sizeof small, "%ss %s%s %d deg", a, b, metric ? "m" : "ft",
                                  static_cast<int>(s.peak_deg + 0.5f));
            if (land[0] && k < static_cast<int>(sizeof small)) {
                k += std::snprintf(small + k, sizeof small - k, "  %s", land);
            }
            if (s.mult_x10 > 10 && k < static_cast<int>(sizeof small)) {
                k += std::snprintf(small + k, sizeof small - k, "  x%u.%u",
                                   s.mult_x10 / 10u, s.mult_x10 % 10u);
            }
            if (s.record && k < static_cast<int>(sizeof small)) {
                std::snprintf(small + k, sizeof small - k, "  RECORD");
            }
            if (stunt_toasts && s.seq != 0) {
                game_event_.set(big, small, s.record ? color::kWarn : color::kGood,
                                now + kStuntToastMs);
            }
        }
    }

    // A Set line that `logic` refused: the answer to a press, so it shows
    // whatever Popups says.
    if (f.lap.line_refused_seq != seen_line_refused_) {
        seen_line_refused_ = f.lap.line_refused_seq;
        const float need_mph = cfg ? core::config::lap_view(*cfg).min_speed_mph : 10.0f;
        core::units::fmt_float(a, sizeof a, metric ? need_mph * 1.609344f : need_mph, 0);
        std::snprintf(small, sizeof small, "ride over %s %s, then hold E", a, dunit);
        game_event_.set("LINE NOT SET", small, color::kWarn, now + kLineToastMs);
    }

    const core::state::Notify& n = f.notify;
    const bool moving = f.motion.best_mph >= kMovingMph;
    if (n.seq != seen_notify_) {
        seen_notify_ = n.seq;
        const char* label = n.kind == 'M' ? "MSG " : n.kind == 'X' ? "MISSED " : "";
        std::snprintf(big, sizeof big, "%s%s", label, n.who);
        const bool text = n.text[0] && (!moving || (cfg && cfg->notify_text_moving));
        // The strip holds about 36 characters of the message: a glance.
        // CRUISE -> PHONE has the rest.
        clip(small, 37, text ? n.text : n.text[0] ? "stop to read" : "");
        if (notify_on && n.seq != 0 && n.kind != 'C' && n.kind != 0) {
            phone_event_.set(big, small, n.kind == 'X' ? color::kWarn : color::kAccent,
                             now + (n.kind == 'M' ? kMessageToastMs : kNotifyToastMs));
            phone_event_.clearable = n.kind == 'M';
        }
    }

    // What shows now: a ringing call over everything, then a trick under
    // way, then the newest finished event while it lasts. Never over the
    // name card or the sweep, and never under an alert.
    const bool allowed = !splash_on_ && sweep_done_ && !alert_.active();
    const bool was = toast_.active();
    bool showing_clearable = false;
    if (allowed && notify_on && core::media::ringing(n, now)) {
        std::snprintf(big, sizeof big, "CALL %s", n.who);
        toast_.show(big, "incoming call", color::kGood);
    } else if (allowed && active_ && current().prompt()) {
        // A custom screen's action that asks twice (CustomScreen::handle).
        toast_.show(current().prompt(), "any other button cancels", color::kWarn);
    } else if (allowed && phone_event_.live(now)) {
        // A message waits a minute, so whether its text shows is decided as
        // it shows, not when it came: stop, and it can be read.
        const char* line = phone_event_.small;
        char msg[40];
        if (phone_event_.clearable && n.kind == 'M' && n.text[0]) {
            const bool text = !moving || (cfg && cfg->notify_text_moving);
            clip(msg, 37, text ? n.text : "stop to read");
            line = msg;
        }
        toast_.show(phone_event_.big, line, phone_event_.color,
                    phone_event_.clearable ? "E: clear" : "");
        showing_clearable = phone_event_.clearable;
    } else if (allowed && stunt_toasts && f.stunt.live_kind != st::None) {
        const core::state::Stunt& s = f.stunt;
        fmt_secs(a, sizeof a, s.live_ms, 1);
        std::snprintf(big, sizeof big, "%s %ss", s.live_kind == st::Stoppie ? "STOPPIE" : "WHEELIE", a);
        core::units::fmt_float(b, sizeof b, metric ? s.live_ft * 0.3048f : s.live_ft, 0);
        int k = std::snprintf(small, sizeof small, "%s%s  %d deg  +%u", b, metric ? "m" : "ft",
                              static_cast<int>((s.live_kind == st::Stoppie ? -s.live_deg : s.live_deg) + 0.5f),
                              static_cast<unsigned>(s.live_points * s.combo_x10 / 10.0f));
        if (s.combo_x10 > 10 && k < static_cast<int>(sizeof small)) {
            k += std::snprintf(small + k, sizeof small - k, "  x%u.%u", s.combo_x10 / 10u,
                               s.combo_x10 % 10u);
        }
        if (s.live_balance && k < static_cast<int>(sizeof small)) {
            std::snprintf(small + k, sizeof small - k, "  BALANCE!");
        }
        toast_.show(big, small, color::kAccent);
    } else if (allowed && game_event_.live(now)) {
        toast_.show(game_event_.big, game_event_.small, game_event_.color);
    } else {
        toast_.hide();
    }
    // What it covered goes back, as for the alert: that strip, not the screen.
    if (was && !toast_.active()) restore(kToastBox);
    toast_clearable_ = showing_clearable;
}

DASH_BIG_FRAME_BEGIN   // the sweep's Frame copy (1.1 kB); runs on render's 8 kB + App stack
void App::update(const core::state::Frame& f) {
    if (!active_) return;
    // STAT -> HEART's ten minutes, kept whatever screen is up.
    if (hr_history_) hr_history_->update(f.heart, f.t_ms);
    wifi_on_ = f.wifi.state != core::wifi::State::Off;
    update_alert(f);
    update_slip(f);
    update_toast(f);
    const bool dev = f.ota.known && f.ota.role != core::ota::Role::Stable;
    if (dev != dev_running_) {
        dev_running_ = dev;
        needs_full_ = true;
    }
    // CONFIG -> Display -> Palette: every pixel on the glass changes colour.
    const uint8_t pal = ctx_.settings ? ctx_.settings->palette : 0;
    if (pal != palette_) {
        palette_ = pal;
        needs_full_ = true;
    }
    // CONFIG -> Display -> Smooth shapes: every edge on the glass may change.
    const bool smooth = !ctx_.settings || ctx_.settings->smooth_shapes;
    if (smooth != smooth_) {
        smooth_ = smooth;
        needs_full_ = true;
    }
    // The FPS counter: turned on, it is drawn as damage; turned off, the
    // patch it covered is painted back, like a dismissed alert.
    const bool fps = ctx_.settings && ctx_.settings->show_fps;
    if (fps != fps_on_) {
        fps_on_ = fps;
        if (fps) fps_tag_.touch();
        else restore(kFpsTag);
    }
    if (fps_on_ && ctx_.system) fps_tag_.set(ctx_.system->render_hz_x10, ctx_.system->render_sent_hz);

    // The phone's keyboard: the search opening, or its text changing, while
    // the rider is elsewhere. On NAV it was the pod typing.
    const bool typed = f.nav.search != core::state::Nav::SearchOff &&
                       (search_was_ == core::state::Nav::SearchOff || std::strcmp(f.nav.query, query_was_) != 0);
    if (typed && active_id_ != ScreenId::Nav) {
        nav_jump_ = true;
        needs_full_ = true;   // render loops call render() only for a whole frame
    }
    search_was_ = f.nav.search;
    std::memcpy(query_was_, f.nav.query, sizeof query_was_);

    // CONFIG hands itself over to the gear calibration page while `logic`
    // has a run open, and takes itself back at the end. Entering needs a
    // canvas, so the swap itself waits for render(); until then the old
    // screen is still the one being shown.
    const bool cal = f.gear_cal.phase != 0 && core::nav::is_config(layout_, nav_.mode);
    if (cal != cal_active_) {
        cal_swap_ = true;
        // A whole frame, which is the only time a render loop calls render()
        // -- where the swap happens. Without it the page was never built on
        // the board: only a test that called render() itself ever saw it.
        needs_full_ = true;
        // CONFIG comes back where it was. Its memo was saved when the
        // calibration page was built in its place.
        if (!cal) config_resume_ = true;
        cal_active_ = cal;
        return;
    }

    // The splash first, timed from the first frame like the sweep. It
    // draws itself and nothing else, so the screen underneath only starts
    // being fed frames once it is over.
    if (!splash_started_) {
        splash_started_ = true;
        splash_start_ms_ = f.t_ms;
        splash_on_ = ctx_.settings && ctx_.settings->splash;
    }
    if (splash_on_) {
        const uint32_t t = f.t_ms - splash_start_ms_;
        if (t < kSplashMs) {
            // The card is painted whole once; after that only the bar
            // moves, so only the bar goes to the panel (a whole frame each
            // time was 31 ms of wire, every frame, for a second and a half).
            const uint16_t pm = static_cast<uint16_t>(t * 1000u / kSplashMs);
            if (pm != splash_permille_) {
                splash_permille_ = pm;
                splash_bar_dirty_ = true;
            }
            char ver[sizeof splash_ver_];
            std::snprintf(ver, sizeof ver, "%s", f.ota.known ? f.ota.running_ver : "");
            if (std::strcmp(ver, splash_ver_) != 0) {
                std::memcpy(splash_ver_, ver, sizeof ver);
                needs_full_ = true;
            }
            return;
        }
        splash_on_ = false;
        needs_full_ = true;
    }

    // The start-up sweep (core/sweep) rewrites the frame the screen sees,
    // timed from the first frame drawn rather than from boot, so the whole
    // sweep is on the panel however long the hardware took to come up. Once
    // it has ended it stays ended.
    if (!sweep_done_) {
        if (!sweep_started_) {
            sweep_started_ = true;
            sweep_start_ms_ = f.t_ms;
        }
        core::sweep::Config sc;
        if (const core::config::Settings* s = ctx_.settings) {
            sc.enabled = s->gauge_sweep;
            sc.duration_ms = s->sweep_ms;
            sc.peak_rpm = s->shift_flash_rpm;
            sc.gears = s->gear_count;
        }
        core::state::Frame swept = f;
        if (core::sweep::apply(swept, f.t_ms - sweep_start_ms_, sc)) {
            current().update(swept);
            return;
        }
        sweep_done_ = true;
    }

    current().update(f);
}
DASH_BIG_FRAME_END

void App::render_splash(Canvas& c) {
    c.fill(color::kBg);
    const int16_t cx = static_cast<int16_t>(kScreenW / 2);
    c.draw_text(cx, 96, "CRF250F", color::kAlarm, 8, Align::Center);
    c.draw_text(cx, 168, "DASH", theme::secondary, 3, Align::Center);
    if (splash_ver_[0]) {
        c.draw_text(cx, 270, splash_ver_, theme::secondary, 1, Align::Center);
    }
    // A bar that fills over the splash, so it reads as "starting", not hung.
    const Rect& track = kSplashBar;
    c.draw_rect(track, theme::rule);
    const int16_t w = static_cast<int16_t>((kSplashBarW - 4) * splash_permille_ / 1000);
    if (w > 0) {
        c.fill_rect(Rect{static_cast<int16_t>(track.x + 2), static_cast<int16_t>(track.y + 2), w,
                         static_cast<int16_t>(kSplashBarH - 4)},
                    color::kAlarm);
    }
}

void App::restore(const Rect& r) {
    for (int i = 0; i < restore_n_; ++i) {
        if (restore_[i].x == r.x && restore_[i].y == r.y &&
            restore_[i].w == r.w && restore_[i].h == r.h) return;
    }
    if (restore_n_ < kMaxRestore) restore_[restore_n_++] = r;
    else needs_full_ = true;
}

void App::paint_region(Canvas& c) {
    // What render(c, true) draws, for whatever part of the screen the
    // canvas is windowed onto, without touching any widget's dirty state:
    // this is one rectangle among the frame's damage, not a new frame.
    c.fill(color::kBg);
    draw_title(c);
    current().draw_background(c);
    for (Widget* w : current().widgets()) {
        if (w && c.intersects(w->bounds)) w->render(c);
    }
    if (slip_bar_.active() && c.intersects(slip_bar_.bounds)) slip_bar_.render(c);
    if (toast_.active() && c.intersects(toast_.bounds)) toast_.render(c);
    if (alert_.active() && c.intersects(alert_.bounds)) alert_.render(c);
    if (dev_running_ && c.intersects(dev_tag_.bounds)) dev_tag_.render(c);
    if (fps_on_ && c.intersects(fps_tag_.bounds)) fps_tag_.render(c);
}

void App::render(Canvas& c, bool full) {
    if (!active_) return;
    c.set_palette(palette_);
    c.set_smooth_shapes(smooth_);
    if (cal_swap_) {
        cal_swap_ = false;
        enter_current(c);
    }
    if (nav_jump_) {
        nav_jump_ = false;
        if (!picker_ && !cal_active_) show(ScreenId::Nav, c);
    }
    if (splash_on_) {
        render_splash(c);
        return;
    }

    const bool repaint = full || needs_full_;
    if (repaint) {
        c.fill(color::kBg);
        // Drawn here rather than by each screen: the App is the only thing
        // that knows both halves, and fifteen hardcoded title strings would
        // be fifteen chances to disagree with the screen's own name().
        draw_title(c);
        current().draw_background(c);
        // A band-based repaint has no memory of what was on the panel, so
        // everything has to be redrawn, not just what changed.
        for (Widget* w : current().widgets()) if (w) w->touch();
        needs_full_ = false;
        restore_n_ = 0;
    }

    // A widget outside the canvas's band is still cleared: on a band-by-band
    // repaint the band that does hold it has drawn it, or will.
    for (Widget* w : current().widgets()) {
        if (!w || !w->dirty) continue;
        if (c.intersects(w->bounds)) w->render(c);
        w->clear_dirty();
    }

    if (slip_bar_.active()) {
        if (c.intersects(slip_bar_.bounds)) slip_bar_.render(c);
        slip_bar_.clear_dirty();
    }
    if (toast_.active()) {
        if (c.intersects(toast_.bounds)) toast_.render(c);
        toast_.clear_dirty();
    }

    // Last, and over everything: the one widget allowed to break the
    // one-screen-at-a-time rule (§7.4).
    if (alert_.active()) {
        if (c.intersects(alert_.bounds)) alert_.render(c);
        alert_.clear_dirty();
    }
    if (dev_running_) {
        if (c.intersects(dev_tag_.bounds)) dev_tag_.render(c);
        dev_tag_.clear_dirty();
    }
    if (fps_on_) {
        if (c.intersects(fps_tag_.bounds)) fps_tag_.render(c);
        fps_tag_.clear_dirty();
    }
}

size_t App::damage(Damage* out, size_t max) {
    if (!active_ || needs_full_ || max == 0) return 0;
    size_t n = 0;
    if (splash_on_) {
        if (splash_bar_dirty_) out[n++] = Damage{nullptr, kSplashBar};
        return n;
    }

    // Uncovered patches first; a widget inside one is drawn again by its own
    // damage below, the same pixels twice rather than a missing one.
    for (int i = 0; i < restore_n_ && n < max; ++i) {
        Damage dm;
        dm.r = restore_[i];
        dm.region = true;
        out[n++] = dm;
    }

    for (Widget* w : current().widgets()) {
        if (!w || !w->dirty) continue;
        Rect rs[kMaxPerWidget];
        const int k = w->damage(rs, kMaxPerWidget);
        if (n + static_cast<size_t>(k) > max) {
            // More than a frame's worth of pieces: send the lot.
            needs_full_ = true;
            return 0;
        }
        for (int i = 0; i < k; ++i) out[n++] = Damage{w, rs[i]};
    }
    // The overlays go only when they changed themselves. Where a widget
    // under them changed, draw_damage() has already put them back on top.
    if (slip_bar_.active() && slip_bar_.dirty && n < max) out[n++] = Damage{&slip_bar_, slip_bar_.bounds};
    if (toast_.active() && toast_.dirty && n < max) out[n++] = Damage{&toast_, toast_.bounds};
    if (alert_.active() && alert_.dirty && n < max) out[n++] = Damage{&alert_, alert_.bounds};
    if (dev_running_ && dev_tag_.dirty && n < max) out[n++] = Damage{&dev_tag_, dev_tag_.bounds};
    if (fps_on_ && fps_tag_.dirty && n < max) out[n++] = Damage{&fps_tag_, fps_tag_.bounds};
    return n;
}

void App::draw_damage(Canvas& c, const Damage& d) {
    c.set_palette(palette_);
    c.set_smooth_shapes(smooth_);
    if (d.region) {
        paint_region(c);
        return;
    }
    if (!d.w) {
        render_splash(c);
        return;
    }
    d.w->render(c);
    // The FPS counter is the topmost thing on the glass: nothing goes over it.
    if (d.w == &fps_tag_) return;
    // Over everything, as on a full repaint: an overlay whose own pixels
    // did not change still has to cover what was just drawn under it.
    if (d.w != &slip_bar_ && d.w != &alert_ && d.w != &dev_tag_ && d.w != &toast_ &&
        slip_bar_.active() && d.r.intersects(slip_bar_.bounds)) {
        slip_bar_.render(c);
    }
    if (d.w != &toast_ && d.w != &alert_ && d.w != &dev_tag_ && toast_.active() &&
        d.r.intersects(toast_.bounds)) {
        toast_.render(c);
    }
    if (d.w != &alert_ && alert_.active() && d.r.intersects(alert_.bounds)) alert_.render(c);
    if (d.w != &dev_tag_ && dev_running_ && d.r.intersects(dev_tag_.bounds)) dev_tag_.render(c);
    if (fps_on_ && d.r.intersects(fps_tag_.bounds)) fps_tag_.render(c);
}

void App::clear_damage() {
    splash_bar_dirty_ = false;
    restore_n_ = 0;
    if (active_) {
        for (Widget* w : current().widgets()) if (w) w->clear_dirty();
    }
    slip_bar_.clear_dirty();
    toast_.clear_dirty();
    alert_.clear_dirty();
    dev_tag_.clear_dirty();
    fps_tag_.clear_dirty();
}

}  // namespace ui
