# 12 — DIY and community angle: features riders built or asked for

Scope: DIY dashboards, ESP32/Arduino bike computers, dirt-bike loggers, Honda K-line projects, rider forum threads.
Every idea below is checked against the ALREADY BUILT list in `context.md` and against `docs/features.md` (splash, gauge sweep, ride summary to phone and the TRUCK waypoint already exist, so they are not proposed again).

**Limits of this report.**
- The shared web-search budget ran out after about 40 searches, so Reddit and ThumperTalk threads were not reached. ADVrider gave no hits.
- Part prices, current draws and some I2C facts come from general datasheet knowledge, not from a page opened here. They are marked "(unverified)".
- "Seen in" links are pages opened or seen in search results during this run.

---

## 1. Per-part service hours, start counter and over-rev log (extension of engine hours + service reminder)

**Name** — Several independent service counters (oil, air filter, valve check, spark plug, chain/sprockets, tyres, piston), each with its own interval and reset, plus an engine-start counter and a max-rpm/over-rev record. The current dash has one service interval only. Dirt riders plan all maintenance by hours, and they distrust cheap meters that lose hours or count hours on the truck.

**Seen in:**
- Hardline HR-8067-2 hour meter: 3 service alerts (air filter 5 h, oil 10 h, valves 20 h), resettable trip hours, non-erasable total, start counter, max rpm — https://hardlineproducts.com/?p=3494
- VitalMX thread "Is an hour meter just an hour meter?": "The hour meter to me is very critical"; complaints about meters that reset or "rack up hours on the way to the ride" — https://www.vitalmx.com/forums/Moto-Related,20/Is-an-hour-meter-just-an-hour-meter,1385361
- MotoSport blog: oil, top end, bottom end, clutch and linkage grease all by hours — https://www.motosport.com/blog/use-an-hour-meter-to-keep-track-of-maintenance-intervals

**Hardware:** current hardware (tach for running detection, VIN sense for starts and cranking, NVS).
**Effort:** S.
**Conflicts:** NVS writes only at key-off or when `core::flash::still`. The counters are tiny, so this is no change from today's engine-hours save. Add CONFIG keys at the end of the list (never renumber).
**Value:** 5. It replaces a $40 hour meter, and the dash already knows "running" better than a spark-lead meter does (tach + wheel speed means hours are not counted in the truck).

Notes: a "log book" page on the Wi-Fi web page (date, hours, item, note) would match the paper log book that Hardline ships. Over-rev events above a set rpm could go to the detail log `_evt`.

---

## 2. Live delta vs best lap, ghost marker and optimal lap (extension of the lap timer; the delta is a placeholder today)

**Name** — A running time gap to the best lap (seconds ahead or behind, and a green/red bar), a "ghost" dot on the track map, and an optimal lap made from the best sectors. This is useful at the backyard go-kart track and on any saved trail loop.

**Seen in:**
- DovesLapTimer (Arduino library): pace delta to current and best lap in ms per metre, optimal lap from best sectors, auto course-layout detection (up to 8 per track), direction detection, "Lap Anything" fallback, sprint mode — https://github.com/TheAngryRaven/DovesLapTimer
- GhostDash (car): ghost car shown when behind, arrow when ahead, time gap to ghost — https://www.jalopnik.com/bringing-ghost-cars-out-of-video-games-and-into-actual-1649505410

**Hardware:** current hardware. Use distance along the lap from fused wheel speed, not raw GPS, because the GPS is stuck at 1 Hz. Store the best lap as distance→time samples on SD.
**Effort:** M.
**Conflicts:** the delta is a small widget (text + bar), so the panel budget is fine. Load the reference lap from SD on core 1, never on core 0.
**Value:** 4.

---

## 3. Point-to-point trail segments ("Strava segments" on the dash) (extension of lap timer)

