// Every screen in the firmware (§7.1).
//
//   Cruise  big speed · media · trip stats · trip map · minimal
//   Track   race · lap timer · lap history · track map · session
//   Stat    all data · engine · attitude
//   Diag    sensors · gps · system · bus and I/O · radio
//   Config  the generated ConfigItem list
//
// Layout is `static constexpr Rect` at the top of each implementation, per
// §7.5. There is no layout engine and there should not be one — the whole
// layout of a screen ought to be readable in ten lines.
#pragma once
#include "ui/screen.hpp"
#include "core/state/track_buffer.hpp"
#include "core/layout/deck.hpp"
#include "core/layout/fields.hpp"

namespace ui {

// --- Cruise -------------------------------------------------------------

class SpeedScreen final : public Screen {
public:
    const char* name() const override { return "SPEED"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    // No title bar: this screen is read at speed and wants every pixel.
    bool wants_title() const override { return false; }
    // C/D/short-E: nav does nothing with them here (focus_count() is 0, and
    // short E is always free — see ui/app.hpp), so this screen claims them
    // for §11's reserved "Ctrl" characteristic: previous, next, play/pause.
    bool handle(const core::nav::InputEvent& e) override;
    WidgetList widgets() override;
    // This is the screen the panel budget is decided on, so it is the one
    // worth naming: the wire-cost report is read to find out which widget
    // to make cheaper.
    const char* widget_name(size_t i) const override;

private:
    // Everything on this screen that moves is a widget, including the tach
    // bar and the lean gauge. Only widgets are tracked for redraw, so live
    // data painted as background would be refreshed on a full repaint and
    // never in between — on a partially updated panel it simply stops.
    BigNumber   speed_;
    BigNumber   rpm_;
    ShiftStrip  shift_;
    Label       gear_;
    Label       clock_;
    TachBar     bar_stem_;
    TachBar     bar_flare_;
    LeanGauge   lean_;
    Label       sats_;
    Label       hdop_;
    // The worst-off device, in two lines: the name big enough to read at a
    // glance and what is wrong with it underneath. Both blank when the bike
    // is healthy, which is nearly always.
    Label       fault_;
    Label       fault_what_;
    MediaRow    song_;
    MediaRow    album_;
    MediaRow    artist_;
    MediaProgress progress_;
    Label       odo_;
    Label       trip_;
    Label       hr_;
    Label       hr_unit_;
    Label       lim_;          // the posted limit; amber with the mph over it when over
    Label       lim_cap_;
    // The ECU's engine temperature and manifold pressure, right of the lean
    // gauge. Blank unless the K-line adapter is heard.
    Bar         eng_bar_;
    Label       eng_val_;
    Label       eng_cap_;
    Bar         map_bar_;
    Label       map_val_;
    Label       map_cap_;
    Widget*     list_[28] = {};
};

// The dedicated now-playing screen: title/artist/album at a size actually
// meant to be read, a big progress ring, and speed kept small beside them
// so this is still useful moving, not just parked. SpeedScreen's own media
// block stays as it is — a glance while the speed is the point — this is
// the screen for when the song is the point.
// The phone's last call or message (§11.1 `N`). The text only when stopped,
// unless CONFIG -> Phone -> Text moving says otherwise.
class PhoneScreen final : public Screen {
public:
    const char* name() const override { return "PHONE"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    WidgetList widgets() override;

private:
    static constexpr int kLines = 3;
    Label   kind_;
    Label   who_;
    Label   line_[kLines];
    Label   age_;
    Label   link_;
    Widget* list_[4 + kLines] = {};
};

class MediaScreen final : public Screen {
public:
    const char* name() const override { return "MEDIA"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    // Same three inputs, same meaning, as SpeedScreen — one control scheme
    // for §11's Ctrl everywhere in Cruise, not a screen-specific one.
    bool handle(const core::nav::InputEvent& e) override;
    WidgetList widgets() override;
    void set_cover(const core::media::cover::Copy* c) { art_.set_source(c); }
    void set_lyrics(const core::media::lyrics::Copy* l) { lyrics_ = l; }

private:
    BigNumber     speed_;
    Label         lim_;
    Label         lim_cap_;
    AlbumArt      art_;
    MediaRow      song_;
    MediaRow      album_;
    MediaRow      artist_;
    MediaBar      bar_;
    Widget*       list_[8] = {};
    const core::media::lyrics::Copy* lyrics_ = nullptr;
};

// Speed and the time, and nothing else. For a long road section where the
// rest of the dash is noise — no tach bar, no lean gauge, no tiles, and no
// title bar either, because a screen showing one number does not need to be
// told apart from anything.
class MinimalScreen final : public Screen {
public:
    const char* name() const override { return "MINIM"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    bool wants_title() const override { return false; }
    WidgetList widgets() override;

private:
    BigNumber speed_;
    Label     clock_;
    Label     lim_;       // SPEED's limit block, above the number
    Label     lim_cap_;
    Widget*   list_[4] = {};
};

// Turn-by-turn routing on the map from the card (core::route,
// docs/navigation.md). Two views. The picker lists where to go: the
// waypoints that are set, the card's favourites, the nearest fuel and food,
// then the speed limit (E up, hold E down: 50 to 75 by 5, off) and dirt roads; E
// goes, and on a waypoint row hold E drops it here. Guidance shows the next
// turn as an arrow, its distance and road, what is left, and the road's
// posted limit; hold E stops. When nothing connects under the speed limit
// the rider is told: E routes at any speed, hold E stops.
class NavScreen final : public Screen {
public:
    const char* name() const override { return "NAV"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    bool handle(const core::nav::InputEvent& e) override;
    WidgetList widgets() override;
    uint8_t focus_count() const override;
    // nav moved the cursor: any reset still waiting is out of date.
    void set_focus(uint8_t f) override { focus_ = f; reset_focus_ = -1; }
    int focus_now() const override {
        const int f = reset_focus_;
        reset_focus_ = -1;
        return f;
    }
    // The route view's map: the bike's trace and the planned route.
    void set_source(const IPointSource* src) { map_.set_source(src); }
    void set_route(const IPointSource* route) { map_.set_route(route); }

private:
    enum class View : uint8_t { Picker, Search, Guide };
    void lay_out(View v);
    void update_picker(const core::state::Frame& f);
    void update_search(const core::state::Frame& f);
    void update_guide(const core::state::Frame& f);
    bool handle_search(const core::nav::InputEvent& e);
    void place_cursor();              // cursor_ onto an enabled key, as near as it can

    Blank     gut_l_;
    Blank     gut_r_;
    Blank     gut_m_;               // guidance only: between the arrow and the numbers
    // The picker.
    Label     head_;
    Table     table_;               // the picker's list, and the search's results
    Label     phint_;
    // "Where to?"
    Label     squery_;
    Label     sstatus_;
    KeyGrid   keys_;
    // Guidance.
    TurnArrow arrow_;
    Label     dist_;
    Label     dist_unit_;
    Label     road_;
    Label     limit_cap_;
    Label     limit_;
    Label     remain_;
    Label     status_;
    Label     hint_;
    // The route view, in place of the arrow and the numbers: on its own
    // when no route fits the speed limit, and E while guiding.
    MapView   map_;
    bool      show_map_ = false;    // laid out with the map
    bool      want_map_ = false;    // the rider's E while guiding
    Widget*   list_[12] = {};
    uint8_t   n_list_ = 0;
    View      view_ = View::Picker;
    bool      laid_out_ = false;
    uint8_t   phase_ = 0;
    uint8_t   focus_ = 0;
    mutable int reset_focus_ = -1;  // where to put nav's cursor after a handled press
    uint8_t   rows_ = 0;            // "Where to?" + destinations + speed limit + dirt
    uint8_t   n_dest_ = 0;
    bool      avoid_dirt_ = false;
    uint8_t   limit_ix_ = 0;        // core::config::kNavLimitMph index
    uint8_t   kind_[core::state::Nav::kMaxDest] = {};
    uint8_t   waypoint_[core::state::Nav::kMaxDest] = {};
    // The search.
    uint8_t   search_ = 0;          // core::state::Nav::Search
    bool      in_list_ = false;     // the cursor is on the results, not the keys
    uint64_t  enabled_ = 0;         // KeyGrid keys that can be pressed
    // The keyboard's cursor, a KeyGrid key (-1: put it on the first
    // letter). The screen moves it itself on C/D, so after a key it stays
    // where it was, or goes to the nearest key still on offer.
    int       cursor_ = -1;
    uint8_t   n_hits_ = 0;
};

class TripScreen final : public Screen {
public:
    const char* name() const override { return "TRIP"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    bool handle(const core::nav::InputEvent& e) override;
    WidgetList widgets() override;

private:
    ValueBox odo_, trip_a_, trip_b_, fuel_, hours_, top_;
    Label    hint_;
    Widget*  list_[7] = {};
};

class TripMapScreen final : public Screen {
public:
    const char* name() const override { return "MAP"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    WidgetList widgets() override;
    void set_source(const IPointSource* src) { map_.set_source(src); }
    void set_route(const IPointSource* route) { map_.set_route(route); }

private:
    MapView  map_;
    ValueBox distance_;
    ValueBox heading_;
    ValueBox speed_;
    Widget*  list_[4] = {};
};

// --- Track --------------------------------------------------------------

class LapScreen final : public Screen {
public:
    const char* name() const override { return "LAP"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    bool handle(const core::nav::InputEvent& e) override;
    WidgetList widgets() override;

private:
    Label     current_;
    Label     last_;
    Label     best_;
    Label     ideal_;
    DeltaBar  delta_;
    ValueBox  lap_count_;
    ValueBox  speed_;
    Label     phase_;
    Label     split_title_;
    Label     split_;
    Widget*   list_[10] = {};
};

class LapHistoryScreen final : public Screen {
public:
    const char* name() const override { return "LAPS"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    WidgetList widgets() override;

    // The logic task owns lap history; the screen is handed a view of it.
    // `peaks` runs parallel to `laps_ms`, or is null.
    void set_history(const uint32_t* laps_ms, size_t count, uint32_t best_ms,
                     const core::state::LapPeak* peaks = nullptr);

private:
    Table           table_;
    Widget*         list_[1] = {};
    const uint32_t* laps_ = nullptr;
    const core::state::LapPeak* peaks_ = nullptr;
    size_t          lap_count_ = 0;
    uint32_t        best_ms_ = 0;
    // What the table was last built from. It only changes when a lap is
    // scored, so it is not rebuilt (and reformatted) every frame.
    bool            shown_ = false;
    size_t          shown_count_ = 0;
    uint32_t        shown_best_ = 0;
    const core::state::LapPeak* shown_peaks_ = nullptr;
};

class TrackMapScreen final : public Screen {
public:
    const char* name() const override { return "TRACK"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    WidgetList widgets() override;
    void set_source(const IPointSource* src) { map_.set_source(src); }

private:
    MapView  map_;
    Label    lap_;
    ValueBox to_line_;
    DeltaBar delta_;
    Widget*  list_[4] = {};
};

// The screen for riding a track day: the revs across the whole top, the
// gear as big as the panel allows, the running lap and the delta, and the
// last and best laps. Nothing else -- the factory "track" layouts strip the
// screen to this, and riders say that is the right call. No title bar.
// E does what it does on LAP: hold to set the line here, tap to re-arm.
class RaceScreen final : public Screen {
public:
    const char* name() const override { return "RACE"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    bool wants_title() const override { return false; }
    bool handle(const core::nav::InputEvent& e) override;
    WidgetList widgets() override;
    const char* widget_name(size_t i) const override;

private:
    RevBar   rev_;
    Label    gear_;
    Label    status_;
    Label    current_;
    DeltaBar delta_;
    Label    last_;
    Label    best_;
    Label    hr_;
    Widget*  list_[8] = {};
};

// The ride so far, on one page: the laps (best, ideal, the track's record),
// how far and how long, how fast, how far over, how high. What a rider wants
// to read in the paddock, and nothing that needs reading while moving.
class SessionScreen final : public Screen {
public:
    const char* name() const override { return "SESSION"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    WidgetList widgets() override;

private:
    static constexpr int kTiles = 9;
    void     show(int i, const char* text, bool valid);
    Label    track_;
    Label    value_[kTiles];
    Widget*  list_[1 + kTiles] = {};
};

// --- Stat ---------------------------------------------------------------

// "0-60 MPH", "1/8 MILE", "60-0 KM/H": a core::state::Perf::Metric by name,
// in the thresholds `metric` riders get.
const char* perf_metric_name(uint8_t m, bool metric);

// The performance timers (core::perf): what the timer is doing, and each
// run's last and best. E forgets the bests.
class PerfScreen final : public Screen {
public:
    const char* name() const override { return "PERF"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    WidgetList widgets() override;
    bool handle(const core::nav::InputEvent& e) override;

private:
    static constexpr int kRows = core::state::Perf::kCount;
    Label   status_;
    Label   name_[kRows];
    Label   last_[kRows];
    Label   best_[kRows];
    Widget* list_[1 + 3 * kRows] = {};
};

// Wheelies and stoppies (core::stunt): the trick under way or the last one,
// its angle against the balance-point band, the combo, and the session's
// score and records. E starts a new session score.
class StuntScreen final : public Screen {
public:
    const char* name() const override { return "STUNT"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    WidgetList widgets() override;
    bool handle(const core::nav::InputEvent& e) override;

private:
    static constexpr int kTiles = 6;
    Label   head_;      // WHEELIE, or LAST: SICK
    Label   time_;      // the trick's time, big
    Label   detail_;    // angle, points, landing
    Label   combo_;
    Label   score_;
    Bar     angle_;     // lift, 0..70 degrees
    Label   value_[kTiles];
    Widget* list_[6 + kTiles] = {};
};

// The rider's heart rate from the watch (core/hr): the reading, its zone
// against CONFIG's max, and this power-on's average, highest and lowest.
class HeartScreen final : public Screen {
public:
    const char* name() const override { return "HEART"; }
    // ui::App's ten minutes, which outlive this screen.
    void set_history(const core::hr::History* h) { graph_.set_source(h); }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    WidgetList widgets() override;

private:
    static constexpr int kTiles = 4;
    Label   bpm_;       // the reading, big
    Label   zone_;      // Z1..Z5
    HrGraph graph_;     // the last ten minutes, from the App's History
    Label   status_;    // the link, the watch's name
    Label   value_[kTiles];
    Widget* list_[4 + kTiles] = {};
};

class AllDataScreen final : public Screen {
public:
    const char* name() const override { return "ALL"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    WidgetList widgets() override;

private:
    Table   table_;
    Widget* list_[1] = {};
};

class EngineScreen final : public Screen {
public:
    const char* name() const override { return "ENGINE"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    WidgetList widgets() override;

private:
    // Every reading the K-line adapter sends, in a grid, plus engine hours.
    ValueBox  rpm_, hours_, ecu_rpm_, tps_, idle_sd_, eng_, air_, map_, volts_, inj_;
    Sparkline rpm_trace_;
    static constexpr uint32_t kRpmTraceMs = 100;
    uint32_t  rpm_trace_ms_ = 0;
    Label     ecu_;
    Widget*   list_[12] = {};
};

class AttitudeScreen final : public Screen {
public:
    const char* name() const override { return "IMU"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    bool handle(const core::nav::InputEvent& e) override;
    WidgetList widgets() override;

private:
    LeanIndicator lean_;
    ValueBox      pitch_, yaw_, g_lat_, g_vert_;
    ValueBox      airtime_, best_air_, land_g_;
    Widget*       list_[8] = {};
};

// --- Diag ---------------------------------------------------------------

// DIAG's front page: its pages as a list, like CONFIG's submenus, each with
// a one-word reading of how it stands. C and D move, E opens a page, and B
// on a page comes back here with the cursor where it was (ui::App), so a
// page eight screens along is not eight presses of B away.
class DiagMenuScreen final : public Screen {
public:
    static constexpr uint8_t kPages = 8;
    const char* name() const override { return "MENU"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    WidgetList widgets() override;
    uint8_t focus_count() const override { return rows(); }
    void set_focus(uint8_t f) override;

private:
    // A build with a ui::IProgram has it as one more row, below the pages.
    uint8_t rows() const {
        return static_cast<uint8_t>(kPages + (has_ctx() && ctx().program ? 1 : 0));
    }

    Table   table_;
    Widget* list_[1] = {};
    uint8_t focus_ = 0;
};

class SensorsScreen final : public Screen {
public:
    void draw_background(Canvas& c) override;
    const char* name() const override { return "SENSORS"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    WidgetList widgets() override;

private:
    StatusDot dots_[core::state::kDevCount];
    Widget*   list_[core::state::kDevCount] = {};
};

class GpsScreen final : public Screen {
public:
    const char* name() const override { return "GPS"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    WidgetList widgets() override;

private:
    Table   table_;
    Widget* list_[1] = {};
};

// Sensor fusion (core::fusion, docs/fusion.md): the fused road speed and
// how sure it is, and each source beside it -- what it reads, how far that
// is from the fused speed, and whether the filter is using it, gating it
// out this step, or has called it suspect. Then the accelerometer's bias,
// the wheel sensors' verdicts, and how often the filter has had to restart.
class FusionScreen final : public Screen {
public:
    const char* name() const override { return "FUSION"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    WidgetList widgets() override;

private:
    Table   table_;
    Widget* list_[1] = {};
};

class SystemScreen final : public Screen {
public:
    const char* name() const override { return "SYSTEM"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    WidgetList widgets() override;

private:
    void temp_row(char* buf, size_t n, float c, bool valid) const;
    Table   table_;
    Widget* list_[1] = {};
};

// Supply, VIN and battery health (core::battery): what the battery rests
// at, how far it sagged on the last start, and what the charging system is
// putting back.
class PowerScreen final : public Screen {
public:
    const char* name() const override { return "POWER"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    WidgetList widgets() override;

private:
    Table   table_;
    Widget* list_[1] = {};
};

class BusScreen final : public Screen {
public:
    const char* name() const override { return "BUS"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    WidgetList widgets() override;

private:
    Table   table_;
    Widget* list_[1] = {};
};

class RadioScreen final : public Screen {
public:
    const char* name() const override { return "RADIO"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    WidgetList widgets() override;

private:
    Table   table_;
    Label   note_;
    Widget* list_[2] = {};
};

// The two firmware slots and updating them (§11.7). Three actions, each a
// focusable row; everything else is read-only. Promotion is only ever done
// here, by hand, from the dev image being kept. Every action is refused by
// `ota` unless parked, and the status line says so.
class UpdateScreen final : public Screen {
public:
    const char* name() const override { return "UPDATE"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    bool handle(const core::nav::InputEvent& e) override;
    WidgetList widgets() override;
    uint8_t focus_count() const override { return kActions; }
    void set_focus(uint8_t f) override { focus_ = f; armed_ = 0; }

private:
    static constexpr uint8_t kActions = 4;
    // Boot dev once and Promote want E twice, as CONFIG's confirmed
    // actions do: the row number + 1 after the first E, 0 otherwise.
    uint8_t armed_ = 0;
    Label   running_;
    Label   other_;
    Label   c6_;
    Label   status_;
    Table   actions_;
    // The hotspot: network and password big enough to type from, then
    // the address and how long until it turns itself off.
    Label   wifi_join_;
    Label   wifi_info_;
    QrCode  wifi_qr_;
    Widget* list_[8] = {};
    uint8_t focus_ = 0;
};

// --- Config -------------------------------------------------------------

class ConfigScreen final : public Screen {
public:
    const char* name() const override { return "CONFIG"; }
    // Its own title, "CONFIG/Bike", as widgets: it changes without a repaint.
    bool wants_title() const override { return false; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    bool handle(const core::nav::InputEvent& e) override;
    WidgetList widgets() override;
    uint8_t focus_count() const override;
    void set_focus(uint8_t f) override { focus_ = f; armed_key_ = 0; }
    int focus_now() const override { return focus_; }

    // The screen reads Settings and never writes it: an edit goes up as a
    // ConfigSet and `logic`, the one writer, applies it (rule 2). It used
    // to edit in place from render, on the other core from logic's own
    // writes to the same table.
    void bind_settings(const core::config::Settings* s) { settings_ = s; }

    // Where CONFIG was: the submenu, the cursor, an edit in progress. The
    // App saves it when the gear calibration page takes CONFIG's place (and
    // destroys this screen), and hands it back to the new one.
    struct Memo {
        bool    in_group = false;
        uint8_t group = 0;
        uint8_t focus = 0;
        bool    editing = false;
    };
    Memo memo() const { return Memo{in_group_, group_, focus_, editing_}; }
    // Coming back from the gear calibration page: the next enter() puts the
    // submenu and the cursor back where `m` says instead of starting over.
    void resume(const Memo& m) {
        in_group_ = m.in_group;
        group_ = m.group;
        focus_ = m.focus;
        editing_ = m.editing;
        resume_ = true;
    }

private:
    bool                    resume_ = false;
    Table                   table_;
    Label                   hint_;
    Label                   crumb_;     // the section open, after "CONFIG/"
    Label                   where_;     // "3/12", top right
    Widget*                 list_[4] = {};
    const core::config::Settings* settings_ = nullptr;
    // The list's top row, kept between frames so the view scrolls only when
    // the cursor would leave it, and keeps a heading above its first item.
    uint8_t                 first_ = 0;
    // The last action run, for the row's answer: "..." until what it shows
    // changes (or kRanMs), then that. ran_ms_ 0 is stamped on the next frame.
    uint16_t                ran_key_ = 0;
    uint32_t                ran_ms_ = 0;
    TextBuf<20>             ran_before_;
    TextBuf<20>             focus_state_;   // the focused action's state, last frame
    void                    section_rows(const core::state::Frame& f);
    // The value last posted for `pending_key_`, until Settings shows it:
    // a second press before logic has applied the first steps on from
    // here, not from the old value, or it would be lost.
    bool                    has_pending_ = false;
    uint16_t                pending_key_ = 0;
    float                   pending_val_ = 0.0f;
    // Two levels: the list of submenus, then one submenu's items. `group_`
    // is the submenu open, or the one to put the cursor back on.
    bool                    in_group_ = false;
    uint8_t                 group_ = 0;
    uint8_t                 focus_ = 0;
    bool                    editing_ = false;
    // A confirmed action (ConfigItem::confirm) that has had its first E:
    // the next E runs it, any other button forgets it. 0 for none.
    uint16_t                armed_key_ = 0;
    // The value the item shows now: what was posted, until logic applies it.
    float                   current(const core::config::ConfigItem& it);
    void                    post_value(const core::config::ConfigItem& it, float v);
};

// The gear calibration page, which takes over CONFIG while a run is open
// (core/gearcal). One screen, three pages by phase: the intro with what the
// learner has seen so far, one gear at a time, and the results. Its whole
// state comes from Frame::gear_cal; the buttons post commands and `logic`
// decides what they did.
class GearCalScreen final : public Screen {
public:
    const char* name() const override { return "GEAR CAL"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    bool handle(const core::nav::InputEvent& e) override;
    WidgetList widgets() override;

private:
    Label   head_;
    Label   status_;
    Label   detail_;
    Bar     bar_;
    Label   line_;
    Table   table_;
    Label   hint_;
    Widget* list_[7] = {};
    uint8_t phase_ = 0;
};

// One readout of a custom screen: a datapoint from the Frame in one of the
// core::layout::Style looks. One widget class for every style, so a screen
// is an array of them and needs nothing built on the heap.
class ReadoutWidget : public Widget {
public:
    static constexpr int kTraceLen = 120;
    // `trace` only for Style::Spark: kTraceLen samples the screen owns, each
    // the fraction of lo..hi in 0..254, kNoSample for no reading.
    static constexpr uint8_t kNoSample = 255;
    void configure(const core::layout::Readout* r, uint8_t* trace);
    void update(const core::state::Frame& f, const core::layout::ShowCtx& c);
    void render(Canvas& c) override;

private:
    const core::layout::Readout*  r_ = nullptr;
    const core::layout::FieldDef* f_ = nullptr;
    TextBuf<32>  text_;
    TextBuf<20>  road_;          // Style::Turn: the road after the turn (19 characters)
    TextBuf<12>  time_;          // Style::Turn: the time to the turn, "45 s"
    const char*  unit_ = "";
    bool         valid_ = false;
    bool         lit_ = false;
    // Where the value sits, in the steps the style can show (a bar's pixels,
    // a gauge's degrees, a segment count, a heading): it repaints only
    // when this changes. -1: no reading. Turn: kind * 1000 + degrees + 500.
    int16_t      level_ = 0;
    Color        ink_ = 0;
    int16_t      speed_shown_ = -1;   // the live speed's whole number on screen; -1 none
    uint8_t*     trace_ = nullptr;
    uint8_t      trace_n_ = 0;
    uint8_t      trace_head_ = 0;
    uint32_t     trace_next_ms_ = 0;
};

// A screen the rider drew on the hotspot page (docs/custom-screens.md §4):
// chrome from the deck drawn as background, readouts as widgets. Short E runs
// the screen's CONFIG action, asking twice for one that loses something.
class CustomScreen final : public Screen {
public:
    void set_deck(const core::layout::Deck* d, uint8_t index);
    const char* name() const override;
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    bool wants_title() const override;
    bool handle(const core::nav::InputEvent& e) override;
    WidgetList widgets() override;
    const char* widget_name(size_t i) const override;
    const char* prompt() const override { return armed_ ? prompt_ : nullptr; }
    uint8_t index() const { return index_; }

private:
    const core::layout::Deck*   deck_ = nullptr;
    const core::layout::Screen* screen_ = nullptr;
    uint8_t        index_ = 0;
    ReadoutWidget  ro_[core::layout::kMaxReadoutsPerScreen];
    Widget*        list_[core::layout::kMaxReadoutsPerScreen] = {};
    uint8_t        n_ = 0;
    uint8_t        traces_[core::layout::kMaxSparksPerScreen][ReadoutWidget::kTraceLen] = {};
    bool           armed_ = false;
    char           prompt_[28] = {};
};

// The hotspot's join line ("<ssid> pass <pw>"), its status line and the join
// QR's text, all empty while it is off (UPDATE page and GO TO).
void wifi_lines(const core::state::Wifi& w, char* join_line, size_t jn, char* info_line,
                size_t in, char* qr_text, size_t qn);

// What the picker lists, from ui::App: a row per place it can go (every
// riding screen, DIAG, CONFIG), then its shortcuts.
class IPickerSource {
public:
    virtual uint8_t picker_rows() const = 0;
    virtual void    picker_row(uint8_t i, char* left, size_t left_n, char* right,
                               size_t right_n) const = 0;
    // The Wi-Fi row's index, or -1 where the list has none (a mode's screens).
    virtual int     picker_wifi_row() const = 0;
protected:
    ~IPickerSource() = default;
};

// GO TO: long B from anywhere. Every place in one list, C/D to move, E to
// go, B to come back, so any screen is a look and a few presses away
// instead of a count of A and B presses made blind (ui::App drives it).
class PickerScreen final : public Screen {
public:
    static constexpr uint8_t kVisible = Table::kRows;   // 12: as many as Table holds
    void set_source(const IPickerSource* s) { src_ = s; }
    const char* name() const override { return "GO TO"; }
    void enter(Canvas& c) override;
    void update(const core::state::Frame& f) override;
    void draw_background(Canvas& c) override;
    WidgetList widgets() override;
    void set_cursor(uint8_t i);
    uint8_t cursor() const { return cursor_; }

private:
    void fill();
    const IPickerSource* src_ = nullptr;
    Table   table_;
    Label   wifi_join_;   // under the Wi-Fi row while it is on, as on UPDATE
    Label   wifi_info_;
    QrCode  wifi_qr_;
    Widget* list_[4] = {};
    uint8_t n_ = 1;
    uint8_t cursor_ = 0;
    uint8_t first_ = 0;   // the list's row at the top of the window
};

}  // namespace ui
