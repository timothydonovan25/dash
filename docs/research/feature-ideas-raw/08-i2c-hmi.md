# 08 — I2C human-interface and helper chips

Angle: chips that sit on the external I2C0 bus (CN1 → handlebar pod) or on the
pod's own MCP23017, turned into rider features. Every idea is checked against:
100 kHz, polled (no interrupt line), shared with the 200 Hz pod poll, and the
~30–40 mA left on the 50 mA-hold polyfuse F2.

**Research note.** The shared web-search budget ran out partway through this
angle. Product facts below come from pages I opened (URLs given). Facts marked
**(unverified)** are from datasheet memory and need a check before buying.

## Ground rules that apply to every idea

- **The I2C0 owner is the `input` task (core 0).** Every new device is read
  and written by that task, round-robin: one slow device per 5 ms poll slot,
  so the pod read (~0.45 ms) still lands every 5 ms. Results go out in a
  `Published<T>` slot; `logic` decides policy. Each device reports health.
- **Bus time.** At 100 kHz one byte costs ~90 µs. The sums at the end show
  all ideas together stay under ~25 % bus load.
- **Pull-ups.** Adafruit STEMMA QT boards carry 10 kΩ pull-ups to their VIN
  ([DRV2605L page](https://learn.adafruit.com/adafruit-drv2605-haptic-controller-breakout.md?view=all)).
  Three of them beside the 4.7 kΩ give ~1.9 kΩ: still fine. **Never power a
  breakout from 5 V with its pull-ups fitted**: it pulls the P4's 3.3 V pins
  to 5 V. Cut the pull-ups, or use SparkFun boards, which have a pull-up jumper
  ([SparkFun haptic guide](https://learn.sparkfun.com/tutorials/haptic-motor-driver-hook-up-guide/hardware-overview-)).
- **12 V never touches the bus.** Any bike-switch input goes through an
  opto-coupler (the PC817 is already in the project's parts) or a clamped
  divider.
- **Power.** Logic-only chips (RTC, FRAM, light sensor) fit CN1's budget
  easily. Anything that moves air or metal (haptic motor, buzzer) or lights
  LEDs brightly needs its own 5 V feed from switched bike 12 V. A small buck
  module in the pod housing does this.

---

## Ideas

### 1. Bike switch states on the pod's 11 spare pins
**Name** — Read turn-signal L/R, high beam, front and rear brake, horn, and
kill/run switch through the pod's spare MCP23017 pins (GPA0..2, GPB0..7). The
pod already sits beside the switchgear. This gives the dash the legal
tell-tales a street-legal bike needs, and new RaceRender columns
(`BrakeFront`, `BrakeRear`, `TurnLeft`, `TurnRight`, `HighBeam`).
- **Seen in:** Motogadget Motoscope Pro, "four indicator lights assignable to
  inputs" (`docs/competitors.md` §33,
  [J&P Cycles listing](https://www.jpcycles.com/product/motogadget-motoscope-pro-2-plug-ride-instruments-f));
  Koso RX-4 and Daytona Velona indicator lamps (competitors §32, §35).
  Arkansas requires electrical turn signals, a horn and a rear lamp on a
  road motorcycle ([Ark. Code § 27-20-104](https://law.justia.com/codes/arkansas/2020/title-27/subtitle-2/chapter-20/subchapter-1/section-27-20-104/)).
  That a high-beam tell-tale is required (FMVSS 108) is **(unverified)**.
- **Hardware:** current hardware (pod MCP23017 at 0x20). Add one PC817 opto
  (or a 47 kΩ/10 kΩ divider + 3.3 V clamp) per 12 V input, about $1 each.
  Set IODIRB=0xFF and read GPIOA+GPIOB in one sequential read: +1 byte
  (~90 µs) per poll. No new address, no new current.
- **Effort:** S (firmware) + wiring the new harness. Do it now, while the
  harness is being remade.
- **Conflicts:** none. Inputs are polled at 200 Hz, which is plenty for
  switches. The current driver writes GPPUA/IPOLA only; port B needs its own
  config (and `refresh_config()` after a brown-out must cover it).
- **Value:** 5.

### 2. Turn-signal-left-on reminder (extension of 1)
**Name** — Warn when a turn signal stays on after the turn is done. The dash
already has yaw rate, lean and GPS heading. Rule: signal on, heading changed
more than 60° and settled, or signal on for more than 300 m / 20 s at speed →
flash the arrow tell-tale and toast "SIGNAL ON". Self-cancelling systems
switch off too early at roundabouts, so a reminder is the safer default.
- **Seen in:** Indimate, a box wired to the indicator circuits that ticks in
  the helmet over Bluetooth with an adjustable delay, about $70 US / £114
  ([RideApart](https://www.rideapart.com/news/560418/indimate-turn-signal-reminder/),
  [Bennetts review](https://www.bennetts.co.uk/bikesocial/reviews/products/motorcycle-technology/indimate-indicator-warning-review)).
- **Hardware:** idea 1 only.
- **Effort:** S. Pure `core/` logic, host-testable.
- **Conflicts:** none.
- **Value:** 4 (once the bike is street legal).

### 3. The dash as the turn-signal flasher, with self-cancel
**Name** — Momentary pod buttons for left / right / cancel (BMW style). Two
spare pod pins set as outputs drive two 12 V high-side switches for the
lamps. The dash blinks them and cancels them after the turn (yaw + lean +
distance), with hazards on a long press. The stock CRF250F has no turn
signals, so this replaces a flasher relay and a switch block.
- **Seen in:** Motogadget mo.unit, built-in flasher, push-button use, and
  cancel after 50 m (mo.unit blue) or 10/20/30 s
  ([Motogadget docs](https://motogadget.helpscoutdocs.com/article/281-mo-unit-flasher-function),
  [mo.unit blue](https://motogadget.com/en/products/mo-unit-blue)).
  Smart Turn System cancels from acceleration, lean, heading and vibration,
  with a 14 s fail-safe
  ([webBikeWorld](https://www.webbikeworld.com/smart-turn-system-review-2/)).
- **Hardware:** pod MCP23017 GPB pins as outputs (logic only, a few mA) +
  two logic-level high-side switches or a 2-channel opto-isolated MOSFET/relay
  board powered from bike 12 V (~$5–10, part not chosen). Lamp current never
  passes through CN1.
- **Effort:** M.
- **Conflicts:** creates the first **output to the bike**. A dead pod, a
  crashed dash or a pod brown-out must not leave the lamps stuck. Use a
  hardware fail-safe: a retriggerable watchdog (e.g. a 555 or RC on the
  switch's enable) so the lamps die if the dash stops toggling. Keep a plain
  mechanical switch as a legal fallback until it is proven. Flash rate must
  meet the legal range, often quoted as 60–120 per minute **(unverified)**.
  The flasher runs in `logic`/`input`, nowhere near the 3 ms tach path.
- **Value:** 4.

### 4. Haptic alerts in the grip or pod (DRV2605L)
**Name** — A small vibration motor felt through the glove. One short pulse
at the shift point (for when eyes are on the trail, not the lamps); two
pulses left / three right for a nav turn 150 m ahead; a long buzz for
over-speed or a critical alert (battery, wheel sensor dead). Works when the
screen is washed out by sun and the lamps are out of view on a jump.
- **Seen in:** Boréal smrtGRiPS, bicycle grips that vibrate before turns
  for eyes-free navigation
  ([GearJunkie](https://gearjunkie.com/biking/vibrating-bike-grips-tell-you-when-to-turn));
  Ford's haptic shift-knob prototype as a replacement for shift lights
  ([Autoblog](https://www.autoblog.com/2013/07/29/ford-vibrating-haptic-shift-knob-with-3d-printer-xbox-controller-video/)).
- **Hardware:** TI DRV2605L, I2C **0x5A** (fixed), 123 built-in effects,
  ERM and LRA, VDD 2.0–5.2 V, 0.5 mA quiescent.
  [Adafruit 2305](https://www.adafruit.com/products/2305) $7.95 (+$1.95 ERM
  disc); [Pimoroni PIM452](https://shop.pimoroni.com/products/drv2605l-linear-actuator-haptic-breakout)
  with an ELV1411A LRA; SparkFun ROB-14538 (pull-up jumper). One I2C write
  (mode + waveform + GO) per cue. Works polled at 100 kHz.
  **Motor current is not stated on any page I opened**; typical coin ERMs
  draw ~60–90 mA **(unverified)**. Feed the DRV2605L's VDD from a separate
  5 V buck. Do not use the CN1 3.3 V. With the board at 5 V, remove its
  pull-ups (Adafruit) or open the jumper (SparkFun).
  Two grips need two chips at the same address: add a TCA9548A (idea 13), or
  use one motor with pattern codes.
- **Effort:** M (mount + supply + patterns).
- **Conflicts:** not on the 3 ms path (a cue 5–10 ms late is fine). Power
  breaks the polyfuse budget unless separately fed. **Open risk:** a
  single-cylinder thumper shakes the bars hard. Whether a 175–235 Hz LRA
  pulse is felt through gloves over engine vibration is unproven; test it
  on the bike with the engine running before building more.
- **Value:** 4 (if it can be felt), 1 if not.

### 5. FRAM journal for odometer, trips, engine hours (no flash writes)
**Name** — Save odometer, trip A/B, engine hours, fuel used and top speed
to FRAM every second while riding. FRAM writes need no flash, so the "no
NVS write while moving" rule stays intact and a power loss mid-ride (crash,
loose connector, blown fuse) loses at most 1 s. It also makes key-off
recovery independent of the power-fail save. A 32 KB ring can also hold the
last ~60 s of key channels at 10 Hz as a crash snapshot.
- **Seen in:** no dash advertises it; ICO Rallye MAX-G keeps settings
  through sleep (competitors §42). Fact source:
  [Adafruit 1895](https://www.adafruit.com/products/1895).
- **Hardware:** Fujitsu MB85RC256V, 32 KB, $9.95 (Adafruit 1895). Address
  0x50–0x57 by A0–A2. 75 µA at 400 kHz, 27 µA standby, no write-cycle wait,
  10¹² writes per byte, −40 to +85 °C
  ([datasheet](https://www.mouser.com/datasheet/2/1113/MB85RC256V_DS501_00017_7v0_E-2329117.pdf)).
  A 64-byte record is ~6 ms of bus per second (0.6 %). Split it over 4
  poll slots of 16 bytes so no slot runs long.
- **Effort:** S–M.
- **Conflicts:** none with the flash rule (that is the point). Design
  trap: if the FRAM lives in the pod, a swapped or unplugged pod changes the
  odometer. Keep NVS as the master copy (written parked, as now); use FRAM
  as the hot journal; at boot take the FRAM value only if it is the same
  bike (store a board ID in it) and ahead of NVS by a sane amount.
- **Value:** 4.

### 6. Battery-backed real-time clock
**Name** — A clock that is right at key-on, before any GPS fix (GPS is
stuck at 1 Hz and needs open sky). Uses: clock on screen at once; correct
log file names and an absolute `Time` from the first row (helps RaceRender
line-up when the fix comes late under trees); measure how long the bike sat
(cold vs warm start, whether the battery rest voltage is a true rest
reading); calendar-based service due ("6 months" as well as engine hours —
an extension of the service reminder).
- **Seen in:** clock on Koso RX-4, Trail Tech Vapor and Endurance II;
  Endurance II has maintenance by time or mileage (competitors §29, §30,
  §32).
- **Hardware:** Micro Crystal RV-8803, [SparkFun 16281](https://www.sparkfun.com/products/16281)
  $20.57, I2C **0x32**, ±1.5 ppm (0–50 °C), CR1225 cell included, 240 nA.
  Alternatives: RV-3028-C7 at 0x52, ~45 nA, with user EEPROM **(unverified)**;
  DS3231 at 0x68 **(unverified)**. Read once at boot and once a minute;
  set from GPS when the fix is good. Polled; no interrupt needed.
- **Effort:** S.
- **Conflicts:** none. Address 0x32 is free. Note the coin cell's heat
  limit if the pod sits in sun.
- **Value:** 4.

### 7. Ambient-light auto-brightness (extension of night dimming)
**Name** — Drive the backlight from a real light sensor, not only from sun
elevation. Handles tree canopy, overcast, tunnels, the garage, and full sun
(boost to 100 %). Sun elevation stays as the fallback when the sensor is
dead.
- **Seen in:** AiM MXm has an ambient light sensor (competitors §1);
  Motoscope Pro sets brightness automatically for direct sunlight
  (competitors §33).
- **Hardware:** Vishay VEML7700, [Adafruit 4162](https://www.adafruit.com/product/4162)
  $4.95, 0–120 klux. Address 0x10 and ~45 µA **(unverified; not on the
  page)**. Read at 2–5 Hz, 2 bytes. Mount it in the pod or under the
  sunshade's lip, facing the sky.
- **Effort:** S.
- **Conflicts:** none. The lux value goes in a slot; `keeper` turns it into
  `Deps::backlight_pct`; `ctrl` stays the only PCA9955B writer.
- **Value:** 3.

### 8. Rotary encoder or 5-way switch on the pod's spare pins
**Name** — A second input set with no new chip: a 5-way navigation switch
(up/down/left/right/press) or a detented encoder wired straight to spare
GPB pins. Scroll menus, zoom the map, pick a waypoint, set the lap delta
reference — faster than five buttons.
- **Seen in:** Beeline Moto II's RockerTop glove buttons (competitors §49);
  ICO Rallye MAX-G 3-button remote (competitors §42).
- **Hardware:** current hardware (pod MCP23017). Parts: a sealed 5-way
  switch or a 24-detent encoder, ~$1–3. The 200 Hz poll catches one encoder
  edge per sample, so about 2 revolutions per second at most (24 detents ×
  4 edges = 96 edges per turn). That is enough for menu use. A 5-way switch
  has no speed limit.
- **Effort:** S.
- **Conflicts:** shares GPB pins with idea 1. Count pins: 4 switch inputs +
  2 flasher outputs + 5 five-way pins = 11. That is exactly the spare count;
  the encoder (3 pins) only fits if something else gives way.
- **Value:** 3.

### 9. Smart I2C encoder or joystick (when pins run out)
**Name** — Same use as idea 8, but the knob counts on its own chip, so no
turns are lost between polls and no pod pins are used.
- **Seen in:** maker parts only.
- **Hardware:**
  - [Adafruit 4991](https://www.adafruit.com/product/4991) seesaw encoder
    board, $5.95 ($7.95 with encoder, 5880), 0x36–0x3D. Polled works; INT
    is optional.
  - [SparkFun Qwiic Twist 15083](https://www.sparkfun.com/products/15083)
    $25.50, 0x3F (0x3E by jumper), 2.8 mA LED off, **40.6 mA with the LED at
    100 %**: keep the LED dim or it blows the budget.
  - [SparkFun Qwiic Joystick 15168](https://www.sparkfun.com/products/15168)
    $12.50, default **0x20, the same as the pod's MCP23017**. Re-address it
    on the bench before it touches the bike bus.
  - Seesaw chips need a short pause between the register write and the
    read **(unverified figure)**; do the write in one poll slot and the read
    in the next.
- **Effort:** S.
- **Conflicts:** the Joystick address clash. Otherwise none.
- **Value:** 3 (2 if idea 8 fits).

### 10. Handlebar tell-tale LEDs (turn, high beam, warning, nav arrow)
**Name** — A few bright single LEDs in the pod in line of sight: green
arrows for the turn signals, blue for high beam, amber for a warning. They
stay readable in sun when the TFT shows another screen.
- **Seen in:** Motoscope Pro indicator lights (competitors §33); Trail Tech
  Vapor's LEDs blink at the shift point and on over-temperature
  (competitors §29).
- **Hardware, three routes:**
  1. **Current hardware:** PCA9955B OUT11–OUT15 are spare but unrouted.
     Bodge wires on the HTSSOP pins give five constant-current channels on
     the board — only usable if the LEDs sit on the dash, not the pod.
  2. **Pod MCP23017 outputs** (with idea 1's pins), 3 LEDs at ~5 mA each.
  3. A small LED driver on I2C0: NXP PCA9633 (4 channel), ISSI IS31FL3193
     (3 channel) or TI LP5562 (4 channel) **(addresses, prices and boards
     not verified)**.
  A 13×9 RGB matrix ([Adafruit 5201 IS31FL3741](https://www.adafruit.com/product/5201),
  $14.95, 117 LEDs at ~4 mA, up to ~40 mA per cathode, 5 V advised) could
  draw nav arrows on the bar. Its 2 mm LEDs are unlikely to be sunlight
  readable **(unverified)**, and it would need its own 5 V.
- **Effort:** S (routes 1–2), M (route 3 or the matrix).
- **Conflicts:** current budget: three tell-tales at 5 mA fit; the matrix
  does not. Pod LEDs get a new writer in `input`; screen tell-tales stay
  pure functions of the Frame.
- **Value:** 3.

### 11. Fork travel and sag from a time-of-flight sensor under the fender
**Name** — On a dirt bike the front fender bolts to the lower triple clamp
**(unverified for the 2023 CRF250F; check)**. A ToF sensor under the fender
looking down at the tyre then reads fork compression directly. Uses: a
guided sag check in the garage (free sag, rider sag); fork travel as a
blackbox column for RaceRender (bottoming on jump landings, next to landing
g). A second sensor under the rear fender looking at the tyre gives rear
travel, wired to the K-line adapter under the seat (the C6 has I2C) and sent
over ESP-NOW.
- **Seen in:** no competitor sources were found before the search budget
  ran out. Commercial suspension loggers usually use linear potentiometers
  **(unverified)**. Sensor facts: [ST VL53L1X](https://st.com/en/product/vl53l1x.html),
  [SparkFun guide](https://learn.sparkfun.com/tutorials/qwiic-distance-sensor-vl53l1x-hookup-guide/all).
- **Hardware:** ST VL53L1X, 0x29 (re-addressable in software), up to 4 m,
  27° FoV, 50 Hz max, 400 kHz I2C, 20 mW at 10 Hz (~6 mA at 3.3 V).
  Short mode reaches ~1.3 m with better ambient-light immunity.
  [Adafruit 3967](https://www.adafruit.com/products/3967),
  [SparkFun 14722](https://sparkfun.com/products/14722). The VL53L4CD
  (short range) fits the 5–30 cm gap better. Polled data-ready works.
- **Effort:** M.
- **Conflicts:** 50 Hz × ~10 bytes ≈ 5 % bus, acceptable. **Limits:** 50 Hz
  is slow for suspension (fine for sag and for bottoming events, poor for
  damping analysis); mud on the window will kill it; the cable to the
  fender is longer than the pod run (consider idea 12).
- **Value:** 3.

### 12. Differential I2C extender for the long runs
**Name** — Make the pod cable (and a fender or tail run) immune to rise-time
and noise trouble, and possibly let I2C0 run faster than 100 kHz, which
gives back bus time for ideas 5, 7 and 11.
- **Seen in:** maker part.
- **Hardware:** NXP PCA9615.
  [SparkFun QwiicBus EndPoint COM-16988](https://www.sparkfun.com/products/14589)
  $14.95 each (two needed: one inside the dash at CN1, one in the pod).
  Tested to 200 ft. I2C side 2.3–5.5 V. Current draw **not stated**.
  The board-side unit needs room inside the dash case.
- **Effort:** S (hardware), plus a re-test of the bus speed.
- **Conflicts:** uses some of the polyfuse budget (two buffers). Changing
  the I2C0 clock means updating `docs` and the pod driver's 100 kHz
  assumption (the `recover_bus` timing too).
- **Value:** 2 (an enabler).

### 13. TCA9548A multiplexer for duplicate addresses and fault isolation
**Name** — Lets two DRV2605L (left and right grip, both fixed at 0x5A) share
the bus. It also isolates branches, so a shorted remote sensor cannot take
the pod down.
- **Seen in:** SparkFun names a mux as the way to use several joysticks
  ([Qwiic Joystick page](https://www.sparkfun.com/products/15168)).
- **Hardware:** TI TCA9548A, 0x70–0x77, about $7 on Adafruit **(price
  unverified)**. One extra 1-byte write per channel switch.
- **Effort:** S.
- **Conflicts:** the pod must stay on the trunk or on a channel that is
  never switched away during its 5 ms slot.
- **Value:** 2 (an enabler).

### 14. Kill-switch and stall logic (extension of 1)
**Name** — With the run/stop switch read (idea 1): tell a stall (rpm → 0,
switch at RUN, in gear) from a rider stop. Count stalls per ride, show
"STALL — neutral/clutch" with the gear, and log a `Stall` event. Trail riders
stall on climbs; this makes it visible in the ride summary.
- **Seen in:** not found in competitors (search budget ran out).
- **Hardware:** idea 1.
- **Effort:** S.
- **Conflicts:** none.
- **Value:** 3.

### 15. Brake-point overlay and lap analysis (extension of 1)
**Name** — The brake switch columns from idea 1 put brake markers on the
RaceRender overlay and in the in-browser lap analysis (braking points per
corner, brake-on time per lap). For the go-kart track and practice loops.
- **Seen in:** race loggers log brake channels through digital inputs (AiM
  MXm digital inputs, competitors §1).
- **Hardware:** idea 1.
- **Effort:** S.
- **Conflicts:** appended blackbox columns only.
- **Value:** 3.

### 16. Proximity wake or "glove wave" (low priority)
**Name** — Raise the backlight from night dim when a hand comes near the
pod, or flip a page with a wave, with no button.
- **Seen in:** maker parts only.
- **Hardware:** Vishay VCNL4040, [Adafruit 4161](https://www.adafruit.com/product/4161)
  $5.95, 0–200 mm proximity, also a lux sensor (could replace idea 7's).
  Address 0x60 **(unverified)**, the same as the ATECC608. APDS-9960
  gesture, [Adafruit 3595](https://www.adafruit.com/product/3595) $7.50,
  proximity only "a few centimeters".
- **Effort:** S.
- **Conflicts:** none on the bus. Infrared proximity and gesture are likely
  unreliable in direct sun and under mud **(unverified)**.
- **Value:** 2.

### 17. Pod buzzer for parked alerts (low priority)
**Name** — A beep at key-on self-test, for "key left on, engine off 10 min",
or on a parked tip-over. Useless at speed under a helmet.
- **Seen in:** Indimate's audible ticks (idea 2's sources), sent to the
  helmet instead.
- **Hardware:** [SparkFun Qwiic Buzzer BOB-24474](https://www.sparkfun.com/products/24474)
  $10.50, 0x34, **~95 mA at full volume**: needs its own feed or a low
  volume.
- **Effort:** S.
- **Conflicts:** blows the polyfuse budget at full volume.
  A parked alarm needs the dash powered with the key off, which it is not.
  Sending a sound to the phone (the BLE link exists) reaches the helmet
  better.
- **Value:** 2.

## Rejected or weak

- **Capacitive buttons (MPR121, CAP1188).** [Adafruit 1982](https://www.adafruit.com/product/1982),
  $7.95, 0x5A–0x5D (0x5A clashes with the DRV2605L). The product page says
  nothing about gloves or water. Rain, mud and thick gloves make capacitive
  pads a poor primary control on a dirt bike. Value 1.
- **Secure element (ATECC608).** [Adafruit 4314](https://www.adafruit.com/product/4314),
  $4.95, fixed 0x60. Secure boot and flash encryption are off by decision,
  and ESP-NOW and BLE already have their own pairing and encryption. The
  only real use would be pod or adapter authentication. Value 1.

## Address map (I2C0)

| Addr | Device | Note |
|---|---|---|
| 0x10 | VEML7700 | (unverified) |
| 0x20 | MCP23017 pod | existing |
| 0x20 | Qwiic Joystick default | **clash**: re-address first |
| 0x29 | VL53L1X | re-addressable |
| 0x32 | RV-8803 RTC | |
| 0x34 | Qwiic Buzzer | |
| 0x36–0x3D | seesaw encoder | |
| 0x3E/0x3F | Qwiic Twist | |
| 0x50–0x57 | MB85RC256V FRAM | |
| 0x5A | DRV2605L | **clash** with MPR121 default |
| 0x60 | ATECC608, VCNL4040 | **clash** (VCNL address unverified) |
| 0x70–0x77 | TCA9548A | |

## Bus and current budget (ideas 1, 4, 5, 6, 7, 11 together)

| Item | Bus per second at 100 kHz | 3.3 V current from CN1 |
|---|---|---|
| Pod poll, ports A+B, 200 Hz | ~108 ms (10.8 %) | MCP23017 ~1 mA |
| FRAM 64 B/s | ~6 ms | <0.2 mA |
| RTC 1/min + boot | <1 ms | ~0 |
| VEML7700 5 Hz | ~3 ms | <0.1 mA (unverified) |
| VL53L1X 50 Hz | ~50 ms | ~6 mA |
| DRV2605L cue | <1 ms | 0.5 mA logic; **motor from own 5 V** |
| **Total** | **~17 %** | **~8 mA** of the 30–40 mA |

## Top 5

1. **Bike switch states on the pod's spare pins** (idea 1): tell-tales, brake columns, no new chip — wire it into the new harness now.
2. **FRAM journal** (idea 5): odometer and trips saved every second without breaking the no-flash-while-moving rule; $10, 0x50.
3. **Battery-backed RTC** (idea 6): correct clock and log time before GPS fix, calendar service dates; RV-8803 at 0x32, $21.
4. **Turn-signal reminder, then dash-as-flasher with self-cancel** (ideas 2–3): street-legal need; the flasher needs a hardware fail-safe.
5. **Haptic cues via DRV2605L** (idea 4): silent shift and turn cues through the glove; needs its own 5 V and a bike test to prove it can be felt over engine vibration.
