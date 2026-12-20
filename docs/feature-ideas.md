# Feature ideas for the road: research, December 2026

New features for the dash, ranked for **street riding** on the street-legal
CRF250F. Each idea says what it is, who has it, what hardware it needs, the
effort, and any conflict with the rules in `CLAUDE.md`.

**Read this first.**

- **Scope.** Timothy asked for road features: commuting, highway, traffic,
  navigation, weather, safety, legal needs, theft. Trail, enduro, track and
  stunt ideas are cut to a list of names at the end (§9). Their full write-ups
  are in `docs/research/feature-ideas-raw/`.
- **Method.** 15 research agents searched in parallel, one angle each:
  race dashes, off-road and rally, navigation units and OEM TFTs, coaching,
  street-legal and maintenance, three I2C angles (environment, engine,
  interface chips), radio, IMU algorithms, safety, DIY projects, the phone
  app, fun and display, logging and video. They started from
  `docs/competitors.md`. Their raw notes (about 270 ideas, with every link)
  are in `docs/research/feature-ideas-raw/`, with the brief they got
  (`context.md`).
- **Not every fact is checked.** The agents shared one web-search budget and
  it ran out partway through. A fact marked *(unverified)* came from general
  knowledge, not from a page that was opened. Check part numbers, addresses
  and currents against the vendor page before buying.
- **Nothing here is built.** Ideas already in `features.md` are left out.
  Where an idea extends a built feature, it says so.
- **Effort:** S = days, M = 1–3 weeks, L = more. **Value** is 1–5 for road
  use on this bike.

## Contents

1. Facts that shape every idea
2. Top 10 for the road
3. Tier 1: small work, big gain
4. Tier 2: worth doing
5. Tier 3: nice to have
6. The output problem: signals, hazards, heated grips
7. Parts list and the I2C0 address map
8. Do not build
9. Trail and track ideas held back
10. Sources

---

## 1. Facts that shape every idea

**The pod has 11 spare pins.** The handlebar pod's MCP23017 (0x20) uses only
GPA3..7 for the buttons. GPA0..2 and GPB0..7 are free
(`components/drivers/src/pod.cpp`). The pod is already read at 200 Hz, so a
switch input on a spare pin costs one more byte per read (about 90 µs), with
no new chip and no new address. This is the cheapest new hardware on the
bike. Wire it into the new harness while the harness is being remade.

**12 V never touches the pod board.** Every bike-switch input (turn signal,
brake, high beam) goes through an optocoupler (PC817 class, about $0.10) or a
clamped divider. An opto is better on a bike: ground offsets and load-dump
spikes.

**CN1 power is small, but an auxiliary line is allowed.** CN1's 3.3 V goes
through F2, a 50 mA-hold polyfuse, so about 30–40 mA is spare for logic.
Timothy can run a separate 2, 5 or 10 A fused line from the battery for
anything that needs more (haptic motors, heated grips, relays, a radar, a
GNSS module with a big antenna). Rules for that line:

1. Take it from **key-switched** 12 V, through a relay or the key circuit.
   An always-on device can back-power the dash through the I2C pull-ups
   while the dash is off.
2. Put a 12 V to 5 V or 3.3 V buck converter at the device.
3. Join the grounds at one point. Do not let load current return through
   CN1's ground wire.
4. Keep SDA and SCL at **3.3 V**. Cut the pull-ups on any breakout fed from
   5 V (Adafruit boards pull up to their own supply), or put a buffer
   between, such as a TCA4307 hot-swap buffer or a PCA9615 differential
   extender.

**I2C0 is 100 kHz and polled.** No interrupt line. A new device is read by
the `input` task, one short transaction in each 5 ms gap between pod reads.
Every I2C idea below fits this. With all of Tier 1 and 2 fitted, the bus goes
from about 10% to about 17–25% busy.

**The dash is off when the key is off.** It runs from switched VIN and the
IMU's interrupt pin is not wired. A live theft alarm is not possible on this
board. What works is a check at the next key-on (§3.9).

