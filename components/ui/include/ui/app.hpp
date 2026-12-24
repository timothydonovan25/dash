// The screen registry and the render loop.
//
// This is the only place that knows which screens exist and which mode they
// belong to. `nav` decides where the rider is, the App decides what that
// means, and the render task calls `update()` then `render()` once a frame.
#pragma once
#include "core/hr/hr.hpp"
#include <algorithm>
#include <cstddef>
#include "ui/screens.hpp"
#include "core/alert/alert.hpp"
#include "core/nav/nav.hpp"

namespace ui {

// Every screen type, in one list: the App keeps only the active screen
// alive, in storage sized and aligned for the largest of these.
template <typename... T>
struct ScreenStorage {
    static constexpr size_t size  = std::max({sizeof(T)...});
    static constexpr size_t align = std::max({alignof(T)...});
};
using AllScreens = ScreenStorage<
    SpeedScreen, MediaScreen, MinimalScreen, TripScreen, NavScreen, TripMapScreen, PhoneScreen,
    RaceScreen, LapScreen, LapHistoryScreen, TrackMapScreen, SessionScreen, AllDataScreen, EngineScreen,
    AttitudeScreen, PerfScreen, StuntScreen, HeartScreen, DiagMenuScreen, SensorsScreen, GpsScreen, FusionScreen, SystemScreen, PowerScreen, BusScreen,
    RadioScreen, UpdateScreen, ConfigScreen, GearCalScreen, CustomScreen, PickerScreen>;

// Which screen is alive. Order follows the modes, but nothing depends on it.
enum class ScreenId : uint8_t {
    None,
    Speed, Media, Trip, TripMap, Nav, Minimal, Phone,
    Race, Lap, LapHistory, TrackMap, Session,
    AllData, Engine, Attitude, Perf, Stunt, Heart,
    DiagMenu, Sensors, Gps, Fusion, System, Power, Bus, Radio, Update,
    Config, GearCal,
    // A screen the rider drew: which one is App::custom_index_.
    Custom,
    // GO TO, over whichever screen long B was held on (never in a deck).
    Picker,
};

class App : private IPickerSource {
public:
    explicit App(const Context& ctx);
    ~App();
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    // Lays out the first screen. Must be called before update or render.
    void begin(Canvas& c);

    // A debounced button event from `input`. Screens get first refusal —
    // the config screen wants C and D while it is editing a value — and
    // anything they do not take goes to the navigation state machine.
    void on_input(const core::nav::InputEvent& e, Canvas& c);

    void update(const core::state::Frame& f);

    // Repaints the widgets that changed. `full` forces everything, which is
    // what a screen change and a panel reset both need.
    void render(Canvas& c, bool full = false);

    // True while a whole-screen repaint is outstanding: the first frame, a
    // screen change, a dev image starting. The render task asks, and clears
    // it once it has actually pushed a full frame. A dismissed alert or a
    // cleared slip bar is not one: that is a region in damage().
    bool needs_full_repaint() const { return needs_full_; }

    // The panel's contents are no longer known (it was reset): the next
    // frame goes out whole.
    void invalidate() { needs_full_ = true; }

    // A partial update, for when no full repaint is due. One rectangle that
    // has to go to the panel, and what draws it (null: the splash).
    struct Damage {
        Widget* w = nullptr;
        Rect    r;
        // A patch of screen whose contents are unknown, painted from the
        // ground up: background, chrome, every widget under it, overlays.
        // What an overlay that has just gone away leaves behind.
        bool    region = false;
    };
    static constexpr size_t kMaxDamage = 64;

    // This frame's rectangles, in order. Each is drawn with draw_damage()
    // into a canvas windowed onto it, which puts the alert and the dev tag
    // back on top wherever it overlaps them, so an overlay is resent only
    // when it changed itself. Clears nothing: call clear_damage() once all
    // of them are on the panel, or they come round again next frame.
    // The bike's render task, the simulator and test_ui all use this, so
    // what is costed, what is sent and what is checked are one thing.
    size_t damage(Damage* out, size_t max);
    void draw_damage(Canvas& c, const Damage& d);
    void clear_damage();

