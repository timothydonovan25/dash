# 04 — Off-road training, coaching and ride analytics

Angle: motocross/off-road coaching apps (LITPro, CrossBox, Pitboard, MX Buddy), Strava-style segments,
motorcycle ride apps (Rever, CurveRank, Ducati Link), Racelogic VBOX / Garmin Catalyst coaching,
rider physiology (heart rate, arm pump, fatigue) and smoothness/telematics scoring.

**Research limits.** The shared web-search budget ran out part-way through. Not researched or not
verified this session: Polar/Garmin training-load formulas (the TRIMP formula below is from general
knowledge), IMU body-position studies, Relive, Calimoto, EatSleepRIDE, Moto-Track, Harley ride
scoring. Facts marked *unverified* were not confirmed on a page.

**The 1 Hz GPS problem shapes every idea here.** At 72 km/h one fix comes every 20 m
([purpl.app](https://purpl.app/blog/gps-lap-timer-accuracy/) gives 2 m at 10 Hz; 20 m at 1 Hz is the same
arithmetic). So the ideas below use **wheel distance and the 200 Hz IMU as the time base**, and GPS only
to anchor position. Idea 1 is the enabler for ideas 2, 3, 4, 5 and 11.

---

## 1. Sub-fix line crossing by wheel distance (enabler; extension of the lap timer)
- **Name:** Time a finish line, sector line or segment gate between GPS fixes. Take the two fixes either side
  of the line, then place the crossing using wheel-sensor distance (and IMU yaw for heading) since the last
  fix. Turns 1 s lap resolution into roughly 20-50 ms. Every timing feature below needs it while GPS is 1 Hz.
- **Seen in:** DovesLapTimer interpolates the crossing from the 4 points nearest the line
  ([DovesLapTimer](https://theangryraven.github.io/DovesLapTimer/)). Racelogic aligns laps by GPS position,
  not wheel distance, but uses 10 Hz+ ([VBOX predictive](https://vboxmotorsport.co.uk/us/predictive-lap-timing)).
- **Hardware:** current hardware (front/rear Hall wheel sensors, ICM-42688-P yaw, PA1616D).
- **Effort:** S if the lap timer already keeps fix history; M otherwise. Check the current lap code first:
  if it already interpolates, this is done.
- **Conflicts:** none (core 0 `logic` math, no I/O).
- **Value:** 5.

## 2. Live predictive lap delta (fills the existing placeholder)
- **Name:** A big "−0.42 / +0.31" against the best lap, updated continuously, green/red. Reference lap is stored
  as (wheel distance since line → elapsed time) at 1 m steps; each lap's distance is rescaled to the reference
  lap length to cancel tyre growth and line changes. GPS position resyncs at each sector line.
- **Seen in:** CrossBox "Delta Time Analysis … live during lap tracking"
  ([App Store](https://apps.apple.com/app/crossbox-lap-timing/id1189940037)); VBOX predictive lap timing
  ([vboxmotorsport](https://vboxmotorsport.co.uk/us/predictive-lap-timing)); Garmin Catalyst shows delta time
  ([evo](https://evo.co.uk/technology/203054/faster-lap-times-promised-by-garmin-catalyst-real-time-coaching-tool)).
  Distance-scaled vs distance-offset models and the ~1 % tyre-distance error are discussed at
  [HP Academy](https://www.hpacademy.com/forum/professional-motorsport-data-analysis/show/predictive-lap-timer-accuracy/).
- **Hardware:** current hardware (wheel sensors, GPS, IMU). Reference lap (~2 kB per km at 1 m, int16 ms deltas)
  in PSRAM, saved to SD.
- **Effort:** M.
- **Conflicts:** panel bus — the delta must be one small widget. Store reference laps on SD, not NVS (no flash
  writes while moving).
- **Value:** 5.

## 3. Theoretical best lap ("Lap X") and rolling optimal lap
- **Name:** Show the sum of best sectors, plus a "rolling best" from the best run of N auto mini-sectors.
  Tells the rider how much time is on the table.
- **Seen in:** CrossBox "Lap X" from fastest sections
  ([App Store](https://apps.apple.com/app/crossbox-lap-timing/id1189940037)); DovesLapTimer
  `getOptimalLapTime()` ([docs](https://theangryraven.github.io/DovesLapTimer/)); Garmin Catalyst's "optimal lap"
  builds a realistic line instead of stitching sectors
  ([evo](https://evo.co.uk/technology/203054/faster-lap-times-promised-by-garmin-catalyst-real-time-coaching-tool)).
- **Hardware:** current hardware.
- **Effort:** S (after idea 1).
- **Conflicts:** none.
- **Value:** 4.

## 4. Automatic mini-sectors and "where you lose time" list
- **Name:** Cut each lap into 10-20 equal-distance mini-sectors automatically. After a session, list the 3
  mini-sectors with the biggest loss against your best and the 3 least consistent (highest spread). Show on the
  dash when parked and on the hotspot lap page.
- **Seen in:** Pitboard "automated sector mapping … where you gain or lose time"
  ([App Store](https://apps.apple.com/us/app/id6747707819)); LITPro "SMART recommendations on where you lose
  time" ([App Store](https://apps.apple.com/us/app/litpro-mx/id940870782)) and "segments where your times are
  inconsistent" ([Ultimate Motorcycling review](https://ultimatemotorcycling.com/?p=197957)).
- **Hardware:** current hardware.
- **Effort:** M.
- **Conflicts:** none; summary screen only when parked.
- **Value:** 4.

## 5. Per-corner analysis: entry, minimum and exit speed, peak lean, corner score
- **Name:** Detect each corner from the gyro (sustained yaw rate and >45° heading change), independent of GPS
  rate. Record entry speed, minimum speed and where it happened, exit speed, peak lean and time in corner.
  Compare each corner with its best. Optional 0-100 smoothness score per corner (see idea 8).
- **Seen in:** LITPro "Cornering analysis: entry and exit speed, and line choice"
  ([App Store](https://apps.apple.com/us/app/litpro-mx/id940870782)); Yamaha SmartRiding scores every corner out of
  100 from phone gyro + GPS ([motorcycle.com](https://www.motorcycle.com/2013/10/04/products/yamaha-smartriding-app-measures-riding-habits/));
  CurveRank "fastest curve speed and curve count"
  ([App Store](https://apps.apple.com/us/app/-/id6762086773)).
- **Hardware:** current hardware (IMU yaw/lean, wheel speed; GPS only to name the corner).
- **Effort:** M.
- **Conflicts:** none. Blackbox: one `CornerMinSpd_mph` column held for the corner, appended at the end.
- **Value:** 4.

## 6. Gate-drop start trainer (extension of performance timers)
- **Name:** Practice starts alone. The rider arms it with the pod, the dash waits a random 1-5 s, then flashes
  all 8 shift lamps and the screen (the "gate drop"). It measures reaction time (cue to first rise in rear-wheel
  speed or longitudinal g), launch rpm, rear wheelspin % in the first 2 s, and time to 5/10/15/30/60 ft. Keeps a
  table of attempts so the rider can compare techniques and launch rpm.
- **Seen in:** LITPro "Live gate drop: reaction and launch measurement"
  ([App Store](https://apps.apple.com/us/app/litpro-mx/id940870782)) and time to 5/10/15/30/60 ft
  ([review](https://ultimatemotorcycling.com/?p=197957)); Risk Racing Holeshot Pro gate drops at random 1-5 s
  ([Risk Racing](https://riskracing.com/pages/holeshot-race-gate)); factory teams tune launch rpm and wheelspin
  ([Racer X](https://racerxonline.com/2023/08/01/next-level-data-acquisition-and-get)).
- **Hardware:** current hardware (PCA9955B lamps, tach, both wheel sensors, IMU, pod button).
- **Effort:** S-M (60 ft timing exists; adds cue, reaction, launch rpm, wheelspin).
- **Conflicts:** lamps have one writer, `ctrl`: the cue must be a request `ctrl` reads, not a direct write.
  The lamp cue must not add work above priority 18 on core 0. Lamp duty is capped on USB (bench only).
- **Value:** 4.

## 7. Brake-lever and clutch-lever switches on the pod's spare GPIOs (true braking points)
- **Name:** Wire a front-brake lever microswitch (and, if fitted, a clutch-lever switch) to spare MCP23017
  inputs. The pod is already on the handlebar beside both levers. This gives the exact brake-on point per
  corner ("braked 6 m earlier than your best"), brake time per lap, and clutch slip time on starts. Street-legal
  conversion needs a brake-light switch anyway.
- **Seen in:** factory MX teams log clutch sensors for starts
  ([Racer X](https://racerxonline.com/2023/08/01/next-level-data-acquisition-and-get)); brake-trace coaching
  ([Coach Dave Academy](https://coachdaveacademy.com/tutorials/a-delta-guide-understanding-brake-traces-to-be-faster),
  seen in search results only).
- **Hardware:** current hardware: MCP23017 at 0x20 on I2C0, spare GPA0..2 / GPB0..7, already polled at 200 Hz,
  so zero extra bus time. Use a dry contact to GND with the MCP23017 internal pull-up. **Do not** connect the 12 V
  brake-light circuit directly: use a separate contact or an opto. Whether the CRF250F has a clutch switch is
  *unverified*.
- **Effort:** S (firmware) + wiring.
- **Conflicts:** none on I2C (same read). Needs harness work (harness is being remade anyway).
- **Value:** 4.

## 8. Smoothness and harsh-event score
- **Name:** Per ride, per lap and per corner: count harsh accelerations, brakes and corners above 0.5 g and
  severe ones above 1.5 g; add a jerk-based smoothness term (rate of change of low-passed longitudinal and lateral
  g) and, with the K-line adapter, throttle-change rate. Show a 0-100 score. Useful on the road (dual-sport) and
  for learning smooth throttle on loose trails.
- **Seen in:** insurance telematics use 0.5 g harsh and 1.5 g severe thresholds
  ([arXiv 2304.10591](https://arxiv.org/html/2304.10591v2)); Yamaha SmartRiding 0-100 per corner
  ([motorcycle.com](https://www.motorcycle.com/2013/10/04/products/yamaha-smartriding-app-measures-riding-habits/)).
- **Hardware:** current hardware (IMU); throttle from the K-line adapter via ESP-NOW (adapter firmware not
  written).
- **Effort:** M.
- **Conflicts:** off-road vibration will swamp jerk: low-pass to ~2-5 Hz first. Thresholds tuned for cars;
  off-road values are *unverified* and must be tuned on the bike.
- **Value:** 3.

## 9. Trail segments with personal records (Strava-style, point-to-point)
- **Name:** Mark a segment start and end on a favourite trail or hill climb (pod button, or from a GPX on SD).
  The dash detects each run automatically, times it (idea 1), keeps the PR and run count per segment, and shows
  live "ahead/behind PR" during a run. Unlike the lap timer, no closed loop and many segments at once.
- **Seen in:** Strava segments, leaderboards, KOM and "Local Legend" for most runs in 90 days
  ([Strava community hub](https://communityhub.strava.com/t5/strava-insider-journal/explore-and-compete-with-segment-leaderboards/ba-p/13523));
  CurveRank leaderboards for motorcycles ([App Store](https://apps.apple.com/us/app/-/id6762086773)).
- **Hardware:** current hardware; segment table and PRs on SD.
- **Effort:** M.
- **Conflicts:** gate radius must be ~25 m at 1 Hz GPS. PR saves go to SD, never NVS, while moving.
- **Value:** 5.

## 10. Jump technique coach (extension of jump detection)
- **Name:** For each jump add: pitch at take-off and at landing (nose-high / flat / nose-down), pitch rate in the
  air (rider correcting with throttle or rear brake), which wheel landed first (front vs rear wheel spin-up time),
  rear-wheel over-rev in the air, and estimated distance (airtime × ground speed). Warn "front-first landing".
- **Seen in:** CrossBox jump distance (with CBX30)
  ([App Store](https://apps.apple.com/app/crossbox-lap-timing/id1189940037)); LITPro airtime and rhythm-section
  analytics ([App Store](https://apps.apple.com/us/app/litpro-mx/id940870782),
  [review](https://ultimatemotorcycling.com/?p=197957)).
- **Hardware:** current hardware (IMU pitch, both wheel sensors, tach).
- **Effort:** S-M.
- **Conflicts:** none.
- **Value:** 4.

## 11. Rough-section ("whoops") analyser
- **Name:** Detect rough sections from vertical-g RMS in a 2-10 Hz band at speed. Report speed through each rough
  section and a "skimming vs pounding" index (high speed with low vertical-g spread = skimming). Compare runs.
- **Seen in:** LITPro rhythm-section comparison ([review](https://ultimatemotorcycling.com/?p=197957)); Motoklik
  compares "measured sections and individual obstacles" with suspension sensors, $1,057
  ([Cycle News](https://cyclenews.com/2022/05/article/motoklik-suspension-measurement-and-laptiming-system)).
- **Hardware:** current hardware (IMU 200 Hz FIFO, wheel speed). Overlaps the unbuilt on-board vibration plan
  (`docs/imu-vibration.md`): build them together.
- **Effort:** M.
- **Conflicts:** FFT/RMS work belongs off the `ctrl` path (core 1 or low priority).
- **Value:** 3.

## 12. Gear and rpm by section; shift-point consistency
- **Name:** Per mini-sector, record the main gear and rpm band; list "always in 2nd here, lugging below X rpm".
  Histogram of upshift rpm to coach consistent shift points.
- **Seen in:** factory teams check "always in second gear in a specific area"
  ([Racer X](https://racerxonline.com/2023/08/01/next-level-data-acquisition-and-get)).
- **Hardware:** current hardware (gear estimate, tach).
- **Effort:** S.
- **Conflicts:** none.
- **Value:** 3.

## 13. Heart-rate training load and per-moto effort (extension of HR zones)
- **Name:** Accumulate a TRIMP-style load per ride and per moto, time in each zone per lap, and peak/average HR per
  lap. Show load on the post-ride card and log it as a blackbox column.
  Banister TRIMP = minutes × HRr × 0.64·e^(1.92·HRr) for men (HRr = heart-rate reserve fraction) — formula from
  general knowledge, *unverified* this session.
- **Seen in:** LITPro "Fitness integration: heart rate, cardio effort, and fatigue"
  ([App Store](https://apps.apple.com/us/app/litpro-mx/id940870782)); Garmin watches for MX riders
  ([Mojo Motosport](https://mojomotosport.com/pages/garmin-moto-tech)). MX riders run near max: ~97-98 % HRmax
  ([JYU thesis](https://jyx.jyu.fi/jyx/Record/jyx_123456789_13577/Description)), 180-190 bpm in a moto
  ([KTM blog](https://blog.ktm.com/the-hardest-sport-3-ways-in-which-mx-will-blow-your-body-as-well-as-your-mind/)).
- **Hardware:** current hardware (watch HR over BLE).
- **Effort:** S.
- **Conflicts:** none.
- **Value:** 3.

## 14. Fatigue and arm-pump warning
- **Name:** Raise a "take a break" toast when signs stack up: HR more than ~10 bpm above the rider's own baseline
  at the same pace, rising lap-time spread, falling corner minimum speeds, and more harsh corrections over the last
  3 laps. Use the rider's own baseline, not a fixed number.
- **Seen in:** grip strength drops most after a motocross ride, and hobby riders fatigue more than advanced riders
  ([JYU thesis](https://jyx.jyu.fi/jyx/Record/jyx_123456789_13577/Description)); rider baselines differ, a jump from
  170-180 to 190 bpm "signals trouble" (LITPro's Michael Ford in
  [Racer X](https://racerxonline.com/2017/10/19/450-words-live-heart-rate-data-on-tv)).
- **Hardware:** current hardware. Optional experiment for grip ("death grip" causes arm pump): an FSR under the
  throttle grip read by an **ADS1115** ADC (Adafruit #1085, ~$15, I2C 0x48-0x4B, ~150 µA; single-shot reads at
  100 kHz polled with no interrupt work fine) in the pod. Whether an FSR under a grip gives a useful reading is
  *unverified*.
- **Effort:** M (heuristics need ride data to tune).
- **Conflicts:** ADS1115 adds ~0.3 ms bus time per read: poll it at 10-20 Hz, interleaved with the 200 Hz pod poll.
  Current is far inside the 50 mA polyfuse.
- **Value:** 3.

## 15. Audio coaching cues through the phone to the helmet headset
- **Name:** The dash has no speaker, so send short event codes over the existing BLE GATT link ("new best sector",
  "plus 0.4", "segment PR", "gate ready"). The backpack Android app speaks them by text-to-speech to the helmet
  Bluetooth headset. Eyes stay on the trail.
- **Seen in:** Garmin Catalyst gives audible cues before and after corners through a headset
  ([evo](https://evo.co.uk/technology/203054/faster-lap-times-promised-by-garmin-catalyst-real-time-coaching-tool))
  and announces "New best" ([Garmin blog](https://www.garmin.com/en-GB/blog/how-to-improve-your-lap-times)).
- **Hardware:** current hardware (C6 BLE, S26 phone, rider's headset).
- **Effort:** M (new GATT characteristic in `docs/radio-and-updates.md` §11.1 + backpack app change).
- **Conflicts:** radio work stays on core 1. GATT contract change must be versioned.
- **Value:** 4.

## 16. Post-ride coaching card
- **Name:** At park or key-off, one screen: best lap vs theoretical best (3), top 3 time-loss mini-sectors (4),
  worst corner (5), best start reaction (6), smoothness score (8), HR load (13). Same data on the hotspot page.
- **Seen in:** LITPro SMART recommendations ([App Store](https://apps.apple.com/us/app/litpro-mx/id940870782));
  MX Buddy session summaries with charts and per-track best setup
  ([App Store](https://apps.apple.com/app/id377664937)).
- **Hardware:** current hardware.
- **Effort:** S once the parts exist.
- **Conflicts:** parked only; any NVS save after `core::flash::still`.
- **Value:** 4.

## 17. Setup and conditions log tied to sessions
- **Name:** On the dash, tag a session with tyre pressure, clicker settings and soil (dry/loam/mud/sand) from a short
  pod-driven list. Later, the best lap per track per condition shows which setup was fastest. TPMS readings can
  fill pressure automatically.
- **Seen in:** MX Buddy "fastest setup per track and soil type"
  ([App Store](https://apps.apple.com/app/id377664937)); CrossBox logbook of bike setup per riding day
  ([App Store](https://apps.apple.com/app/crossbox-lap-timing/id1189940037)).
- **Hardware:** current hardware (pod, SD, BLE TPMS).
- **Effort:** S-M.
- **Conflicts:** write to SD; settings via `ConfigSet` only if stored in NVS (parked).
- **Value:** 2.

## 18. Standing vs seated time (experimental)
- **Name:** Percent of the ride standing, per section. Off-road coaching stresses standing in rough terrain.
  A bike-mounted IMU cannot see the rider directly, so this needs a seat switch (membrane switch under the seat
  cover) on a spare MCP23017 input.
- **Seen in:** no product found before the search budget ran out — *unverified* idea.
- **Hardware:** spare MCP23017 input (but the pod is on the bars; the wire runs to the seat). Or a second MCP23017
  (Adafruit #5346, ~$6, address 0x21-0x27, ~1 mA) spliced into the cable near the seat; polled at 10 Hz is fine.
- **Effort:** S firmware, M wiring.
- **Conflicts:** extra I2C device adds bus time: poll slowly.
- **Value:** 2.

---

## Sources opened or seen
- LITPro App Store: https://apps.apple.com/us/app/litpro-mx/id940870782
- LitPro review: https://ultimatemotorcycling.com/?p=197957
- CrossBox App Store: https://apps.apple.com/app/crossbox-lap-timing/id1189940037
- Pitboard App Store: https://apps.apple.com/us/app/id6747707819
- MX Buddy App Store: https://apps.apple.com/app/id377664937
- CurveRank App Store: https://apps.apple.com/us/app/-/id6762086773
- Garmin Catalyst (evo): https://evo.co.uk/technology/203054/faster-lap-times-promised-by-garmin-catalyst-real-time-coaching-tool
- Garmin blog: https://www.garmin.com/en-GB/blog/how-to-improve-your-lap-times
- VBOX predictive lap timing: https://vboxmotorsport.co.uk/us/predictive-lap-timing
- HP Academy forum: https://www.hpacademy.com/forum/professional-motorsport-data-analysis/show/predictive-lap-timer-accuracy/
- DovesLapTimer: https://theangryraven.github.io/DovesLapTimer/
- purpl GPS accuracy: https://purpl.app/blog/gps-lap-timer-accuracy/
- Racer X data acquisition: https://racerxonline.com/2023/08/01/next-level-data-acquisition-and-get
- Racer X heart rate: https://racerxonline.com/2017/10/19/450-words-live-heart-rate-data-on-tv
- Risk Racing Holeshot gate: https://riskracing.com/pages/holeshot-race-gate
- Strava segments: https://communityhub.strava.com/t5/strava-insider-journal/explore-and-compete-with-segment-leaderboards/ba-p/13523
- Yamaha SmartRiding: https://www.motorcycle.com/2013/10/04/products/yamaha-smartriding-app-measures-riding-habits/
- Telematics thresholds: https://arxiv.org/html/2304.10591v2
- Motoklik: https://cyclenews.com/2022/05/article/motoklik-suspension-measurement-and-laptiming-system
- JYU motocross physiology thesis: https://jyx.jyu.fi/jyx/Record/jyx_123456789_13577/Description
- Gobbi 2005 (abstract only): https://pubmed.ncbi.nlm.nih.gov/16306501/
- KTM blog: https://blog.ktm.com/the-hardest-sport-3-ways-in-which-mx-will-blow-your-body-as-well-as-your-mind/
- Mojo Motosport Garmin: https://mojomotosport.com/pages/garmin-moto-tech
- Ducati Link (lean/power/mode stats need DMS): https://www.ducati.com/ww/en/app-ducati/ducatilink
- Rever help: https://rever.co/help/using-rever

## Best 5
1. Sub-fix line crossing by wheel distance + IMU (1) — makes every timer usable at 1 Hz GPS.
2. Live predictive lap delta (2) — fills the existing placeholder; CrossBox, VBOX, Catalyst all have it.
3. Trail segments with PRs and live ahead/behind (9) — Strava-style, fits a trail rider better than laps.
4. Gate-drop start trainer with random lamp cue, reaction time, launch rpm and wheelspin (6) — LITPro's paid feature, all current hardware.
5. Brake/clutch lever switches on the pod's spare MCP23017 pins (7) — true braking points for zero bus cost.