**Name** — Save start and finish gates on any trail section (a hill climb, a favourite single-track run). The dash times every pass, shows the best time and the live gap, and keeps a per-segment leaderboard of your own runs. Laps need a loop; most trail riding is not a loop.

**Seen in:**
- stravaV10 (nRF52 bike computer): "real-time compete with the internally stored Strava Segments (500+)" — https://www.github.com/vincent290587/stravaV10
- DovesLapTimer sprint mode: point-to-point with optional splits and run cancellation — https://github.com/TheAngryRaven/DovesLapTimer

**Hardware:** current hardware (GPS + fused distance, SD).
**Effort:** M. Most code is shared with the 16 saved tracks.
**Conflicts:** gate crossing at 1 Hz GPS needs interpolation with fused speed (the same problem the lap timer already solves).
**Value:** 4.

---

## 4. Ride roughness score ("how rough was that trail")

**Name** — A number per ride, per mile and per lap for how rough the ground was, from vertical-g RMS. The breadcrumb map could be coloured by roughness. Riders can compare trails, see which section beat them up, and track suspension changes.

**Seen in:** DirtLog app "H-factor hardness": rating from the phone's motion sensor, map coloured by section, lap and mile, own scale — https://play.google.com/store/apps/details?id=com.dirtlog.app

**Hardware:** current hardware (ICM-42688-P, 200 Hz FIFO data the `imu` task already reads).
**Effort:** S for the score and a blackbox column; M for the coloured map.
**Conflicts:** compute RMS in `logic` (cheap), not in the `imu` loop. Append a new blackbox column `Rough_g` at the end. None otherwise.
**Value:** 4.

---

## 5. Spoken callouts through the phone to the helmet headset

**Name** — The dash sends short events over BLE and the Backpack app speaks them with Android text-to-speech to the rider's helmet headset: lap time, jump airtime, "new best", low battery, "GPS lost", next turn. The dash has no speaker; the phone and headset already exist.

**Seen in:**
- DirtLog: voice callouts for lap times, milestones, pauses and jumps "through the phone or a helmet headset" — https://play.google.com/store/apps/details?id=com.dirtlog.app
- ESP32 smart bike system with Android app and custom TTS (post + repo description) — https://community.platformio.org/t/built-an-esp32-smart-bike-system-looking-for-feedback-and-ideas/54208

**Hardware:** current hardware (C6 BLE, existing §11.1 GATT contract; new message type). Android work in `~/phone/backpack`.
**Effort:** S on the dash, S–M in the app.
**Conflicts:** none. Rate-limit the callouts so the toast/alert stream does not spam the headset.
**Value:** 4.

---

## 6. Ambient temperature, humidity and ice/fog warning

**Name** — Show outside air temperature and add an alert when air is at or below about 3 °C ("possible ice"), and a dew-point warning (visor fog, road mist). Optional barometric pressure adds weather trend and climb/descent per ride. This matters for dual-sport road use in Arkansas winters. Today the dash has only ECU intake-air temperature, which engine heat skews.

**Seen in:**
- Honda-Motorcycle-Dash (ESP32, CRF250L K-line dash): DHT22 ambient temperature; humidity planned — https://github.com/sophienyaa/Honda-Motorcycle-Dash and Hackaday write-up https://hackaday.com/2020/09/21/a-motorcycle-dashboard-straight-from-the-ecu
- Open Rally Computer / Baja Pro: thermistor added because the author "wanted to know the ambient temperature" — https://matto.io/posts/open-sourcing-the-baja-pro/
- hackaday.io 168272 motorcycle dashboard: DS18B20 ambient probe — https://hackaday.io/project/168272-motorcycle-dashboard
- GTAMotorcycle thread: car systems warn of possible ice around 5 °C air — https://www.gtamotorcycle.com/xf/goto/post?id=2249924
- AutoPi black-ice build: warns engine heat skews air sensors; alert when IR road surface < 0 °C — https://www.autopi.io/blog/build-your-own-black-ice-detection-system/