    // The name card at key-on, before the sweep. Whole milliseconds.
    static constexpr uint32_t kSplashMs = 1000;
    bool splashing() const { return splash_on_; }
    void clear_full_repaint() {
        needs_full_ = false;
        splash_bar_dirty_ = false;
        restore_n_ = 0;
    }

    // The screen on the panel. Only one screen exists at a time: a screen is
    // built when it is entered and destroyed when it is left, so a reference
    // to it does not survive a screen change, and anything a screen keeps
    // between visits (a cursor, a trace) starts again. Not before begin().
    Screen& current() { return *active_; }
    ScreenId current_id() const { return active_id_; }
    const core::nav::State& nav_state() const { return nav_; }
    // The mode and screen, (mode << 8) | screen, saved across key-off.
    uint16_t place() const {
        return static_cast<uint16_t>((static_cast<unsigned>(nav_.mode) << 8) | nav_.screen);
    }
    // Before begin(): start on a saved place(). One out of range (another
    // firmware's layout, blank NVS) is ignored.
    void resume_place(uint16_t p) {
        const unsigned m = p >> 8, sc = p & 0xFFu;
        if (m >= layout_.mode_count || sc >= layout_.screens[m]) return;
        nav_.mode = static_cast<core::nav::Mode>(m);
        nav_.screen = static_cast<uint8_t>(sc);
    }
    const char* mode_name() const;

    // The rider's modes and screens (core::layout, docs/custom-screens.md).
    // Null: the stock layout, from the switch in screen_for(). The deck is
    // not copied: it lives in PSRAM, owned by the wiring, and must outlive
    // the App or the next set_deck(). Before begin() it only sets the
    // layout; after, it repaints everything and goes to `place` ((mode << 8)
    // | screen, as place()), or home if that is not in the new deck: a place
    // in the old deck means nothing in this one, so the caller says which.
    void set_deck(const core::layout::Deck* d, Canvas* c = nullptr, uint16_t place = 0);
    // Where custom screen `index` is in the current deck, as place(); 0
    // (home) if no mode holds it.
    uint16_t place_of_custom(uint8_t index) const;
    const core::layout::Deck* deck() const { return deck_; }
    // A few seconds of warning along the bottom strip, from outside the
    // Frame: render's "layout refused" when the card's file does not check out.
    void notice(const char* big, const char* small, uint32_t now_ms) {
        game_event_.set(big, small, color::kWarn, now_ms + 6000);
    }

    AlertOverlay& alert() { return alert_; }
    // Which alert the overlay is showing, None if it is down or dismissed.
    core::alert::Kind alert_kind() const { return alert_kind_; }
    SlipBar& slip_bar() { return slip_bar_; }
    Toast& toast() { return toast_; }

    // Wiring for the things a screen reads but does not own. The App keeps
    // it and hands it to the screen each time that screen is built.
    // The heart-rate history STAT -> HEART graphs; the App writes it.
    void set_hr_history(core::hr::History* h) { hr_history_ = h; }
    // render's copy of the phone's album cover, kept current by render.
    void set_cover(const core::media::cover::Copy* c) { cover_ = c; }
    // render's copy of the phone's newest lyric sheet (2.38), kept current by render.
    void set_lyrics(const core::media::lyrics::Copy* l) { lyrics_ = l; }
    void set_trip_source(const IPointSource* s);
    // The planned route, for the trip map (core::route); null for none.
    void set_route_source(const IPointSource* s) { route_src_ = s; }
    void set_track_source(const IPointSource* s);
    // `peaks`, when given, runs parallel to `laps`: each lap's top speed,
    // rpm and lean, for LAPS.
    void set_lap_history(const uint32_t* laps, size_t n, uint32_t best,
                         const core::state::LapPeak* peaks = nullptr);
    void bind_settings(core::config::Settings* s);

