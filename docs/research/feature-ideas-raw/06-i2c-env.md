# 06 — Environmental and ambient sensors on the external I2C0 bus

Angle: barometer, temperature/humidity, ambient light, UV, gas, magnetometer
and lightning parts that could hang off CN1 (I2C0, 100 kHz, polled, shared
with the MCP23017 pod at 0x20, 50 mA polyfuse, about 30–40 mA spare).

Note on sources: the web-search budget for this run ran out part way
through. Facts marked **(unverified)** come from general datasheet knowledge
and were not re-checked on a page in this run. Every URL listed was opened or
appeared in a search result.

---

## A. Bus, power and mounting facts that apply to every idea

### A.1 Recommended parts and the I2C address map

| Part | Job | Breakout (price seen) | 7-bit address | Current (typ.) | Clash |
|---|---|---|---|---|---|
| MCP23017 (existing pod) | buttons | — | 0x20 | ~1 mA | — |
| **BMP581** | barometer | SparkFun SEN-20170, $22.95 | 0x47 / 0x46 | ≤260 µA continuous; 1.3 µA at 1 Hz low power | OPT3001 at 0x47 |
| DPS310 | barometer (alt.) | Adafruit 4494, $6.95, now "no longer stocked" | 0x77 / 0x76 (unverified) | ~0.2–0.7 mA (unverified) | BME688 |
| **SHT45 (PTFE)** | temp + RH | Adafruit SHT45 with PTFE membrane (AUD 26.20 seen) | 0x44 fixed | 0.4 µA average | OPT3001 at 0x44 |
| BME688 | T/RH/P + gas | SparkFun SEN-19096, $24.95 | 0x76 / 0x77 | 3.9 mA during gas scan; µA without gas | DPS310 |
| **VEML7700** | lux | SparkFun SEN-29211 $6.95; Adafruit 4162 | 0x10 fixed | 45 µA at 100 ms; 2 µA at 4.1 s | none |
| OPT3001 | lux (alt.) | TI part; breakouts vary | 0x44–0x47 (unverified) | 1.8 µA | SHT45, BMP581 → use 0x45 |
| **LTR390** | UV index + lux | Adafruit 4831; Waveshare UV Sensor (C) $9.99 | 0x53 fixed | ~0.1 mA (unverified) | ENS160 default |
| **MMC5983MA** | magnetometer | SparkFun SEN-19921, $18.50 | 0x30 | <1 mA at 50 Hz (unverified); 1 µA off | none |
| BMM350 | magnetometer (alt.) | DFRobot SEN0619 / Fermion; M5Stack Unit | 0x14 (unverified) | ~200 µA at 100 Hz | none |
| AS3935 | lightning | SparkFun $34.95 (I2C not supported by SparkFun) | 0x01–0x03 (reserved range) | 60–70 µA listening | reserved addresses |
| SGP41 | VOC/NOx | Adafruit (out of stock) | 0x59 | ~3–4 mA (unverified) | none |
| ENS160 | VOC/eCO2 | SparkFun $24.95 | 0x53 / 0x52 | ~4 mA? plus 65 mA for <5 ms at start | LTR390 |
| SCD41 | CO2 | SparkFun Qwiic SCD4x | 0x62 | **205 mA peak**, 18 mA average | **rejected** |

**Suggested set:** BMP581 + SHT45 (PTFE) + VEML7700 + LTR390 + MMC5983MA.
These have no address clashes with each other or with the pod.

### A.2 Current budget

- Suggested set, sensors only: about 0.26 + 0.001 + 0.05 + 0.1 + 1 ≈ **1.5 mA**.
  That is well inside the 30–40 mA spare.
- **Risk: breakout power LEDs and regulators.** Each Adafruit/SparkFun board
  has a power LED (1–2 mA) and often an LDO (~50 µA quiescent). Cut the LED
  jumper on every board. Feed 3.3 V to the 3V3 pin, not through the LDO.
- **Risk: the SHT4x heater.** Its highest heater setting is about 200 mW
  (≈60 mA at 3.3 V) **(unverified figure)**. Use only the lowest heater
  setting, briefly, and never with the bike moving.
