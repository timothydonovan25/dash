# 15 — Data logging, video and analysis

Angle: what to add on the dash and in host tools so the RaceRender blackbox
lines up with GoPro video by itself, marks the good moments, and turns rides
into clips, history and comparisons.

**Research limits.** The shared web-search budget ran out after 9 searches.
Facts below come from pages I opened (WebFetch) or saw in search results,
plus this repo's `docs/competitors.md` and `docs/features.md`. Items marked
*unverified* were not confirmed on a page.

**What already exists (so these ideas build on it):** the blackbox CSV with
`Time` (ms exact) and `GpsUtc`; the `_evt` detail log with every jump, trick,
lap and command; the 200 Hz raw IMU in `_imu`; GPX export in the Wi-Fi page;
the SESSION paddock screen; the 30 s ride summary to Backpack on Ctrl `R`;
Backpack's log download over the hotspot; `core/qr` (version 3 QR, 42 bytes,
used for the Wi-Fi join code); the MARK waypoint (a place, not a moment).

**Key facts found.**
- RaceRender has **no automatic data-to-video sync**. Its Synchronization
  Tool and Data Sync Wizard need you to pick a matching event by hand; the
  docs suggest the track map, the G plot or "gear-change audio" for fine
  sync. (racerender.com/RR3/docs/InputFileSync.html)
- Telemetry Overlay can auto-sync, but its own manual says this "doesn't
  always work well". Its custom CSV wants a `utc (ms)` or ISO `date` column
  and `name (unit)` headers. (manuals.plus/GoPro/telemetry-overlay-manual)
- Race Technology's QuickSync and RaceChrono sync by the GPS track inside
  the GoPro file. RaceChrono also makes a sync point when it starts the
  camera itself over BLE. (race-technology.com/gb/industrial/video-licence,
  racechrono.com/article/3285)
- **HERO12 has no GPS.** GPS9 (10 Hz, ms time) is on HERO11 and HERO13;
  every HERO5+ records ACCL and GYRO at about 200 Hz.
  (github.com/gopro/gpmf-parser)
- Open GoPro's BLE API has Set Shutter, Set Date Time (7 bytes, seconds
  only), Set Local Date Time, Keep Alive (send 0x42 every 3 s), Sleep, and
  a Hilights section. (gopro.github.io/OpenGoPro/docs/ble/control)
- GoPro Labs firmware reads an animated QR to set its clock "very
  accurately" (HERO7–13, MAX). Tentacle says the camera has a read latency
  that its app offsets per model. (gopro.github.io/labs/control/precisiontime/,
  support.tentaclesync.com/hc/en-us/articles/6542891685393)
- Cross-correlating an accelerometer with video motion synchronised driving
  data to about 13.5 ms, but needed about 8–10 minutes of data.
  (arxiv.org/pdf/1510.06113)

---

## A. Camera control and sync markers (on the dash)