**The radio has limits.** `CONFIG_BT_NIMBLE_MAX_CONNECTIONS=2` (phone and
watch). A GoPro, radar or BLE remote needs a third slot; the C6 allows up to
6. Bonds outside the 60 s phone pairing window are deleted, so a camera needs
its own bond path. ESP-NOW listens on channel 6, so the dash must never join
another Wi-Fi network (a GoPro's or a home network) without losing the ECU
link. The C6 has no Bluetooth Classic, so it cannot send audio to a helmet
intercom; the phone must speak for it.

**The phone's GPS is probably 1 Hz too.** Android phones give about one fix
a second whatever the app asks for *(S26 rate unverified)*. The phone fix
helps as a second source, not as a faster one.

**Arkansas law.** Ark. Code §27-20-104 requires headlight, tail lamp, red
reflector, brakes, horn and muffler; §27-36-216 requires turn signals on a
motorcycle built after 27 July 2011. The registration affidavit adds
mirrors. **No law asks for a speedometer, odometer or dash indicators.** The
dash's road value is the indicators, the reminders and the odometer Honda's
schedule needs.

---

## 2. Top 10 for the road

| # | Idea | Hardware | Effort | Value |
|---|---|---|---|---|
| 1 | Turn, high-beam and brake tell-tales from the pod's spare pins (§3.1) | optos + pod pins | S | 5 |
| 2 | Signal-left-on warning from yaw and distance (§3.2) | current + §3.1 | S | 5 |
| 3 | Fuel log, real mpg, range and low-fuel alert (§3.3) | current + K-line adapter | M | 5 |
| 4 | Voice prompts in the helmet through the phone (§3.4) | current + phone app | S–M | 5 |
| 5 | Honda's full service schedule by miles, hours and months (§3.5) | current | M | 5 |
| 6 | GoPro as a dashcam: auto record, clock sync, mark button (§4.1) | current (BLE) | M | 4 |
| 7 | Auto-brightness from a light sensor, plus a glare mode (§3.6) | VEML7700, $5 | S | 4 |
| 8 | Engine heat warning in traffic for the air-cooled engine (§3.7) | K-line adapter | S | 4 |
| 9 | Rain ahead and weather alerts from the phone (§4.2) | phone app | M | 4 |
| 10 | Phone-left-behind alert: crash SOS is off (§3.8) | current | S | 4 |

---

## 3. Tier 1: small work, big gain

### 3.1 Bike switch states and tell-tales from the pod's spare pins
**Status (2.35): logic built, not wired** (`core/telltale`, `features.md`
§37). No hardware, no screen.
Read left and right turn signals, high beam, front and rear brake, horn and
(if fitted) the side-stand switch on the pod's spare MCP23017 pins. The dash
shows green arrows, a blue high-beam symbol and a brake symbol, and logs
them.
- **Seen in:** Motogadget Motoscope Pro, four indicator lights assignable to
  inputs ([J&P Cycles](https://www.jpcycles.com/product/motogadget-motoscope-pro-2-plug-ride-instruments-f));
  Koso RX-4 and Daytona Velona indicator lamps (`competitors.md` §32, §35).
  The Baja Designs ($459.95) and Tusk ($182.99) dual-sport kits add signals,
  horn and brake switches but **no dash indicators**
  ([Baja Designs](https://www.revzilla.com/motorcycle/baja-designs-dual-sport-kit-for-electric-start),
  [Tusk](https://adventurepartsllc.com/products/tusk-motorcycle-enduro-lighting-kit-honda-crf250f-x-crf450x-2004-2025)).
- **Hardware:** current hardware. One PC817 opto per 12 V input, about $1
  each with resistors. Set IODIRB to inputs and read GPIOA+GPIOB in one
  burst.
- **Blackbox:** append `TurnLeft`, `TurnRight`, `HighBeam`, `BrakeFront`,
  `BrakeRear` (0/1). RaceRender then shows braking over the video.
- **Effort:** S firmware, S for a small opto board in the pod.
- **Conflicts:** none. `refresh_config()` after a pod brown-out must also
  set port B. Signals flash at about 1.5 Hz, far below the 200 Hz read.
- **Value:** 5.

### 3.2 "Signal left on" warning
**Status (2.35): logic built, not wired** (`core::telltale::SignalReminder`).
If a turn signal still flashes after the turn, warn on screen and pulse a
lamp. Rule from Zero's patent: from switch-on, add up distance and yaw. Yaw
over about 45° means a turn: warn after 100 m. Less yaw means a lane change:
warn after 800 m. Add a moving fail-safe of 14 s, as the Smart Turn System
uses. A forgotten signal is a classic new-road-rider mistake.
- **Seen in:** Zero Motorcycles patent
  [US11970179](https://patents.google.com/patent/US11970179); Smart Turn
  System, 14 s fail-safe ([webBikeWorld](https://www.webbikeworld.com/smart-turn-system-review/));
  Motogadget mo.unit blue, off after 50 m
  ([docs](https://motogadget.helpscoutdocs.com/article/281-mo-unit-flasher-function));
  Indimate, a reminder box that ticks in the helmet, about $70
  ([RideApart](https://www.rideapart.com/news/560418/indimate-turn-signal-reminder/)).
- **Hardware:** current hardware + §3.1.
- **Effort:** S. Pure `core/` logic with a host test.
- **Conflicts:** the lamp pulse is a pattern request to `ctrl`, the lamps'
  only writer. A warning only, not an auto-cancel (see §6 for that).
- **Value:** 5.

### 3.3 Fuel log, real mpg, range and a low-fuel alert (extends the fuel estimate)
**Status (2.35): built** (`core/fuel`, `features.md` §17.1). Waits on the
K-line adapter's firmware to count from the ECU; `logs/fuel.csv` is not
written yet.
A FUELED action (long press, or the phone app) zeroes fuel used. Fuel used
comes from the ECU's injector pulse width × rpm × injector flow, not from the
idle/WOT guess. The dash shows mpg for this tank, miles of range left and a
green/amber/red fuel symbol, and warns at a rider-set range. Each fill goes
to `logs/fuel.csv` (date, odometer, hours, place, gallons the dash counted).
Gallons actually pumped, entered later on the web page or the app, calibrate
the flow constant. This removes both reasons `features.md` §33 gives for
having no low-fuel alert. The tank holds about 1.6 gal, so range matters on a
road loop.
- **Seen in:** Garmin zūmo fuel tracking with a low-fuel warning at a set
  distance ([manual](https://www8.garmin.com/manuals/webhelp/zumo395/EN-US/GUID-5C107F8C-9237-4FA7-98F2-1E4EC6997683.html));
  Yamaha Y-Connect fuel consumption by day and month
  ([Yamaha](https://global.yamaha-motor.com/business/mc/connectivity/yconnect/sccu.html));
  Kawasaki Rideology range and average consumption
  ([bike-urious](https://www.bike-urious.com/tech-review-kawasakis-rideology-app/)).
- **Hardware:** current hardware + the K-line adapter's injector data. It
  falls back to today's model with no adapter.
- **Extension:** compare range with the distance to the nearest fuel (built)
  or along the active route: "Fuel: 18 mi left, next station 15 mi".
- **Effort:** M.
- **Conflicts:** tank-used saves at key-off, as the odometer does. A new
  Feed tag for pumped gallons goes in `radio-and-updates.md` §11.1.
- **Value:** 5.

### 3.4 Voice prompts in the helmet, spoken by the phone
The dash has no speaker and the C6 has no Bluetooth Classic. So the dash
sends a short line over BLE and the phone app speaks it through the intercom,
ducking the music: the next turn ("left on Main in 300 feet"), speed limit
drops, over-limit, rain ahead, low fuel, signal left on, battery not
charging. Eyes stay on the road.
- **Seen in:** Honda RoadSync voice guidance
  ([Honda](https://powersports.honda.com/technology/honda-roadsync));
  KTMconnect turn-by-turn with voice warnings
  ([KTM](https://www.ktm.com/en-qa/tech-guide/ktmconnect-street-features.html));
  Ducati DMS voice to the helmet
  ([Ducati](https://www.ducati.com/ww/en/app-ducati/ducatilink/dms));
  Beeline Moto II spoken alerts ([Beeline](https://beeline.co/pages/moto-ii)).
- **Hardware:** current hardware. The intercom pairs with the phone.
- **Work:** new Ctrl line `V <prio 0..2> <text>`. The dash builds the words,
  so routing logic stays in firmware. The app uses Android TextToSpeech with
  navigation audio focus, drops lines older than 5 s and lets priority 2
  cut in. CONFIG → Phone → Voice per category. Rate limit 1 line per 3 s.
  Check the free letter against `parseCtrl` first.
- **Effort:** S link and app, M with every category wired.
- **Conflicts:** none. Ctrl notifications run on core 1.
- **Value:** 5.

### 3.5 Honda's full service schedule (extends the service reminder)
Replace the single engine-hours interval with a list of items, each due by
miles, hours or months, whichever comes first, preloaded from the CRF250F
manual. The stock bike has no odometer, so only the dash can follow Honda's
mileage schedule. Road miles also wear the chain and knobby tyres fast.
- **Defaults** (from the 2021 owner's manual; a tool read the PDF table, so
  check page 43 before hard-coding): first service at 100 mi / 1 month; oil,
  oil filter, valve clearance, air cleaner, spark plug, idle every 600 mi /
  6 months; chain lube every 300 mi / 3 months; spark arrester 1,000 mi /
  100 h; brake fluid 2 years; fuel filter 4,800 mi
  ([manual](https://cdn.powersports.honda.com/documentum/MWOM/ml.remawmom.2021_31k99q20_crf250f.pdf)).
- **Add-ons:** per-tyre miles since fitted; registration and insurance renewal
  dates; "done" by pod or web page, with history in `logs/service.csv`;
  chain 41-pin length (wear limit 638 mm) recorded on the web page.
- **Seen in:** Y-Connect oil change by mileage and days elapsed (Yamaha link
  above); My Triumph time or distance to service
  ([App Store](https://apps.apple.com/app/my-triumph/id1470040586)); MotoMind
  Honda defaults by hours or date ([App Store](https://apps.apple.com/ca/app/id6759178145)).
- **Hardware:** current hardware. Months come from the GPS or phone date (or
  the RTC in §4.6).
- **Effort:** M.
- **Conflicts:** CONFIG keys are permanent: append new ones. "Done" writes
  NVS only when parked.
- **Value:** 5.

### 3.6 Auto-brightness from a light sensor, plus a glare mode (extends night dimming)
Set the backlight from measured light, not only sun elevation. It reacts to
overpasses, tunnels, parking garages, overcast and dusk in under a second.
A one-gesture **glare mode** sets the backlight to 100%, a high-contrast
palette and a big-digit screen (speed, gear, one alert). Add a ctest that
checks every theme colour pair for at least 4.5:1 contrast.
- **Seen in:** AiM MXm has an ambient light sensor (`competitors.md` §1);
  Motoscope Pro sets brightness for direct sun (§33); KTM's stripped-down TFT
  view ([KTM](https://www.ktm.com/pt-br/tech-guide/tft.html)); contrast rule
  from [game accessibility guidelines](https://gameaccessibilityguidelines.com/provide-high-contrast-between-text-ui-and-background).
- **Hardware:** Vishay VEML7700, I2C 0x10, about 45 µA, read at 2–5 Hz.
  [Adafruit 4162](https://www.adafruit.com/product/4162) $4.95 or
  [SparkFun SEN-29211](https://www.sparkfun.com/sparkfun-ambient-light-sensor-veml7700-qwiic.html)
  $6.95. Mount it on top of the pod, facing up.
- **Effort:** S.
- **Conflicts:** none if the level goes `keeper` → `Deps::backlight_pct` →
  `ctrl`. Add hysteresis so a shadow does not flicker the screen.
- **Value:** 4.

### 3.7 Engine heat warning in traffic (air-cooled, no fan)
The CRF250F has no radiator and no fan. At a long red light or in stop-start
traffic, an air-cooled engine heats fast. Use the ECU engine temperature from
the K-line adapter: show a rising-heat trend, warn at a set temperature, and
say "HOT: idle time 4 min". Add a cold-engine note too (lower shift-light rpm
until warm).
- **Seen in:** alarm thresholds per channel on AiM, Alfano, MoTeC and
  PZRacing dashes (raw notes 01, idea 10); Trail Tech Vapor blinks on
  over-temperature (`competitors.md` §29).
- **Hardware:** K-line adapter (needs its firmware). Optional: a
  cylinder-head thermocouple washer under the plug + MCP9600 amplifier
  (I2C 0x60–0x67, about $16, max 100 kHz, which suits I2C0) for a direct
  reading. Check the plug thread before buying the washer.
- **Effort:** S once the adapter runs.
- **Conflicts:** the ECU temperature ranges are guesses until a logged ride.
  A lamp warning goes through `ctrl`.
- **Value:** 4.

### 3.8 Phone-left-behind alert
If the phone was linked this power-on and the link drops, and the bike then
rides above 10 mph for 30 s, show "PHONE LEFT?". It catches a phone left on
a tailgate or a counter. It also tells the rider that crash SOS, which needs
the phone, is off.
- **Seen in:** BLE proximity alarms in hobby projects
  ([Circuit Digest](https://circuitdigest.com/microcontroller-projects/ble-based-proximity-control-using-esp32));
  no competitor dash has it.
- **Hardware:** current hardware.
- **Effort:** S.
- **Conflicts:** none. It must not fire when no phone was linked.
- **Value:** 4.

### 3.9 Find my bike, and "moved or tipped while parked"
At key-off, send the last good fix to the phone app, which offers walking
directions back to the bike (a big lot, a festival, a new town). At key-off
also save the fix and the gravity vector with the odometer save. At the next
key-on, compare: "Bike moved 1.4 mi while off" or "Bike was knocked over".
- **Seen in:** Yamaha Y-Connect last parking location
  ([Yamaha](https://global.yamaha-motor.com/business/mc/connectivity/yconnect/sccu.html));
  Chigee AIO-6 LTE bike location
  ([Bennetts](https://www.bennetts.co.uk/bikesocial/reviews/products/motorcycle-technology/chigee-aio-6-review-lte-max-carplay-android-auto)).
- **Hardware:** current hardware.
- **Effort:** S.
- **Conflicts:** the key-off window is short. Send the BLE line first, and
  also when parked for 60 s, not only at VIN cut. Check the extra bytes fit
  in the existing key-off NVS write.
- **Value:** 3. For a live alarm, hide a commercial AirTag or Google-network
  tag on the bike; a Find My clone on the dash cannot work because the dash
  is off when parked.

### 3.10 Air temperature with ice and fog warnings
An air sensor in the pod gives an air-temperature tile, "ICE?" at 37 °F
(3 °C) or below, and a fog-risk note when air minus dew point is under about
4 °F. Shaded valleys and bridges freeze first on early winter rides. The
same sensor drives the heated grips in §6.
- **Seen in:** Trail Tech Voyager Pro shows ambient temperature
  (`competitors.md` §27); car ice warnings at about 3–4 °C *(unverified)*.
- **Hardware:** Sensirion SHT45 (choose the PTFE-membrane version), I2C 0x44,
  µA average. Write the measure command in one slot, read 6 bytes about 9 ms
  later in another. Keep it out of the sun and away from the rider's hand.
  Mark it stale after 60 s stopped (engine heat soaks it). No-hardware
  fallback: the ECU intake-air temperature above 20 mph.
- **Effort:** S.
- **Conflicts:** use only the lowest SHT45 heater setting; the highest draws
  about 60 mA *(unverified)*.
- **Value:** 3 (4 if he rides through winter).

---

## 4. Tier 2: worth doing

### 4.1 GoPro as a dashcam: auto record, clock sync, HiLights, mark button
The dash pairs with a GoPro (Hero 9 or newer) over BLE. It starts recording
when the bike moves and stops after parking. It sets the camera's clock from
GPS UTC on every connect, so video and blackbox line up without RaceRender's
manual sync. It shows a REC dot and warns "NOT RECORDING". A **mark button**
(a spare pod pin or a chord) adds a HiLight, a `Mark` blackbox column and an
`_evt` line: after a near miss, the clip is easy to find. On a hard brake
over 0.8 g or a crash hit, the dash also writes the 60 s before and 30 s
after to `incidents/<time>.csv` from a PSRAM ring.
- **Seen in:** Open GoPro BLE spec: Set Shutter, Set Local Date Time, Keep
  Alive every 3 s, service 0xFEA6, one client at a time
  ([control](https://gopro.github.io/OpenGoPro/docs/ble/control),
  [HiLights](https://gopro.github.io/OpenGoPro/docs/ble/hilights),
  [FAQ](https://gopro.github.io/OpenGoPro/faq)); I2M Chrome Pro 2 starts a
  GoPro with its data (`competitors.md` §7); My Triumph GoPro control
  ([App Store](https://apps.apple.com/app/my-triumph/id1470040586)); Chigee
  AIO-6 dashcam with braking overlays (`competitors.md` §50).
- **Hardware:** current hardware (C6 as BLE central).
- **Effort:** M (S for the mark button alone).
- **Conflicts:** needs a third BLE connection and its own bond path. Use BLE
  only: GoPro Wi-Fi would pull the station off channel 6. The incident ring
  costs about 0.6 MB of PSRAM. SD writes stay on core 1.
- **Value:** 4.

### 4.2 Rain ahead, weather and severe-weather alerts from the phone
The app polls a forecast for the bike's position and points along the active
route every 10 min, plus National Weather Service alerts. The dash shows air
temperature, gusts and "Rain in 25 min" or "Rain on route at mile 14", and
"FLASH FLOOD WARNING until 6:15 PM". A rider on an unfaired 250 wants this
before leaving the gas station.
- **Seen in:** Honda RoadSync weather at current location or destination
  ([Honda FAQ](https://global.honda/en/voice-control-system/en-top/faq.html));
  Garmin Tread app weather ([App Store](https://apps.apple.com/us/app/tread/id1518331465));
  MotoMeteo rain along the route ([App Store](https://apps.apple.com/app/id6757950324));
  REVER weather hazard alerts
  ([CRA](https://cra.com/rever-and-charles-river-analytics-introduces-first-of-its-kind-in-app-safety-capabilities-for-motorcycle-riders/)).
  Data: [Open-Meteo](https://open-meteo.com/en/docs), no key for
  non-commercial use, 15-minute rain data in North America.
- **Hardware:** current hardware (phone LTE).
- **Work:** new Feed tag `M` with temperature, gust, rain in the next 60 min,
  minutes to rain and a weather code. While routing, the dash sends up to 5
  points ahead on Ctrl. Numbers only, no radar picture.
- **Effort:** M.
- **Conflicts:** none. Show the forecast's age; the weather tile is a small
  widget.
- **Value:** 4.

### 4.3 10–25 Hz GNSS on CN1 (fixes the stuck 1 Hz GPS without rework)
A u-blox M10 receiver in the pod, on I2C0. At 1 Hz the bike moves 25 m
between fixes at 55 mph. Faster fixes sharpen turn timing, off-route
detection, the speed-limit road match and the map. The pod also gives the
antenna a clear sky view.
- **Seen in:** every current lap timer runs 10–50 Hz (AiM Solo 2 25 Hz,
  [AiM](https://www.aimshop.com/products/aim-solo-2-gps-motocross-track-day-lap-timer));
  RaceBox Micro 25 Hz over BLE, about 25 mA, $129
  ([RaceBox](https://racebox.pro/products/racebox-micro/tech-specs)).
- **Hardware:** SAM-M10Q or MAX-M10S breakout (SparkFun, about $45–60
  *(unverified)*), I2C 0x42, about 10–25 mA *(unverified)*, so fine on CN1
  or on the aux line. Turn off NMEA, output only UBX-NAV-PVT. Read the
  bytes-available register, then the stream in 16–24 byte chunks between pod
  reads. At 10 Hz that is about 12% of the bus.
- **Alternative:** a RaceBox Micro on the aux line under the seat, over BLE
  (needs a BLE slot).
- **Effort:** M.
- **Conflicts:** bus sharing with the pod is the real work. No PPS; reuse
  `core/fixtime` with UBX time.
- **Value:** 4.

### 4.4 Map hazard alerts beyond curves (extends pace notes and speed limit)
The map builder also extracts OSM rail crossings, school areas, stop signs,
animal-crossing signs, fixed speed cameras and the next lower speed limit on
the route. The dash warns 150–300 m ahead: "RAIL X-ING", "SCHOOL", "LIMIT 35
AHEAD". Back roads in Benton County have rail crossings and deer.
- **Seen in:** Garmin rider alerts for school zones, limit reductions, rail
  and animal crossings, curves, fatigue
  ([Garmin manual](https://www8.garmin.com/manuals/webhelp/zumo595/EN-US/GUID-EEB783D7-1CEE-47C0-AE49-2380869F02F8.html));
  KTMconnect safety alerts
  ([KTM](https://www.ktm.com/en-qa/tech-guide/ktmconnect-street-features.html)).
- **Hardware:** current hardware (SD map, GPS).
- **Effort:** M (map format change, matcher, tests).
- **Conflicts:** keep old maps readable. OSM coverage of these tags in NW
  Arkansas is uneven *(unverified)*.
- **Value:** 3. Pair it with voice prompts (§3.4).

### 4.5 FRAM journal: odometer and trips saved every second, no flash writes
Write odometer, trips, engine hours, fuel used and top speed to FRAM once a
second while riding. FRAM is not flash, so the "no NVS write while moving"
rule holds, and a crash or a pulled fuse costs at most 1 s of distance
instead of the whole ride. It also stops relying on the untested power-fail
save (`bringup.md` §8.1).
- **Seen in:** no dash advertises it; part facts from
  [Adafruit 1895](https://www.adafruit.com/products/1895) and the
  [MB85RC256V datasheet](https://www.mouser.com/datasheet/2/1113/MB85RC256V_DS501_00017_7v0_E-2329117.pdf).
- **Hardware:** Fujitsu MB85RC256V, 32 KB, $9.95, I2C 0x50–0x57, 27 µA
  standby, 10¹² writes. A 64-byte record is about 0.6% of the bus; split it
  over 4 slots.
- **Effort:** S–M.
- **Conflicts:** none with the flash rule. Trap: if the FRAM sits in the pod,
  swapping the pod changes the odometer. Keep NVS as the master, store a
  board ID in FRAM, and take the FRAM value only if it matches and is a sane
  amount ahead.
- **Value:** 4.

### 4.6 Battery-backed real-time clock
A clock that is right at key-on, before any GPS fix: the clock on screen,
log names and the `Time` column from the first row, how long the bike sat
(a true battery rest reading), and calendar dates for the service list.
- **Seen in:** clocks on the Koso RX-4 and Trail Tech Vapor and Endurance II
  (`competitors.md` §29, §30, §32).
- **Hardware:** Micro Crystal RV-8803,
  [SparkFun 16281](https://www.sparkfun.com/products/16281) $20.57, I2C 0x32,
  ±1.5 ppm, coin cell included. Read at boot and once a minute; set from GPS.
- **Effort:** S.
- **Conflicts:** none. Watch the coin cell's heat limit in summer sun.
- **Value:** 3.

### 4.7 Safety for the solo rider
Four small additions to crash SOS (`features.md` §24.3):
1. **Low-speed "bike down, not righted".** Today the detector arms only above
   10 mph. Add a second path: more than 60° off upright for 60 s, engine
   stopped, then a longer countdown. Polimi's detector uses the same two
   paths and tuned them on 850 trips
   ([paper](https://re.public.polimi.it/retrieve/e0c31c10-5add-4599-e053-1705fe0aef77/1-s2.0-S2405896319307025-main.pdf)).
   Build a replay harness in `sim/` on the 200 Hz detail logs to count
   false triggers per 100 mi. S, value 4.
2. **Richer SOS text:** direction of travel, impact size, time, heart rate
   from the watch, a resend every 10 min until "I'm OK"
   ([Specialized ANGi](https://dcrainmaker.com/2018/11/specialized-helmet-sensor.html),
   [REALRIDER](https://apps.apple.com/us/app/id1080699050)). S dash, M app,
   value 3.
3. **Ride start and finish texts, and a "back by" timer held by the phone**,
   so a dead dash still triggers it
   ([REVER LiveRIDE](https://www.advpulse.com/adv-news/rever-liveride),
   [Twiceme](https://bikerumor.com/twiceme-digital-safety-technology-now-available-on-select-smith-cycling-helmets/)).
   M, value 3.
4. **"Where am I" screen** when the SOS cannot send: big coordinates, nearest
   named road from the offline map, and "use phone Satellite SOS". The S26
   has satellite texting on Verizon and T-Mobile
   ([Samsung](https://news.samsung.com/us/samsung-expands-satellite-communication-support-to-galaxy-smartphones-in-the-u-s)).
   Whether an app's own SMS goes over satellite is *unverified*. S, value 3.
- **Hardware:** current hardware.
- **Conflicts:** a GATT change for the richer `X` message; version it.

### 4.8 Charging and load current (extends the battery monitor)
A shunt and an INA228 at the battery show charge current in and load out.
Once the headlight, signals and heated grips are fitted, the small stator may
not keep up. The dash shows amp-hours used per ride and warns when charge
current falls at the same rpm (stator or regulator failing).
- **Seen in:** [TI INA228](https://www.ti.com/product/ina228): 85 V, 20-bit,
  hardware charge counter, 16 addresses (0x40–0x4F), 640 µA.
- **Hardware:** INA228 or INA226 breakout, about $10–20 *(unverified)*, and
  a 1–2 mΩ shunt sized for the starter (or on the accessory branch only).
  It lives at the battery under the seat, so it needs a long I2C run (use a
  PCA9615 extender pair, [SparkFun QwiicBus](https://www.sparkfun.com/products/14589),
  $14.95 each) or a small ESP-NOW sensor node there.
- **Effort:** M.
- **Conflicts:** do not run raw I2C to the rear on the pod's bus.
- **Value:** 3 now, 4 once road lights are fitted.

### 4.9 Haptic cues through the glove (aux line)
A small vibration motor in the grip or pod: one pulse at the shift point, two
pulses left or three right before a nav turn, a long buzz for over-limit or
a critical alert. It works when sun washes out the screen.
- **Seen in:** Boréal smrtGRiPS turn cues for cyclists
  ([GearJunkie](https://gearjunkie.com/biking/vibrating-bike-grips-tell-you-when-to-turn)).
- **Hardware:** TI DRV2605L, I2C 0x5A (fixed), 123 built-in effects,
  [Adafruit 2305](https://www.adafruit.com/products/2305) $7.95 + ERM disc.
  The motor draws about 60–90 mA *(unverified)*: feed the board from a 5 V
  buck on the aux line and cut its pull-ups. Two grips at one address need a
  TCA9548A mux (0x70).
- **Effort:** M.
- **Conflicts:** **open risk:** nobody has shown a pulse can be felt through
  gloves over a single's vibration. Test with the engine running before
  building more.
- **Value:** 4 if it can be felt, 1 if not.

---

## 5. Tier 3: nice to have

| Idea | What | Hardware | Effort | Value |
|---|---|---|---|---|
| Remote settings over BLE | Change CONFIG from the app without the hotspot; `logic` stays the writer, `keeper` saves when parked | current | M | 3 |
| Firmware through the phone | App downloads the `.bin` and uploads over the existing hotspot (`W 1`) | current | M (app) | 3 |
| Automatic ride sync | App pulls new logs when parked and files them in a Drive folder | current | S–M (app) | 3 |
| Phone GPS as a second receiver | `Q` always on; pick the better fix; two 1 Hz sources ~0.5 s apart give ~2 Hz | current | M | 3 |
| Indirect tyre-pressure loss | Learn front/rear wheel-speed ratio after setting pressures; alert on drift ([US7333008](https://patents.google.com/patent/US7333008)). A cross-check for the BLE TPMS | current | M | 3 |
| Rear radar | Chigee SR-1 (77 GHz, 70 m, $219, needs 12 V: aux line) works standalone with its own lights ([Chigee](https://www.chigee.com/blogs/radar/motorcycle-blind-spot-detection-sr-1-radar)); or a Garmin Varia over BLE, community-decoded ([forum](https://forums.garmin.com/developer/connect-iq/f/discussion/240452/bluetooth-profile-for-garmin-varia-rtl515/1225303)) | aux / BLE slot | M | 2–3 |
| Daylight and dusk | "Sunset in 30 min" and a deer icon at dusk on roads above 35 mph, from `core/sun` | current | S | 3 |
| Break and heat reminders | Break after 90 min riding; "drink" every 20 min above 80 °F; heat warning from watch HR + air temperature | current (+ SHT45) | S | 2–3 |
| Compass when stopped | Heading at a junction before moving off. MMC5983MA, 0x30, $18.50. It turns with the bars, so a stopped bike can be 30° off | I2C | M | 2 |
| Barometric altitude | Smooth altitude and climb (BMP581, 0x47, $22.95). Vent it away from ram air (60 mph reads ~36 m high) | I2C | S–M | 2 |
| Calendar "leave by" | Next event with a place, time to it from the dash's own router | phone | S–M | 2 |
| Medical ICE card | Screen after an SOS, or an NFC sticker on the pod (NTAG215, under $1) | current | S | 2 |
| Economy shift hint | Upshift hint at road cruise, as HealTech's optimal rev-range light (`competitors.md` §38) | current | S | 2 |

---

## 6. The output problem: signals, hazards, heated grips

The dash has **no outputs to the bike**. Three road features need one. With
Timothy's aux line, each is now possible.

**Self-cancelling signals and hazards.** Momentary pod buttons for left,
right and cancel. The dash runs the flasher, cancels by yaw and distance
(§3.2), and runs hazards on a long press or after a crash SOS.
- **Seen in:** Motogadget mo.unit, built-in flasher and 50 m auto-off
  ([docs](https://motogadget.helpscoutdocs.com/article/281-mo-unit-flasher-function));
  Signal Dynamics, time set by press length
  ([RevZilla](https://www.revzilla.com/motorcycle/signal-dynamics-self-canceling-turn-signal-module)).
- **Two routes:**
  1. Two spare pod pins as outputs drive two logic-level high-side switches
     fed from the aux line. Lamp current never passes through CN1.
  2. A small ESP-NOW node (ESP32-C3 or C6 + automotive high-side switches)
     on the aux line, like the K-line adapter.
- **Do not use** the SparkFun Qwiic Quad Relay (about 250 mA with all relays
  on, and mechanical relays clicking for years) or the Qwiic SSR kit (AC
  only) ([SparkFun](https://learn.sparkfun.com/tutorials/sparkfun-qwiic-quad-solid-state-relay-kit-hookup-guide/all)).
- **Safety:** turn signals are legally required. A crashed dash or a dead
  link must not leave lamps stuck on or dead. Add a hardware watchdog (the
  lamps die if the dash stops toggling) and keep a plain switch as the legal
  fallback until it is proven. The flash rate must meet the legal range
  *(unverified)*.
- **Effort:** M–L. **Value:** 3 (the kit's flasher relay already works).

**Heated grips by air temperature.** Commercial grips already hold their own
temperature (Oxford HotGrips Pro uses a thermistor, three levels at 30, 40
and 45 °C, and turns off when the engine stops,
[Bennetts](https://www.bennetts.co.uk/bikesocial/reviews/products/motorcycle-heated-kit/oxford-hotgrips-pro-heated-grips-review)).
The dash can add: set the level from the SHT45 air temperature and speed,
show it, and drop it when the battery stops charging. Hardware: a PWM MOSFET
module on the aux line, driven from a pod output (slow PWM is fine for a
heater), or a PCA9685 PWM chip (I2C 0x40, which clashes with the INA228's
default; re-address one). Effort M, value 3 (winter riding).

**Do not build a flashing brake light.** See §8.

---

## 7. Parts list and the I2C0 address map

Road picks, in build order. Prices from the vendor pages seen; check before
buying.

| Part | Job | Address | Current | Price | Where |
|---|---|---|---|---|---|
| PC817 optos (×5–7) | switch inputs | (pod pins) | — | ~$1 each | pod |
| VEML7700 | light sensor | 0x10 | 45 µA | $4.95–6.95 | pod top |
| SHT45 (PTFE) | air temp, humidity | 0x44 | µA | ~$13 *(unverified)* | pod, shaded |
| MB85RC256V | FRAM journal | 0x50 | 27 µA | $9.95 | dash or pod |
| RV-8803 | RTC | 0x32 | 240 nA | $20.57 | dash or pod |
| u-blox M10 | 10–25 Hz GNSS | 0x42 | 10–25 mA *(unverified)* | ~$45–60 *(unverified)* | pod |
| MCP9600 + plug washer | head temperature | 0x60–0x67 | ~1 mA *(unverified)* | ~$16 *(unverified)* | pod |
| DRV2605L + motor | haptics | 0x5A | motor on aux 5 V | $7.95 + $1.95 | grip |
| INA228 + shunt | charge current | 0x40–0x4F | 640 µA | $10–20 *(unverified)* | battery, via extender |
| PCA9615 pair | long I2C runs | — | — | $14.95 each | ends of a run |
| TCA9548A | mux, fault isolation | 0x70–0x77 | — | ~$7 *(unverified)* | dash end |

**Address clashes to avoid:** the SparkFun Qwiic Joystick defaults to 0x20,
the pod's address; the DRV2605L and MPR121 share 0x5A; the PCA9685 and
INA228 both default to 0x40. **Power:** the logic parts together draw under
2 mA; cut the 1–2 mA power LED on every breakout. Only the GNSS module comes
near CN1's budget; put it on the aux line if in doubt.

---

## 8. Do not build

- **Flashing brake light.** NHTSA reads FMVSS 108 as requiring a steady
  stop lamp and says a flashing device "would appear to [be precluded]"
  ([NHTSA](https://www.nhtsa.gov/node/47891)).
- **Find My or Google Find My clone on the dash.** The dash is off when
  parked. The open firmwares are experimental
  ([OpenHaystack](https://raw.githubusercontent.com/seemoo-lab/openhaystack/main/README.md)).
  A $25–30 commercial tag works better.
- **GoPro or home Wi-Fi as a station.** It moves the C6 off channel 6 and
  the ECU link goes deaf. `radio-and-updates.md` §11.7.1 also says the dash
  never connects out. Change that rule only on purpose.
- **SCD41 CO2 sensor** (205 mA peak) and **AS3935 lightning detector**
  (reserved addresses, and the spark ignition swamps it).
- **Capacitive buttons** (rain and gloves) and a **secure element** (secure
  boot is off by decision).
- **Speed-camera alerts from a paid database.** OSM camera nodes in the map
  (§4.4) do it for free.
- **A live weather radar picture.** Too big for the link and the panel bus.

---

## 9. Trail and track ideas held back

Researched but cut by the road focus. Full write-ups, sources and effort are
in `docs/research/feature-ideas-raw/` (file number in brackets).

- **Lap and segment timing:** predictive lap and lamp delta bar, optimal and
  rolling laps, corner report, consistency, Strava-style trail segments,
  ghost runs, trackside ESP-NOW timing gate for the kart track, drag tree on
  the lamps (01, 04, 14).
- **Trail:** GPX track follow and retrace to TRUCK, compass arrow to a
  waypoint off the road graph, daylight and fuel "turn back" to the truck,
  trail roughness score, rider-marked hazards (02, 03, 10, 11).
- **Rally and enduro:** rally odometer with AutoCal, timekeeping enduro
  computer, digital roadbook (02).
- **Group:** ESP-NOW buddy tracking and "rider down", Meshtastic LoRa node
  (02, 09, 11).
- **Chassis and engine:** suspension travel and sag, steering angle, EGT,
  wideband lambda, IR tyre temperature, brake pressure, an ESP-NOW sensor
  node under the seat (07).
- **Fun and analysis:** achievements and "Ride Wrapped", shift-lamp styles,
  wheelie balance gauge, tilt games when parked, `tools/gosync` video sync,
  more export formats, heatmaps (12, 14, 15).

---

## 10. Sources

Each idea above links its sources inline. The raw notes list every page the
agents opened or saw:

| File | Angle |
|---|---|
| `01-race-dash.md` | race dash-loggers and GPS lap timers |
| `02-offroad-rally.md` | off-road, enduro and rally instruments |
| `03-nav-oem.md` | navigation units and OEM TFTs |
| `04-coaching.md` | training, coaching and ride analytics |
| `05-street-maint.md` | street-legal needs and maintenance |
| `06-i2c-env.md` | environmental I2C sensors |
| `07-i2c-engine.md` | engine and chassis sensors |
| `08-i2c-hmi.md` | interface and helper chips |
| `09-radio.md` | BLE, Wi-Fi and ESP-NOW |
| `10-algorithms.md` | new algorithms on current sensors |
| `11-safety.md` | rider safety |
| `12-diy-community.md` | DIY and community projects |
| `13-phone.md` | phone-assisted features |
| `14-fun-ux.md` | fun, gamification and display |
| `15-logging-video.md` | logging, video and analysis |
| `context.md` | the brief every agent read |
