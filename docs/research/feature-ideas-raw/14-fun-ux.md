# 14 — Fun, gamification and display/UX ideas for the CRF250F dash

Angle: ride achievements, ghost and segment racing, start lights and
reaction games, shift-lamp styles, launch helper, records and yearly
stats, animations, themes and sunlight readability, parked games,
music visualiser, and a go-kart mode.

**Research limits.** The shared web-search budget ran out part-way
through. Facts marked *(unverified)* come from general knowledge, not
from a page opened in this run. Every URL listed was opened with
WebFetch or appeared in search results.

**Hardware facts that shape these ideas.** The 8 shift lamps are
single-colour, so "F1 colours" must be done with position, brightness
and flashing. `ctrl` is the only writer of the lamps. Any lamp mode
below must be a mode inside `ctrl`/`shift::pattern()`, never a second
writer. The GPS runs at 1 Hz, so gate crossings must be interpolated.
The fused speed and wheel distance help here.

---

## 1. Trail segments ("Strava segments for trails")

**Name** — The rider marks a point-to-point stretch of trail with a
start gate and a finish gate. The dash sees the rider approach, times
the run automatically and shows a finish toast with the time against
the personal record (PR). This is the trail version of the lap timer:
most trail riding is not a loop.

- **Seen in:** Strava Live Segments on Garmin gives an alert on
  approach and at the start. The target is your goal, a rival, your PR
  or the KOM. A finish alert says whether you beat it
  (https://support.strava.com/hc/en-us/articles/216918277-Strava-Live-Segments-on-Garmin-Device,
  Garmin manual
  https://www8.garmin.com/manuals/webhelp/GUID-9D99A9D4-467A-4F1A-A0EA-023184FEA3DD/EN-US/GUID-A31B940D-7C93-4202-94D9-8D3A2C018514.html).
  MTB Hangtime lets you create segments with PRs and "live segment
  performance" (https://apps.apple.com/us/app/mtb-hangtime/id1516615267).
  LITPro lists segment times and personal records (competitors.md #21).
- **Hardware:** Current hardware: GPS, fused speed, wheel distance, pod
  buttons and SD. A segment is made in 2 ways: on the dash (press at the
  start, press at the end, as with waypoint MARK), or on the Wi-Fi page
  from a GPX breadcrumb.
- **Effort:** M. Reuse the lap timer's gate-crossing code and its saved
  tracks (16 slots). A segment is a track with a separate start and
  finish line.
- **Conflicts:** At 1 Hz GPS and 30 mph, fixes are about 13 m apart.
  Interpolate the crossing time with the fused speed between fixes.
  Expect ±0.3–0.5 s *(unverified estimate)*. Store PRs on SD, not NVS,
  so nothing writes flash while moving. Otherwise none.
- **Value:** 5

## 2. Ghost run on a trail (live delta against your best run)

**Name** — While a segment (idea 1) or a lap is running, show a delta
bar: "+1.4 s behind / −0.8 s ahead" against your best run. Match the
runs by distance from the start gate, not by GPS position. On trail,
wheel distance is more exact than 1 Hz GPS.

- **Seen in:** AiM MyChron 6 shows a delta time against your best lap,
  a per-sector delta bargraph and a predictive lap
  (https://aim-sportline.com/en/products/mychron6/index.htm).
  TrailTimer shows the "gap to your personal best" live
  (https://apps.apple.com/app/id6787160710). AiM Solo 2 has
  10 LEDs compared against the best lap (competitors.md #3).
- **Hardware:** Current hardware: wheel sensors (distance), fused speed
  and GPS. The `DeltaBar` widget already exists.
- **Effort:** M. This is an **extension** of the lap-delta placeholder
  (features §7.3). Store the best run as time-at-distance samples (for
  example every 2 m) on SD. Load it into PSRAM when the segment starts.
  Add a **predictive time** field: PR time + current delta.
- **Conflicts:** Wheel distance drifts with wheelspin and air time.
  Re-anchor at each GPS fix and at split gates. Load the ghost from SD
  on core 1 before the start gate. None otherwise.
- **Value:** 5

## 3. Drag-race "Christmas tree" on the 8 shift lamps, with reaction time

**Name** — When the bike is stopped, a pod press arms a start tree.
The lamps show pre-stage, stage, 3 amber steps, then all 8 lamps for
green. Reaction time runs from "green" to the first wheel movement.
Moving before green gives a "red light" (all lamps flash). The result
feeds the existing performance timers, so a run shows reaction time +
60 ft + 1/8 mile.

- **Seen in:** NHRA tree rules. Standard (Sportsman) tree: ambers
  0.5 s apart, green 0.5 s after the last amber. Pro tree: all ambers
  at once, green 0.4 s later. Leaving early is a red light
  (https://en.wikipedia.org/wiki/Christmas_tree_(drag_racing),
  https://www.r1concepts.com/blog/?p=696). Practice trees are a product
  category (https://www.summitracing.com/search/part-type/Practice-Trees).
- **Hardware:** Current hardware. Lamp mapping: 2 lamps for pre-stage,
  2 for stage, then 3 amber steps as 2 lamps each, or 3 brightness
  levels. Green = all 8 at full. The rear-wheel Hall edge gives the
  launch moment. Also use the IMU's longitudinal acceleration over a
  threshold, which reacts before the first Hall edge at low speed.
- **Effort:** S–M. Add a tree sequence as a lamp mode in `ctrl`. Add
  the reaction measurement in `core/` with a host test. A RACE/PERF
  screen shows RT with 3 decimals.
- **Conflicts:** `ctrl` must stay the only lamp writer, so the tree is
  a `ctrl` mode chosen by `logic`. Wheel-edge resolution at walking
  speed is coarse; use the IMU for the start moment. Allow it only when
  stopped, then in gear. None otherwise.
- **Value:** 4

## 4. Reaction-time game (parked)

**Name** — A parked mini-game: a random lamp lights after a random
delay, and the rider presses the matching pod button. The game shows
the average and best times, with a best-score table. It is quick fun
at the trailhead and uses only the lamps and the pod.

- **Seen in:** This is the same idea as the drag tree's reaction
  measurement (idea 3 sources). No dash product with it was found in
  the searches run.
- **Hardware:** Current hardware: lamps and pod. Note the pod is polled
  at 200 Hz, so button timing has 5 ms resolution. That is fine for
  human reaction (200–300 ms) but say "±5 ms" on screen.
- **Effort:** S. Build it as a `ui::IProgram` next to Doom (features
  §31.1). The lamp writes go through `ctrl` (a "game lamp" request).
- **Conflicts:** Parked only (`core::flash::still`). Scores go to SD.
  None otherwise.
- **Value:** 2

## 5. Shift-lamp style presets: F1, centre-out, both-ends-in, flash

**Name** — An **extension** of the built shift patterns. Add selectable
styles. **Fill** (today's style). **F1-style**: 3 lamps dim, 3 at
medium, 2 at full, then all flash at the shift point. **Centre-out**.
**Both-ends-in** (the lamps meet in the middle at the shift point).
**Single moving dot**. A pattern that differs from the fill shape
helps peripheral vision with single-colour LEDs.

- **Seen in:** F1 game LEDs run green ×3, red ×3, purple ×3, left to
  right, and a reply says real grids use 5 red + 4 purple
  (https://forums.ea.com/discussions/f1-23-en/purple-shift-lights/8398591).
  A FerrariChat thread asks for lights moving in from both ends to the
  centre, an earlier start that flashes near the shift point, and
  colour zones for peripheral vision
  (https://www.ferrarichat.com/forum/posts/143362813). Fanatec RevLEDs
  let you set each LED's threshold, colour, flash point and 15
  brightness steps
  (https://www.fanatec.com/eu/fi/explorer/products/steering-wheel/customizing-revleds-for-fanatec-steering-wheels/).
- **Hardware:** Current hardware: PCA9955B OUT0–7. The lamps are
  single-colour, so the F1 colour zones become brightness zones. The
  PCA9955B has 8-bit PWM and IREF per channel.
- **Effort:** S. This is a table in `shift::pattern()` with a host test
  per style. The sim shows each style.
- **Conflicts:** Must keep the 3 ms tach-to-lamp path. A style is only
  a lookup, so the path is unchanged. Brightness zones and today's fade
  must not fight: define fade per style.
- **Value:** 3

## 6. Per-gear shift points

**Name** — An **extension** of the shift lamps. Set a separate "flash
above" rpm (and, as an option, a separate first lamp) for each gear,
using the built gear estimate. Example: shift 1st→2nd earlier on the
trail, and run 4th–5th to the peak on the road.

- **Seen in:** Fanatec RevLEDs can set thresholds per gear (URL in
  idea 5). The AiM MXS has RGB shift lights with a max rpm per gear
  (competitors.md #2). HealTech Shift Light Pro switches between saved
  profiles (competitors.md #38).
- **Hardware:** Current hardware: tach, gear estimate (wheel/rpm
  ratio), lamps.
- **Effort:** S. Add 5 new CONFIG keys, appended and never renumbered.
  `shift::pattern()` takes the gear as an input. When the gear is
  unknown (clutch in, neutral, spinning), use the global values.
- **Conflicts:** Read the gear in `ctrl` from the last published value.
  Do not compute it on the edge path. A wrong gear during a shift
  gives a wrong threshold for about 100–300 ms. Hold the last gear while
  the clutch is in or the gear is unknown. None otherwise.
- **Value:** 3

## 7. Launch-rpm helper on the lamps

**Name** — When the bike is stopped in gear (or after a pod press),
the lamps become a target-rpm gauge. The centre lamps light when the
rpm is inside the launch window. Left lamps mean too low, right lamps
mean too high, and all lamps flash means "go". It helps repeat
launches for the 0–30/0–60 timers and the drag tree (idea 3).

- **Seen in:** Athena RPM Dash, launch mode: you set a target rpm, the
  LEDs show whether to open or close the throttle, and full LEDs mean
  release the clutch (https://www.athena.eu/en-us/corporate/rpm-dash).
- **Hardware:** Current hardware: tach, neutral switch, wheel speed,
  lamps.
- **Effort:** S. Add a lamp mode in `ctrl`. The window centre and width
  are CONFIG items. It ends at the first wheel movement.
- **Conflicts:** `ctrl` stays the only writer. None otherwise.
- **Value:** 3

## 8. Wheelie balance-point gauge on the lamps

**Name** — An **extension** of the built stunt scoring. During a
detected wheelie, the shift lamps change from rpm to pitch. The centre
lamps mean "at the balance point". Lamps toward the left mean front
dropping; lamps toward the right mean near the loop-out angle, with a
fast flash. The rider sees the lamps in peripheral vision while
looking ahead.

- **Seen in:** No product with this was found in the searches run
  *(unverified that none exists)*. It builds on features already in the
  dash (pitch, wheelie detection).
- **Hardware:** Current hardware: ICM-42688-P pitch (core 0, 200 Hz),
  lamps.
- **Effort:** S. `ctrl` reads the published pitch slot on its 2 ms tick
  while `logic` reports a wheelie. The balance angle is a CONFIG value,
  or it is learned from the rider's longest wheelies.
- **Conflicts:** Over-rev is a real risk mid-wheelie. Keep the
  over-limit flash on top (rpm above the flash point wins over pitch).
  The pitch slot is already on core 0, so the 3 ms path is not
  touched.
- **Value:** 4

## 9. Personal records board ("trophy case")

**Name** — One RECORDS screen with lifetime and per-trail bests:
longest air time, hardest landing, best wheelie score and distance,
max lean, top speed, longest ride, most jumps in one ride, best
0–60, best segment times (idea 1). A new lifetime best gives a toast
and a 🏆 mark in the ride summary.

- **Seen in:** Strava's Year in Sport counts "PRs logged this year"
  (https://www.tomsguide.com/wellness/fitness/you-collected-6-legendary-cards-whats-new-with-stravas-personalized-year-in-sport-stats-for-2026).
  The Apex app pins a rider's best-lean ride to the profile
  (https://apps.apple.com/app/id6786601726). MTB Hangtime has jump and
  turn leaderboards (https://apps.apple.com/us/app/mtb-hangtime/id1516615267).
- **Hardware:** Current hardware: SD. The session bests already exist;
  this keeps them across sessions.
- **Effort:** S–M. Use a small records file on SD, written by `logger`
  or `storage` on core 1. Records are evaluated in `core/` (host test).
- **Conflicts:** SD only, so no flash write while moving. None.
- **Value:** 4

## 10. Achievements and badges with tiers

**Name** — A set of unlockable badges evaluated from ride data. Examples:
"First 100 miles", "10 engine hours", "1 s of air", "50 jumps in a
ride", "Wheelie 100 m", "Ridden after sunset" (sun elevation is
already computed), "4 weekends in a row", "New trail" (first visit to
a segment), "Street legal" (first ride on a road with a speed limit).
Use tiers like Strava's Rare and Legendary cards. Here the tiers are
bronze/silver/gold thresholds, since there is no community to rank
against.

- **Seen in:** Strava 2026 Year in Sport has collectible cards, with
  Rare (top 10 %) and Legendary (top 2 %)
  (https://9to5mac.com/2026/12/11/strava-revamps-its-annual-fitness-recap-with-new-insights-collectible-cards-more/).
  Rever runs mileage challenges with a leaderboard
  (https://www.rever.co/post/road-warrior-challenge-2022). MTB Hangtime
  lists achievements (https://apps.apple.com/us/app/mtb-hangtime/id1516615267).
- **Hardware:** Current hardware: all existing sensors, SD and pod.
- **Effort:** S–M. Use a rule table in `core/` (pure, host-tested).
  Show an unlock toast. Add a BADGES screen and a Wi-Fi page grid.
- **Conflicts:** Keep the unlocked set on SD. If it must be in NVS,
  write it only at key-off or while still. None otherwise.
- **Value:** 3

## 11. Yearly "Ride Wrapped" (on the Wi-Fi page and the dash)

**Name** — A year-in-review built from the SD logs. It shows miles,
hours, rides, ride days as a calendar heat map, top speed, total air
time, jumps, best wheelie, max lean, the longest ride, the most-ridden
segment, the most-played song (the now-playing data is already
there), average heart rate and new badges. It shows on the Wi-Fi page
as swipeable cards, and as a short scroll on the dash the first time
it starts in a new year.

- **Seen in:** Strava Year in Sport: totals, year-over-year
  comparison, lifetime milestones, places ridden, a persona, PRs and
  segments collected
  (https://9to5mac.com/2026/12/11/strava-revamps-its-annual-fitness-recap-with-new-insights-collectible-cards-more/,
  https://www.tomsguide.com/wellness/fitness/you-collected-6-legendary-cards-whats-new-with-stravas-personalized-year-in-sport-stats-for-2026).
  Apex offers a yearly summary card (https://apps.apple.com/app/id6786601726).
- **Hardware:** Current hardware: SD logs, Wi-Fi hotspot page.
- **Effort:** M. Keep a per-ride summary line in a yearly file on SD,
  written at key-off. The page's JavaScript draws the cards, so the
  firmware does almost no work.
- **Conflicts:** The summary write at key-off needs the power-fail
  save's time budget. Append one short line only. None otherwise.
- **Value:** 3

## 12. Automatic Day / Night palette from an ambient light sensor

**Name** — An **extension** of the built Standard/Contrast palette and
the sun-elevation dimming. Add a **Day** palette (dark text on a light
background) and a **Night** palette (dim, low-blue). Switch between
them from a real lux reading, with hysteresis. Also drive the
backlight from lux, not only from the sun angle: shade, tree cover and
cloud change the light more than the time of day does.

- **Seen in:** Ducati Diavel: a light sensor switches the background
  to black at night and white in strong daylight, with a NIGHT/DAY/AUTO
  override
  (https://www.manualslib.com/manual/618732/Ducati-Diavel.html?page=20).
  Honda uses a sunlight sensor to switch Day and Night mode
  (https://techinfo.honda.com/rjanisis/pubs/OM/AH/AT202424IOM/enu/detailsnavi/20066047-150045.html).
  Microsoft's light-aware UI notes say black-on-white reduces
  reflections in sunlight and works together with brightness
  (https://learn.microsoft.com/en-us/previous-versions/windows/win32/sensorsapi/examples-of-light-aware-user-interfaces).
  AiM MyChron 6 uses an ambient light sensor for brightness and
  contrast (https://aim-sportline.com/en/products/mychron6/index.htm).
- **Hardware:** I2C part: **Vishay VEML7700**. Breakouts: Adafruit 4162
  (or right-angle 5378), US$4.95
  (https://learn.adafruit.com/adafruit-veml7700/overview); SparkFun
  Qwiic SEN-18981. I2C address **0x10**, fixed. Supply current **45 µA**
  measuring, 0.5 µA in shutdown
  (https://docs.sparkfun.com/SparkFun_Ambient_Light_Sensor-VEML7700/hardware_overview/).
  Range 0 to about 120 klx. It works at 100 kHz with polling and no
  interrupt *(standard I2C per the vendor; the interrupt pin is
  optional)*. Poll at 1–2 Hz, one 2-byte read: well under 1 % of the
  bus. No clash with the pod's MCP23017 at 0x20. Put it in the pod
  housing behind a clear window, facing up and not shaded by the visor.
- **Effort:** S (driver, health) + S (palette and hysteresis in
  `keeper` and `core/`).
- **Conflicts:** A palette change forces a full repaint (about 12 ms).
  Use about 10 s of hysteresis so it never flickers. The backlight
  stays written by `ctrl` only (level from `keeper`). Current draw is
  trivial against the 50 mA polyfuse. Test on this IPS panel whether a
  white background really reads better: it is transmissive, so a white
  background also uses the most backlight *(unverified for this
  panel)*.
- **Value:** 4

## 13. "Glare mode" and sunlight design rules (software only)

**Name** — One pod gesture (for example a long press on 2 buttons)
does 3 things: backlight 100 %, the Contrast palette, and a big-digit
screen with only speed, gear and one alert. Also set theme rules: text
contrast at least 4.5:1; outlines or shadows where text sits on
graphics; no thin fonts or dark-blue text on black.

- **Seen in:** Game accessibility guidelines: at least 4.5:1 contrast,
  plain high-contrast backgrounds, outlines and shadows otherwise
  (https://gameaccessibilityguidelines.com/provide-high-contrast-between-text-ui-and-background).
  KTM offers "a stripped-down view with only the essentials"
  (https://www.ktm.com/pt-br/tech-guide/tft.html). The Ducati
  Superleggera V4's "Race GP" layout gives the lap time and shift
  indication more prominence for quick reading
  (https://www.ducati.com/us/en/bikes/panigale/superleggera-v4/superleggera-v4-tft-dashboard).
  The rule "saturated blue and red text on black read poorly" is
  general design knowledge *(unverified here)*.
- **Hardware:** Current hardware: panel, PCA9955B backlight, pod.
- **Effort:** S. Add a contrast check for each theme colour pair to
  `test/` (compute the WCAG ratio from RGB565 values), so a bad pair
  fails ctest.
- **Conflicts:** Backlight at 100 % is capped on USB already. More heat
  in the sun. None otherwise.
- **Value:** 4

## 14. Start-up and shut-down animations, with a ride summary card at key-off

**Name** — An **extension** of the 1 s splash. At power-on: a tach
needle sweep to the limit and back, with a matching lamp chase (also
a quick lamp self-test). At key-off: a 3–5 s "ride card" with
distance, ride time, top speed, air time, jumps, best trick and new
records or badges.

- **Seen in:** The BMW M 1000 RR has an M start animation on its TFT
  (competitors.md #51). Sweep-on-start is common on OEM clusters
  *(general knowledge, not sourced here)*.
- **Hardware:** Current hardware: panel, lamps, VIN sense (key-off).
- **Effort:** S.
- **Conflicts:** The lamp chase must go through `ctrl`. The key-off
  card depends on how long the dash stays powered after VIN drops,
  which the power-fail save already budgets: the card must not delay
  that save. If there is no hold-up time, show the card at the next
  power-on instead ("Last ride: …"). Keep the boot sweep off the boot
  critical path (it is optional, like the splash).
- **Value:** 3

## 15. Parked attract mode / idle screensaver

**Name** — After N minutes parked with the engine off, dim the
backlight, then show a low-redraw clock, battery voltage and the last
ride card. A press or engine start wakes it. This saves the battery at
a trailhead and looks good in the garage.

- **Seen in:** No source opened in this run *(general product
  pattern)*.
- **Hardware:** Current hardware.
- **Effort:** S.
- **Conflicts:** Use small widgets only (panel bus budget). The
  backlight level comes from `keeper` as usual. None otherwise.
- **Value:** 2

## 16. Tilt-controlled parked games (IMU as the controller)

**Name** — More `ui::IProgram` games beside Doom, controlled by tilt
or yaw: a marble maze, a lunar lander, or a "balance the wheelie"
game that uses pitch. If the dash turns with the bars, use the gyro
yaw rate so turning the handlebars steers. Pod buttons give fire and
jump.

- **Seen in:** Doom on this dash is the framework (features §31.1). No
  other dash product with tilt games was found in the searches run.
- **Hardware:** Current hardware: ICM-42688-P (gyro and accelerometer
  at 200 Hz), pod, panel.
- **Effort:** M per game. A simple maze is S–M.
- **Conflicts:** Parked only (the same `core::flash::still` gate as
  Doom). Keep the game on core 1. Draw it as small moving sprites or
  at reduced frame size, to stay inside the panel budget.
- **Value:** 2

## 17. Music visualiser for Now Playing

**Name** — The phone sends 8–16 spectrum band levels with the track.
The dash draws a small bar widget next to the album cover. When
parked, the 8 shift lamps can pulse to the bass as a "lamp disco".

- **Seen in:** No dash source opened in this run. Android's
  `android.media.audiofx.Visualizer` API gives FFT data from the output
  mix *(general knowledge; it needs the RECORD_AUDIO permission;
  unverified for the S26)*.
- **Hardware:** Current hardware, plus a GATT contract change
  (`docs/radio-and-updates.md` §11.1) and work in the backpack app. The
  dash has no microphone or speaker, so the data must come from the
  phone.
- **Effort:** M (phone + contract + widget).
- **Conflicts:** BLE notifications at 10–20 Hz cost radio time, so send
  them only while the Now Playing screen is shown. The widget redraw
  must stay small. Lamp disco is parked only and goes through `ctrl`.
- **Value:** 2

## 18. Go-kart mode: one dash, two vehicles

**Name** — A vehicle profile switch (BIKE / KART) that changes the
pulses per revolution, wheel circumference, rpm limits and shift
points, gear table, saved tracks and screens. On the kart, the dash
becomes a MyChron-style lap timer for the backyard track: lap, rolling
lap, splits, best and theoretical lap, delta bar, and a **cylinder
head or exhaust temperature** with an alarm. The kart has a 1998 Suzuki
GS500 engine (air/oil-cooled twin), so CHT under the spark plug is the
useful reading.

- **Seen in:** AiM MyChron 6: lap and rolling lap, splits, delta
  bargraph, predictive lap, EGT/CHT/water temperature input, 5 RGB
  shift LEDs plus 2 alarm LEDs, best theoretical lap and data recall
  (https://aim-sportline.com/en/products/mychron6/index.htm,
  https://store.aim-sportline.com/en/content/9-kart-systems). The
  MyChron 6 CHT/EGT options and alarm settings: conditions, flash,
  text message, priority
  (https://aimshop.com/products/mychron-6-gps-lap-timer-thermocouple-sensor).
  Alfano 6 for kart and MiniGP: 4 temperature inputs, 2,550 tracks
  (competitors.md #14).
- **Hardware:** Current hardware for laps and rpm. The tach wrap goes
  on a GS500 plug lead; the pulses per revolution must be configurable
  *(GS500 spark pattern unverified)*. One wheel sensor (a Hall sensor
  on a sprocket or rotor) replaces the bike's. For temperature, an
  **I2C thermocouple amplifier**: Microchip **MCP9600** on the Adafruit
  breakout (product 4101, about US$16, I2C 0x60–0x67, about 1.5 mA)
  *(all MCP9600 figures unverified: from memory, the search budget ran
  out)*. Use a type-K spark-plug washer (CHT) or an EGT probe. It works
  polled at 1–5 Hz with no interrupt. Note: the MCP9600 is reported to
  need I2C clock stretching *(unverified)*. Check this at 100 kHz on
  the ESP32-P4 bus before buying. On the kart, a small "kart pod" on
  CN1 holds the MCP9600 and 2–3 buttons (MCP23017 at 0x20, the same
  driver). The kart needs a 12 V supply and its own harness.
- **Effort:** M (profiles: many CONFIG items gain a profile index) + S
  (MCP9600 driver). The MCP9600 on the **bike** would also give a true
  head temperature or EGT for tuning, beside the ECU reading.
- **Conflicts:** Switch profiles only while still (it writes NVS).
  Logs need a vehicle column so RaceRender templates stay valid. The
  MCP9600's draw is small against the 50 mA polyfuse. Clock stretching
  could hold the shared bus during a conversion: test that the 200 Hz
  pod poll survives.
- **Value:** 4

## 19. Trail roughness score ("how gnarly was that?")

**Name** — A per-ride and per-segment roughness score from vertical
acceleration (RMS above a speed-dependent floor). It is shown on the
ride card, and colours the breadcrumb map by rough and smooth stretches.
It gives riders a number to brag about and helps compare trail
conditions week to week.

- **Seen in:** DirtLog's "H-factor": a roughness score per ride from
  the phone's motion sensor, with harder and easier sections marked on
  the map (https://play.google.com/store/apps/details?id=com.dirtlog.app).
- **Hardware:** Current hardware: ICM-42688-P at 200 Hz, wheel speed,
  breadcrumb map.
- **Effort:** M. Use a simple RMS in `core/` (host test with recorded
  detail logs), plus a blackbox column appended at the end.
- **Conflicts:** Engine vibration pollutes the reading. Band-pass
  below the engine's firing frequency, which links to the unbuilt
  on-board vibration plan (`docs/imu-vibration.md`). Runs on core 1 or
  in `logic` at low rate. None otherwise.
- **Value:** 3

## 20. Easter eggs

**Name** — Small surprises. A Konami-style pod button sequence opens a
hidden credits or stats screen. A toast at odometer milestones and
"palindrome" readings (1234.5, 2002.0). A "bike birthday" toast on the
purchase date. The lamps do a celebration chase when a lifetime record
falls (while still or below 5 mph).

- **Seen in:** No source opened in this run *(general product
  pattern)*.
- **Hardware:** Current hardware.
- **Effort:** S.
- **Conflicts:** Lamp chase goes through `ctrl` and only at low speed.
  None otherwise.
- **Value:** 1

---

## Ranking (value ÷ effort)

| # | Idea | Effort | Value |
|---|---|---|---|
| 1 | Trail segments | M | 5 |
| 2 | Ghost / live delta on trail (extends §7.3) | M | 5 |
| 3 | Drag tree + reaction time on lamps | S–M | 4 |
| 8 | Wheelie balance gauge on lamps | S | 4 |
| 12 | Auto Day/Night palette, VEML7700 on pod (0x10, 45 µA, $4.95) | S | 4 |
| 13 | Glare mode + contrast test in ctest | S | 4 |
| 9 | Records board | S–M | 4 |
| 18 | Go-kart profile + MCP9600 CHT/EGT | M | 4 |
| 5, 6, 7 | Lamp styles, per-gear shift points, launch helper | S each | 3 |
| 10, 11, 14, 19 | Badges, Wrapped, animations/ride card, roughness | S–M | 3 |
| 4, 15, 16, 17, 20 | Reaction game, screensaver, tilt games, visualiser, Easter eggs | S–M | 1–2 |