- **Rejected: SCD41.** 205 mA peak (SparkFun hardware overview) breaks the
  50 mA polyfuse and would droop the 0.5 m cable. Outdoor CO2 is also
  ~420 ppm and tells a rider nothing.
- **Caution: ENS160.** Its datasheet shows a 65 mA peak for under 5 ms on the
  switch to STANDARD mode. A polyfuse will survive 5 ms, but the voltage dip
  on the cable could reset the pod expander.

### A.3 Bus time at 100 kHz, polled

- One byte on the wire is about 90 µs. A register read of N bytes costs
  about (3 + N) × 90 µs plus start/stop: ~0.85 ms for 6 bytes.
- BMP581 at 25 Hz ≈ 2 %. MMC5983MA at 50 Hz ≈ 4.5 %. SHT45, VEML7700 and
  LTR390 at 1–2 Hz together < 0.5 %. Total extra ≈ 7 %, so the bus goes
  from ~10 % to ~17 % busy.
- **Rule: one transaction per 5 ms pod slot.** The task that already owns
  I2C0 (`input`) does the reads round-robin between pod polls. Pod latency
  then grows by at most ~1 ms. No new task touches I2C0.
- The BMP581 has a 32-sample FIFO. Read it in chunks of ≤8 samples
  (~2.5 ms) so no single transaction blocks a pod poll for long.
- The SHT45 uses command, wait 8.3 ms, then read. It does not stretch the
  clock, so it fits a polled bus well.
- **No interrupt line on CN1, but the pod has 11 spare MCP23017 pins
  (GPA0..2, GPB0..7).** A sensor's data-ready or IRQ pin can go to a spare
  expander pin. The 200 Hz pod poll then sees it for the cost of one extra
  byte (GPIOB). This only works for sensors inside the pod housing.
- **Pull-ups.** Each breakout adds its own pull-ups (Adafruit 10 kΩ, the
  SparkFun BME688 2.2 kΩ). Parallel pull-ups below ~1.1 kΩ exceed the 3 mA
  sink limit at 3.3 V. Cut the breakout pull-ups and keep the 4.7 kΩ on the
  dash.

### A.4 Mounting rules

- **Light and UV sensors** face the sky, on top of the pod, under a clear
  window (no tinted plastic; UV needs a UV-transparent window such as quartz
  or PTFE film, not polycarbonate).
