# CRF250F Dashboard — Feature Reference

Every feature of the v2 firmware, its tools and its simulator, as of
firmware **1.62** (`bike-doom`), 2026-11-02. This is the reference for
*what exists and how it behaves*; `CLAUDE.md` keeps only the rules and the
traps, and `system-architecture.md` the argument for the shape.

**Read this first.** Everything below is *written*. The parts under
`components/core/` and `components/ui/` are host-tested (`test/test_*.cpp`)
and run in the simulator. The parts that talk to hardware compile and link
for the ESP32-P4, and **only some of it has run on the bike board**:
`docs/bringup.md`'s status table is the one record of what has. Where a
feature is a placeholder or runs on guessed thresholds, its section says so.

Each section gives what the feature does, where it lives in the code, and
how a rider reaches it. Paths are relative to the repo root.

### Find a feature by its code

| Code | § | Code | § |
|---|---|---|---|
| `core/alert` | 11.1 | `core/log` (blackbox, detail) | 23 |
| `core/attitude` | 14.1 | `core/media`, `core/media/apple` | 24 |
| `core/battery`, `core/power` | 21 | `core/nav` | 3, 9 |
| `core/ble` (pairing) | 24 | `core/nmea`, `core/fixtime` | 16, 7.1 |
| `core/c6` (C6 firmware push) | 24 | `core/ota` | 26 |
| `core/crash` (crash SOS) | 24.3 | `core/ecu` (K-line adapter link) | 35 |
| `core/config` | 10, 34 | `core/perf` | 19 |
| `core/delta` | 7.3 | `core/session` | 7.6 |
| `core/flash` (`still`) | 28 | `core/shift`, `core/tach` | 12 |
| `core/fusion` | 13 | `core/slip` | 11.3 |
| `core/gear`, `core/gearcal` | 15 | `core/state` (slots, Frame, Command) | 2, 34 |
| `core/geo`, `core/lap` | 7 | `core/stunt` | 20 |
| `core/health` | 22 | `core/sun` | 27 |
| `core/hr` | 24.2 | `core/sweep` | 5 |
| `core/input` | 3 | `core/track` | 7.5 |
| `core/jump` | 14.2 | `core/trip`, `core/units` | 17 |
| `core/waypoint` | 18 | `core/wifi` | 25 |
| `core/tpms` (BLE TPMS) | 24.4 | `core/fuel` (fuel log) | 17.1 |
| `core/telltale` (built, not wired) | 37 | | |
| `core/route`, `services/route_store` | 6.5, 18 | `tools/routegraph` | 18 |
| `ui/` widgets, `Shadow`, fonts | 4 | `ui::Toast` | 11.2 |
| `components/doom` | 31.1 | `sim/` | 29 |
| `tools/`, `mount/` | 30 | `demo_p4/` | 31 |
| `core/layout`, `ui::CustomScreen`, `services/layout_store` | 36 | `tools/frame_fields.py`, `tools/screens/` | 36 |

---

## Contents