**Hardware (I2C0, in the pod housing, away from the engine):**
- Sensirion SHT40/SHT45 (temp + RH): Adafruit 4885 or similar, about $6–13, address 0x44, about 0.4 mA during a measurement and µA idle (unverified). 100 kHz polled at 1 Hz: yes; a measurement is a write, a 10 ms wait, then a 6-byte read, so it does not block the pod poll.
- Or Bosch BME280 (temp + RH + pressure): about $10–15, 0x76/0x77, under 1 mA (unverified). Same polling fit.
- Mount: inside the pod housing with a vent, out of sun and engine heat.

**Effort:** S.
**Conflicts:** I2C budget: one transaction per second is far below 1% bus load. Current: under 1 mA, fine for the 50 mA polyfuse.
**Value:** 4. Add blackbox columns `AirTemp_F`, `RH_pct` (appended).

---

## 7. IR road-surface or tyre temperature

**Name** — One MLX90614 aimed at the road gives a true road-surface temperature for the ice warning in idea 6. Aimed at a tyre, it shows tyre warm-up at the kart track or on the road.

**Seen in:**
- alexcarr892 Motorcycle-Arduino-Project: two MLX90614 on a TCA9548A mux, ESP32-S3, web graph of tyre temps; author suggests 3 sensors per tyre — https://github.com/alexcarr892/Motorcycle-Arduino-Project
- KartPulse forum: MLX90614 per tyre at about 8 Hz showed "over heating the right rear in some corners" — https://forums.kartpulse.com/t/diy-tire-temp-monitoring-with-arduino/1792
- TireTempDAQ (cars and motorcycles, up to 4 MLX90614) — https://github.com/synfinatic/TireTempDAQ
- Instructables contactless tyre sensor with a 16×4-pixel IR array (MLX90641-class) — https://www.instructables.com/CONTACTLESS-TIRE-TEMPERATURE-SENSOR
- AutoPi black ice: IR road temp, emissivity 0.95 for asphalt — https://www.autopi.io/blog/build-your-own-black-ice-detection-system/