### 1. GoPro remote over BLE: record with the ride, log the sync point
**Name** — The dash starts the GoPro when the bike first moves (or at a
button press) and stops it after a set time parked. It logs the exact
`Time` of each shutter command. It sets the camera clock from GPS UTC at
connect. The rider never forgets to press record, and every clip has a known
start in the log.
- **Seen in:** I2M Chrome Pro 2 starts a GoPro in sync with its data
  (`docs/competitors.md` §7, §12; hhrperformance.com link there). RaceChrono
  makes a sync point when it starts the camera
  (https://racechrono.com/article/3285). Commands: Set Shutter, Set Local
  Date Time, Keep Alive (https://gopro.github.io/OpenGoPro/docs/ble/control).
- **Hardware:** current hardware — the C6's BLE as a central (the dash is
  already a central for the watch and TPMS). No I2C part.
- **Effort:** M. Pairing, the keep-alive, reconnect and a `ble_service`
  client. Add an `_evt` line `cam rec=1 t=…` and a blackbox column
  `CamSec` (seconds since the camera started recording, 0 when not
  recording), appended at the end.
- **Conflicts:** BLE link count on the C6 (phone + watch + GoPro + TPMS
  scan) — check how many links ESP-Hosted NimBLE allows. Bond storage is a
  flash write: store only when `core::flash::still` (existing rule).
  Camera start latency after the command is *unverified*; measure it once
  with the lamp flash (idea 6) and store it as an offset.
- **Value:** 5

### 2. Camera status on the dash and a "NOT RECORDING" alert
**Name** — A small widget shows a red dot while the GoPro records, its
battery % and card space left. An alert fires when the bike moves faster than
a set speed and the camera is linked but not recording, or the link drops.
The usual failure is finding out at home that the camera stopped.
- **Seen in:** Open GoPro BLE Query/Status pages (listed on
  https://gopro.github.io/OpenGoPro/docs/ble). The exact status IDs for
  encoding, battery and remaining space are *unverified* (on the ID Tables
  page, not opened).
- **Hardware:** current hardware (C6 BLE), after idea 1.
- **Effort:** S once idea 1 exists.
- **Conflicts:** one small widget; the alert joins `core/alert`. None
  otherwise.
- **Value:** 5

### 3. "Mark this moment" button
**Name** — One press writes a marker: an `_evt` line, a blackbox column
`Mark` (a running count, so RaceRender can show "mark 3"), and a GoPro
HiLight over BLE when a camera is linked. Use it after a good jump or a near
miss, so the clip is easy to find. This is not the MARK waypoint, which saves
a place.
- **Seen in:** GoPro HiLight tags (Hilights section of
  https://gopro.github.io/OpenGoPro/docs/ble; the exact BLE command is
  *unverified*). RaceRender's Data Sync Wizard aligns on a chosen event
  (https://racerender.com/RR3/docs/InputFileSync.html).
- **Hardware:** current hardware. Use an existing pod chord, or add one
  thumb button on a spare pod GPIO (MCP23017 GPA0–GPA2 or GPB0–GPB7 at
  0x20, already polled at 200 Hz; no extra I2C traffic, a button costs
  under 1 mA with the 100 kΩ internal pull-up).
- **Effort:** S (dash). The HiLight part needs idea 1.
- **Conflicts:** none. The pod read is already on the bus.
- **Value:** 5

### 4. Automatic HiLights on jumps, tricks, crashes and bests
**Name** — The dash sends a HiLight to the GoPro when `logic` logs a jump
over a set airtime, a stunt grade over a set level, a crash, or a new
performance best. GoPro Quik then lists those moments without any host tool.
- **Seen in:** the events already exist in `_evt` (features §23.2). HiLights:
  https://gopro.github.io/OpenGoPro/docs/ble (command *unverified*).
- **Hardware:** current hardware (C6 BLE), after idea 1.
- **Effort:** S.
- **Conflicts:** the HiLight goes out from `ble` on core 1; `logic` only
  posts an event. None.
- **Value:** 4

### 5. Sync QR on the screen at ride start
**Name** — For the first 10 s of a session (and on demand), the dash shows a
QR holding the session number and the dash's `Time` in ms, redrawn about 10
times a second. Point the GoPro at the dash for 2 s. A host tool finds the QR
in the video and knows the exact log file and offset. It works with any
camera, including a HERO12 with no GPS, and needs no camera firmware.
- **Seen in:** GoPro Labs animated time QR (camera reads a changing code,
  https://gopro.github.io/labs/control/precisiontime/); Tentacle Timebar shows
  a QR timecode to the GoPro
  (https://support.tentaclesync.com/hc/en-us/articles/6542891685393). Reading
  the QR on the host instead of in the camera is this repo's own twist.
- **Hardware:** current hardware — the panel and `core/qr` (version 3,
  42 bytes). A payload like `DSH1;s007;0001234567;20261220T150405Z` fits.
- **Effort:** S on the dash, S–M for the host side (ffmpeg frames +
  `zbar`/OpenCV, then pick the frame where the number changes for
  sub-frame timing).
- **Conflicts:** a 29×29 QR at 8 px per module is 232×232 px; one redraw is
  about 107 kB, roughly 4–5 ms on the 25 MHz bus. Only while parked or at
  ride start; it must be one widget and `invalidate()` the shadow after.
  Sunlight glare on the panel may stop the camera reading it (*unverified*).
- **Value:** 5

### 6. Lamp-flash sync code
**Name** — At ride start and at each Mark, `ctrl` flashes all 8 shift lamps
(and/or blinks the backlight) in a short fixed pattern, for example a 7-bit
Barker code at 50 ms per bit. The edges go to `_evt` with ms times. A host
tool measures lamp brightness in the video and matches the pattern. It gives
frame-level sync whenever the dash is in shot (a helmet or chest camera).
- **Seen in:** RaceRender's own advice to sync on a visible event such as
  brake lights (https://racerender.com/RR3/docs/InputFileSync.html). The
  coded-pattern idea is this report's suggestion.
- **Hardware:** current hardware — PCA9955B lamps and backlight. No output
  to the bike needed.
- **Effort:** S on the dash (a lamp pattern beside the existing Test), M for
  the host detector.
- **Conflicts:** `ctrl` stays the PCA9955B's only writer; the pattern is a
  `ctrl` mode, not a new writer. Must never run while the tach drives the
  lamps above the shift point. Lamp duty is capped on USB.
- **Value:** 3

### 7. GoPro clock set from GPS (Labs QR or BLE)
**Name** — The dash sets the camera's clock from GPS UTC, so video file times
and the log agree within about one second before any fine sync. Over BLE use
Set Local Date Time (seconds only). With Labs firmware, show the Labs
precision-time QR, which sets it more finely.
- **Seen in:** https://gopro.github.io/OpenGoPro/docs/ble/control (7-byte and
  10-byte date formats), https://gopro.github.io/labs/control/precisiontime/
  and https://gopro.github.io/labs/control/gpssync (GPS sync "within a frame
  or two" on HERO9–13). The Labs QR text format was not shown on the page
  (*unverified*).
- **Hardware:** current hardware. Note the dash GPS has no PPS and is stuck
  at 1 Hz, so its UTC is only as good as the NMEA arrival time (tens of ms,
  *unverified*).
- **Effort:** S.
- **Conflicts:** none.
- **Value:** 3 (most useful as the coarse step before ideas 5, 8 or 9)

---

## B. Host tools (`tools/`), no dash change needed

### 8. `tools/gosync`: automatic log-to-video alignment from the GoPro's own data
**Name** — A Python tool reads each GoPro MP4's GPMF track and finds the
offset to the dash log by cross-correlation: dash 200 Hz gyro magnitude
(`_imu`) against the GoPro GYRO (mount-independent, works on every HERO5+),
then refines with GPS9 speed against `FusedMPH` where the camera has GPS
(HERO11/13). It writes the offset for RaceRender's "Starting Position".
- **Seen in:** Race Technology QuickSync (GPS from the GoPro,
  https://race-technology.com/gb/industrial/video-licence); RaceChrono links
  videos by embedded GPS (https://racechrono.com/article/3285); FourCCs and
  rates in https://github.com/gopro/gpmf-parser; parsers such as
  https://pypi.org/project/py-gpmf-parser/ and
  https://pypi.org/project/gopro-overlay/0.109.0 (GoPro data to CSV/GPX);
  method and 13.5 ms result in https://arxiv.org/pdf/1510.06113.
- **Hardware:** none (host). Uses the existing detail log.
- **Effort:** M.
- **Conflicts:** none on the dash. Needs a few minutes of riding per clip for
  a confident match; short clips should fall back to the QR or lamp marker.
  Check that the GoPro's GYRO axes are handled per model (they differ).
- **Value:** 5

### 9. Engine-sound sync from the GoPro audio
**Name** — The tool tracks the engine's firing frequency in the video's
audio (a single-cylinder four-stroke fires once per two turns: rpm / 120 Hz,
so 3,000–12,000 rpm is 25–100 Hz plus harmonics) and matches it to the `RPM`
column. Revs and shifts make a strong, unique pattern. It works with any
camera and no GPS.
- **Seen in:** RaceRender suggests "gear-change audio" for fine sync
  (https://racerender.com/RR3/docs/InputFileSync.html); audio-energy
  correlation in https://arxiv.org/pdf/1510.06113.
- **Hardware:** none (host). The inductive tach already logs RPM.
- **Effort:** M.
- **Conflicts:** none. Wind noise at speed may hide the engine (*unverified*;
  a GoPro on the bike body hears it better than one on the helmet).
- **Value:** 4

### 10. Per-clip logs, auto-clips and chapter markers
**Name** — After sync, the tool (a) writes one RaceRender CSV per GoPro clip,
trimmed so row 0 is frame 0 (no sync step in RaceRender at all), joining
GoPro chapters; (b) cuts short clips around each jump, trick, crash, Mark and
best with ffmpeg; (c) writes YouTube chapter text and a DaVinci Resolve /
Premiere marker list from `_evt`.
- **Seen in:** gopro-overlay cuts sections of GoPro files with their metadata
  and joins chapters (https://pypi.org/project/gopro-overlay/0.109.0);
  RaceChrono links GoPro chapters automatically
  (https://racechrono.com/article/3285); Telemetry Overlay trims gauges to
  in/out points (https://manuals.plus/GoPro/telemetry-overlay-manual).
- **Hardware:** none (host).
- **Effort:** M (after idea 8, 5 or 9).
- **Conflicts:** none. `-c copy` cuts land on keyframes (about 0.5–1 s);
  frame-exact clips need a re-encode.
- **Value:** 5

### 11. More export formats: Telemetry Overlay CSV, FIT, KML, VBO
**Name** — Add exports to the Wi-Fi page (JavaScript, like the GPX export)
and to `tools/ridelog`: a Telemetry Overlay custom CSV (`utc (ms)` from
`GpsUtc`, SI units, extra channels prefixed `_`), FIT for Garmin Connect and
Strava, KML coloured by speed or air time for Google Earth, and a Racelogic
VBO. Telemetry Overlay, RaceRender and many analysis tools read these.
- **Seen in:** Telemetry Overlay's import list and CSV rules (FIT, GPX, KML,
  VBO, AiM CSV, RaceChrono CSV, custom CSV;
  https://manuals.plus/GoPro/telemetry-overlay-manual); RaceRender reads CSV,
  GPX, TCX, FIT, NMEA (https://racerender.com/RR3/docs/HowTo-DataInput.html).
  MoTeC `.ld`: the open `ldparser` only reads it, by reverse engineering
  (https://github.com/gotzl/ldparser), so an `.ld` writer would be guesswork
  — skip it. AiM `.xrk` is closed; AiM's CSV columns (`Time (sec)`,
  `GPS_Latitude (°)` …) are an option.
- **Hardware:** none (page JavaScript or host).
- **Effort:** S per format (FIT is M: binary with CRC; *unverified* whether the
  page can carry a FIT encoder without growing too much).
- **Conflicts:** none; the page stays self-contained.
- **Value:** 3

### 12. Heatmaps of jumps, hard braking and wheelies
**Name** — A host tool reads every ride's `_evt` and blackbox and draws a map
of where you jump (dot size = airtime), brake hardest (X below −0.5 g),
wheelie and spin the rear. Over a season it shows the favourite spots and
how each one is improving. A small "spots" file on the card could also feed
an optional layer on the dash's own map.
- **Seen in:** Yamaha Y-TRAC overlays logged data on the track map
  (`docs/competitors.md` §53); LITPro records airtime, launch and landing
  speed per jump (`docs/competitors.md` §21). No heatmap product page was
  opened (*unverified* as a competitor feature).
- **Hardware:** none for the host part. The dash layer uses the existing map
  renderer and SD.
- **Effort:** M host, M dash layer.
- **Conflicts:** the dash layer must be widgets/partial redraws; the spots
  file is read at boot, never written while moving (SD only, which is fine).
- **Value:** 3

### 13. Compare two rides on the same trail
**Name** — The tool projects two rides onto the same path by distance and
plots speed, rpm, gear and time gained or lost against distance. It can also
write a RaceRender pair of CSVs aligned by distance for a side-by-side video.
It answers "was I faster through the creek section than last week?" without
a lap.
- **Seen in:** RaceRender takes several data inputs and has a side-by-side
  sync tool (https://racerender.com/RR3/docs/HowTo-MultipleDataInputs.html);
  LITPro times segments (`docs/competitors.md` §21).
- **Hardware:** none (host).
- **Effort:** M.
- **Conflicts:** none. With the GPS stuck at 1 Hz, use `FusedMPH`
  integrated distance between fixes for the distance axis.
- **Value:** 4

---

## C. On the dash: history, summaries, transfer

### 14. Point-to-point segments with live time gain (extension of the lap timer)
**Name** — Save a start gate and a finish gate anywhere on a trail (a hill
climb, a section of single-track). The dash times each pass, keeps the best,
and shows a live time gain against the best by distance. Trail riding has no
laps, so segments are what this rider can actually race.
- **Seen in:** LITPro segment times and personal records
  (`docs/competitors.md` §21).
- **Hardware:** current hardware (GPS, fused speed, the lap timer's gate
  code).
- **Effort:** M. Shares the lap timer's line crossing; the live time gain is
  the same work as the lap delta that is still a placeholder.
- **Conflicts:** saving a segment is a settings write — store when stopped
  only. Gate crossing at 1 Hz GPS needs the fused-speed interpolation the lap
  timer already uses.
- **Value:** 4

### 15. Ride history and all-time bests
**Name** — At each session end, write one summary line (date, distance, ride
time, top speed, jumps, longest airtime, best stunt, peak lean, max rpm,
engine hours) to `logs/index.csv` on the card. A RIDES screen lists recent
rides and season totals (total airtime, total wheelie distance) and all-time
bests with their dates. The Wi-Fi page and Backpack can list rides from the
index without opening every log.
- **Seen in:** LITPro: total and longest airtime per session and personal
  records (`docs/competitors.md` §21). The dash already sends a per-ride
  summary to Backpack (features "Ride summary and logs to the phone").
- **Hardware:** current hardware (SD).
- **Effort:** M.
- **Conflicts:** SD only (core 1), not NVS, so no flash-write rule clash.
  The write happens at the power-fail save or when parked.
- **Value:** 4

### 16. Last-ride card (extension of SESSION)
**Name** — When the engine stops for more than 30 s with the key on, or at
the next boot, a one-page card shows the last ride: distance, time, top
speed, jumps, best trick, new bests in highlight. Press any key to leave.
- **Seen in:** the existing SESSION screen and Backpack summary (features
  §7, phone section). No outside source opened.
- **Hardware:** current hardware. A card after key-off is not possible
  unless the power-fail hold lasts long enough (*unverified*); so show it at
  engine stop or next boot.
- **Effort:** S (reads idea 15's line, or the session state).
- **Conflicts:** none.
- **Value:** 3

### 17. Home Wi-Fi upload (opt-in station mode)
**Name** — When the bike is parked within 100 m of the saved home point (or
on "Sync now"), the dash joins the home Wi-Fi and pushes new logs to a home
server (HTTP PUT or WebDAV), then drops back. Logs land on the desktop for
`tools/gosync` without pulling the card.
- **Seen in:** Yamaha Y-TRAC pulls ride data over Wi-Fi
  (`docs/competitors.md` §53). The dash already runs Wi-Fi as a station for
  the K-line adapter (radio-and-updates §11.7.1).
- **Hardware:** current hardware (C6 Wi-Fi via ESP-Hosted, SD).
- **Effort:** M.
- **Conflicts:** **breaks a stated design rule**: radio-and-updates §11.7.1
  says the dash is "a hotspot, never a station", "stores no network
  passwords" and "never connects out". It would need a decision and a
  stored home password (write it only when stopped). Parked only. Battery
  drain with the key on during upload. Backpack's existing hotspot download
  covers part of this need already.
- **Value:** 3

### 18. Smaller detail logs
**Name** — Write `_imu`, `_tach` and `_det` as binary records with delta
coding (and optional LZ compression) instead of CSV, with `tools/ridelog`
converting back. The detail log is about 130 MB an hour; a 3–5× cut makes
hotspot downloads and phone transfer practical and saves card wear.
- **Seen in:** no source opened (search budget ran out). The ratio is an
  estimate (*unverified*). heatshrink (an embedded LZSS library) and miniz
  are the usual choices (*unverified* on P4).
- **Hardware:** current hardware (core 1 CPU, SD).
- **Effort:** M.
- **Conflicts:** compression must stay on `logger` (core 1), never in the
  producers. The blackbox stays plain CSV for RaceRender.
- **Value:** 3

---

## Suggested order

1. Idea 3 (Mark) and idea 5 (sync QR): small, dash only, and they make
   every later host tool easier.
2. Idea 8 (`gosync`) and idea 10 (per-clip logs and auto-clips): the big
   time saver at the desk.
3. Ideas 1, 2, 4 (GoPro over BLE): the best rider feature, but needs the
   BLE link budget checked first.
4. Ideas 15, 14, 13: history and trail comparison.

## Sources opened or seen
- https://racerender.com/RR3/docs/InputFileSync.html
- https://racerender.com/RR3/docs/HowTo-DataInput.html
- https://racerender.com/RR3/docs/HowTo-MultipleDataInputs.html
- https://manuals.plus/GoPro/telemetry-overlay-manual
- https://race-technology.com/gb/industrial/video-licence
- https://racechrono.com/article/3285
- https://gopro.github.io/OpenGoPro/docs/ble/control
- https://gopro.github.io/OpenGoPro/docs/ble
- https://gopro.github.io/labs/control/precisiontime/
- https://gopro.github.io/labs/control/gpssync
- https://support.tentaclesync.com/hc/en-us/articles/6542891685393
- https://github.com/gopro/gpmf-parser
- https://pypi.org/project/gopro-overlay/0.109.0
- https://pypi.org/project/py-gpmf-parser/ (search result only)
- https://arxiv.org/pdf/1510.06113
- https://www.hackster.io/news/have-you-got-the-time-e39c0e8c2f5f (SyncWISE)
- https://github.com/gotzl/ldparser
- This repo: `docs/competitors.md` §7, §12, §21, §50, §53; `docs/features.md` §7, §23