    // Screen count per mode, for tests and for the diag dump.
    const core::nav::Layout& layout() const { return layout_; }

    // GO TO (long B) is up.
    bool picker_open() const { return picker_; }

private:
    // GO TO's rows (IPickerSource): the modes and Wi-Fi, or one mode's screens.
    uint8_t picker_rows() const override;
    void    picker_row(uint8_t i, char* left, size_t left_n, char* right,
                       size_t right_n) const override;
    int     picker_wifi_row() const override;
    void open_picker(const core::nav::State& from, Canvas& c);
    void close_picker(const core::nav::State& to, Canvas& c);
    // A press while GO TO is up. False: closed, and the press goes on to be
    // what it would have been (A changes mode from where the rider was).
    bool picker_input(const core::nav::InputEvent& e, Canvas& c);
    const char* mode_name_of(core::nav::Mode m) const;
    void        draw_title(Canvas& c);
    const char* screen_name_of(core::nav::Mode m, uint8_t screen) const;

    // `custom`, for ScreenId::Custom: the deck's screen index.
    ScreenId screen_for(core::nav::Mode m, uint8_t index, uint8_t* custom = nullptr) const;
    void     enter_current(Canvas& c);
    // Straight to a screen of the current mode, with the cursor at `focus`:
    // DIAG's menu and back.
    void     go_screen(uint8_t screen, uint8_t focus, Canvas& c);
    // To wherever the layout puts `id`, in whatever mode; false if it has none.
    bool     show(ScreenId id, Canvas& c);
    // Destroys the active screen, if any, and builds `id` in its place.
    void     build(ScreenId id);
    void     destroy_active();

    const Context&    ctx_;
    core::nav::State  nav_{};
    // GO TO. `picker_from_` is where the rider was, and where B goes back to.
    bool              picker_ = false;
    core::nav::State  picker_from_{};
    // Which list is up: the modes, or one mode's screens (its index).
    static constexpr uint8_t kPickerTop = 0xFF;
    uint8_t           picker_mode_ = kPickerTop;
    // The short B a hold begins with moves a screen on before the long one
    // says "picker": this is where it moved from, so the picker opens on the
    // screen the rider was looking at.
    bool              b_moved_ = false;
    core::nav::State  b_from_{};
    // A hold of B that closed the picker: its long half must not reopen it.
    bool              swallow_long_b_ = false;
    bool              wifi_on_ = false;   // for GO TO's Wi-Fi row
    core::nav::Layout layout_{};

    // The one live screen. 21 screens held at once were 12.9 kB of the
    // render task's stack, and every new screen added to it; one at a time
    // is the largest screen, whatever the count.
    alignas(AllScreens::align) unsigned char slot_[AllScreens::size];
    Screen*          active_ = nullptr;
    ScreenId         active_id_ = ScreenId::None;
    const core::layout::Deck* deck_ = nullptr;
    uint8_t          custom_index_ = 0;    // the custom screen built, or to build

    // What the screens are handed when they are built.
    const IPointSource*     trip_src_ = nullptr;
    const IPointSource*     route_src_ = nullptr;
    const IPointSource*     track_src_ = nullptr;
    const uint32_t*         laps_ = nullptr;
    size_t                  lap_count_ = 0;
    uint32_t                best_lap_ = 0;
    const core::state::LapPeak* lap_peaks_ = nullptr;
    // STAT -> HEART's graph: the last ten minutes, fed every Frame. Owned by
    // the wiring (PSRAM), not by the App: the App is on render's stack and
    // must stay within 1 kB of its screen slot.
    core::hr::History*      hr_history_ = nullptr;
    const core::media::cover::Copy* cover_ = nullptr;
    const core::media::lyrics::Copy* lyrics_ = nullptr;
    core::config::Settings* settings_ = nullptr;
    // CONFIG's submenu and cursor, kept while the gear calibration page has
    // its place, and given back when CONFIG is built again.
    ConfigScreen::Memo      config_memo_{};
    bool                    config_resume_ = false;
    bool                    config_seen_ = false;   // config_memo_ holds a place