**Hardware:** Melexis MLX90614 (3 V version, "GY-906" modules about $10–15; Adafruit lists it as no longer stocked), fixed address 0x5A per Adafruit (the chip's address can be reprogrammed in its EEPROM per the datasheet, unverified here), about 1.5–2 mA (unverified). Its SMBus interface is specified to 100 kHz (unverified here), which matches I2C0 exactly. Poll at 2–5 Hz.
**Effort:** S for the sensor; M for a weatherproof mount.
**Conflicts:**
- Cable: the front fender or fork is reachable from the pod cable. A rear-tyre sensor is far from CN1; it needs a P82B715/PCA9615 extender, or it could sit on the K-line adapter under the seat and report over ESP-NOW (whether that board has free I2C pins is unknown).
- Mud and water will coat the lens on a trail bike.
**Value:** 2 for tyre temp on knobbies off-road; 3 as the road-surface half of the ice warning.

---

## 8. GoPro start/stop and markers from the dash over BLE

**Name** — The dash starts GoPro recording when the ride starts and stops it at key-off. It drops a HiLight marker on big jumps, wheelie bests and best laps. Every clip then has a matching blackbox file, which makes RaceRender sync easier and nobody forgets to press record.

**Seen in:**
- bbTalkie (ESP32, ESP-NOW cycling walkie-talkie) controls a camera over Bluetooth (Sony only for now) — https://hackaday.com/2026/01/29/these-ultra-cute-handsfree-walkie-talkies-are-built-for-cycling
- Open GoPro (GoPro's public BLE/Wi-Fi API) — https://gopro.github.io/OpenGoPro/ (the page opened but returned no content; which models and commands are supported is unverified here).

**Hardware:** current hardware (C6 BLE, as a central). Needs a BLE central connection beside the phone, the watch and TPMS scanning.
**Effort:** M.
**Conflicts:** BLE link count and airtime on the C6 through ESP-Hosted; `start_ble` stays last. No core 0 impact. The Backpack app could do the GoPro link instead if the C6 runs out of links.
**Value:** 5 for this rider (GoPro + RaceRender is the main purpose of the logging).

---

## 9. Street-legal indicator inputs on the pod's spare GPIOs (turn signal, high beam, brake) with "signal left on" reminder

**Name** — Read the turn-signal and high-beam switch lines at the handlebar through the pod's spare MCP23017 pins. Show indicator icons, log them, and warn when a turn signal has been on for more than a set distance (for example 0.3 mi) with no turn. This fits the plan to make the bike street legal; the signals live at the handlebar, next to the pod.

**Seen in:** hackaday.io 168272 motorcycle dashboard: turn indicator and high-beam lamps wired to the factory indicator lines; also a low-fuel input — https://hackaday.io/project/168272-motorcycle-dashboard . The "signal left on" reminder is a common rider wish, but no source thread was reached in this run (unverified).

**Hardware:** pod MCP23017 spare pins (GPA0–2, GPB0–7) as inputs, each behind an optocoupler (PC817, about $0.10) or a divider + clamp, because the lines are 12–14 V. The pod is already read at 200 Hz; one extra register read (GPIOB) per poll, or reading both banks in one 2-byte read.
**Effort:** S–M (wiring + opto board in the pod).
**Conflicts:** none for the bus (one more byte per poll). Isolation from 12 V is mandatory, because the pod shares 3.3 V with the dash.
**Value:** 4 once the bike is street legal; 1 before.

---

## 10. Ride achievements, badges and streaks

**Name** — Unlockable milestones from data the dash already has: first 100 miles, 1 s airtime, 40° lean, 10-second wheelie, 5 rides in a row on consecutive days, 10 new trails, first ride below freezing. Shown as a toast and on a trophy screen. It is a cheap way to make the stunt and jump data more fun.

**Seen in:**
- Trailforks badges: distance goals, trail-count goals, difficulty, consecutive-day activity counts — https://www.trailforks.com/badges/help/
- RidePal app badges and leaderboards (search result only) — https://ridepal.app/faq/community-and-leaderboards/badges-and-leaderboards

**Hardware:** current hardware. Store unlocks on SD (no NVS while moving), or in NVS at key-off.
**Effort:** S–M.
**Conflicts:** none. The toast exists already.
**Value:** 3.

---

## 11. Rally / roadbook mode with partial-odometer correction

**Name** — A rally screen: a large partial odometer (0.01 mi) that the rider nudges up or down with pod buttons to match the roadbook, total distance, GPS course heading ("CAP"), average speed, and a reset per roadbook box. Useful for dual-sport events, poker runs and following printed or digital roadbooks.

**Seen in:**
- Open Rally Computer (ex Baja Pro), ESP32 + GPS + handlebar remote: partial and total distance, speed, average and max speed — https://hackaday.com/2021/11/11/motorcycle-rally-computer-goes-open-source/ and https://matto.io/posts/open-sourcing-the-baja-pro/
- Thomas Styles' ESP32 roadbook control panel — https://hackster.io/news/thomas-styles-esp32-powered-control-panel-puts-motorcycle-rally-roadbook-control-within-easy-reach-21df1ddd9996
- Bluetooth roadbook controller (MakerWorld, search result) — https://makerworld.com/en/models/3416432-motorcycle-bluetooth-roadbook-controller
- The +/- correction is standard on commercial tripmasters (ICO); the Baja Pro article does not confirm it (unverified).

**Hardware:** current hardware (wheel distance, GPS course, pod buttons). Optionally a 2-button rocker on spare pod GPIOs, the usual rally-switch layout.
**Effort:** S.
**Conflicts:** none. A new screen needs a `ScreenId` appended at the end.
**Value:** 3. Bonus: send the partial odometer to a phone roadbook app (for example over the existing BLE contract).

---

## 12. Group-ride buddy radar (ESP-NOW, or LoRa via a bridge)

**Name** — Riding friends carry a cheap ESP32 + GPS puck (or another dash). The dash shows each rider's distance and bearing on a radar, a "rider lost" alert when someone stops reporting, and a distress button. Trails often have no cell signal.

**Seen in:**
- Spoke (open hardware): LoRa, up to 5 people, radar of distance and bearing, signal-lost timeout, geofence, distress alarm — https://github.com/FeruzTopalov/spoke
- TrailLink (ESP-NOW hiking messenger, relays, about 150 m tested) — https://kengll.github.io/projects/8_TrailLink
- bbTalkie (ESP-NOW voice among cyclists) — https://hackaday.com/2026/01/29/these-ultra-cute-handsfree-walkie-talkies-are-built-for-cycling
- hackaday.io off-grid GPS race tracker — https://hackaday.io/project/13013-off-grid-gps-race-tracker-client-and-server

**Hardware:** ESP-NOW is already on the C6 (used by the K-line adapter). Range is the weak point: 150 m tested in TrailLink; ESP-NOW long-range mode may reach further (unverified). LoRa needs an SX1262 radio on SPI, which the dash does not have, so it would be a separate ESP32+LoRa bridge board talking ESP-NOW or BLE to the dash, or a Meshtastic node linked to the phone.
**Effort:** M (ESP-NOW only), L (LoRa bridge + pucks).
**Conflicts:** ESP-NOW channel must match the K-line adapter and the Wi-Fi hotspot channel when that is on. `competitors.md` also mentions group/buddy features, so this may overlap another report.
**Value:** 3.

---

## 13. Suspension sag helper and travel logger (ToF sensor)

**Name** — A parked "set sag" mode: clip a time-of-flight sensor between fork/shock parts, and the dash reads unloaded, bike-only and rider-on lengths and shows static and race sag in mm and %. A riding mode could log travel and count bottom-outs.

**Seen in:**
- VitalMTB "DIY mtb telemetry" thread: VL53L0X ToF front and rear at 100 Hz, checked against a linear pot; bottom-outs need higher rates — https://www.vitalmtb.com/forums/The-Hub,2/DIY-mtb-telemetry-data,11126
- Yoctopuce sag measurement with a laser rangefinder and a 3D-printed reflector — https://www.yoctopuce.com/EN/article/diy/adjusting-your-suspensions-with-a-yocto-rangefinder
- Arduino forum: measuring motorcycle fork extension — https://forum.arduino.cc/t/moto-how-to-measure-the-elongation-of-a-front-fork-motorcycle/1283147

**Hardware:** ST VL53L4CD (SparkFun Qwiic, 1–1300 mm, up to 100 Hz, 24 mA) or VL53L1X (to 4 m, 50 Hz, 18 mA), address 0x29 per SparkFun. Price about $15–25 (unverified). Works polled at 100 kHz (status check, then a short result read).
**Effort:** S for parked sag mode; M for the riding logger.
**Conflicts:**
- Current: 18–24 mA uses most of the 30–40 mA budget. Use it parked only, or power it separately.
- Bus: polling at 50–100 Hz while riding adds several % bus load beside the 200 Hz pod; acceptable but must be measured.
- Mud will blind an optical sensor on a trail bike; parked sag mode avoids that.
**Value:** 3 (sag mode), 2 (riding logger).

---

## 14. Ride journal and Strava/Garmin export (extension of ride summary + GPX export)

**Name** — After each ride, the Backpack app stores the dash's ride summary with the GPX track and lets the rider add a note and photo; optionally it uploads to Strava (or Garmin Connect) automatically. The dash could also write FIT files beside the CSV.

**Seen in:**
- ESP32 LoRa GPS bike thing: writes FIT files on the ESP32, uploads them when Wi-Fi is up, and Garmin Connect accepts them — https://hackaday.io/project/171304-esp32-lora-gps-bike-thing/log/180812-fit-files-network-service-and-logging
- MotoTracker (ESP32 + SIM7000G): ride history, stats, replay, GPX per day — https://arturkos.github.io/projects/mototracker/esp32-sim7000g-gps-tracker-motorcycle.html
- DirtLog: share cards, GPX export, Drive backup — https://play.google.com/store/apps/details?id=com.dirtlog.app

**Hardware:** current hardware. Upload is the phone's job (Strava's public API accepts GPX/FIT uploads; from general knowledge, unverified here).
**Effort:** S on the dash (FIT writer optional, M); M in the Android app.
**Conflicts:** none (SD on core 1, phone over existing BLE + hotspot path).
**Value:** 3.

---

## 15. Parked-bike motion alert and last-parked location (separate board)

**Name** — When the bike is parked, a motion or tilt alert reaches the phone, and the phone shows where the bike was last parked. A "bike was moved/tipped while parked" note shows at next power-on.

**Seen in:**
- mcalarm (ESP32, accelerometer, text on movement, then position reports) — https://github.com/nilwes/mcalarm
- Moto-Alarm-Project (6-axis IMU, SMS on movement, position every 2 min) — https://www.github.com/ArtCC/Moto-Alarm-Project

**Hardware:** the dash powers down at key-off, so it cannot watch while parked. This needs a separate always-on node: a small ESP32-C3/C6 board with an LIS3DH-class accelerometer on the battery, talking BLE to the phone. The dash's part is only "save last GPS fix at key-off and send it to the phone", which is S with current hardware.
**Effort:** S (last-parked location), M–L (alarm node).
**Conflicts:** no outputs on the dash (no siren). Battery drain from an always-on node on a small bike battery.
**Value:** 2 (alarm), 3 (last-parked location for the phone; the TRUCK waypoint already covers "find my truck" on the dash).

---

## 16. Audible alert buzzer on a spare pod GPIO

**Name** — A small active buzzer in the pod, switched by a spare MCP23017 output, beeps for critical alerts (crash countdown, battery, over-rev, sag-mode capture done). The dash has no speaker, and riders often miss a visual alert in daylight.

**Seen in:** no community source was reached for this exact build (unverified). Related: the Hardline and hackaday.io 168272 builds only give visual warnings, which is the gap.

**Hardware:** one spare pod pin (GPA0–2/GPB0–7) set as output. A 3 V self-oscillating buzzer draws about 10–30 mA (unverified); drive it through a small N-MOSFET, not directly from the pin. One I2C write per on/off.
**Effort:** S.
**Conflicts:** current: up to 30 mA during a beep shares the 30–40 mA polyfuse budget with any other I2C sensor; keep beeps short. Writes to the expander must be done by the task that owns the pod (`input`), so other tasks post a request. Engine noise at speed may drown it out.
**Value:** 2.

---

## Not proposed (already built or not sourced)

- Startup animation: splash and gauge sweep already exist (`features.md` §5). A custom splash image from SD would be a small extension.
- Games when parked: Doom is built.
- Kill-switch and fuel-petcock reminders, easter eggs: no useful DIY or forum source was reached before the search budget ran out. The CRF250F is fuel-injected, so a petcock reminder does not apply.
- Fuel stop finder and "find my truck": already built (nearest fuel, TRUCK waypoint).

---

## Best 5

1. Per-part service hours + start counter + over-rev log — replaces a $40 hour meter, current hardware, S.
2. GoPro start/stop and HiLight markers over BLE — direct fit for the RaceRender workflow, M.
3. Live delta, ghost and optimal lap at the kart track and trail loops (plus point-to-point segments) — finishes the placeholder delta, M.
4. Spoken callouts via the phone to the helmet headset — no speaker needed, S–M.
5. Ambient temperature/humidity with ice and fog warning on I2C0 (SHT40 or BME280 in the pod) — under 1 mA, 1 Hz poll, S.
