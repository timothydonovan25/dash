# 01 — Race dash-loggers and GPS lap timers: features this dash lacks

Angle: AiM (Solo 2 / DL, MX series, Race Studio 3), MoTeC (C1212), Starlane, I2M, PZRacing,
Alfano 7, RaceBox, Racelogic, Apex Pro, Garmin Catalyst, LITPro.

**Read this first.**

- The web-search budget ran out partway through (a shared limit across agents). Later sources are
  pages fetched from earlier results. 2D Datarecording, Harry's LapTimer and TrackAddict were not
  reached. Part prices and currents marked "unverified" are from memory, not a page opened here.
- The lap timer that exists today (repo `docs/features.md` §7): GPS finish line, 3 automatic
  sectors, ideal lap = sum of best sectors, a **placeholder** lap delta, peaks per lap, 16 saved
  tracks with auto-recall, RACE/LAP/LAPS/MAP/SESSION screens. Ideas below that build on it are
  marked **(extension)**.
- The GPS is stuck at 1 Hz. Every lap idea below works better with idea 1. Where an idea can work at
  1 Hz, it says how (wheel distance and the 200 Hz IMU between fixes).

---

## 1. A 10–25 Hz GNSS receiver on the external I2C bus (or over BLE)

**Name** — A second GPS on CN1 that reads at 10–25 Hz. It fixes the stuck-at-1 Hz PA1616D without
rework. Every race timer in this survey runs at 10–50 Hz; at 1 Hz the bike moves 15–30 m between
fixes.