    AlertOverlay     alert_;
    // Decides what goes in alert_; see update_alert().
    core::alert::Alerter alerter_;
    core::alert::Kind    alert_kind_ = core::alert::Kind::None;
    void             update_alert(const core::state::Frame& f);
    // A crash's countdown and SOS (core::crash) take the alert box over
    // any alert; the phase is kept so a press can cancel it.
    core::crash::Phase   crash_phase_ = core::crash::Phase::Idle;
    bool                 update_crash(const core::state::Frame& f);

    // Wheelspin and lockup (core/slip), over the top of every screen.
    SlipBar              slip_bar_;
    core::slip::Meter    slip_meter_;
    void                 update_slip(const core::state::Frame& f);

    // The strip along the bottom: tricks, timed runs, the phone. What it
    // last showed for an event, so a live trick taking it over for a moment
    // can hand it back; and which events it has already shown.
    Toast                toast_;
    bool                 toast_seen_init_ = false;
    uint16_t             seen_perf_ = 0, seen_stunt_ = 0, seen_notify_ = 0, seen_hrr_ = 0;
    uint16_t             seen_line_refused_ = 0;
    // Two kinds of event, so a trick cannot bury a message: the phone's,
    // and the game's (a trick, a run).
    struct ToastEvent {
        uint32_t until_ms = 0;     // 0: nothing to show
        char     big[28] = {};
        char     small[44] = {};
        Color    color = color::kAccent;
        bool     clearable = false;   // waits for E (a text message)
        void set(const char* b, const char* s, Color c, uint32_t until);
        bool live(uint32_t now) const;
    };
    ToastEvent           phone_event_;
    // The strip is showing a message E clears (set by update_toast).
    bool                 toast_clearable_ = false;
    ToastEvent           game_event_;
    void                 update_toast(const core::state::Frame& f);

    // A dev image (§11.7) wears this on every screen.
    DevTag           dev_tag_;
    bool             dev_running_ = false;
    // CONFIG -> Diag -> FPS counter: the render rate, top-left, over
    // everything (SystemInfo::render_hz_x10).
    FpsTag           fps_tag_;
    bool             fps_on_ = false;
    uint8_t          palette_ = 0;   // the canvas palette, from Settings::palette
    bool             smooth_ = true; // Settings::smooth_shapes, set on the canvas with the palette
    bool             needs_full_ = true;
    // CONFIG shows the gear calibration page instead while a run is open.
    bool             cal_active_ = false;
    bool             cal_swap_ = false;
    // Typing on the phone's keyboard (Feed `I`) brings NAV's "Where to?" up:
    // what the last frame said, and a jump waiting for render()'s canvas.
    uint8_t          search_was_ = 0;
    char             query_was_[25] = {};
    bool             nav_jump_ = false;

    // The start-up gauge sweep: when the first frame arrived, and whether
    // the sweep has finished for good.
    bool             splash_started_ = false;
    bool             splash_on_ = false;
    uint32_t         splash_start_ms_ = 0;
    uint16_t         splash_permille_ = 0;
    bool             splash_bar_dirty_ = false;
    char             splash_ver_[32] = {};
    void             render_splash(Canvas& c);

    // Patches of screen an overlay has just uncovered (the slip bar, an
    // alert, the toast), repainted as damage rather than as a whole frame: the slip bar
    // is 2.9 ms of wire and the alert box 6.7, a full repaint 31.
    static constexpr int kMaxRestore = 3;
    Rect             restore_[kMaxRestore] = {};
    int              restore_n_ = 0;
    void             restore(const Rect& r);
    void             paint_region(Canvas& c);

    bool             sweep_started_ = false;
    bool             sweep_done_ = false;
    uint32_t         sweep_start_ms_ = 0;
};

}  // namespace ui