1. [Hardware platform](#1-hardware-platform)
2. [Software architecture](#2-software-architecture)
3. [Controls: the five-button pod](#3-controls-the-five-button-pod)
4. [Display and rendering](#4-display-and-rendering)
5. [Startup](#5-startup)
6. [CRUISE mode](#6-cruise-mode)
7. [TRACK mode: lap timing](#7-track-mode-lap-timing)
8. [STAT mode](#8-stat-mode)
9. [DIAG mode](#9-diag-mode)
10. [CONFIG mode](#10-config-mode)
11. [Overlays: alerts, toasts, slip bar](#11-overlays-alerts-toasts-slip-bar)
12. [Shift lights and tachometer](#12-shift-lights-and-tachometer)
13. [Speed: wheel sensors and sensor fusion](#13-speed-wheel-sensors-and-sensor-fusion)
14. [Attitude: lean, pitch, jumps](#14-attitude-lean-pitch-jumps)
15. [Gear indication and calibration](#15-gear-indication-and-calibration)
16. [GPS](#16-gps)
17. [Trip computer, fuel and engine hours](#17-trip-computer-fuel-and-engine-hours)
18. [Navigation waypoints](#18-navigation-waypoints)
19. [Performance timers](#19-performance-timers)
20. [Stunt scoring](#20-stunt-scoring)
21. [Battery and power](#21-battery-and-power)
22. [Health monitoring and fault recovery](#22-health-monitoring-and-fault-recovery)
23. [Logging](#23-logging)
24. [Bluetooth: media control and phone notifications](#24-bluetooth-media-control-and-phone-notifications)
25. [Wi-Fi hotspot and web page](#25-wi-fi-hotspot-and-web-page)
26. [Firmware updates: stable and dev slots](#26-firmware-updates-stable-and-dev-slots)
27. [Night dimming](#27-night-dimming)
28. [Real-time guarantees](#28-real-time-guarantees)
29. [The desktop simulator](#29-the-desktop-simulator)
30. [Host-side tools](#30-host-side-tools)
31. [The demo board build](#31-the-demo-board-build)
32. [Release and version management](#32-release-and-version-management)
33. [Deliberately not here](#33-deliberately-not-here)
34. [Configuration reference](#34-configuration-reference)
35. [The ECU link (K-line adapter)](#35-the-ecu-link-k-line-adapter)
36. [Custom screens and modes](#36-custom-screens-and-modes)
37. [Tell-tales (built, not wired)](#37-tell-tales-built-not-wired)

---

## 1. Hardware platform

The firmware targets one custom PCB, built around the Guition
**JC-ESP32P4-M3-C6** module.

| Function | Part | Bus / pin | Notes |
|---|---|---|---|
| Main CPU | ESP32-P4 (dual core) | — | No radio of its own |
| Radio co-processor | ESP32-C6 (MINI-1U) | internal SDIO, ESP-Hosted | BLE and Wi-Fi; needs an external antenna on its IPEX |
| Display | 3.5" ILI9488, 320×480, used landscape 480×320 | 8-bit 8080 parallel (i80) | RGB565, IM[2:0] = 011; D0..D7 on GPIO33..26 (reversed); RST 53, WR 52, DC 51, CS 50, TE 49 |
| Shift lamps + backlight | PCA9955B (U2) | I2C1 at 1 MHz | OUT0–7 lamps, OUT8–10 backlight cathodes |
| IMU | ICM-42688-P | SPI2 | FIFO-driven, 200 Hz |
| GPS | PA1616D | UART1 | NMEA; baud negotiated to 57600 |
| SD card | microSD in SPI mode | SPI2 (own clock) | Shares the bus with the IMU |
| Handlebar button pod | I/O expander over cable | I2C0 at 100 kHz | No interrupt line; polled at 200 Hz |
| Tachometer | Inductive wrap on the plug lead | capture input | 5–10 V signal; R34/C19 reworked to 10 kΩ / 47 pF |
| Wheel speed | Hall sensors, front and rear | capture inputs | Same counter block as the tach |
| Neutral switch | Opto-isolated (U6) | GPIO12 | Reads LOW in neutral |
| VIN sense | R17/R18 divider | GPIO20 | Tells bike power from USB and sees key-off |
| USB-C | P4 USB-Serial/JTAG | GPIO24/25 | Flashing, console, JTAG |

Pin numbers live in one place, `components/bsp/include/bsp/pins.hpp`, and
`docs/p4-board-pin-map.md` documents them. `components/bsp/src/buses.cpp`
brings up SPI2, I2C0, I2C1, UART1 and the i80 bus. A driver only ever adds a
device to a bus that already exists.

Drivers, one per chip, in `components/drivers/`:
`ili9488`, `pca9955b`, `icm42688p`, `pa1616d`, `pod`, `sdcard` (SPI mount,
plus an SDMMC mount on the demo), `engine_sense` (tach and both wheels),
`vin_sense`, `chip_temp`, `nvs_storage`, `clock`. Each reports its health
and leaves policy to someone else: no driver aborts, blocks forever or
retries in a tight loop.

---

## 2. Software architecture

The firmware is a clean rewrite (v2). `docs/system-architecture.md` is its
contract. In summary:

- **Layers.** `bsp` (pins, buses) → `drivers` (chips) → `dash_hal`
  (abstract interfaces: `IEngine`, `IImu`, `IGnss`, …) → `services` (the
  tasks) → `core` (pure logic) and `ui` (screens and widgets).
- **No globals.** A module gets its data from its arguments.
- **One writer per piece of state.** Each producer owns a `Published<T>`
  slot. Readers get a consistent copy without locks. The slot is
  double-buffered, not a seqlock, so a reader never waits on a writer that
  stopped half way.
- **The `Frame`.** `snapshot()` copies every slot into one `Frame`. A screen
  is a pure function of a Frame: it does not read sensors or touch the bus.
- **Commands down.** Changes go downward as `Command`s (set the lap line,
  reset a trip, `ConfigSet`, OTA actions, …) into a queue. The owning task
  applies them.
- **`core/` is host-portable.** It includes no ESP-IDF or FreeRTOS header,
  and time comes in as a parameter. So all of it builds and is tested on a
  laptop.
- **Bulk data** (map traces, lap history, the log ring) lives in ring
  buffers (`TrackBuffer`) outside the Frame.

**Thirteen tasks.**

| Core 0 (real-time) | Core 1 (can be late) |
|---|---|
| `ctrl` 500 Hz + every tach edge — shift lamps, LED driver | `render` 120 Hz — the panel |
| `imu` — IMU FIFO, attitude | `logger` — SD writes |
| `gnss` — NMEA in | `storage` — card, track files |
| `logic` 50 Hz + a pass on each fix or command (`wake_logic`, `LogicPass`) | `keeper` 20 Hz — health, NVS, backlight level |
| `input` 200 Hz — the pod | `power` 1 kHz — VIN, battery |
| | `ota`, `ble` (+ NimBLE host), `wifi` |

---

## 3. Controls: the five-button pod

Five buttons, A to E, on a handlebar pod read over I2C. The pod has no
interrupt line, so `input` polls it at 200 Hz. `core/input/` debounces it:
the reading must be stable for 4 ms, which is two reads. A spike seen by one
read is never a press. A press registers 5–10 ms after it lands.

| Button | Short press | Long press (600 ms, `core::input::Config::long_press_ms`) |
|---|---|---|
| **A** | Next riding mode, acted on the press (2.26: DIAG and CONFIG are no longer in the loop; A from either goes to the first riding mode) | Jump to CRUISE screen 0. Fires on top of the short press, so the escape works from anywhere |
| **B** | Next screen in this mode, acted on the press | **GO TO** (2.26), the picker: fires on top of the short press, and puts back the screen that press moved to first |
| **C** | Up / previous, acted on the press. On a riding screen with nothing to focus: the previous screen (2.26) | Repeats while held |
| **D** | Down / next, acted on the press. On a riding screen with nothing to focus: the next screen (2.26) | Repeats while held |
| **E** | Accept / select, acted on release | The screen's own action (2.26: it no longer toggles an overlay menu nothing drew) |

E alone waits for its release, because its short and long presses do
different things. Which buttons act on the press is `core::input`'s
`on_press_mask`: a button given a long meaning must leave that mask. Long presses fire when the hold reaches 600 ms, not on
release, so a rider holding E to set the finish line knows when it took.

**Modes**, cycled by A: CRUISE → TRACK → STAT (or a custom layout's riding
modes). DIAG and CONFIG are always there, last, and reached from GO TO.

**GO TO** (2.26; two levels since 2.28, `ui::PickerScreen`,
`App::open_picker`). Hold B anywhere: the modes, one row each (CRUISE,
TRACK, STAT or the deck's own, with how many screens), then DIAG, CONFIG and
Wi-Fi; the cursor starts on the mode you are in, marked `<`. C and D move
(and wrap, so from home C once is Wi-Fi, twice CONFIG, three times DIAG). E
on a riding mode with more than one screen lists its screens, the cursor on
the one you were on; E there goes. E on DIAG or CONFIG (or a one-screen
mode) goes straight there. B in a mode's screens goes back up to the modes;
B on the modes comes back to where the hold began. A closes it and changes
mode from there. E on Wi-Fi turns the hotspot on or off and the list stays
up to show it. While the hotspot is on, the modes' list shows under the
Wi-Fi row what UPDATE shows: the network and password, the address, who has
joined, and the join QR (2.29; the QR needs 9 rows or fewer). DIAG and
CONFIG are at most three presses from opening it.

**Where you are**: a riding screen's title has a dot per screen of its mode
after its name, the current one filled (2.26). **CONFIG reopens where it was
left** (section and row; not an edit in progress), so tuning one thing over
several rides does not walk the menu each time.

Reaching a screen from home (stock layout), in presses: CRUISE 0–6 with B,
or 1 back with C from anywhere in the mode; TRACK and STAT 1–7; DIAG 3 and
CONFIG 2 through GO TO (hold B, C, C or C, C, C, E), where both used to take
3–4 A presses and CONFIG's items 12 on average.

Screens get first refusal on a button. CONFIG takes C and D while a value is
being edited, and SPEED takes C, D and short E for media control. Anything a
screen does not take goes to the navigation state machine in `core/nav/`.

---

## 4. Display and rendering

- **Panel.** A 480×320 landscape panel on an 8-bit 8080 bus at a 25 MHz
  write clock (clean at 25 and 30 MHz on the first board). A whole frame is
  307 kB in RGB565, about 12 ms on the wire, roughly one and a half render
  periods (31 ms at the 10 MHz it started at). The driver is the
  `esp_lcd_ili9488` component on an i80 IO handle. Two panels are
  supported: the HT035SHV007NS (IPS: it takes the component's `_ips` init;
  the default TN init gave a negative with a crawling speckle) and VIEWE's
  transflective UEED035HV (ST7365, VIEWE's own init table in
  `drivers/ili9488.cpp`, with WR and RS the other way round on FPC pins
  10/11). The first `init()` tells the two wirings apart by which one makes
  TE pulse, trying the one saved last boot first (`hal::kKeyPanelModel`).
- **Partial updates.** `render` sends only the widgets that changed, and
  where a widget can say (`Widget::damage()`), only the part that changed:
  a table's changed rows, the tach marker's rows. Anything that moves is a
  widget. Background chrome is redrawn only on a full repaint. `test_ui`
  checks that a partial update lands the same pixels as a full repaint.
- **Shadow framebuffer** (`ui::Shadow`). A copy of the glass is kept in
  PSRAM, and each strip goes out only where it differs from that copy. This
  trades CPU for bus time: the SPEED screen's riding frame is about 1 ms on
  the wire instead of 2. A screen change over a known glass takes 6–26 ms
  instead of 31. Anything that leaves the glass unknown (a failed blit, a
  panel re-init) invalidates the shadow.
- **Scrub.** `render` resends one band of the shadow every second (3.9 ms
  of bus). This repairs an ILI9488 that has lost its memory, with no write
  failing.
- **Anti-aliased large text** (1.31). At scales 3–6 (all of ASCII) and 8,
  10, 20, 22 (digits, `+-.:%`, N C F R), glyphs from Noto Sans Condensed
  Bold are blended at 4 bits into the 5×7 bitmap's cell. Widths, layout and
  per-character damage stay the same. `tools/gen_font.py` generates
  `font_aa.cpp`. It costs about 350 kB of flash and no RAM.
- **Widgets stay in their boxes** (2.25). A repaint clears only a widget's
  box, so anything drawn outside it stays behind when the value changes, and
  a box over a frame line erases it. Found by fuzzing every screen with every
  Frame field and comparing partial repaints with full ones:
  - SPEED's gear tile was missing its sides from y 10 to 80 (its text box
    sat on them); it is now inset like the rpm and speed tiles.
  - `ValueBox` fits its value: the unit tucks in closer, then goes, then the
    number shrinks a size at a time (ENG HOURS past 1000 h ran its `h` out of
    the tile). `BigNumber` shrinks; `Label` keeps the whole characters that
    fit, and repaints whole when cut. All three clip to their box.
  - A sparkline sample that is NaN or infinite breaks the line instead of
    landing anywhere; the rev bar's number and edge survive NaN and infinite
    rpm (both were undefined behaviour in the cast to an integer).
  - NAV's search list no longer reads past its eight hits if the slot ever
    says more.
  - Custom screens' gauge and lamp were a pixel wider than their box.
  `test_ui` checks every screen for erased background lines and for widgets
  drawing outside their boxes with absurd values; `test_custom` does the
  same for every readout style.
- **Smooth shapes** (2.25, CONFIG → Display → Smooth shapes, on by
  default). `FrameBufferCanvas` antialiases the edges of discs (radius 4
  and up), arcs and rings (3 px thick and up), panel corners (radius 4 and
  up), and triangles and quads (3 px wide and up), at 4 bits, blended over
  what is already there. Coverage comes from the shape's geometry at each
  pixel's centre, so a shape drawn in bands or through a damage window is
  the same as drawn whole (`test_smooth`), and a crisp shape's extent is
  kept. **Small features stay crisp**: status dots, 1–2 px rings, hairline
  slivers and tight corners, which read better hard-edged in sunlight.
  1-pixel lines and circle outlines keep their full-strength Bresenham core
  and gain a fringe of up to half strength on the side the true line lies,
  so they are never fainter than before, only less stepped; straight and
  45° lines are untouched; rounded frames' corners are drawn the same way.
  Rectangles and small text are unchanged. Rounded frames (the boxes round
  rpm, gear and speed) had holes in their corners before 2.25, smoothing or
  not: each corner row was one pixel, and where the curve runs nearly flat it
  moves more than a pixel a row. Crisp corners are now runs that join row to
  row; `test_smooth` checks every outline is a closed curve.
  Shapes that meet must be one shape: two smoothed triangles sharing an
  edge leave a faint line down it, so `Canvas::fill_quad` draws a convex
  quad in one pass (the dial needle, `widgets.cpp`'s thick lines), and the
  lean gauge's band is one arc across north. Cost on a desktop: a full
  SPEED repaint 1.24 → 1.54 ms; not yet measured on the P4 (CONFIG → Diag →
  FPS counter will show it). The editor's preview follows the
  same rules (its **smooth** box).
- **23 widgets** in `ui/widgets.hpp`: Label, ValueBox, BigNumber, Bar,
  StatusDot, ShiftStrip, DeltaBar, LeanIndicator, Sparkline, Table, MapView,
  TachBar, RevBar, LeanGauge, MediaRow, MediaProgress, AlbumArt,
  AlertOverlay, NavArrow, SlipBar, HrGraph, DevTag (the red DEV tag a dev
  image wears) and Toast.
  `ui/chrome.hpp` holds the shared titles, rules and framed tiles, and
  `theme.hpp` is the semantic colour layer.
- **One live screen.** `ui::App` builds the current screen into one slot
  sized for the largest (`AllScreens`) and destroys it on leaving, so the
  App costs about 1.9 kB on render's stack instead of 13 kB. Anything that
  must outlive a screen (map traces, lap history, CONFIG's place) is held by
  the App and handed back.
- **FPS counter** (2.0, CONFIG → Diag → FPS counter, off by default). The
  render rate as `tried/sent` (2.2), e.g. `120/15`: frames a second
  (`SystemInfo::render_hz_x10`, the figure DIAG → System shows) and how many
  of them put anything on the wire (`render_sent_hz`; at least 1, the tag's
  own redraw), small, in the top-left corner over every
  screen (`ui::FpsTag`, owned by the App like the DEV tag). It changes once a
  second, so it costs one tiny blit a second; switched off, the corner is
  painted back as damage. It covers the start of a title bar.
- **Frame rate** (2.1, CONFIG → Diag → Frame rate): `render`'s deadline,
  10, 20, 30, 60 or 120 Hz (the default), or Unlimited. Read every pass, so
  a change takes effect at once. Unlimited still waits one 1 ms tick a
  frame: `render` outranks `ble`, `keeper`, `storage`, `wifi`, `logger` and
  `ota` on core 1, and a loop that never blocked would starve them and the
  idle task the watchdog checks. A button press always cuts the wait short.
  The bike's `render` only; the demo board's loop is its own.
- **Backlight.** Three PCA9955B channels. `keeper` decides the level and
  `ctrl`, the chip's only writer, applies it.

---

## 5. Startup

- **Splash.** 1 s at power-on (`ui::App::kSplashMs`; CONFIG → Startup →
  Splash turns it off).
- **Gauge sweep** (`core/sweep/`). Rpm, speed and gear run to full scale and
  back. It takes 1 s by default (500–5000 ms, CONFIG → Startup → Sweep
  time), with peak rpm 8800 and five gears. The sweep is applied to the
  Frame by `ui::App` and never written to a slot. It aborts if the bike
  moves faster than 1 mph.
- **Restore.** `logic_restore` brings back settings, waypoints, odometer,
  trips and engine hours from NVS. The saved track nearest the first good
  fix is recalled.
- **Boot image.** Power-on always boots the stable slot, with no chooser, so
  nothing slows the boot (§26).
- **Radio last.** `start_ble` comes last in the boot order, so a radio that
  will not come up delays nothing else.

---

## 6. CRUISE mode

Seven screens, cycled by B.

### 6.1 SPEED (screen 0)
The main riding screen. It has no title bar, to leave every pixel for data.
- Big speed. The source is set by CONFIG → Display → Speedo: Wheels or
  Fused. The number holds until the speed is more than 0.8 away from it
  (2.38.7, `units::steady_speed`), so it does not flip between two numbers.
  Every built-in speedo and the live speed on custom screens do the same;
  the logs, the odometer and the limit block use the raw speed.
- Big rpm, a tach bar (stem plus flare section) and an on-screen shift strip
  that mirrors the lamps.
- Gear, from the neutral switch or the gear estimator.
- Clock (GPS time plus the UTC offset).
- Lean gauge.
- **ECU pair**, right of the lean gauge: engine temperature in °F whatever
  the units setting (104–284 °F, red from 248 °F) and manifold pressure (0–110 kPa) as vertical bars with
  the number under each. Blank with no K-line adapter heard, `--` when the
  ECU is silent (§35). The ranges are guesses until a logged ride.
- GPS satellite count and HDOP.
- **Worst device**: the name of the device in the worst health, with what is
  wrong underneath. Blank when everything is healthy.
- **Now playing**: song, album, artist and a progress bar from the phone.
- Odometer and trip.
- **Media control**: C = previous track, D = next, short E = play/pause,
  sent to the phone over BLE's Ctrl characteristic.

### 6.2 MEDIA
A dedicated now-playing screen (laid out again in 2.35). Top left the speed
and, under it, the road's limit as on SPEED (`limit_block`, amber when
over). Under those the song, album and artist at scale 2, scrolling when
longer than sixteen characters. The right half is the cover, 208 px square,
drawn 1:1 (2.37.2; before, the phone's 120 px scaled up to 210), with a thin progress bar under it
(`ui::MediaBar`). Code: `MediaScreen` in `screens_cruise.cpp`.

**Lyrics over the cover (2.35).** While the phone streams lyric lines
(Feed `Y`), the cover goes blurred and dark (`core::media::cover::blur`: radius 2, 60 %
brightness since 2.37.2, so the album stays recognisable;
made once per cover by `take()`) and the last three lines are drawn on it:
the current one lowest and white, the two before it above in grey, so the
lyric scrolls up as lines arrive. A long line wraps onto as many rows as it
needs and is never cut; the older ones are pushed up, off the top if need
be. Once the song has played 15 s past the last line the lyrics go and the
cover is sharp again (`Media::lyric_pos_ms`, `kLyricShowMs`); song time, so
a pause keeps them up. Every `Y` is a new line, so a chorus line sung twice
shows twice: the phone sends one each time the .lrc moves to a new line,
same words or not (backpack `Feed.updateLyric`). The dash keeps those two itself
(`Media::lyric_prev`, set by `apply_line`); a new song clears them. A blank
`Y` (a gap in the song) shows blank and is not kept.

**Lyric sheets (2.38).** A protocol 4 phone sends the track's whole timed
lyrics once (Feed `R`/`E`, `docs/ble-protocol.md` §5.2), filed on the NimBLE
host task into a two-buffer PSRAM store (`core/media/lyrics.hpp`, Filer)
and copied by render when a new one is whole (`lyrics::take`). MEDIA picks
the line due from the song position it already keeps (`elapsed_ms`), with
`lyrics::at`: the same three lines as above, but a pause holds the line and
a seek or a skip moves it at once instead of showing what the phone last
streamed. Since 2.38.1 the last line sung stays up through a gap and goes
5 s after it ends (`kHoldMs`), not 15 s after it began. A .lrc times only
line starts: a line ends at the blank timed line after it (942 of the
rider's 1130 files mark gaps so), else one typical line after it starts —
the sheet's median start-to-start time, 1.5–8 s (`typical_line_ms`).
Since 2.38.2 the line sung next shows dim under the current one, and a
silence of 10 s or more (`kGapMs`, the intro too) shows a box at the bottom
of the cover, a note and the time to the next line sung (`View::wait_ms`,
`AlbumArt::set_wait`); no preview across such a gap. Shown only under the title and album the sheet was
keyed on (`lyrics::key`); without one (an older phone) MEDIA uses `Y`. A
track with no lyrics gets an empty sheet. Sent by backpack's `LyricSheet`.

**MEDIA's progress bar (2.38).** Left of the bar the play state (a triangle
playing, two bars paused or stopped, as SPEED's ring), right of it the
track's time left (`-M:SS`, dim, since 2.38.2; the length in 2.38.0;
none while the length is unknown); since 2.38.5 the length under the time
left, and the bar (10 px) and the icon (14 px) taller. `ui::MediaBar`.

**Song card and volume bar (2.38.3).** For 3 s after the title changes
(`Media::title_at_ms`) the cover blurs and shows the title large (scale 3,
two rows) with the artist under it, in place of the lyrics. For 2 s after the
phone's media volume changes (Feed `O`, `Media::volume_pct`/`volume_at_ms`)
a box at the bottom of the cover shows VOL and a bar, in place of the gap
countdown; the first value on a link is no change. `AlbumArt::set_card`,
`set_volume`. Backpack also puts a blank timed line where a .lrc line ends
well before the next (`LyricSheet.withGapMarkers`), so the 5 s hold and the
countdown work for files with no silence markers.

**Current lyric band; instant clear (2.38.4).** The rows behind the current
line are redrawn from the blurred cover at half brightness (inset 6 px), so
it stands out from the lines before and after. A sheet whose .lrc marks its
own silences (`R` flag 1, `Sheet::marked`) clears the lyrics the moment a
blank line is reached; the countdown still shows. Without the flag the last
line holds 5 s as before.

**Cover previews (2.38.6).** A protocol 5 phone sends the cover at 16 px,
raw, ahead of the full one (`docs/ble-protocol.md` §5.3): 3 writes against
about 42. MEDIA draws it scaled up (soft, the album's colours and
shapes), with the loading bar over it, until the full cover arrives
(`cover::Assembler::add_preview`, `Copy::pre`, `AlbumArt::previewed`).

**Album covers (2.32).** The art is the cover the phone sends over BLE's
Cover characteristic (radio §11.1.2): 208×208 raw RGB565 since 2.37.2 (was
120×120, scaled up), drawn 1:1 in MEDIA's tile, about 1 to 2 s
after a new album, shown only while the album on screen matches it. Without
one (an iPhone, or a player with no artwork) the tile is blank; the covers
once baked into flash were removed in 2.37.1. Code: `core/media/cover.hpp`, `ble_service.cpp` `cover_access`,
`ui::AlbumArt`. Sent by `~/phone/backpack` (`Cover.kt`).

**Cover loading bar (2.37.3).** While a cover for the album on screen comes
in, its blank tile shows a 96×4 px bar in the centre, filled in accent as
the bytes arrive (grey track, as `MediaBar`). Since 2.37.4 it shows, empty,
from the album change on: about two thirds of a skip's wait is the dash's
settle (none since 2.37.5; 0.2 s in 2.37.4, 0.7 s before) and the ask, before any byte comes (`Media::cover_wait`, from
`core::ble::CoverAsk::waiting`). It goes when the cover is whole, or once
the last ask's 4 s has run out with nothing (a phone with no art). A cover
lost to a gap drops back to the empty bar while the dash asks again. The Assembler publishes
`cover::Loading` (key, per mille) in the Store; `take()` copies it to
render's `Copy` each frame; `AlbumArt` redraws only when the fill moves a
pixel. A JPEG cover is in under 1 s, so the bar mostly shows for raw ones.

**Cover cache (2.34.7).** The dash keeps the last 62 covers in PSRAM
(5.4 MB), so an album played again shows its cover at once. Before each
cover the phone reads which ones the dash holds and skips those. The oldest
cover received is the one replaced. The cache empties at key-off. With
protocol 2/3 (2.37) the dash asks for a cover only when no slot holds it
(Ctrl `A <key>`), and a decoded JPEG cover is cached like a raw one.

**JPEG covers (2.36).** The phone may send the cover as a 208×208 baseline
JPEG instead (`docs/ble-protocol.md` §5.1): about 10 kB, 42 writes, not
86,528 bytes and 361; decoded in about 3 ms (bench, 2026-12-21). The side
must be a multiple of 8: the decoder refused 210 ("Picture sizes not
divisible by 8 are not supported") and every cover fell back to raw. The P4's hardware JPEG decoder turns it into the same
RGB565 picture on the NimBLE host task when its last chunk arrives, so
render and core 0 see no change. At start `ble` decodes a built-in 16×16
red picture to learn the decoder's pixel order; if that fails, JPEG is off
and the dash tells the phone `V 2` (raw only). A JPEG that does not decode
is dropped and asked for again; the phone then sends it raw. Code:
`core/media/cover.hpp` (`Decoder`, `Jpeg`), `services/src/cover_jpeg.cpp`,
`ble_service.cpp` `setup_cover`. The link to the C6 (SDIO, 4-bit at
40 MHz, about 20 MB/s) is not what limits a cover; the BLE air time is.

### 6.3 TRIP
Odometer, trip A, trip B, fuel estimate, engine hours and top speed, each in
a framed box. **Long** E resets trip A. A short press does nothing, so a bump cannot reset it by accident.

### 6.4 MAP (trip map)
A live breadcrumb trace of the ride (`MapView` over the trace ring), with
distance, heading and speed.

### 6.5 NAV — turn-by-turn routing (2.x, not yet run on the board)
Offline routing on an OpenStreetMap map from the card (`route/map.rgf`,
built by `tools/routegraph`). A **speed limit** (50 to 75 mph by 5, or
off) keeps routes off roads posted over it; off allows interstates. See
`docs/navigation.md`.

The distance to the next turn carries the time to it at the present speed
(2.34.2, `ui::nav_time`): "45 s", "12 min", "1 h 05"; none under 3 mph.
NAV puts it after the unit; a custom screen's Turn readout gives it a line of
its own under the distance, as large and in the same colour (2.34.6).

**Picker:**
- The first row is **Where to?**: spell an address, town or place with the
  pod, as on an old Garmin. Only letters that lead somewhere are offered;
  results come nearest first; a street then takes a house number, or GO
  for the street. It works offline from `route/search.idx`
  (docs/navigation.md §7.1).
- Then a destination sent from the phone (Feed `G`, routed to at
  once), the waypoints that are set, the favourites from
  `route/destinations.csv`, the nearest fuel and food, a **Speed limit**
  row (E up 5 mph, hold E down: 50 ... 75, off; CONFIG → Nav → Speed
  limit) and a
  "Dirt roads" switch (CONFIG → Nav → Avoid dirt).
- CRUISE → MAP draws the route, dim, under the ridden trace; stretches
  over the speed limit amber (2.7).
- E goes. Hold E on a waypoint row drops that waypoint here.

**Guidance:**
- Only the cues kept (turns and name changes) take room: a straight-on
  junction is marked on its point (2.24.14; a raw cue per road had filled
  the 1024 and lost the last 47 km of turns into Little Rock). A route
  whose cues still do not fit fails as too long, not cut short.
- A turn arrow, the distance to the turn and the road's name, the posted
  limit (held 2 s on a change, so it does not flicker at junctions), and
  the distance and minutes left. CRUISE → SPEED shows the limit too, under
  the heart rate.
- **Off a route too** (not yet versioned): with a map and a fix, SPEED shows the
  posted limit of the road within 50 m, held 2 s as on a route, and the
  blackbox's `LimitMPH` carries it. Blank on an untagged road or with no
  fix (`RouteMailbox::Op::Road`, once a second).
- **Over the limit**: a whole mph or more over it (the speedo's speed), the
  whole limit block on SPEED turns amber and reads `+7` over `OVER`; under
  it again, it goes back to the limit. No hysteresis, and no lamps.
- Off the route for 5 s, it reroutes. It knows the direction of travel above
  8 mph and routes on ahead unless going back saves more than a minute; if
  the route starts behind the bike, it shows a U-turn and "Turn around"
  (2.38.7). On a road over the speed limit, it
  routes along it, and back under the limit once off it (2.6).
- Short E switches to the **route view** and back (2.7): the whole route
  fitted to the screen, north up, blue with stretches over the limit amber, the
  destination ringed and the bike a white dot and arrow. The distance and
  time left stay below it.
- The route view names the route's **main roads** (2.18; 2.17 named the
  next three turns): the two the route spends longest on, plus a third and
  fourth if each takes a tenth of its time or more. A dot sits in the middle
  of each road's longest stretch with the name beside it, 15 characters at
  most. A name tries right, left, above and below its dot, then the same at
  half size (2.19); with no room clear of a bigger road's name, the dot
  shows alone. Picked once per
  route (`core::route::longest_roads`, in `route_store`), placed by
  `logic`'s `label_route`, carried in `Nav::labels`.
- **Pace notes** (2.8): the next bends on the road graded rally style,
  1 (tightest) to 6, with into / tightens / opens / long / hairpin, on the
  status line: `300 R4 tightens 150 L3 into R5` (docs/navigation.md §7.2).
  From the map's shape only; first-guess thresholds, not yet ridden.
- Hold E stops.
- When nothing connects under the speed limit: it says so with the route
  view up; E routes at any speed for this destination, hold E stops.

### 6.6 MINIMAL
Speed and the time, with no title, tach, lean or tiles. For long road
sections. Above the number, SPEED's limit block (2.34.1): the limit over
LIMIT, or amber with the mph over it over OVER, only while a limit is known.

### 6.7 PHONE
The phone's last call, missed call or message (§24). The message text shows
only while stopped, unless CONFIG → Phone → Text moving allows it.

---

## 7. TRACK mode: lap timing

Five screens: **RACE, LAP, LAPS, MAP, SESSION.**

### 7.1 The lap timer (`core/lap/`, `core/geo/`)
- **The finish line** is a segment through the bike's position when it is
  set, perpendicular to its heading. Its half-width defaults to a setting
  (CONFIG → Lap → Line width, 10–200 ft). Hold E on RACE or LAP, or use
  CONFIG → Lap → Set line here.
- **Crossing detection** uses sub-sample interpolation between fixes, so the
  crossing time falls between two GPS samples.
- **Gates** turn a geometric crossing into a real lap:
  - Arm speed: the bike must be above a set speed (0–60 mph).
  - Min lap: a lap shorter than the minimum (2–600 s) is rejected.
  - Fix gap: a crossing across a long loss of GPS is not scored. At 1 Hz,
    one lost fix is not a gap and jitter is not silence (1.45).
- **Fix timing** (`core/fixtime/`, 1.24). Each fix is timed by its own GPS
  time, mapped onto the system clock with an NTP-style lowest-latency
  offset, not by when it arrived. This took lap error from up to 17 ms to
  about 2 ms.
- **Arming.** Tap E to re-arm.
- **Clear laps** (CONFIG → Lap) drops the session's laps and stops track
  recall until the next power-on.

### 7.2 Sectors (`core/lap/sectors.hpp`, 1.26)
- Two split lines are placed automatically at one third and two thirds of
  the first clean lap's distance. There is no rider setup, and it works on
  any track.
- They are timed in order with the finish line's crossing.
- The firmware tracks each sector's best and the **ideal lap**, the sum of
  the best sectors.
- They are forgotten when the line is set or cleared, and restored from a
  saved track.

### 7.3 Lap delta (`core/delta/`) — placeholder
A live gain or loss against the quickest clean lap known, from this session
or from the saved track. Matching is nearest-point on the reference trace,
searched in a window around the last match, and quantised to a tenth of a
second. **Every threshold is a guess that has never seen a real GPS trace.**
Tune it on the first track day.

### 7.4 Peaks (`Peaks`)
Each lap's top speed, top rpm and peak lean go into `LapHistory`. Lean
counts only above 10 mph. The session's lean each way is kept too, and the
IMU screen shows it.

### 7.5 Track memory (`core/track/`, 1.30)
- **A track is its finish line.** Setting a line saves it to the card as
  `tracks/tNN.trk`, with 16 slots. The file holds the splits the first clean
  lap places, the record, each sector's best and the reference lap.
- **Auto-recall.** A good fix within 1500 ft of a saved line brings it all
  back with no button pressed, and the delta works from the first lap.
- **Moving a line.** A line set within 300 ft of a saved one is that track's
  line moved, and its record starts over.
- **Forget track** (CONFIG → Lap) deletes the saved file.
- `logic` cannot touch the card, so `storage` does the file work through
  `services::TrackMailbox`, which holds one job at a time and keeps the
  library in PSRAM.

### 7.6 The screens
- **RACE** is the track-day screen. It has no title bar. A full-width rev
  bar (`RevBar`) is lit the colour the shift lamps are, the gear is drawn at
  scale 20, and the screen shows the running lap, the delta, and the last
  and best laps. E works as on LAP.
- **LAP** shows the current lap, last, best and ideal, a delta bar, the lap
  count, speed, the timer's phase (unarmed, armed, timing) and the SPLITS
  tile. **LAST flashes for 5 s on a new best.**
- **LAPS** is a table of every lap with its time and its peaks (top speed,
  rpm, lean), with the best marked.
- **MAP** (track map) shows the track trace, the lap, the distance to the
  line and a delta bar.
- **SESSION** (`core/session/`) is the paddock summary: best lap, ideal lap,
  track record, distance, riding time, top and average speed, jump count and
  the longest jump, and altitude.

---

## 8. STAT mode

Six screens: **ALL, ENGINE, IMU, PERF, STUNT, HEART.**

- **ALL** — every live value in one table.
- **ENGINE** (2.24.9) — the rpm in use (labelled `RPM (ECU)` while it is
  the ECU's, see below), engine hours and an rpm sparkline sampled every
  100 ms, then the K-line adapter's readings (§35) in a 4 × 2 grid: the
  ECU's rpm, throttle %, idle variability, engine and intake temperature,
  MAP, the ECU's battery voltage and the raw injector pulse. **Idle
  variability** (`IDLE +/-`, `core::ecu`) is how much the idle wanders: the
  standard deviation of the ECU's rpm over the last 3 s at idle (throttle
  at or under 1%, 300-3000 rpm). It reads `--` off idle and for the first
  second of it.
  Each ECU value reads `--` without fresh ECU data; the line across the
  top says whether the adapter and the ECU are heard.
- **RPM fallback** (2.24.8, `core::ecu::RpmPick`) — the rpm is the tach
  pickup's, unless the pickup has read 0 for 2 s while the ECU reports a
  fresh rpm between 300 and 14000. Then the ECU's rpm drives every screen,
  the gear estimate, the peak hold and the shift lamps (about 100 ms
  behind, at the adapter's rate), until the pickup reads anything above 0.
- **IMU (attitude)** — a lean indicator, pitch, yaw rate, lateral g and
  vertical g, airtime, best airtime and landing g, plus the session's peak
  lean left and right. Short E resets the lean peaks (`LeanPeaksReset`).
- **PERF** — the performance timers (§19). E clears the bests.
- **STUNT** — wheelie and stoppie scoring (§20). E starts a new session
  score.
- **HEART** — the watch's heart rate, zone, session average/high/low, a
  ten-minute graph (`ui::HrGraph`) and the RECOVERY tile (§24.2).

---

## 9. DIAG mode

**DIAG's screen 0 is a menu** (1.29). It lists the eight pages, each with a
one-word reading of how it stands. C and D move the cursor, E opens a page,
and B on a page returns to the menu with the cursor where it was. The menu
flags a core dump left in flash. A ninth row starts Doom (§31): on the
bike only while it is still, reading "parked only" otherwise.

| Page | Shows |
|---|---|
| **SENSORS** | A status dot and state for each device: IMU, GNSS, LED driver, pod, SD, ECU, display, BLE host, phone, TPMS front and rear, front wheel, rear wheel |
| **GPS** | Fix and its quality, satellites used of those in view, signal strength (2.24.2: strongest and mean of the four strongest, dB-Hz, from GSV; open sky reads in the 40s, a weak aerial in the 20s; "--" with no GSV, as at 10 Hz), HDOP, latitude, longitude, altitude (m), speed, UTC, bad checksums, fused speed and its sources |
| **FUSION** | Fused road speed and its sigma. For each source (IMU, front wheel, rear wheel, GPS): its reading, its residual, and whether it is used, gated or suspect. Accelerometer bias, the wheel verdicts, filter restarts |
| **SYSTEM** | Heap free and low-water mark, PSRAM free, the tightest task's stack, uptime, P4 die temperature (1 Hz), IMU temperature, render rate, log rows and drops, the last crash dump (the task, labelled CRASHED if this boot was the crash), SD card state including "safe to pull" after an eject |
| **POWER** | Supply (bike or USB), VIN, battery volts (with trim), the rest voltage at key-on, cranking low, charging voltage and a verdict (§21) |
| **BUS** | Each bus's state: I2C0 pod, I2C1 LEDs (or the LED driver's own lamp/backlight faults, §12.2), SPI2 IMU, SPI2 SD, UART1 GPS, i80 TFT. Counters: pod NACKs, I2C recoveries (and "still stuck"), IMU missed interrupts and errors, GPS bad checksums, `ctrl` overruns. The neutral input and VIN sense |
| **RADIO** | The BLE host, bonds, pairing window, the connected phone and its RSSI, whether it has subscribed, media feed state, the Wi-Fi hotspot |
| **UPDATE** | Version and build date of both firmware slots, which one is running, and three actions: install from SD, boot dev once, promote to stable. Shows the Wi-Fi password while the hotspot is on (§25, §26) |

---

## 10. CONFIG mode

One screen built from the single `ConfigItem` table in `core/config/`.
Items are numbers (with min, max, step and unit), choices, booleans or
actions.

**Layout (2.22).** CONFIG opens on eight sections (`kSections` in
`core/src/config.cpp`): Display, Shift lights, Ride, Phone, Bike, Sensors,
Card & Wi-Fi, Developer. Each row carries a live summary ("80 %, Imperial",
"1 paired", "Card ok, Wi-Fi off"). A section lists its items under a
small heading per table group (DISPLAY, STARTUP; LAP, TRIP, NAV, LOG ...);
headings are never focused, and the list scrolls only when the cursor
would leave it. The title is a breadcrumb, `CONFIG/BIKE`, with the cursor's
place (`3/12`) on the right. Group names did not change (the log's
`# setting` lines and the Wi-Fi page still use them).

**Every row answers (2.22).** A number or choice being edited shows
`< 80 % >` in an accent frame. An action shows the state it acts on:
Eject card `Card ok` → `Safe to pull` (or `On laptop`, `No card`), Wi-Fi
`Off`/`On, 2 joined`, Pairing mode `Open 45s`, Forget phone `2 paired`,
Set line here `No line`/`Line set`/`Needs GPS`, Clear laps `12 laps`,
Reset trip A its miles, Mark done `Due in 12 h`, Calibrate level the
offsets, Learn front/rear `No sensor`/`Bound`/`Heard`. After E the row says
`...` until that state changes (4 s at most; a TPMS learn says
`Listening...` for up to its minute); one with nothing to show says `Done`.
DIAG → Update's armed row says `E again?` and an available one `Ready`.

**Settings have one writer at run time, `logic`.** The CONFIG screen, the
Wi-Fi page and IMU's Calibrate level all post `ConfigSet` commands. A task
that keeps its own copy compares and re-reads. `keeper` saves settings to
NVS, and only while the bike is still (§28). §34 lists every item. It
compares against what NVS holds, so a change made before the first stop
after a reboot is saved too (2.24.14).

**Editing (2.12).** One E flips an On/Off item; numbers and choices still
take E, C/D, E. A long E puts any item back to its default
(`core::config::default_value`), and a `*` after a label marks one that
differs. Actions that lose something (`ConfigItem::confirm`: Clear laps,
Forget track, Reset to base, Reset trip A, Forget phone, Test crash) show
"E again" on the first E and run on the second; any other button cancels.
CONFIG → Shift → **Test lamps** runs the start-up sweep on the lamps once
(`Deps::lamp_test_req`, `logic` to `ctrl`); it stops when the wheels turn.
It takes **Test time** (2.24.12, key 0x030B, 1–20 s, default 1 s), up and
back; the start-up sweep keeps Startup → Sweep time. The test sweeps from
where lamp 1 starts to fade in up to Flash above (2.24.13), so none of it
is spent below the lamps.

**Start where you left off (2.12).** The mode and screen showing are saved
(`hal::kKeyUiPlace`, by `keeper` while still) and the dash starts on them.
**Three quick key-ons go home (after 2.20).** With the pod dead there is no
other way off a screen: switch on and off three times, each time inside 2 s,
and the third boot starts on CRUISE → SPEED. `wiring` counts boots in
`hal::kKeyQuickBoots` before `ctrl` starts; `keeper` zeroes it once the dash
has been up 2 s (while still, like every life write). A boot mid-ride that
never got to be still also counts, which at worst lands on SPEED.

While a gear calibration run is open, `ui/screen_gearcal.cpp` takes over
CONFIG (§15).

---

## 11. Overlays: alerts, toasts, slip bar

### 11.1 Alerts (`core/alert/`)
`ui::App` evaluates alerts on every Frame and shows one at a time, by
priority:

| Alert | Trigger |
|---|---|
| **No pulse** | The watch, worn this ride, has sent readings with no pulse for 10 s (§24.2) |
| ~~Bike down~~ | Retired in 2.24.0: a crash shows the Crash SOS countdown instead (§35) |
| **Battery high** | Regulator fault, battery cooking near 16 V |
| **Battery low** | Engine running and not charging |
| **Front wheel / Rear wheel** | The speed sensor has gone quiet |
| **GPS lost** | Mid-session, a lap timer with no position |
| **SD card** | The log has stopped |
| **Shift lamps** | The lamp driver is gone, and the backlight with it |
| **IMU** | Lean, jump and lap-delta inputs are gone |
| **Low fuel** | Range under CONFIG → Fuel → Low fuel at, from a calibrated ECU fuel count (§17.1, 2.35). 10 s onset |
| **Service due** | The engine-hours interval has run out (§17, 2.14). Last, and dismissed with a press until Mark done |

Each alert has an onset delay and a clear delay. A dismissal holds until
the fault genuinely clears. Low fuel shows only once a fill-up has
calibrated the ECU's injector count (§17.1); from the throttle model alone it
never does, because that model is a guess.

### 11.2 Toasts (`ui::Toast`, 1.32)
A strip along the bottom of every screen, under the alert. In priority
order:
1. A ringing call
2. A phone notification (8 s)
3. A trick under way (live)
4. A finished trick (3.5 s) or a new perf best (4 s)

Toasts do not appear on STUNT or PERF for those screens' own events.
CONFIG → Display → Popups and CONFIG → Phone → Notifications turn them off.

### 11.3 Slip bar (`core/slip/`)
A bar across the top of every screen for **wheelspin and lockup**. Each
wheel is compared with road speed (fused, with GPS behind it), and the bar
holds at its peak for 0.7 s. CONFIG → Display → Slip bar turns it off.

---

## 12. Shift lights and tachometer

### 12.1 Tach (`core/tach/`)
- Spark pulses become rpm. CONFIG → Shift → Revs/spark is 1 or 2 (wasted
  spark or not).
- **Smoothing in time, not per pulse** (1.46). CONFIG → Shift → Tach smooth,
  0–50 ms.
- An ISR refractory window rejects ringing after each spark edge.
- `tach::RateEstimator` gives the rpm slope, which the lamp lead uses.
- `PulseWindow` counts extra and missed pulses for the detail log.

### 12.2 Shift lamps (`core/shift/`)
- Eight lamps on PCA9955B OUT0–7. `shift::pattern()` maps rpm to a lamp
  pattern.
- **Fade-in** (2.24.10, `shift::fade()`). The next dark lamp brightens as
  the rpm climbs from the lamp below's threshold to its own (lamp 1 from
  one step under First lamp), and is full when it lights. Only that one
  lamp is ever part-lit, its duty squared so it brightens evenly to the
  eye, in 32 steps. Not while the lamps flash over the limit. `ctrl`
  writes a fade change on its 2 ms tick; an edge wake writes it only with
  a lamp change, so the 3 ms tach-to-lamp path is unchanged.
- Settings: **First lamp** rpm, **Span**, **Hysteresis**, **Flash above**
  rpm, lamp **Brightness**, **Peak hold** (how long the top pattern is
  held), and **Test time** (how long Test lamps takes, 1–20 s).
- **Lead time** (0–300 ms, off by default). The lamps show where the rpm
  will be, from the slope, less a noise floor.
- **Latency.** The tach ISR wakes `ctrl` on every edge, so the lamps are
  decided at the edge and not at the next 2 ms tick. The budget from tach
  edge to lamp is **under 3 ms** (§28).
- **USB cap.** On USB power (VIN sense low), `ctrl` caps lamp duty.
- **Re-init.** The PCA9955B's reset is tied to the P4's EN, so a software
  reset does not reset it. `init()` rewrites every register, and `ctrl`
  refreshes the config once a second.
- **Lamp and backlight faults (2.10).** Just before that refresh, `ctrl`
  reads the chip's own flags (MODE2, EFLAG0–3) and the refresh clears them,
  so each read covers one second. `core::shift::decode_led_faults` sorts
  them into lamps open/short, backlight strings open/short and
  overtemperature, published as `Engine::led_faults`. DIAG → BUS shows
  them on the I2C1 row (`open 1+4`, `short 2`, `BL 3`, `OVERTEMP`) and
  `_evt` logs a `led_fault` line on each change. Health only: nothing is
  switched off over one. The chip tests an output only while it is lit at
  PWM 8..254, so 100 % is 254, and a lamp is checked once the rpm lights
  it. Backlight shorts are unproven on a 5 V anode and kept out of DIAG
  (`datasheets/PCA9955B-USAGE.md`).
- The on-screen ShiftStrip and RACE's RevBar mirror the lamp colour.
- **Bike board:** the backlight lights, so the PCA9955B answers; the lamps
  are untested. The tach wrap gave no signal through the as-built R34/C19
  filter; reworked to 10 kΩ / 47 pF, it reads a signal generator on the
  bench, not yet the bike (bringup §8).

---

## 13. Speed: wheel sensors and sensor fusion

### 13.1 Wheel speed
Front and rear Hall sensors. Settings for circumference (mm), pulses per
revolution and smoothing (ms) are under CONFIG → Wheels.

### 13.2 Fusion, stage 1 (`core/fusion/`, `docs/fusion.md`)
- A filter estimates road speed from IMU longitudinal acceleration, both
  wheels and GPS Doppler. Each source is gated, and GPS referees the wheels.
- It estimates and removes accelerometer bias.
- **`WheelCheck`.** A wheel that reads 0 for 5 s at speed is faulted into
  the health table as FrontWheel or RearWheel, and `ctrl` skips it.
- **`shown_speed_mph` / `Motion::best_mph`** (1.36) picks the speed to show:
  the front wheel, unless the filter rejected it or it is far from the fused
  speed (a wheelie, a locked front, a dying sensor). Then the fused speed,
  then the rear wheel, then GPS.
- **The gear uses the rear wheel** (`core::gear::road_mph`, `Motion::gear_mph`):
  only the rear is chained to the gearbox, so the gear holds through
  wheelspin and airtime. A faulted rear falls back to the shown speed. Gear
  estimation and gear calibration use the same figure.
- **A (re)start** (boot, a gap, or every source rejected) begins at GPS if
  it has a fix, else at the faster wheel (2.24.14). Starting at the front
  left a dead front wheel's 0 agreed with for good: 0 mph at 40.
- `tools/replay` runs the same filter over a log or a synthetic ride (§30).

---

## 14. Attitude: lean, pitch, jumps

### 14.1 Lean (`core/attitude/`)
- **Lean comes from `v·Ω`, not from the accelerometer.** Ω is the world's
  yaw rate through the Euler-rate transform. The yaw gyro alone read 33° for
  a true 40°.
- Frame: x forward, y left, z up, right-handed.
- **Bar mount.** The IMU is on the handlebars. The mount offset (CONFIG →
  IMU → Roll/Pitch offset, or **Calibrate level**) rotates all six axes, and
  the steady-corner steering angle, from rake and wheelbase, is estimated
  and removed.
- **Slide detection.** On each fixtime-stamped GPS fix, the gyro's heading
  change over two fixes is compared with the GPS course change. A mismatch
  is a slide or airtime, and the v·Ω correction and the steering estimate
  hold until the two agree again.

### 14.2 Jumps (`core/jump/`)
Airtime detection: each jump's duration and landing g, the best airtime,
and the jump count for SESSION.

---

## 15. Gear indication and calibration

### 15.1 Gear estimate (`core/gear/`)
The nearest gear by the ratio of rpm to rear-wheel speed (§13.2), against a table in CONFIG →
Gearing (1st to 6th in rpm per mph, and the number of gears). The table
depends on the sprockets and the rolling radius, so set the wheel
circumference first. Neutral comes from the opto-isolated switch.

### 15.2 Guided calibration (`core/gearcal/Guide`)
CONFIG → Gearing → **Calibrate gears** opens a three-phase page:
1. **Intro**, with what the learner has seen so far.
2. **One gear at a time.** Ten steady seconds per gear, and the page says
   when to shift. E starts or moves on, long E skips a gear, B cancels.
3. **Results**, as the % error of each gear before you accept them.

`Window` finds steady stretches: rpm, speed and their ratio all still, GPS
agreeing, and in gear.

### 15.3 Auto-adjust (`core/gearcal/Learner`)
When **Auto-adjust** is on, the learner runs the rest of the time. It moves
one entry by at most 1 % per power cycle, after eight agreeing episodes at
least 30 s apart, and never more than 5 % from the calibrated base (CONFIG
→ Gear base). **Reset to base** puts the table back.

---

## 16. GPS

- **Driver** (`pa1616d`). Bytes only. Parsing is `core/nmea/`.
- **NMEA parser.** RMC and GGA: position, course, Doppler speed, altitude,
  satellites, HDOP, UTC and date. `day_of_year` comes from the RMC date,
  because `utc_ms` is time of day only.
- **Baud negotiation that proves itself** (1.42/1.43). The driver asks for
  57600 and checks that the receiver really answers at it before moving.
  Running at 1 Hz reports as *Degraded*, not as a fault.
- **Fix ageing** (`age_fix`). With no new fix for 2.5 s, the slot's `fix`
  goes false. One lost fix at 1 Hz is not a fault.
- **The phone as backup clock and GPS** (2.33, `core/phone`,
  `gnss_service.cpp`). With no receiver fix for 10 s the dash asks the
  linked phone (Backpack) for its GPS; its fixes then fill the slot,
  marked `gnss.src` = 1 and logged as `GpsPhone`. Speed, maps, NAV and the
  SOS use them; the lap timer does not. Without any fix, the phone's
  clock gives the time of day and the log's date. Radio §11.1 `U`, `Q`.
- **Phone status** on the PHONE screen: battery, charging and signal bars
  from the phone (`H`), and "phone GPS" while it is the source.
- **Ride summary and logs to the phone** (2.34, `core/phone`,
  `ble_service.cpp`). The dash sends the session's distance, times, top
  and average speed, jumps and lean on Ctrl `R` every 30 s. On Feed `W 1`
  it starts the hotspot and returns its password on Ctrl `W`, so Backpack
  can download new ride logs by itself. Radio §11.1 `W`, `R`.
- **Fix timing** onto the system clock (§7.1).
- **Bike board: stuck at 1 Hz.** The receiver never hears the P4 (GPIO3 →
  U4-10), so the baud and rate commands never land; the firmware's side is
  proven (bringup §7). 9–13 satellites on the first rides.

---

## 17. Trip computer, fuel and engine hours

`core/trip/`:
- **Odometer**, saved at key-off by `power` and kept in NVS.
- **Trip A** and **Trip B.** Reset from TRIP's E or CONFIG → Trip → Reset
  trip A.
- **Engine hours**, counted while the engine is running.
- **Service reminder** (2.14, `core::trip::service_due`). CONFIG → Service →
  **Interval** (engine hours, 0 = off, the default) and **Done at**; once
  the engine has run the interval past Done at, **SERVICE DUE** shows
  (§11.1). **Mark done** (E twice) sets Done at to the hours now.
- **Setting the totals** (2.14): console `odo <miles>` and `hours <h>`, the
  laptop only (docs/console.md). Totals that failed to read back at boot
  are not saved over what is stored until both have been given.
- **Top speed.**
- **Fuel model.** Burn is interpolated between the idle rate and the WOT
  rate (gph) by load, against the tank size. It is an estimate. Since 2.35
  it is the fuel log's fallback (§17.1), not the fuel figure shown.
- **Units** (`core/units/`). Imperial or metric, and all display formatting.

### 17.1 Fuel log (`core/fuel`, 2.35)

*Host-tested and run in the simulator; **nothing here has run against an
ECU**: the K-line adapter's firmware is not written (§35).*

Fuel used this tank, miles per gallon, range and a low-fuel alert, counted
from the ECU's injector pulse. `logic` owns the tank (`LogicState::tank`) and
publishes it in the Trip slot (`fuel_*` fields, bindable on custom screens;
`fuel_used_gal` is now the tank's).

- **The count.** Table 0x15's bytes 14–15 are the injector pulse, scale
  unknown (`kline-adapter/ecu-findings.md` §6). Each pass adds
  `inj_raw × rpm / 120 × dt` (one injection every two revolutions) to the
  tank's counts. Gallons are counts × `gal_per_count`.
- **Calibration.** `gal_per_count` is learnt from fill-ups. Type the gallons
  the pump took in CONFIG → Fuel → **Pumped**, then **Filled up** (E twice).
  If the ECU was heard for at least 80 % of the engine's running time this
  tank, `gal_per_count` becomes (pumped − gallons modelled in the gaps) ÷
  counts. Later fill-ups blend in (the newest weighs at least a fifth); one
  that would move it more than 2× is rejected as a typo. Pumped goes back to
  0 after each fill-up. Filled up with Pumped at 0 starts a new tank and
  calibrates nothing.
- **Before calibration, and in gaps.** Until one fill-up has calibrated it,
  the tank is counted with the throttle model (§17) and the ECU counts are
  only collected. After it, the throttle model fills only the passes when
  the ECU is not heard.
- **Assumptions, untested:** the raw value is linear in pulse time, and the
  injector's dead time is small or roughly constant. If fill-ups disagree
  by more than a few percent between riding styles, suspect the dead time.
- **Range** is fuel left (Tank − used) × mpg: this tank's once it has 10 mi
  and 0.1 gal behind it, else the last fill-up's. Unknown (0,
  `fuel_range_known` false) before either exists.
- **Low fuel** (CONFIG → Fuel → **Low fuel at**, default 10 mi, 0 off): range
  under it, cleared 1 mi above it or by a fill-up. Only from a calibrated
  count.
- **Saved.** `keeper` writes the tank (`hal::kKeyFuelBase`, 0x0006–0x000E in
  `life`) while still, when it has burnt 0.005 gal or gone 0.05 mi more, or
  after a fill-up. `power` does not write it at key-off: the hold-up time is
  the odometer's. The bike is still at key-off, so `keeper` has had its
  second.
- **Logged.** Each fill-up is a `fuel` line in the detail log's `_evt`
  (tank miles, counted and pumped gallons, mpg, ECU %, calibrated or not).
  `core::fuel::fill_csv_line` formats a `logs/fuel.csv` line; nothing writes
  that file yet (the storage side needs the board build).

Code: `core/fuel` (`test/test_fuel.cpp`), `services/logic_tick.cpp`
(`fuel_pass`, `fuel_filled`; `test/test_logic_fuel.cpp`),
`services/keeper_service.cpp` (`write_fuel`).

---

## 18. Navigation waypoints and routing

`core/waypoint/`:
- Five named waypoints: **START, TRUCK, CAMP, FUEL, MARK.**
- **START sets itself** at the first good fix of a ride if it is not set,
  is from another day, or is more than 6 h old. A key-off at lunch keeps it.
- `logic` owns them, `keeper` saves them to NVS while stopped, and
  `logic_restore` brings them back.
- They are destinations in CRUISE → NAV's picker (§6.5).

`core/route/` (routing), `services/route_store` (the card side) and
`tools/routegraph` (the map builder): the whole design, the measured
numbers and what is left are in `docs/navigation.md`. The blackbox gains
`NavTurnFt`, `NavDestMi` and `LimitMPH` at the end (§23).

---

## 19. Performance timers

`core/perf/` (1.32), run in `logic` on every pass, off the fused speed:
- **0-30 and 0-60 mph** (0-50 and 0-100 km/h when metric).
- **60 ft, 330 ft and 1/8 mile**, with trap speed.
- **30-0 and 60-0 braking distance.**
- A run starts from a stop held for 1 s.
- Thresholds are interpolated between passes, and distance is integrated
  from speed, not from GPS.
- Session bests are kept. A new best shows a toast, and PERF's E clears the
  bests.

---

## 20. Stunt scoring

`core/stunt/` (1.32): **wheelies and stoppies.**
- **Lift** is IMU pitch minus the path's angle, asin(climb/speed). The climb
  rate comes from a small inertial + GPS-altitude filter (accelerometer
  rotated into the world frame), so a hill does not count as a wheelie. The
  climb filter is suspended in the air, so a jump does not count either.
- **Detection.** 20° for 400 ms (2.9) starts a trick, under 4° for 120 ms ends it,
  under 0.5 s scores nothing, and past 70° is a loop-out.
- **Scoring.** Points rise with angle and speed, with 1.5× in the 30–50°
  balance band. Landings are smooth (+20 %) or slammed (−30 %) by vertical
  g. Tricks within 4 s chain into a combo, +0.5× each up to 4×.
- **Grades** from POP to LEGENDARY.
- **Length.** A trick's time up and the road it covered up (`ft`,
  integrated from the fused speed), on STUNT, the toast and `_evt`.
- Session only, nothing saved. **Every threshold is a guess that has never
  seen a real wheelie.**
- Shown on STAT → STUNT and as a toast.

---

## 21. Battery and power

### 21.1 Battery monitor (`core/battery/`)
`power` feeds it at 100 Hz with the mean and the minimum VIN of each 10 ms
window, as battery volts: VIN plus CONFIG → Battery → Trim (default
+0.35 V, the input diode's drop).
- **Rest voltage** is read once per key-on, after the fuel pump's prime and
  never after a ride, since surface charge reads full.
- **Crank dip** comes from the minimum. A sag below the bike/USB line
  (8 V) once on the bike supply, above 5 V and under 3 s, is a crank, not
  USB, so a battery that weak reads weak (2.24.14).
- **Charging voltage** comes from the mean.
- **Verdict:** good, weak, not charging, or overcharging. It feeds the
  battery alerts and DIAG → POWER. `power` owns the `battery` slot;
  `keeper`'s `elec.vbat` carries the same trimmed battery volts
  (`core::power::battery_v`).

### 21.2 Power-fail handling (`core/power/FailDetector`)
The `power` task runs at 1 kHz on core 1. When VIN falls below about 9 V and
stays down a few ms, it:
- Blanks the backlight and lamps.
- Stops `logger` from starting SD writes.
- Saves the odometer and engine hours.

Hold-up is only a few ms, so it cannot flush a file. **Never run on the
board** (bringup §8.1).

### 21.3 USB vs bike power
VIN sense tells them apart, and `ctrl` caps lamp duty on USB.

---

## 22. Health monitoring and fault recovery

`core/health/`:
- **Devices tracked:** IMU, GNSS, LED driver, pod, SD, ECU, display, BLE
  host, phone, TPMS F/R, front wheel, rear wheel.
- **One tracker, one writer.** Any task reports into the one `Tracker`
  through per-device atomics. Only `keeper` (20 Hz) turns reports into
  `DevState`s and publishes, and only on change.
- **Rules.** A device must `begin_init` before it reports. An init still
  running is not silence (1.44). A report for an absent device is ignored,
  so an ejected SD card stays ejected.
- **Retry policy.** `keeper` decides when to retry (`claim_retry`) and sets a
  bit in `Deps::retry_requests`. The task that owns the device does the
  re-init: `imu`, `gnss`, `input` (the pod bus), `ctrl` (the LED driver) and
  `render` (the panel). A re-init never runs on another core under the
  device's transactions.
- **Task watchdog.** `ctrl`, `imu`, `logic` and `render` join it and are fed
  once a loop. On the bike a 5 s stall panics, reboots with a core dump, and
  the next session's reset reason reads "task watchdog".
- **Stack watch** (`services::watch_stacks`). The tightest task's high-water
  mark goes on DIAG → System, and every task's is logged every 10 s.
- **Core dump viewer.** `keeper` reads a core dump from flash at boot, and
  DIAG shows the crashed task. Read the full dump with
  `idf.py coredump-info`.
- **Radio task demotion.** ESP-Hosted's tasks and IDF's `sys_evt` are
  lowered below priority 18 at run time (§28).

---

## 23. Logging

### 23.1 Ride log, the blackbox (`core/log/`)
- **CSV, with columns named for RaceRender**, so one file is both the
  blackbox and a video overlay source:
  `Time,Latitude,Longitude,MPH,RPM,X,Y,Lap,Heading,Gear,Lean,Pitch,GVert,LapTime,Sats,Flags,FrontMPH,RearMPH,GpsMPH,HDOP,GpsUtc,FusedMPH,FusedSigma,AltFt,HR,NavTurnFt,NavDestMi,LimitMPH,Volts,ShiftLamps,SlipPct,ThrottlePct,MapKpa,EngineTempF,IntakeTempF,InjRaw,FrontPsi,RearPsi,GpsPhone`
  (`core/src/log.cpp`). `Time` is in seconds, exact to the millisecond
  (2.24.14: a float lost it after 2.3 h), X is longitudinal g and Y is
  lateral g. `Volts` is the battery (0: no reading), `ShiftLamps` how many
  lamps are lit (0–8), `SlipPct` wheel slip against road speed: + the rear
  spinning, − a wheel locking (2.14). `GpsMPH` and `AltFt` are 0 without
  a fix (2.24.14). **Rules for a new column** (CLAUDE.md, *Logging is for
  RaceRender*): append it at the end, name it with its unit, never rename or
  move one, and write a missing reading as 0, never the last value held.
- **Lap tags** (`# Lap 0: 00:02:43.08`) come from the lap timer's own
  measurement and are placed between the right two rows.
- **Rate.** CONFIG → Log → Rate: No log, 1, 5, 10 (default), 25 or 50 Hz, all
  divisors of the 50 Hz tick so rows are evenly spaced. A tick that starts
  or ends a lap always gets its row, unless the rate is No log (which writes no blackbox file at all).
- **ECU columns (2.15).** `ThrottlePct`, `MapKpa`, `EngineTempF`,
  `IntakeTempF` and `InjRaw` (the injector pulse as the ECU sends it, scale
  not known) come from the K-line adapter (§35) and are all 0 on a row
  without the `Flags` ECU bit.
- **Ring.** Fixed 132-byte records, 512 of them in PSRAM, drained to SD in
  8 kB blocks. Producers never touch the filesystem or block.
- **`FlushPolicy`.** A block goes to the card when its oldest row is 2 s
  old. fsync happens 5 s after the first uncommitted write, or when the bike
  stops. A power cut loses up to about 7 s of rows.
- **File names.** `logs/sNNN.csv` until GPS gives a date, then renamed to
  `logs/2026-10-13_s007.csv`. The session number is one past the highest on
  the card, and `session_of` makes sure a number is never reused.

### 23.2 Detail log (`core/log/detail.hpp`, 1.36)
For the first rides: five more files per session in `detail/`, each from
one producer through its own ring.

| File | Rate | Producer | Contents |
|---|---|---|---|
| `_imu` | 200 Hz | `imu` | Every raw sample in sensor axes, before mount and bias; FIFO backlog per read |
| `_tach` | 50 Hz | `ctrl` | Per-window pulse intervals, extra and missed pulses, refractory rejects and how long after the spark, edge-to-ctrl and edge-to-lamp latency, tick work time |
| `_det` | 50 Hz | `logic` | Every speed source and fusion's verdict, the attitude filter's internals, stunt lift, rpm/mph |
| `_evt` | events | `logic` | Every command, health change, fix, lap, jump, trick, gear and engine change, power cut, ring drop, LED-driver fault change (`led_fault`) and fill-up (`fuel`, §17.1). The file opens with the firmware, the reset reason and every setting |
| `_diag` | 1 Hz | `logger` | Heap, stacks, timing, temperatures, battery, device states, rows and drops per stream, the card's own write times |

CONFIG → Log → Detail log, on by default, about 130 MB an hour. `SdCard`
holds up to six files open. `tools/ridelog` reads a session back (§30).

### 23.3 SD card management
- **Eject** (CONFIG → SD card → Eject card) flushes and unmounts, and DIAG →
  System shows "safe to pull" until the card is removed. `storage` first has
  `logger` put its RAM blocks on the card (`Deps::log_flush_req`/`ack`,
  1.61); before that the last ~2 s of every stream, ~20 kB, were lost.
- **Bike board:** on 12 V the card mounts and writes ~32 kB/s clean; on USB
  alone it did not mount (the supply). Test the card on 12 V.
- One lock in `drivers/sdcard` guards every card call from `logger`, `ota`,
  `storage` and `wifi`.
- The SD card shares SPI2 with the IMU. The IMU's FIFO absorbs the SD
  host's bus holds.

---

## 24. Bluetooth: media control and phone notifications

`services/src/ble_service.cpp`. **On the bike board the Android app has
bonded and sent Feed lines (2026-10-31)**; no watch or iPhone has tried
there. The signal is weak (−90 dBm beside it; the phone never gets the scan
response): check the C6's antenna. The watch has run on the demo.

### 24.1 Transport, the C6, and the phone link
- **Transport.** ESP-Hosted over SDIO to the C6, with the NimBLE host on
  core 1. `start_ble` is last in the boot order, so a radio that will not
  come up delays nothing.
- **C6 firmware** (`core/c6`, `services/src/c6_firmware.cpp`). `slave_fw`
  holds `demo_p4/c6_cp`'s image (`idf.py -p /dev/ttyACM0 c6-flash`). The
  dash pushes it over SDIO when the C6 is older than 2.12 or its build id
  (first four bytes of its ELF SHA-256) differs, once per image, and never
  across an ESP-Hosted major version from a dev image. A C6 with no Wi-Fi in
  its firmware gets it replaced the same way. DIAG → Update shows
  `2.12.8 #<id>`. A C6 with **blank flash** (the first bike board's) cannot
  be reached over SDIO: flash it over its UART once (`docs/bringup.md` §9.2).
- **A lost C6 does not reboot the dash** (1.61,
  `CONFIG_ESP_HOSTED_TRANSPORT_RESTART_ON_FAILURE=n`). `ble` hears
  `ESP_HOSTED_EVENT_TRANSPORT_FAILURE` on the default event loop (which it
  creates) and reports the radio lost until the next power-on. Console
  `c6 hold` / `c6 release` tests it.
- **NimBLE's timers mended at link time** (1.48). With
  `CONFIG_BT_NIMBLE_USE_ESP_TIMER=n`, IDF v6.0.2's FreeRTOS callouts never
  stored their event queue, so every NimBLE timer ran on the FreeRTOS timer
  task, and the central role asserted in `ble_hs_timer_exp` during sync.
  `ble_service.cpp` wraps `npl_freertos_funcs_init` (`-Wl,--wrap`, set in
  `components/services` and `demo_p4/main`). Keep both flags.
- **Names.** Advertises as `CRF250F-Dash`; the scan response carries the
  short `CRF250F` beside the ANCS solicitation, so a phone stores the bond
  under `CRF250F` and the app matches either.
- **Dash Media GATT service** (`radio-and-updates.md` §11.1): **Feed** in (phone →
  dash, line protocol) and **Ctrl** out (dash → phone: previous, play/pause,
  next).
- **Feed parser** (`core/media/`). Bounded and UTF-8-safe, with `P` as an
  anchor. Carries title, artist, album, position and duration, and
  notifications.
- **Security** (`core/ble/`). The phone must bond, and Feed needs an
  encrypted link. The first phone bonds freely, after that only in
  CONFIG → Phone → **Pairing mode**'s window. **Forget phone** clears all
  bonds. A link that is not encrypted within 30 s is dropped. A Feed line
  counts only from the accepted phone's encrypted link, not from a refused
  one waiting to be dropped (2.24.14).
- **Notifications** (tag `N`, 1.32). Calls, missed calls and messages from
  the phone app's `NotifListener` show as a toast and on CRUISE → PHONE.
  CONFIG → Phone → Notifications and → Text moving control them. The app's
  `NotifyFilter` is JVM-tested, but the two ends have never talked over
  this tag.
- **One writer.** NimBLE's callbacks only queue, and `ble` is the one writer
  of `media`, `notify` and `ble_diag`.
- **Priority demotion.** ESP-Hosted makes its SDIO/RPC tasks at priority 23
  with no core affinity, and `ble` lowers them to 8 by name.
- The bond store writes flash only when the bike is still (§28).
- The Android companion app is `~/phone/backpack`, not in this repo. `~/phone/media-player` (the flip phone's) is deprecated.
- **An iPhone needs no app** (1.59, `radio-and-updates.md` §11.1.1). Once it is let
  in, `ble` finds its AMS and ANCS and subscribes: what is playing, the
  transport keys (as AMS remote commands), and calls, missed calls and
  messages. The scan response solicits ANCS so the iPhone lists the dash
  under Settings → Bluetooth. Parsed in `core/media/apple`, which feeds the
  same `apply_line()`/`apply_notify()` as the feed. Never run against a real
  iPhone.

### 24.2 Heart rate from the watch (`core/hr`, 1.48–1.58)
The rider's watch over the standard Heart Rate Service (0x180D/0x2A37), as a
Garmin sends it with Broadcast Heart Rate on. Run against the rider's D2 Air
X10 on the demo (its spec sheet says ANT+, but it broadcasts over Bluetooth
too). CONFIG → Heart rate → **Watch HR**, off by default; **Max HR** sets the
zones.
- **Central role.** `ble` scans while the setting is on and no watch is
  linked (3 s scans, 50 ms in 100, no controller duplicate filter): two
  scans back to back, then with growing gaps up to a minute while nobody
  answers (`core::ble::watch_scan_gap_ms`, Dec 2026; it was continuous, half
  the radio taken from the phone for the whole ride). The TPMS scan has the
  radio during a gap. Turning the setting on again starts from no gap,
  and `Picker` takes the strongest advertiser above −95 dBm once a scan has
  heard them all, then only that one (address or name) for the power-on.
  Turning the setting off and on forgets it. The watch is the second of
  `CONFIG_BT_NIMBLE_MAX_CONNECTIONS=2`, on its own GAP callback, and its bond
  is never stored. The log's 30 s `watch search` line with no adverts means
  the watch is not broadcasting (its Broadcast ends when it restarts).
- **Shown** on STAT → HEART, under SPEED's rpm tile and in RACE's gear tile,
  coloured by zone, blank with the setting off (`chrome::hr_readout`); DIAG →
  Radio shows the link. The blackbox's last column is `HR` (0 for no
  reading); `_evt` has a `heart` event per link change.
- **No pulse** (1.56). Off the wrist the D2 keeps sending its last bpm with
  the contact bit clear (`04 5E` against `06 61` worn), so a reading without
  contact is published as bpm 0 (`Measurement::pulse()`). `no_pulse()` (live,
  a pulse seen on this link, readings arriving, none with a pulse) for 10 s
  raises **NO PULSE**, first of all the alerts; `_evt` logs `pulse=none`.
- **History** (1.57). `core::hr::History`, a sample every 2 s with gaps for
  no pulse, in PSRAM (`Deps::hr_history`), fed by `ui::App` every Frame so it
  fills whatever screen is up.
- **Recovery** (1.58, `core::hr::Recovery`, run by `logic`). The pulse at
  the stop less the pulse one and two minutes later, **parked only**: within
  15 s of stopping the bike must be in neutral or the engine off, and stay
  that way, after 2 min riding above 5 mph since the last one. Stops in gear
  never count. HEART's RECOVERY tile, a toast, `hr_recovery` in `_evt`.

### 24.3 Crash SOS (`core/crash`, 2.x)

After a crash the rider does not cancel, the phone texts someone the bike's
position. **The whole path has run on the bench** (2026-11-03): CONFIG →
Phone → Test crash, the countdown, `X` to the phone, the text, `K` back
(SOS TEXTED), and E's "I'm OK". The detector's thresholds have not met a
real crash or a real ride.

- **A crash is three things in order** (`core::crash::Detector`, in
  `logic` at 50 Hz): ridden upright above 10 mph within 5 s before a hit
  (so a board mounted on its side, as in the car tests, never arms); a hit
  over 3 g (the largest |a| of every 200 Hz IMU sample, `imu`'s
  `PeakHold` → `Attitude::hit_g`/`hit_ms`, so a 10 ms spike is not missed
  between logic's looks); then, within 30 s of it, the bike on its side
  (the low-passed gravity vector more than 60° off the frame's up) and under
  3 mph for 5 s straight. A jump landing is a hit with the bike upright; a
  tip-over in the car park has no speed before it; a board face-down on a
  car seat has neither. No IMU, no crash.
- **Then a 30 s countdown** in the alert box over every screen, "CRASH? SOS
  IN 27s", ahead of any alert. **Any button cancels it** and nothing is
  sent. Riding off (10 mph) cancels it too; after the SOS went, riding
  off or turning Crash SOS off is an "I'm OK" (2.24.14).
- **Then the SOS.** `ble` sends `X` on Ctrl with the last fix it saw
  (radio-and-updates §11.1), every 15 s until the phone answers `K`. The box
  shows SOS SENDING / SOS TEXTED / SOS OFF ON PHONE / SOS FAILED, RETRY /
  SOS: NO PHONE. **E then says "I'm OK"**: the phone texts a false alarm to
  the same contacts, only if the SOS went.
- **Two switches, both on to text.** CONFIG → Phone → Crash SOS on the dash
  (on by default; off, there is no countdown and nothing shows: the BIKE DOWN
  alert was retired in 2.24.0, a bike on its side alone says nothing), and
  the app's Settings → Crash SOS text (off by default) with SOS contacts
  (numbers, commas between). The app asks for SEND_SMS when it is turned on.
  Settings → Send SOS test text sends a test through the same path.
- **Bench test**: console `crash test` starts the countdown as a crash would
  (docs/console.md). With the phone linked and the app's switch on, it texts.
- The phone texts only once per SOS (its id, for 10 min: the dash's ids
  restart at power-on) and answers the resends. A text that failed (no
  signal) is tried again on the next resend.

### 24.4 Tyre pressure, BLE TPMS (`core/tpms`, after 2.20)

**Written, not run on the board, and no sensor has been sniffed.** BLE TPMS
sensors only advertise: pressure, temperature, battery and an ID in the
manufacturer data. `ble` runs a passive scan (300 ms / 30 ms, duplicate
filter off) whenever a wheel has a sensor bound, a learn is open, or
`tpms sniff` runs. The watch search has the radio's one scan when it wants
it, and the sensors are decoded from its adverts meanwhile.

- **Decoders** (`core::tpms::decode`): one family so far, company ID 0x0100
  (the `TPMSII` app's sensors): 18 bytes, pressure in Pa, temperature in
  0.01 °C, battery %, alarm. **Whether the Wistek sensors use it is not
  known.** A new layout is one function and one test in `core/tpms`.
- **CONFIG → TPMS**: **Front ID** / **Rear ID** (24-bit, 0 none) and
  **Learn front** / **Learn rear**. A learn takes the next decoded sensor in
  60 s that is not the other wheel's, so fit or pump up one wheel's sensor
  at a time. `ble` posts the ID as a ConfigSet; `logic` stays Settings'
  writer.
- **Shows** on STAT (pressure per wheel, `--` without a reading) and DIAG →
  Sensors (TPMS front/rear Ok when heard, Absent otherwise). A wheel goes
  `--` 10 min after its last reading (a parked sensor sleeps).
- **Logs** `FrontPsi`, `RearPsi` (blackbox, last columns; 0 without a
  reading).
- **Console `tpms sniff`**: 60 s of every advert at -70 dBm or nearer, as
  hex, with what the decoder made of it. Hold a sensor by the dash.

---

## 25. Wi-Fi hotspot and web page

Built, and **run on the demo board.** On the bike the hotspot comes up and
goes down cleanly (20 cycles from CONFIG, internal RAM back each time);
nothing has joined it or uploaded. `radio-and-updates.md` §11.7.1.
- **On-demand WPA2 hotspot**, `CRF250F-Dash`, with an eight-digit
  password that changes at local midnight (2.30; the same all day, through
  restarts), shown on DIAG → Update and GO TO. It is never a station.
  Toggle it with CONFIG → Wi-Fi → Wi-Fi on/off.
- **Auto-off** after 10 idle minutes or when the bike moves
  (`core/wifi/`).
- **The page at `http://192.168.4.1`** has these sections:
  - **Upload firmware.** A `dash-*.bin` goes to the dev slot through
    `Deps::ota_stream` to `ota`, with the same checks as the card. An image
    built for the other board (demo vs bike) is refused. Nothing on the
    network can boot an image. A sender silent for 30 s ends the upload
    (2.24.14: it held the server, and the hotspot, on for good).
  - **Ride logs.** Download and delete, with only names the policy allows.
    **GPX export** is converted in the page's JavaScript.
  - **Lap analysis** (1.30). In-browser analysis of a log: each lap's time,
    gap and splits, two laps on a map, and speed and time lost against
    distance with the laps aligned by position.
  - **Games.** Upload a `.wad` into `games/` (`valid_game_name`), for the
    demo's Doom.
  - **Settings.** Edit every CONFIG item. Each change is a `ConfigSet` that
    `logic` applies.
  - **Screens** (2.23). A link to the screen editor at `/screens` (§36).
  - **Firmware backup.** Download the slots' images.
- Wi-Fi is an end-user feature, not a debug channel. Debugging goes over
  USB.
- **RAM watch.** `wifi` logs free internal RAM at every change of state,
  because SDIO, lwIP and NimBLE share it.

---

## 26. Firmware updates: stable and dev slots

See `radio-and-updates.md` §11.7. **Partly run on the bike board** (2026-11-01):
`flash_dev.py` to the dev slot, Boot dev once, and a reset and a panic in
dev both falling back to stable. Install from SD, the refusals and Promote
have not run (bringup §9.1).
- **Two 6 MB app slots** hold a stable image and a dev image. Which is which
  is read off the bootloader's rollback state, never stored.
- **A dev image never confirms itself**, so any reset returns to stable.
- **Power-on always boots stable**, with no chooser.
- **DIAG → Update** has three actions, all refused unless parked:
  - **Install from SD** writes `update/dash.bin` into the dev slot.
  - **Boot dev once.**
  - **Promote to stable** works only from inside the running dev image, by
    hand.
  - Boot dev once and Promote want **E twice** (2.14): the first arms
    the row and the status line says "E again to confirm"; any other button
    cancels.
- **Other routes in.** `tools/flash_dev.py` writes the dev slot over USB,
  `idf.py flash` writes a new stable, and the Wi-Fi page uploads to dev.
- **Image header check** (`core/ota/`). An image for the wrong board is
  refused.
- **Bootloader guards** that `main.cpp` enforces at build time:
  - Rollback must be in the first bootloader flashed.
  - The partition table is at 0x10000, giving the bootloader 56 kB.
  - Secure boot and flash encryption are off by decision, because they burn
    eFuses and would end USB recovery.

---

## 27. Night dimming

`core/sun/`: sun elevation from the GPS date, time and position, and a
backlight dim curve, behind CONFIG → Display → **Dim at night**. `keeper`
sets the level, as a percentage of CONFIG → Display → Brightness, and
`ctrl` applies it.

---

## 28. Real-time guarantees

- **Tach edge to shift lamp under 3 ms.** Core 0 is a real-time island with
  no radio and no filesystem. Nothing above priority 18 is allowed on core
  0. ESP-Hosted and `sys_evt` are demoted at run time
  (`services::demote_radio_tasks`, before `ctrl` starts and once a second
  after), lwIP is pinned to core 1, and NimBLE uses FreeRTOS timers instead
  of `esp_timer` (a build error otherwise).
- **No flash writes while moving.** A flash write freezes core 0 for up to
  about 20 ms. `keeper` and the BLE bond store write only when
  `core::flash::still` holds (every speed source below the line, engine at
  most idling). OTA runs only while parked. `power` saves totals at key-off.
- **Stack discipline.** No stack frame over 1 kB, enforced by
  `-Wframe-larger-than=1024 -Werror` (`cmake/dash_stack.cmake`), with
  explicit `DASH_BIG_FRAME_BEGIN/END` exceptions.
- **No dynamic allocation after boot**, no exceptions, no RTTI.
- **IDF's `esp_timer` task is at 22 on core 0**, so NimBLE uses FreeRTOS
  timers (`CONFIG_BT_NIMBLE_USE_ESP_TIMER=n`, a build error in `main.cpp`
  otherwise). ESP-Hosted's host port still makes esp_timers.
- **Internal RAM ceiling.** Until the scheduler starts, the only internal
  heap runs from `_heap_start` to 0x4FF3AFC0 plus 18 kB; the 384 kB region
  at 0x4FF40000 is added after. ESP-Hosted's constructor once took ~87 kB
  of it and the demo boot-looped (`vApplicationGetIdleTaskMemory` assert).
  Its buffers are now in PSRAM (`CONFIG_ESP_HOSTED_MEMPOOL_PREFER_SPIRAM`:
  38 kB internal at constructor time instead of ~125 kB); it falls back to
  internal RAM **silently** if PSRAM fails, so check that first if the boot
  loop returns. After adding statics, `nm build/dash.elf | grep _heap_start`:
  the bike is at 0x4FF56650 (2.36; 0x4FF54960 at 2.10; Doom is ~64 kB of it), the demo at
  0x4FF2A680 (1.40). Big buffers go in PSRAM with `EXT_RAM_BSS_ATTR` or on a
  task stack, never in a plain static. The SDIO link, lwIP and NimBLE share
  what is left at run time; `wifi` logs free internal RAM at every change.

---

## 29. The desktop simulator

`sim/`. No hardware and no ESP-IDF.

```bash
cmake -S sim -B build-sim && cmake --build build-sim
python3 sim/dash_sim.py
```

- **Runs the firmware's own code:** `ui::App`, every screen and widget,
  `logic_tick`, button debounce and `shift::pattern()`, against a fake bike
  (`sim_bike.cpp`). What the window shows is what the panel will show.
- **Sliders** for speed, rpm, lean and more. The bike reaches the speed
  slider at 0.8 g accelerating and 1.1 g braking, never in one step.
- **Five buttons** send down and up separately, so the real debounce and
  long-press timing decide what a press was.
- **Event buttons:** a jump, wheelspin and lockups, a crank, a wheelie and
  a stoppie (`cmd wheelie` / `cmd stoppie`, played as the IMU would see
  them).
- **Stand-ins** for tasks the sim does not run: OTA, storage eject, the
  Wi-Fi hotspot and a BLE phone, so every alert and every DIAG state can be
  reached.
- **Fault injection.** Each device can be set ok, failing or absent. You can
  kill a wheel sensor, lay the bike on its side, or shift the GPS clock to
  night (the window dims as `keeper` would).
- **Phone messages.** `notify <kind>\t<who>\t<text>` runs a notification
  through the firmware's parser.
- **Crash stand-in.** `crash <task|none> [new]` fakes a core dump.
- **Simulated card** in `sim_card/`, for tracks and logs.
- **Scriptable.** `build-sim/dash_sim` reads a text protocol on stdin and
  writes PPM frames on stdout, so you can pipe it into ffmpeg. The FRAME
  line carries the slip bar, the alert and the backlight.
- **`sim/wire_report`** reports bus cost per widget through the same Shadow
  as the firmware.

---

## 30. Host-side tools

| Tool | What it does |
|---|---|
| **Host tests** (`test/`, ctest) | One `test_*.cpp` per module over `core/`, `ui/` and `logic_tick`, using a 40-line harness (`test/check.hpp`); `check_no_esp_headers.sh` enforces rule 3. The fast loop |
| **`tools/pod_keys.py`** | Laptop keys 1–5 (shift for long) press the pod's buttons over the USB console; `docs/console.md` |
| **`tools/imu_view.py`** | Live pitch/lean/heading from `keeper`'s USB stream, for checking the IMU axes |
| **`tools/c6_uart.py`** | Listen to, back up, inspect and flash the C6 over its own UART (`docs/bringup.md` §9.2) |
| **`tools/replay`** | Runs `core::fusion::SpeedFilter` over a blackbox log or a synthetic ride with a known truth (`--scenario`). Tune the filter's noise and gate settings on a laptop. `plot.py` draws the output |
| **`tools/ridelog/ridelog.py`** | Reads a session off the card (blackbox plus detail log) and reports, one section per firmware assumption, what the ride measured, most suspect first, with verdicts. Optional numpy vibration spectrum and matplotlib plots |
| **`tools/flash_dev.py`** | Writes the dev slot over USB |
| **`tools/gen_font.py`** | Generates the anti-aliased font tables from Noto Sans Condensed Bold |
| **`tools/dash_media_peripheral.py`** | A laptop BLE peripheral speaking §11.1, so the phone app has a counterpart |
| **`tools/replay/plot.py`** | Draws a `replay --out` CSV as an SVG (`docs/fusion.md`) |
| **`mount/`** (CadQuery) | `pod.py`: the isolated mount — tray on four silicone damping balls in front of an H-frame clamp, three prints, tuned for fn ≈ 15–20 Hz; the frame holds the C6's RP-SMA antenna bulkhead and a zip-tie slot; the tray carries a sunshade visor over the screen (`docs/imu-vibration.md` §6). The third print is `bolt_bracket` (2026-11-09, `mount/mount-specs.txt`), not the bar clamp's cap: it bolts onto the frame's clamp half with the same four M5s, fills its half-bore, and runs an arm under the board to a plate trapped under the two handlebar-holder bolts (98.4 mm apart, raked 26.1°). That puts the panel's centre 1″ ahead of and 2″ above the bolt heads, facing 20° above horizontal. The holder bolts need 6 mm more length. `clamp()` still builds the bar cap. `mount.py`: the earlier rigid carrier. `cd mount && python pod.py` writes `mount/out/pod_*.stl`, `*.step` |
| **`kline-adapter/gen_sch.py`, `pcb_drc.py`** | Generate the K-line adapter's EasyEDA schematic/netlist from LCSC parts; check its PCB's connectivity and clearances (`kline-adapter/review.md`) |

---

## 31. The demo board build

`demo_p4/` builds the firmware for the off-the-shelf Guition P4 board, which
does exist, so UI, Wi-Fi and OTA could run before the bike board arrived,
and still can away from it.
- Its own panel and pins (`p4_panel.cpp`, `p4_pins.hpp`) and a fake bike
  task.
- Its SD card is the Guition's microSD on 4-bit SDMMC slot 0. ESP-Hosted
  owns the SDMMC host, so the card only adds slot 0.
- It reuses the bike's `ota`, `ble`, `c6_firmware`, `settings_store` and
  `wifi` services by source (`demo_p4/main/CMakeLists.txt`), so those run
  here as they are, not as copies.
- The serial command `inputs` traces raw pod pins, touch zones and decoded
  presses for 30 s.
- `c6_cp/` is the C6 co-processor firmware (BLE + Wi-Fi) that `slave_fw`
  holds and the dash pushes to the C6. `demo_p4/README.md` has the build and
  the demo's own bring-up story.

### 31.1 Doom (`components/doom`, both boards)
1.32 on the demo; on the bike since 1.62, **parked only**. DIAG's menu has a
ninth row, `doom::Program` (a `ui::IProgram`), over doomgeneric
(`components/doomgeneric`, GPL-2.0, vendored). Each board's main supplies a
`doom::Board`: how a picture reaches its panel, held buttons, parked.
- E starts it on render's task, and render draws nothing while `active()`.
  The bike shows 320×200 at 1.5×, 480×300; its Doom task is core 1,
  priority 1.
- **Leaving needs no reset.** Quit Game pauses it (`I_Quit` → `DG_Quit`) and
  DIAG → Doom resumes where it was; on the bike so does moving
  (`core::flash::still` false; it starts only still). Every `exit()` in Doom
  is `DG_Exit` (`src/dg_dash.h`), which stops Doom for the power-on
  ("error") and gives the panel back.
- **Buttons are raw held state** (`Deps::buttons_held`, the pod before
  debounce, ORed with the console's `hold <mask>`): A/B forward/back, C/D
  turn, E fire/select/yes, A+B menu, C+D use. `pod_keys.py` always sends
  `hold`; without the kitty protocol a key is held while it autorepeats, so
  taps run long and combos drop a key (`docs/console.md`).
- The WAD is the first `.wad` in `games/` on the card, uploaded from the
  Wi-Fi page's Games section (`Deps::games`, `core::wifi::valid_game_name`).
- **Memory.** The big arrays are in PSRAM by `DG_EXTRAM` (IDF v6.0.2's
  ldgen emits nothing for a `* (extram_bss)` mapping); `states` ships const
  in flash and is copied to PSRAM at start, because Nightmare and `-fast`
  write its tics (2.24.3: a store into flash had crashed it). It still
  costs ~64 kB of internal RAM on either board.
- **Freedoom** (2.24.3): its demos are Boom's format (version 202), which
  Doom 1.9 cannot play; each is skipped and the title pages cycle.

---

## 32. Release and version management

- `firmware.txt` holds the version and a one-to-three-word feature name.
  Bump it before a build you mean to keep. `cmake/dash_version.cmake` makes
  the image's version string `"<version> <board> <feature>"` (31 chars max).
- Every build of either board is copied to `releases/` as
  `dash-<version>-<date>-<board>-<feature>.bin`, read back out of the image.
  `releases/` is in git.
- The Update screen and the Wi-Fi page show the version and date for both
  slots. An upload built for the other board (`demo` vs `bike`) is refused.
- C6 images are `releases/c6-<esp_hosted version>-<date>-<feature>.bin`;
  `releases/README.md` lists them and the known-bad dash images.

---

## 33. Deliberately not here

- **A wire to the ECU.** The board has no CAN transceiver and no spare
  pins. ECU data comes by radio from a separate adapter (§35), and without
  one its fields render `--`.
- **USB mass storage.** The ownership seam exists, and the TinyUSB half is
  not written. It must unmount the card first or the FAT is corrupted.
- **A tuned lap delta.** The matcher is a placeholder (§7.3).
- **A track database** beyond the 16 saved finish lines.

---

## 34. Configuration reference

Every item in `components/core/src/config.cpp`, by table group (the
heading it sits under in its CONFIG section, §10).

| Group | Item | Range / options | Unit |
|---|---|---|---|
| Display | Brightness | 5–100, step 5 | % |
| Display | Units | Imperial / Metric | — |
| Display | UTC offset | −12 to +14 | h |
| Display | Dim at night | On / Off | — |
| Display | Speedo | Wheels / Fused | — |
| Display | Slip bar | On / Off | — |
| Display | Popups | On / Off | — |
| Display | 12h clock | On / Off | — |
| Display | Palette | Standard / Contrast (2.11): Contrast takes the background to true black and the panels darker, and brightens the captions and rules, for a washed-out panel. Mapped in `FrameBufferCanvas` by `ui::theme::palette_color`; screens never see it | — |
| Display | Smooth shapes | On / Off (2.25): antialiased edges on discs, arcs, needles, panel corners and lines; small features stay crisp (§4) | — |
| Display | Stock screens | Action, asks twice (2.23): clears `ui/active` on the card, so the dash shows its built-in screens (§36) | — |
| Startup | Gauge sweep | On / Off | — |
| Startup | Sweep time | 500–5000, step 100 | ms |
| Startup | Splash | On / Off | — |
| Wheels | Front circ. | 1000–3000, step 5 | mm |
| Wheels | Rear circ. | 1000–3000, step 5 | mm |
| Wheels | Front pulses | 1–32 | /rev |
| Wheels | Rear pulses | 1–32 | /rev |
| Wheels | Smoothing | 0–100, step 5 | ms |
| Shift | First lamp | 2000–12000, step 100 | rpm |
| Shift | Span | 200–6000, step 100 | rpm |
| Shift | Hysteresis | 0–500, step 10 | rpm |
| Shift | Flash above | 3000–14000, step 100 | rpm |
| Shift | Brightness | 5–100, step 5 | % |
| Shift | Revs/spark | 1–2 | — |
| Shift | Lead time | 0–300, step 10 | ms |
| Shift | Peak hold | 0–5000, step 250 | ms |
| Shift | Tach smooth | 0–50 | ms |
| Lap | Line width | 10–200, step 5 | ft |
| Lap | Arm speed | 0–60 | mph |
| Lap | Min lap | 2–600 | s |
| Lap | Set line here | action | — |
| Lap | Clear laps | action | — |
| Lap | Forget track | action | — |
| Gearing | Gears | 1–6 | — |
| Gearing | 1st … 6th | 40–900 (6th from 0), step 5 | rpm/mph |
| Gearing | Calibrate gears | action | — |
| Gearing | Auto-adjust | On / Off | — |
| Gearing | Reset to base | action | — |
| Gear base | Base 1st … Base 6th | 40–900 (6th from 0), step 5 | rpm/mph |
| Fuel | Idle burn | 0.02–2.0 | gph |
| Fuel | WOT burn | 0.10–8.0 | gph |
| Fuel | Tank | 0.20–10.0 | gal |
| Fuel | Low fuel at | 0–50 (0 off), step 1 | mi |
| Fuel | Pumped | 0–10, step 0.01 | gal |
| Fuel | Filled up | action | — |
| IMU | Roll offset | −45 to +45, step 0.5 | deg |
| IMU | Pitch offset | −89 to +89, step 0.5 | deg |
| IMU | Calibrate level | action | — |
| Trip | Reset trip A | action | — |
| Phone | Forget phone | action | — |
| Phone | Pairing mode | action | — |
| Phone | Notifications | On / Off | — |
| Phone | Text moving | On / Off | — |
| Phone | Crash SOS | On / Off (on by default) | — |
| Heart rate | Watch HR | On / Off (off by default) | — |
| Heart rate | Max HR | 120–230 | bpm |
| Nav | Avoid dirt | On / Off (off by default; NAV's picker switches it too) | — |
| SD card | Eject card | action | — |
| SD card | USB drive | action: the card as a USB drive on a laptop, parked only (a toast says so when moving); Eject on the laptop gives it back and the dash restarts (2.6) | — |
| Wi-Fi | Wi-Fi on/off | action | — |
| Battery | Trim | −1.0 to +1.5, step 0.05 | V |
| Log | Rate | No log / 1 / 5 / 10 / 25 / 50 Hz | — |
| Log | Detail log | On / Off | — |
| Diag | FPS counter | On / Off (off by default) | — |
| Diag | Frame rate | 10 / 20 / 30 / 60 / 120 (default) Hz / Unlimited | — |
| Service | Interval | 0 (off, default)–200 | h |
| Service | Done at | 0–100000 | h |
| Service | Mark done | action (E twice) | — |
| ECU | Adapter | On / Off (off by default) | — |

### Commands
Everything a screen, the Wi-Fi page or a service can ask of the owning
tasks (`core/state/command.hpp`): LapSetLine, LapArm, LapClear, TripReset,
ConfigSet, LogStart, LogStop, StorageToHost, StorageEject, ImuCalibrate,
ImuSetMountOffset, MediaCtrl, BleForgetPhone, BlePairingMode, OtaInstallSd,
OtaBootDevOnce, OtaPromote, WifiToggle, NavDropWaypoint, NavClearWaypoint,
GearCalStart, GearCalNext, GearCalSkip, GearCalCancel, GearCalReset,
LeanPeaksReset, TrackForget, PerfReset, StuntReset, CrashCancel, CrashTest,
the Nav commands, ShiftLampTest, ServiceDone, OdoSet, EngHoursSet.

## 35. The ECU link (K-line adapter)

*Since 2.15. Host-tested; **nothing here has run against an adapter**, and
the adapter's board is not ordered (`kline-adapter/review.md`).*

The ECU's live data reaches the dash by radio. A separate board under the
seat reads the Keihin ECM's K-line and broadcasts each table it reads over
ESP-NOW; the dash's C6 hears it and passes it to the P4. Nothing is sent
back to the adapter. The adapter's own firmware is not in this repo yet.

- **Turning it on.** CONFIG → ECU → Adapter, off by default. On, the C6's
  Wi-Fi runs all the time as a station that joins nothing, on channel 6,
  so that it can listen; the update hotspot uses the same channel and comes
  up beside it. Off, the radio is BLE's alone, as before.
- **What it gives.** Throttle opening, the ECU's engine and intake
  temperatures, manifold pressure and the raw injector pulse: STAT →
  ENGINE's throttle tile and top line, the SPEED screen's engine
  temperature and manifold pressure bars (§6.1), and five blackbox columns (§23).
  The ECU's rpm is not used: the pickup's is first-hand, and the shift
  lamps never wait on a radio.
- **The frame** (`core/ecu`): magic `0x4B`, version, sequence number,
  flags (bit 0: the ECU is answering), the Keihin table number, a length,
  then the table's bytes as the ECU sent them. A frame with no table is a
  heartbeat. The dash decodes table `0x11`; other tables are accepted and
  ignored.
- **Which adapter.** The first one heard after power-on, for that power-on.
  Frames from any other are counted and dropped. There is no pairing and
  no encryption.
- **MAP is averaged** over the last 4 readings (0.2 s at 20 Hz), on the
  dial and in the `MapKpa` column: on one cylinder a single reading lands
  anywhere in the intake stroke. A gap over 500 ms starts the average again.
- **Stale and lost.** A reading older than 500 ms is no reading, and every
  ECU field goes back to `--` and 0 in the log. Frames are lost (the radio
  is shared with BLE); they are counted by sequence number and nothing
  needs every one.
- **The byte map is a guess.** It is community reverse-engineering from a
  CRF250L, a CBR600RR and a Winner 150, not a CRF250F capture. Throttle is
  scaled ×0.5 on the weaker of two readings of the sources. Check every
  field against the bike before believing a column.
- **Seeing it work.** The console summary's `ecu` line says whether the
  adapter is heard and the ECU answering, with frames lost and refused;
  the log prints the adapter's address when it is first heard.

Code: `core/ecu` (format, decode, link state; `test/test_ecu.cpp`),
`services/ecu_link` (`EspNowEngine`), `services/wifi_service.cpp` (the
listening station), `demo_p4/c6_cp/main/dash_espnow.c` (the C6's half).

---

## 36. Custom screens and modes

*Since 2.23. Host-tested and run in the simulator; **not run on the board**.
The plan and its reasons: `docs/custom-screens.md`.*

The rider can rearrange the riding modes and draw new screens from the
hotspot page, at `http://192.168.4.1/screens`.

- **Modes.** Up to 8 riding modes, each with up to 12 screens, in any order
  and under any name. Any built-in riding screen (CRUISE's, TRACK's,
  STAT's) or custom screen can go in any mode, and in more than one.
  **DIAG and CONFIG are always the last two modes** and cannot be changed:
  CONFIG has the Wi-Fi switch, and a layout must never lock the rider out
  of the page that fixes it. Mode 0 is home: long A and the three quick
  key-ons go there.
- **Custom screens.** Up to 16, each with a background, an optional title
  bar, shapes and up to 24 readouts (16 before 2.27). Shapes (drawn once per full repaint):
  line, frame, box, rounded frame, panel, circle, disc, arc, triangle, text
  (the 5×7 font at any scale), the dash's icons, and 1-bit images from a
  PNG (up to 64×64, 4 kB in all). Readouts (widgets, repainted when their
  value changes): value (caption, value, unit), big, text, bar, arc gauge,
  lamp, trace (the last 12 s), and since 2.25: **vbar** (upright, filling
  from the bottom), **LED segments** (a row, or a column when taller than
  wide, 3–32 segments; segments past warn/alarm light amber/red, so an rpm
  row reads like the shift lamps and a battery row runs red at its low
  end), **dial** (a needle over a 240° scale with ticks, warn and alarm
  stretches marked on the scale), **centre bar** (filled from zero either
  way: lean, pitch, a lap delta), **badge** (the value in a pill that turns
  amber/red; text in the ground colour) and **compass** (heading-up rose,
  the cardinal point and degrees in the middle; for `gnss.course_deg` or
  `att.heading_deg`), and since 2.27 **turn** (the route's next turn as
  NAV draws it: the arrow, the distance and the road after the turn; the
  arrow on the left when the box is wide, on top otherwise; `--` with no
  route; it reads the Frame's nav, so its field is only a label,
  `nav.cue_kind`). Each has an ink and a ground colour, a range,
  and warn/alarm limits (above, or below for a battery or a tyre) that turn
  it amber or red. Colours are the theme's, so CONFIG → Palette still
  applies, or any RGB565. A readout repaints only when what it shows
  changes: a bar per pixel, a dial per degree of its sweep, segments per
  segment, a compass per degree.
- **Every datapoint.** A readout can show any field of the Frame: 521 of
  them, every number, flag, enum and string, by name (`engine.rpm`,
  `tpms.front.psi`, `health.dev[Gnss].state`). The table is generated from
  the Frame's headers by `tools/frame_fields.py`; ctest `frame_fields`
  fails if a field was added and the table not regenerated. Units follow
  CONFIG → Units; a missing reading shows `--`. Field ids are permanent
  (`components/core/layout_fields.ids`). Two fields are computed when the
  Frame is assembled (`core::state::snapshot`), so they move every frame
  (2.27): `media.progress_pct` (how far through the song, 0–100, 0 with
  no duration: a bar from 0 to 100 shows it) and `nav.limit_delta_mph`
  (`motion.best_mph` minus the road's speed limit: + over, − under, 0
  with no limit; it ignores CONFIG's fused speedometer). The editor's
  presets add Song progress, Next turn and Speed vs limit. The **limit**
  style (2.31, preset "Speed limit (as SPEED)") draws SPEED's limit
  block: the road's limit over LIMIT, or, a whole mph or more over it,
  the box amber with `+N` over OVER; blank with no limit. It is in
  CONFIG's units.
- **Short E** on a custom screen runs one CONFIG action chosen in the
  editor (Reset trip A, Clear laps, Test lamps ...). One that loses
  something asks for E twice, with `E AGAIN: ...` along the bottom; any
  other button cancels.
- **The editor** (`components/services/web/screens.html`, embedded in the
  image) is laid out like Lopaka: tools on the left, the 480×320 glass in
  the middle with zoom, snap and grid, screens, layers and properties on the
  right, a Modes tab. Draw by dragging; move, resize with the corner handle,
  arrow keys nudge (Shift ×10), Delete, Ctrl+D duplicates, Ctrl+Z / Ctrl+Y.
  Text and icons preview pixel for pixel; the dash smooths its big digits,
  the editor does not. The readouts show the bike's own values, polled from
  `/api/values` twice a second. Since 2.25:
  - **Ready-made readouts** (the READY list under the tools): speed, rpm
    dial, shift LEDs, gear, throttle, lean, heading, battery, tyres, engine
    temperature, lap time and delta, heart rate, neutral, song. Each comes
    with its field, style, size and range, and lands in the first free
    spot on the screen.
  - **Ranges from the field.** A new readout, or a new field picked for
    one, takes a range and limits that suit it: rpm 0–10000, warn 8400 and
    alarm 8800 (CONFIG → Shift's defaults); battery 11–15 V, warn below 12.2
    and alarm below 11.8; lean ±60°; percentages 0–100; and so on. A heading
    field turns a value readout into a compass.
  - **Handles on every corner and edge**, bigger under a finger; a plain
    click only selects (it no longer nudges the item onto the grid or adds
    an undo step).
  - **Guides**: dragging snaps an item's edges or centre to other items'
    and to the glass's centre, shown as pink lines. Alt drags freely.
  - **Copy and paste** between screens (Ctrl+C / Ctrl+V, or the buttons),
    **⟷ / ↕ centre** buttons, undo and redo buttons for a phone, `[` `]`
    for the previous and next screen, Esc, and `?` for the shortcuts.
  - **Animate** sweeps every readout through its range, so needles, LED
    rows and warn/alarm colours can be seen moving without the bike.
  - **Fit** zoom (the default on a phone) scales the glass to the screen.
  - The red message that stops a save is a link: tap it to go to the
    readout, shape or mode at fault.
  - **Unsaved work is kept in the browser**: a closed tab or a phone that
    dropped off the hotspot is offered it back (Restore / Discard) on the
    next visit.
- **Live.** With Live on, each edit goes to the dash 300 ms after the last
  one and shows on the glass at once, on the screen being edited, unsaved.
  It ends on Save, on Live off, or after 30 s without an edit; the dash then
  goes back to the card's layout.
- **On the card.** Layouts are `ui/<name>.dui` files; `ui/active` names the
  one in use. The page lists, opens, saves (through a `.tmp`, renamed),
  downloads, uploads, deletes and activates them. **No card, no active file,
  or a file that does not check out: the stock layout**, which is compiled
  in. A refused file shows `LAYOUT REFUSED` and why along the bottom. A card
  pulled while running changes nothing until key-off. CONFIG → Display →
  Stock screens clears `ui/active` from the pod.
- **Checked twice.** Every deck from the page or the card goes through
  `core::layout::decode` (CRC, limits, names) and `validate`: no readout off
  the glass or under the title, no two readouts overlapping, and **no shape
  crossing a readout** unless it holds it whole (a panel behind a value) --
  a readout repaints its whole box, so anything under it would be wiped on
  the first change. The page runs the same checks as you draw and marks the
  offender in red.

Code: `core/layout` (deck, format, validation, the generated field table;
`test/test_layout.cpp`), `ui::CustomScreen` and `ui::ReadoutWidget`
(`components/ui/src/screen_custom.cpp`; `test/test_custom.cpp`),
`services/layout_store` (the card, the hand-over to `render`;
`test/test_layout_store.cpp`), `services/editor_info` (the editor's JSON),
`wifi_service.cpp` (`/screens`, `/api/fields`, `/api/values`, `/api/draft`,
`/api/ui`, `/ui/*`). On the laptop: the simulator reads `sim_card/ui/`
(`layout reload`, `layout draft <file>`, `layout end` on its stdin), and
`tools/screens/dev_server.py` serves the editor against it, checking each
file with `build-host/screens_json`.

---

## 37. Tell-tales (built, not wired)

*Since 2.35. Host-tested only. **No bike has the inputs, nothing calls this
code, and nothing shows it.** It is a future option, built so the logic is
ready when the street harness is.*

The bike's own switch states, read through the handlebar pod's spare
MCP23017 pins: left and right turn signals, high beam, front and rear brake,
horn, side stand. Each 12 V lamp wire would come in through an optocoupler
(PC817 class) that pulls a spare pin low against the chip's pull-up. 12 V
never reaches the pod board. The pins are GPA0..2 and GPB0..7 (pod pins 0..2
and 8..15); GPA3..7 are the buttons.

- **`Wiring`**: which signal is on which pin, active low or high. All
  unwired by default. `valid()` refuses a button pin, a pin past 15 or a
  shared one, and a refused wiring reads nothing.
- **`Reader`**: one update per pod read. Steady signals are debounced (two
  matching reads, as the buttons). A turn signal stays on through its
  flasher's dark phase (900 ms) and reports its flash rate; under 45 or over
  150 a minute is flagged (a stuck flasher, or a blown bulb's hyperflash).
  Both turn signals on is the hazards.
- **`SignalReminder`**: "signal left on". From switch-on it adds up distance
  and yaw. Past 45° it was a turn: remind 100 m after it. Under it, a lane
  change: remind after 800 m (both from Zero's patent US11970179). Remind
  anyway after 60 s moving above 5 mph. Hazards never remind; switching side
  starts again.
- **`port_config()`, `port_b_used()`, `levels()`**: what the pod driver and
  `input` will need: IODIRB/GPPUB/IPOLB for the wired pins, whether GPIOB
  must be read, and both ports as electrical levels (port A comes back
  inverted by its IPOL).

**To turn it on, not done:** a Wiring in CONFIG; `input` reading GPIOB in
the same burst as GPIOA when `port_b_used()`, and the pod driver's
`refresh_config()` setting port B; a slot for the State; `logic` feeding the
reminder; then whatever screens, lamps and blackbox columns are wanted.
`docs/feature-ideas.md` §3.1–3.2 has the hardware.

Code: `core/telltale` (`test/test_telltale.cpp`).