- **Temperature and humidity** go in shade and airflow, away from the
  rider's hand and the sun-heated pod shell. Best: a small puck spliced into
  the CN1 cable under the bars or near the headstock, sensor facing down,
  PTFE membrane over it. BMW warns its own ambient reading is wrong when
  stationary because of engine heat ([BMW F 750 GS manual p.40](https://www.manualslib.com/manual/2010078/Bmw-F-750-Gs.html?page=40)):
  flag the value as stale after ~60 s below walking pace.
- **Barometer** needs a vent with a PTFE membrane, port facing sideways or
  rearward. **Ram air is a real error:** dynamic pressure q = ½ρv². At
  60 mph (26.8 m/s), q ≈ 430 Pa ≈ **36 m of false altitude**; at 30 mph,
  ≈ 9 m. Fix: subtract k·v² from the reading and learn k by regressing baro
  altitude against GPS altitude over speed.
- **Magnetometer.** The pod and the dash both turn with the bars, so the
  heading is the front end's heading, not the frame's. At speed the steering
  angle is a few degrees; when stopped it can be 30°+. Keep it ≥10 cm from
  the steel bar clamps, the headlight wiring and any speaker or magnet.
  Because the pod and the IMU are both on the steering, a one-time alignment
  is enough for tilt compensation.

---

## B. Ideas

### 1. Barometric altitude, climb rate, total ascent and trail grade
**Name** — Smooth altitude (m/ft), live climb rate (ft/min), total ascent
and descent per ride, and current grade (%). The GPS is stuck at 1 Hz with
noisy altitude; a barometer gives cm-level relative altitude at 25 Hz. Hill
climbs and trail elevation become readable numbers.
- **Seen in:** Garmin Montana series (barometric altimeter and compass page,
  [Garmin manual](https://www8.garmin.com/manuals/webhelp/GUID-16B1D74D-857B-4FFB-8DE2-A0960FE0D090/EN-US/GUID-57116E79-9C9E-445F-8D6A-AA9903481A92.html));
  Trail Tech Voyager Pro shows elevation ([trailtech.net](https://www.trailtech.net/en-us/voyager-pro/)).
- **Hardware:** BMP581, SparkFun SEN-20170, $22.95, 0x47, ≤260 µA,
  pressure noise 0.08–0.78 Pa by oversampling (≈1–7 cm), I2C up to 1 MHz
  so 100 kHz is fine, polled with FIFO ([SparkFun hookup](https://learn.sparkfun.com/tutorials/qwiic-pressure-sensor-bmp581-hookup-guide/hardware-overview),
  [product page](https://www.sparkfun.com/sparkfun-pressure-sensor-bmp581-qwiic.html)).
  Cheaper alternative: DPS310 ([Adafruit 4494](https://www.adafruit.com/products/4494), $6.95, discontinued; Adafruit suggests SPA06-003).
- **Effort:** M (driver, GPS/baro complementary filter in `core/`, ram-air
  correction, widgets, blackbox columns).
- **Conflicts:** none if reads stay on the `input` task between pod polls.
  New blackbox columns must be appended.
- **Value:** 4.

### 2. Jump height from barometer + IMU (extension of jump detection)
**Name** — Peak jump height in feet next to the existing airtime and landing
g. Fuse baro altitude with IMU vertical acceleration (complementary or
Kalman filter at 200 Hz). Airtime alone cannot tell a flat 3 ft hop from a
long drop of the same duration.
- **Seen in:** no motorcycle product found with it. The basis is barometric
  altimetry as in the Garmin page above. Treat as a derived idea.
- **Hardware:** BMP581 as in idea 1 at its fastest useful rate (~50 Hz).
- **Effort:** M. Validate in the simulator with recorded IMU, then on jumps.
- **Conflicts:** ram air and turbulence at take-off add errors; expect
  ±0.3 m, not cm (unverified estimate). Core logic stays in `core/`.
- **Value:** 4 (this rider does jumps and wheelies).

### 3. Air density, density altitude and "engine power %"
**Name** — Show density altitude and an estimated power figure, e.g.
"Air 91 %". A normally aspirated engine loses about 3.5 % of power per
1,000 ft of density altitude. Explains a soft bike on a hot day or up a
mountain, and makes performance-timer runs comparable.
- **Seen in:** AOPA rule of thumb and definition ([AOPA](https://www.aopa.org/news-and-media/all-news/2016/september/08/density-altitude)).
- **Hardware:** BMP581 + SHT45 (temperature, plus humidity for the small
  vapour correction).
- **Jetting note:** the CRF250F is fuel injected; the ECU corrects fuel from
  MAP and IAT, so a jetting chart is useless on this bike. A jetting
  suggestion only makes sense on a carbureted engine, such as a kart.
- **Effort:** S once ideas 1 and 6 exist. Tag each perf-timer result with
  density altitude (extension of performance timers).
- **Conflicts:** none.
- **Value:** 3.

### 4. Barometric pressure from the ECU's MAP at key-on (no new part)
**Name** — Read MAP before cranking: with the engine stopped and throttle
shut, manifold pressure equals ambient pressure. That gives a once-per-start
baro reading and a rough altitude and density altitude with no new
hardware.
- **Seen in:** common EFI practice; not checked for the Keihin table 0x15
  in this run **(unverified)**.
- **Hardware:** current hardware: K-line adapter (ESP32-C6, ESP-NOW) reading
  MAP. The adapter's firmware is not written yet.
- **Effort:** S after the adapter firmware works.
- **Conflicts:** none. Accuracy depends on the MAP sensor's resolution.
- **Value:** 3 (a free fallback for idea 3).

### 5. Weather trend and storm alert from pressure tendency
**Name** — Show the 1–3 hour pressure trend (rising, steady, falling) and
warn when pressure falls fast, a sign of an incoming storm on a long ride.
- **Seen in:** Garmin "Storm Alert", a barometer rate-of-change alert
  ([Garmin manual](https://www8.garmin.com/manuals/webhelp/GUID-B613EA0B-EFB7-451C-BA10-DB9EE5A990BF/EN-US/GUID-9F4E6FB5-8E23-4BEE-B106-252C23803D02.html)).
- **Hardware:** BMP581.
- **Effort:** M. While riding, altitude changes swamp weather changes. Reduce
  pressure to sea level using filtered GPS altitude (GPS altitude noise of
  ±10 m ≈ ±1.2 hPa, so this needs long averaging), or trend only during
  stops.
- **Conflicts:** the dash is off at key-off, so it cannot watch the
  pressure overnight at camp. The phone's weather app does this better.
- **Value:** 2.

### 6. Ambient air temperature and ice warning
**Name** — Show outside temperature. Below 3 °C, switch the readout to
temperature, flash it and show an ice symbol once per crossing, as BMW
does. Important for early-morning or winter dual-sport road use.
- **Seen in:** BMW F 750 GS (below 3 °C: auto-switch, flashing value, ice
  crystal symbol; [manual p.40](https://www.manualslib.com/manual/2010078/Bmw-F-750-Gs.html?page=40));
  Trail Tech Vapor and Voyager Pro show ambient temperature (`docs/competitors.md` §29;
  [trailtech.net](https://www.trailtech.net/en-us/voyager-pro/)).
- **Hardware:** SHT45 with PTFE membrane (IP67 membrane), 0x44, 0.4 µA
  average, ±0.1 °C, ±1 % RH, FM+ I2C, polled at 1 Hz is fine
  ([Adafruit guide](https://learn.adafruit.com/adafruit-sht40-temperature-humidity-sensor.md?view=all),
  [Core Electronics listing](https://core-electronics.com.au/adafruit-sensirion-sht45-precision-temp-humidity-sensor-stemma-qt-qwiic.html)).
- **Effort:** S (driver, alert, widget, blackbox column).
- **Conflicts:** mounting (A.4). Mark the value stale when stopped. The
  alert writes nothing to flash.
- **Value:** 4.

### 7. Dew point, fog/mist and frost risk
**Name** — Compute dew point from temperature and RH. Warn "Mist risk" when
the temperature is within ~1–2 °C of the dew point, and "Frost risk" when
the temperature is at or below 3 °C and the dew point is at or below 0 °C.
Shaded trail sections and bridges ice first.
- **Seen in:** no motorcycle dash found with it; BMW's manual warns that
  black ice forms above 3 °C on bridges and in shade (same BMW page).
- **Hardware:** SHT45 (idea 6).
- **Effort:** S.
- **Conflicts:** none.
- **Value:** 3.

### 8. Rider heat-stress warning (extension of heart-rate zones)
**Name** — Combine heat index (temperature + RH) with watch heart rate.
Warn "Drink / rest" when the heat index is high and heart rate has been in
the top zones for a set time. Arkansas summer trail rides in full gear are
a real heat risk.
- **Seen in:** no dash found with it (derived). Heat index is the standard
  NWS formula (not opened in this run).
- **Hardware:** SHT45 + existing watch heart rate over BLE.
- **Effort:** S.
- **Conflicts:** none.
- **Value:** 3.

### 9. Intake heat-soak metric (ECU IAT minus ambient)
**Name** — Show and log IAT − ambient. A large gap means the airbox is
drawing engine-heated air, which costs power. Useful when testing airbox
or side-panel changes.
- **Seen in:** no product found (derived).
- **Hardware:** SHT45 + current hardware: K-line adapter's IAT.
- **Effort:** S after the K-line adapter works.
- **Conflicts:** none.
- **Value:** 3 (an engineering-type rider metric).

### 10. Measured auto-brightness, tunnel and canopy response (extension of night dimming)
**Name** — Set backlight level from measured lux instead of sun elevation
alone. It reacts to tree canopy, overcast, dusk in a valley, tunnels and
parking garages in under a second. Also: switch day/night colour themes by
lux, and a "lights on?" reminder at dusk for road use (reminder only; the
dash has no output to the lights).
- **Seen in:** AiM MXm has an ambient light sensor for its backlight
  (`docs/competitors.md` §1).
- **Hardware:** VEML7700, SparkFun SEN-29211 $6.95 or Adafruit 4162, 0x10,
  45 µA at 100 ms integration, 0–120k/167k lux, polled at 2–5 Hz
  ([SparkFun](https://www.sparkfun.com/sparkfun-ambient-light-sensor-veml7700-qwiic.html),
  [Adafruit guide](https://learn.adafruit.com/adafruit-veml7700.md?view=all)).
  OPT3001 is a human-eye-matched alternative at 1.8 µA
  ([TI](https://www.ti.com/product/OPT3001)) but its addresses clash with
  SHT45/BMP581 unless set to 0x45.
- **Effort:** S. The level still goes through `keeper` →
  `Deps::backlight_pct` → `ctrl`, the PCA9955B's only writer. Add
  hysteresis and a rate limit so a shadow does not flicker the screen.
- **Conflicts:** none if the single-writer path is kept. A rider's arm or
  helmet can shade the sensor: mount it on top of the pod, facing up.
- **Value:** 4.

### 11. UV index and sun-dose reminder
**Name** — Show the UV index and the ride's cumulative UV dose. Toast
"UV 8 — sunscreen" when it is high. Long open-face or goggle rides burn
necks and faces.
- **Seen in:** Waveshare UV Sensor (C) outputs UV index directly
  ([waveshare](https://waveshare.com/uv-sensor-c.htm)); Adafruit's library
  derives UVI from raw counts ([Adafruit guide](https://learn.adafruit.com/adafruit-ltr390-uv-sensor.md?view=all)).
  A Pimoroni listing says the Adafruit board "will not give you UV Index
  readings" ([Pimoroni](https://shop.pimoroni.com/en-eu/products/adafruit-ltr390-uv-light-sensor-stemma-qt-qwiic)),
  so sources disagree: expect to calibrate UVI yourself.
- **Hardware:** LTR390, 0x53 fixed (clashes with ENS160's default), ~0.1 mA
  (unverified), polled at 1 Hz. Needs a UV-transparent window.
- **Effort:** S.
- **Conflicts:** none.
- **Value:** 2.

### 12. Compass heading when stopped or slow; compass rose; heading-up map at walking pace
**Name** — GPS course is useless below walking pace and only updates at
1 Hz. A tilt-compensated magnetometer gives heading when stopped, so the
map and the turn-by-turn arrow point the right way at a trail junction
before moving off.
- **Seen in:** Beeline Moto II (magnetometer, Compass mode;
  `docs/competitors.md` §49); Garmin Montana 3-axis compass (Garmin page in
  idea 1); IceNav (ILI9488 GPS project) supports HMC5883L and MPU9250
  compasses ([GitHub](https://github.com/jgauchia/icenav-v3)).
- **Hardware:** MMC5983MA, SparkFun SEN-19921, $18.50, 0x30, ±8 G, 18-bit,
  0.4 mG RMS noise, ±0.5° heading, SET/RESET removes its own offset
  ([SparkFun](https://www.sparkfun.com/sparkfun-micro-magnetometer-mmc5983ma-qwiic.html),
  [hookup guide](https://learn.sparkfun.com/tutorials/qwiic-micro-magnetometer---mmc5983ma-hookup-guide/hardware-overview)).
  Alternative: BMM350, ~200 µA at 100 Hz, field-shock recovery
  ([Bosch](https://bosch-sensortec.com/products/motion-sensors/magnetometers/bmm350),
  [DFRobot](https://wiki.dfrobot.com/sen0619/)). Avoid QMC5883L/HMC5883L
  clones: noisy (unverified).
- **Effort:** M. Calibrate hard iron by riding one slow full circle (collect
  min/max with IMU tilt compensation); store offsets only when parked.
- **Conflicts:** heading follows the bars (A.4). Offsets go to NVS only when
  `core::flash::still`. Headlight current changes can shift the field:
  recalibrate with the light on.
- **Value:** 3.

### 13. Gyro + magnetometer heading to bridge the 1 Hz GPS (extension of speed fusion and lap timer)
**Name** — Fuse IMU yaw rate with magnetometer heading at 50–200 Hz.
Dead-reckon position between 1 Hz GPS fixes. This gives a smoother
breadcrumb map and more accurate finish-line crossing times for the lap
timer until the GPS rework is done.
- **Seen in:** no product found with this exact use (derived); standard
  AHRS practice.
- **Hardware:** MMC5983MA (idea 12) + existing ICM-42688-P.
- **Effort:** L (filter in `core/`, replay against logged rides in the sim).
- **Conflicts:** fusion stays off the 3 ms tach path. The mag read must not
  run above priority 18 on core 0; it lives in `input`.
- **Value:** 3 (4 while the GPS is stuck at 1 Hz).

### 14. Environmental columns in the RaceRender blackbox (extension of logging)
**Name** — Append `AltBaro_ft`, `Climb_fpm`, `Grade_pct`, `AirTemp_F`,
`RH_pct`, `DensityAlt_ft`, `Lux`, `UVI`, `Heading_deg` as new columns.
RaceRender overlays can then show elevation, temperature and a compass
over the GoPro video.
- **Seen in:** derived from this repo's logging rule (CLAUDE.md "Logging is
  for RaceRender").
- **Hardware:** whichever sensors from ideas 1, 6, 10, 11, 12 are fitted.
- **Effort:** S per column.
- **Conflicts:** append only; write 0 for a missing reading.
- **Value:** 4.

### 15. Lightning detector — not recommended
**Name** — Distance to the storm's leading edge (to ~40 km), for exposed
trail riding.
- **Seen in:** SparkFun AS3935 board ([product](https://www.sparkfun.com/sparkfun-lightning-detector-as3935.html),
  [hookup](https://learn.sparkfun.com/tutorials/sparkfun-as3935-lightning-detector-hookup-guide-v20/hardware-overview)).
- **Hardware:** AS3935, $34.95, 60–70 µA listening
  ([datasheet](https://www.mouser.com/datasheet/2/588/ams_AS3935_Datasheet_EN_v5-1214568.pdf)).
  **Problems:** SparkFun does not support its I2C mode "because of
  reliability issues". Its 7-bit addresses (0x01–0x03) sit in the I2C
  reserved range. It needs an IRQ (usable via a spare MCP23017 pin).
  Its 500 kHz antenna sits near a spark ignition, a TFT and DC-DC
  converters, which SparkFun lists as disturber sources.
- **Effort:** M, with a high risk of false alarms.
- **Conflicts:** reserved I2C address; needs the IRQ routed in the pod.
- **Value:** 1. The phone's weather radar does this better.

### 16. Exhaust/VOC air-quality sensing — low value
**Name** — Warn of exhaust fumes when stuck behind traffic or riding in a
group in a dusty, smoky section.
- **Seen in:** sensor vendor pages only ([SparkFun BME688](https://www.sparkfun.com/sparkfun-environmental-sensor-bme688-qwiic.html),
  [Adafruit SGP41](https://learn.adafruit.com/adafruit-sgp41-multi-pixel-gas-sensor-breakout.md?view=all),
  [ENS160 datasheet](https://cdn.sparkfun.com/assets/9/f/e/9/c/ENS160_datasheet.pdf)).
- **Hardware:** BME688 (0x76, 3.9 mA during gas scan, also gives T/RH/P but
  at ±1 °C / ±3 % RH, worse than SHT45); SGP41 (0x59, needs T/RH
  compensation, conditioning time); ENS160 (0x53/0x52, 1.8 V core, 65 mA
  start-up peak). **SCD41 rejected** (205 mA peak).
- **Effort:** M. Gas sensors drift and need baselines; road dust clogs them.
- **Conflicts:** ENS160 peak current vs polyfuse and cable; LTR390 address.
- **Value:** 1.

---

## C. Best five

1. Barometric altitude, climb rate, ascent and grade (BMP581, 0x47, ≤0.26 mA) — value 4.
2. Lux-based auto-brightness and tunnel response (VEML7700, 0x10, 45 µA) — value 4.
3. Ambient temperature + ice/frost/mist warnings (SHT45-PTFE, 0x44, µA) — value 4.
4. Baro + IMU jump height, extending jump detection (BMP581) — value 4.
5. Environmental blackbox columns for RaceRender overlays — value 4.