**Seen in:** AiM Solo 2, 25 Hz, four constellations
(https://www.aimshop.com/products/aim-solo-2-gps-motocross-track-day-lap-timer); Alfano 7, 25 Hz,
"the Alfano 6 used 10 Hz" (https://www.manualslib.com/manual/3423864/Alfano-7.html); PZRacing Start
Plus, 50 Hz (https://moto-parts.ch/en/chronometer-gps/14056-pzracing-start-plus-50hz-gps-multifunction-dashboard.html);
RaceBox Micro, up to 25 Hz, Bluetooth 5.2, 3.5–16 V, about 25 mA, $129
(https://racebox.pro/products/racebox-micro/tech-specs).

**Hardware:** two routes.

- **I2C:** a u-blox M10 module (SAM-M10Q or MAX-M10S) on a breakout. SparkFun sells both (about
  $45–60, unverified). u-blox DDC (I2C) address is **0x42**. Tracking current is about 10–25 mA at
  3.3 V (unverified; check the module sheet), inside the 30–40 mA left on the F2 polyfuse.
  **100 kHz polled works:** read the "bytes available" registers (0xFD/0xFE), then read the stream.
  No interrupt is needed. Turn off NMEA and output only UBX-NAV-PVT (100 bytes). At 10 Hz that is
  about 1 kB/s, roughly 12% of a 100 kHz bus. At 25 Hz it is about 30%. Read in chunks of 16–24
  bytes (1.5–2.2 ms each) between the 200 Hz pod reads, so a pod read is never delayed. The module
  fits in the pod housing, which also gives the antenna a clear sky view.
- **BLE:** a RaceBox Micro under the seat on 12 V. The C6 connects as a central. No wiring to CN1
  and no polyfuse load. The protocol is RaceBox's own; the repo's `competitors.md` notes NMEA over
  BLE too (the tech-spec page opened here does not confirm that).

**Effort:** M. The UBX parser and `IGnss` swap are small. The bus sharing with the pod is the work.

**Conflicts:** I2C budget: the bus owner (today the pod poll) must interleave reads. No PPS on
either route; reuse `core/fixtime` with UBX iTOW. Pins: none needed.

**Value:** 5.

---

## 2. Predictive lap time with a choice of reference (extension of the §7.3 placeholder)

**Name** — A live "this lap will be 1:42.3" figure and a gain/loss figure, against a reference the
rider picks: session best, day best, previous lap, saved track lap, or a target time. It turns the
placeholder delta into the main track-day number.

**Seen in:** AiM Predictive Reference Lap, reference = session best, day best, previous lap or a
saved lap (https://www.aim-sportline.com/docs/racestudio3/manual/html/racer-utilities.html); Solo 2
(https://www.aimshop.com/products/aim-solo-2-gps-motocross-track-day-lap-timer); PZRacing Start Plus
"2 predicted time visualizations" (moto-parts.ch link above); Alfano 7 target-time countdown
(manualslib link above).

**Hardware:** current hardware. Use **distance along the lap** as the track coordinate, from the
fused wheel distance at 500 Hz, reset at each finish-line crossing. Match distance against the
reference lap's time-at-distance table. This works between 1 Hz fixes; GPS only corrects drift.

**Effort:** M (the matcher, plus tuning on a real track day).

**Conflicts:** none. Runs in `logic`; the reference trace already lives in PSRAM via
`TrackMailbox`.

**Value:** 4.

---

## 3. Shift lamps as a delta bar on track

**Name** — Below the shift rpm, the 8 lamps show gain or loss against the reference: one lamp per
0.1 s, growing from the centre. Above the shift rpm they go back to shift lights. The rider sees
the delta without reading the screen.

**Seen in:** AiM: LEDs green when faster than the reference, red when slower, threshold per LED
(https://aim-sportline.com/us/products/mx-tft-series/shift-lights-and-alarms.htm); Alfano 7: "each
LED step is one tenth of a second", and a "Best lap + RPM" mode (manualslib link above); PZRacing:
central LED bar shows rpm or chrono difference (moto-parts.ch link above).

**Hardware:** current hardware (8 single-colour lamps on the PCA9955B). No colour, so encode by side:
lamps 1–4 lit outward = behind, 5–8 lit outward = ahead, or one blink rate for "behind".

**Effort:** S.

**Conflicts:** `ctrl` stays the only lamp writer. It reads a delta value from a slot `logic` owns.
The shift pattern must win above its threshold; the tach-to-lamp path (under 3 ms) does not change.

**Value:** 4.

---

## 4. Best rolling lap

**Name** — The fastest one-lap-length stretch of the session from any start point, not only from
the line. It shows real pace when a slow first sector hides it.

**Seen in:** Alfano 7 on-device analysis lists "rolling lap" beside best lap and theoretical best
(https://www.manualslib.com/manual/3423864/Alfano-7.html).

**Hardware:** current hardware. A sliding window over the session's (distance, time) trace, run on
core 1 when parked, or incrementally in `logic`.

**Effort:** S.

**Conflicts:** none.

**Value:** 2.

---

## 5. More sectors, auto-placed at corners (extension of §7.2)

**Name** — Place split lines at each corner the first clean lap reveals (heading change from the
yaw rate), up to 9, instead of fixed thirds. The ideal lap becomes a sharper target, and the rider
learns which corner costs time.

**Seen in:** Alfano 7 up to 9 sector lines (manualslib link above); I2M Chrome Pro 2 four sectors
and ideal lap (https://hhrperformance.com/products/i2m-chrome-pro-2-dash-5-tft-data-logger); LITPro
"GPS lap maps & segments" (https://apps.apple.com/us/app/litpro-mx-gps-lap-timer/id940870782).

**Hardware:** current hardware (IMU yaw rate + fused distance).

**Effort:** S–M.

**Conflicts:** `.trk` file format grows (more split records); keep old files readable.

**Value:** 3.

---

## 6. Achievable "optimal lap" (average of fast laps), beside the ideal lap

**Name** — Per segment, average the rider's fastest few runs, not the single best. The sum is a
target the rider can reach. The existing ideal lap (sum of best sectors) is often out of reach.

**Seen in:** Garmin Catalyst. A Rennlist poster says the comparison is "the average of fast laps
instead of THE fastest lap" and "a better coaching metric"
(https://rennlist.com/forums/racing-and-drivers-education-forum/1211482-garmin-automated-coaching-58.html);
evo says Catalyst avoids the "theoretical optimum" built from best sectors
(https://www.evo.co.uk/technology/203054/faster-lap-times-promised-by-garmin-catalyst-real-time-coaching-tool).
Garmin's exact method is not published; this is an approximation.

**Hardware:** current hardware.

**Effort:** S (after idea 5).

**Conflicts:** none.

**Value:** 3.

---

## 7. Consistency statistics

**Name** — On SESSION: spread of lap times (standard deviation), laps within 1 s of best, and the
sector with the largest variation. A trail or motocross rider gains more from steady laps than from
one fast lap.

**Seen in:** Garmin Catalyst "first measures how consistent your laps are, then coaches you toward
consistency" (https://www.hagerty.com/media/motorsports/review-garmin-catalyst/); LITPro
"Consistency Challenge" (App Store link above).

**Hardware:** current hardware. Pure `core/session` maths with a host test.

**Effort:** S.

**Conflicts:** none.

**Value:** 3.

---

## 8. Corner-by-corner report ("opportunities")

**Name** — For each auto-detected corner: entry speed, minimum speed, exit speed, brake point (where
longitudinal g first passes −0.3 g) and time gained or lost against the best lap. Parked, SESSION
lists the 3 corners with the most time to gain.

**Seen in:** Garmin Catalyst lists "opportunities" when parked
(https://www.hagerty.com/media/motorsports/review-garmin-catalyst/); MoTeC C1212 shows "minimum
corner speeds and maximum straight speeds" (https://www.motec.com.au/c1212/); LITPro corner entry
and exit speed (App Store link above); a Catalyst user finds "braking point and minimum speed the
most actionable" (Rennlist link above).

**Hardware:** current hardware: fused speed, IMU longitudinal g and yaw at 200 Hz. Brake point is
placed by fused distance, so it holds up at 1 Hz GPS; idea 1 sharpens it.

**Effort:** M–L.

**Conflicts:** panel bus: a parked report screen, no moving widgets. No audio, so no spoken cues.

**Value:** 4.

---

## 9. Point-to-point timed segments (trail and hill-climb mode)

**Name** — Time a favourite trail section with a start line and a different finish line. Next time,
the dash recognises the start, shows ahead/behind against the rider's record, and saves a new
record. This suits a trail bike better than a closed circuit.

**Seen in:** Alfano 7 "Track Open mode: start and end points don't need to match"
(https://www.manualslib.com/manual/3423864/Alfano-7.html); RaceBox app hill-climb sessions
(https://apps.apple.com/us/app/racebox/id1521988789?mt=8); Garmin watch "racing a segment"
(https://www8.garmin.com/manuals/webhelp/GUID-AC520B63-3C82-4266-90F6-6E9F22D5F76E/EN-US/GUID-97E9B519-2749-4910-A2BE-783B4DDB0E34.html).

**Hardware:** current hardware. Reuse the line geometry from `core/lap` twice; store segments
beside tracks on the SD card. Delta uses idea 2's matcher.

**Effort:** M.

**Conflicts:** none. The segment library lives on SD, not NVS.

**Value:** 5.

---

## 10. Per-channel alarm engine

**Name** — Rider-set alarms on any Frame value: high or low limit, a hold time, "all or any" of
several conditions, a message, and a lamp blink pattern. Examples: ECU engine temperature high on an
air-cooled engine, intake air too hot, rpm high while cold, battery low while riding.

**Seen in:** AiM alarm LEDs: conditions, "all or any", own text message, colour and blink frequency
(https://aim-sportline.com/us/products/mx-tft-series/shift-lights-and-alarms.htm); Alfano 7: two
alarm LEDs, high or low limit each, up to four alarms (manualslib link above); PZRacing: 2 alarm
LEDs, fixed or flashing, temperature, chrono or rpm type (moto-parts.ch link above); MoTeC C1212: 48
user-defined message lines (https://www.motec.com.au/c1212/); I2M: 11 configurable RGB alarms
(hhrperformance link above).

**Hardware:** current hardware. No buzzer, so the outputs are the alert box, a toast and a lamp
pattern. Engine channels need the K-line adapter's firmware.

**Effort:** M (an alarm table in CONFIG and the web settings editor, evaluated in `logic`).

**Conflicts:** settings saved to NVS only when parked (existing rule). Lamp patterns go through
`ctrl`, below the shift pattern.

**Value:** 4.

---

## 11. Cold-engine warm-up gate

**Name** — At start-up, show "WARM UP" with the ECU engine temperature until it passes a set value.
While cold, the shift lamps light at a lower rpm ("soft redline"). An air-cooled single wears fast
if revved cold.

**Seen in:** Alfano 7 temperature alarms with a **low** limit (manualslib link above); PZRacing
temperature warning (moto-parts.ch link above). A lower redline while cold is common on factory road
bikes; no page for it was opened here (unverified).

**Hardware:** current hardware plus the K-line adapter (ECU engine temperature over ESP-NOW). Without
the adapter, a fallback is a timer from engine start.

**Effort:** S (after the adapter firmware).

**Conflicts:** the lowered shift threshold is a value `ctrl` reads; the 3 ms path is unchanged.

**Value:** 4.

---

## 12. Tyre-warm reminder (estimated, or with an IR sensor)

**Name** — "COLD TYRES" for the first minutes of a ride, cleared by time, distance and cornering
work (lean and lateral g), with a lower threshold when the intake air is cold. An optional IR sensor
reads the front tyre's surface temperature instead.

**Seen in:** I2M TPMS reads rim temperature "which helps check heating with tire warmers"
(https://hhrperformance.com/products/i2m-chrome-pro-2-dash-5-tft-data-logger); Alfano 7 external
sensors show tyre surface temperature (https://www.manualslib.com/manual/3423864/Alfano-7.html).

**Hardware:** estimate mode: current hardware (IMU, fused speed, ECU intake air temperature). Sensor
mode: Melexis MLX90614 IR thermometer, Adafruit #1747 or SparkFun breakout, about $15–20
(unverified). SMBus address **0x5A**, about 1.5–2 mA. Its SMBus is 10–100 kHz, so the 100 kHz bus
suits it; poll it at 2–5 Hz. Mount it on the fork leg aimed at the front tyre, spliced into the pod
cable. The rear tyre is too far for this bus without a P82B715 or PCA9615 extender.

**Effort:** S (estimate), M (sensor plus mount).

**Conflicts:** small I2C load. A sensor near the front wheel needs a sealed mount and strain
relief.

**Value:** 2 (trail tyres at trail speeds rarely need it; more useful on the kart track or road).

---

## 13. Session management: auto sessions, out-laps, in-laps and pit lane

**Name** — Start a new session after a stop of N minutes or at key-off. Mark the first lap
(out-lap) and a lap that enters a pit line (in-lap), and leave both out of best and ideal. Keep a
session list per track with date, laps, best and ideal.

**Seen in:** AiM "User Pit Lane" detects pit entry, exit and laps through the pit lane, by GPS
(beta) (https://www.aim-sportline.com/docs/racestudio3/manual/html/racer-utilities.html); Starlane
DaVinci R "16 circuits and 99 sessions"
(https://www.motoblouz.com/en/sale-digital-meter-starlane-davinci-r-12790.html); RaceBox app sorts
sessions by date, type and best, with notes (App Store link above); Alfano 7 driver swap splits a
session (manualslib link above).

**Hardware:** current hardware.

**Effort:** S–M.

**Conflicts:** session files go to SD, not NVS.

**Value:** 3.

---

## 14. Moto and target-time countdowns

**Name** — A race-length timer ("15 min + 2 laps") with laps to go, and a per-lap target-time
countdown that restarts at each lap. Useful for motocross practice motos and backyard kart races.

**Seen in:** Alfano 7 "Target time: a countdown restarts with each new lap"
(https://www.manualslib.com/manual/3423864/Alfano-7.html). A "laps remaining" figure on MoTeC was
searched for but not confirmed on the page opened (https://www.motec.com.au/c1212/).

**Hardware:** current hardware.

**Effort:** S.

**Conflicts:** none.

**Value:** 3.

---

## 15. Start-light and launch reaction trainer

**Name** — Parked in gear, the 8 shift lamps act as a start light: all on, then off after a random
1–3 s delay. The IMU marks the launch (longitudinal g above 0.3 g). The dash shows reaction time and
60 ft time. Gate-drop practice for motocross starts.

**Seen in:** LITPro "LIVE GATE DROP: live gate-drop reaction and launch measurement"
(https://apps.apple.com/us/app/litpro-mx-gps-lap-timer/id940870782).

**Hardware:** current hardware (lamps, IMU, the existing 60 ft timer).

**Effort:** S.

**Conflicts:** lamps are driven through `ctrl` in a parked-only mode. Lamp duty is capped on USB.

**Value:** 3.

---

## 16. Trackside timing gate over ESP-NOW (backyard track)

**Name** — A small ESP32 board at the finish line with a break-beam or time-of-flight sensor. It
broadcasts "crossed" over ESP-NOW; the dash's C6 hears it and the lap timer uses it instead of GPS.
That gives millisecond-class laps at the backyard kart track without any GPS rate.

**Seen in:** Freelap MX Timer, a transmitter-based lap timer, 2/100 s (repo `docs/competitors.md`
§18, https://www.freelapusa.com/?p=2836, not reopened here); Alfano 7 "Magnetic mode" and GPS with
magnetic/IR priority (https://www.manualslib.com/manual/3423864/Alfano-7.html).

**Hardware:** a separate board: ESP32-C3 or C6 dev board (about $5, unverified) plus a VL53L1X
time-of-flight sensor (Pololu or Adafruit, about $12–15, unverified) or a 12 V retro-reflective
photo-eye, on a battery. Dash side: current hardware (the C6 already receives ESP-NOW from the K-line
adapter). Time the packet's arrival; ESP-NOW plus SDIO latency is a few milliseconds (unverified,
measure it).

**Effort:** M (gate firmware + a "gate" lap source in `core/lap`).

**Conflicts:** none on the dash. Any rider crossing triggers the gate; one rider at a time, or
pair the gate to one dash.

**Value:** 4 (backyard kart track).

---

## 17. GoPro start/stop in step with the blackbox

**Name** — When a session or ride starts, the dash tells the GoPro to record and logs the command
time. RaceRender alignment then needs no hand-matching.

**Seen in:** I2M Chrome Pro 2 controlling a GoPro Hero 4–7 over Wi-Fi (repo `docs/competitors.md`
§7). The retailer page opened here did **not** confirm it
(https://hhrperformance.com/products/i2m-chrome-pro-2-dash-5-tft-data-logger). Garmin Catalyst syncs
its own camera with lap data (https://www.hagerty.com/media/motorsports/review-garmin-catalyst/).

**Hardware:** current hardware: the C6 as a BLE central to the GoPro (GoPro publishes its BLE
control spec as Open GoPro; not opened here, unverified).

**Effort:** M.

**Conflicts:** BLE central role beside the phone link and TPMS scanning; `start_ble` order.

**Value:** 4.

---

## 18. Multiple named service counters (extension of the single service reminder)

**Name** — Several counters, each with its own interval in engine hours or miles: oil, air filter,
valve check, chain, spark plug. A dirt bike has more than one service interval.

**Seen in:** Alfano 7 "four time counters and one distance counter, each can be activated,
deactivated, initialized, or renamed" (https://www.manualslib.com/manual/3423864/Alfano-7.html);
PZRacing Start Plus "2 engine meters and 2 odometers" (moto-parts.ch link above).

**Hardware:** current hardware.

**Effort:** S.

**Conflicts:** counters persist at key-off like engine hours (no NVS write while moving). New
CONFIG keys are permanent IDs.

**Value:** 4.

---

## 19. Math channels for screens and the blackbox

**Name** — A few rider-defined channels: scale and offset, sum or difference of two channels, and
a "bias" (A as a percentage of A+B). Examples: front/rear wheel speed ratio, MAP minus ambient,
throttle × rpm as a load figure. Bind them to custom screens and log them as blackbox columns.

**Seen in:** Race Studio 3 math channel types: Bias, Bias with Threshold, Calculated Gear,
Pre-Calculated Gear, Linear Corrector, Simple Operation
(https://support.aimshop.com/faq/software/rs3/pdf/Math.pdf).

**Hardware:** current hardware.

**Effort:** M.

**Conflicts:** blackbox columns must keep fixed names and positions; use fixed names (`Math1` to
`Math4`) appended at the end. Each Frame field change needs `tools/frame_fields.py`.

**Value:** 2.

---

## 20. Per-lap engine summary and peak-hold (extension of §7.4 peaks)

**Name** — Add each lap's maximum engine temperature, intake temperature and battery minimum to
LAPS. Hold a widget at its new peak for a few seconds so the rider can read it.

**Seen in:** Alfano 7 "lap synthesis" of maximum and minimum temperatures, and "freeze time: a
widget is held for a set time when a max/min value is reached"
(https://www.manualslib.com/manual/3423864/Alfano-7.html); Starlane DaVinci R maximum rpm per lap
(motoblouz link above).

**Hardware:** current hardware plus the K-line adapter.

**Effort:** S.

**Conflicts:** none.

**Value:** 2.

---

## Searched or seen, not proposed

- **Large preloaded track database** (AiM over 4,000 tracks, Alfano over 2,550, RaceBox over 1,500):
  low value for a rider with a few local tracks. The 16-slot library with auto-recall covers it. A
  `.trk` import/export on the Wi-Fi page is the cheap version.
- **Apex Pro "Apex Score"** lights (grip used versus available, learned in 1–3 laps,
  https://motoiq.com/apex-pro-trust-the-lights/): a vehicle-dynamics model for cars on tarmac; it
  does not transfer to a dirt bike on loose ground.
- **Spoken coaching** (Garmin Catalyst): no speaker. The phone could speak over BLE, but a rider
  wearing a helmet without a headset would not hear it.
- **Crew view / pitboard on a friend's phone** (Apex Pro Crew View; LITPro coach pitboard): possible
  through the phone app; low value for a solo rider.

---

## Best five

1. **10–25 Hz GNSS on CN1** (u-blox M10 at 0x42, or a RaceBox Micro over BLE): fixes the 1 Hz GPS for every lap feature.
2. **Point-to-point trail segments** with ahead/behind against a record: the lap timer's best use on a trail bike.
3. **Predictive lap + shift lamps as a delta bar**: finishes the placeholder delta; uses wheel distance so it works at 1 Hz.
4. **Per-channel alarm engine + cold-engine warm-up gate**: protects an air-cooled engine once the K-line adapter runs.
5. **Trackside ESP-NOW timing gate**: millisecond laps at the backyard kart track, using the C6 that is already there.
