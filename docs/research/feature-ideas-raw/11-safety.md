# 11 — Rider safety features for the CRF250F dash

Angle: rider safety. Scope: crash detection improvements, group rider-down, overdue alerts, solo off-road, fatigue, heat, ice, visibility, radar, brake flash, animals, daylight, fuel to the truck, hazard marks, incident recording.

**Research limits.** The shared web-search budget ran out after 14 searches. Facts marked **(verified)** come from a page I opened or a search result I saw. Facts marked **(unverified)** come from general knowledge; I did not open a page for them. Check these before building.

**Starting point in the repo.** Crash SOS (`core/crash`, features.md §24.3) arms only after riding upright above 10 mph within 5 s of a hit over 3 g. It then needs the bike on its side under 3 mph for 5 s within 30 s. A 30 s countdown follows, and the phone texts the last fix. The BIKE DOWN alert was retired in 2.24.0. `sdkconfig.defaults` sets `CONFIG_BT_NIMBLE_MAX_CONNECTIONS=2` (phone + watch). The C6 slave allows 6 (`demo_p4/c6_cp/sdkconfig.defaults`). Any idea below that adds a BLE peripheral must raise the host limit.

---

## 1. Low-speed "bike down, not righted" path (extension of Crash SOS)

- **What:** A second trigger for crashes the current detector cannot see. Trail crashes in rock gardens, ruts and hill climbs often start under 10 mph, so the detector never arms. A rider pinned under a 260 lb bike is the worst case for a solo rider. New rule: bike more than 60° off upright, for 60 s, engine stopped (tach 0), with no speed history needed. Also require the bike to be more than 0.2 mi from START or TRUCK, so a tip-over in the trailer park says nothing. Then run a longer countdown (60–90 s) with the shift lamps flashing, and send the same SOS.
- **Seen in:** Politecnico di Milano two-wheeler crash detector, IFAC 2019 **(verified)**. It uses two event paths: "low speed and high lean" for fallen vehicles, and an impact path for crashes without a fall. A sanity window then confirms the event. They tuned on 850 trips (5,300 km): triggers fell from 321 to 17, about 1 per 310 km. https://re.public.polimi.it/retrieve/e0c31c10-5add-4599-e053-1705fe0aef77/1-s2.0-S2405896319307025-main.pdf
- **Also:** Build a replay harness in `sim/` that runs `core::crash::Detector` over the 200 Hz detail logs of real rides. Report false triggers per 100 mi, as Polimi did. This tunes both paths without crashing.
- **Hardware:** current hardware (IMU gravity vector, tach, GPS, waypoints).
- **Effort:** S. Pure `core/` logic plus a host test.
- **Conflicts:** none. Tach 0 with the key on also covers a stall. Watch for a parked bike on its side stand at a steep angle; 60° is far past a side stand.
- **Value:** 5.

## 2. Richer SOS and escalation (extension of Crash SOS)

- **What:** Make the text more useful and keep it current.
  1. Add heading of travel, impact size, time of crash, and the rider's heart rate (from the watch) to the text. "HR 128, watch linked" tells a contact the rider is alive.
  2. Resend the location every 10 min until "I'm OK". Add a short breadcrumb (last 10 min of track) as a map link.
  3. Ask the phone whether the rider is walking (Android step counter). If steps appear after the crash, show "Walking? Tap OK" on the phone, not a silent cancel.
  4. If the watch's heart-rate stream drops to zero after a crash, shorten the countdown.
  5. Queue a failed text and send it when signal returns. The app already retries on each 15 s resend; make the queue survive an app restart.
- **Seen in:**
  - Specialized ANGi **(verified)**: countdown default 15 s, adjustable to 90 s. Queues the alert until service returns. Sends a location link and breadcrumb dots. https://dcrainmaker.com/2018/11/specialized-helmet-sensor.html
  - REALRIDER **(verified)**: sends precise location, direction of travel, bike details and medical details. https://apps.apple.com/us/app/id1080699050
  - Twiceme **(verified)**: "immobility alert" if the user does not answer a phone notification. https://bikerumor.com/twiceme-digital-safety-technology-now-available-on-select-smith-cycling-helmets/
  - Garmin Edge **(verified)**: 30 s countdown, then text and email with name and GPS location. https://www8.garmin.com/manuals/webhelp/edgeexplore820/EN-US/GUID-F109FB24-B55D-49D2-B388-D042E7FBA965.html
- **Hardware:** current hardware (IMU, watch HR over BLE, phone). Needs new fields in the §11.1 `X` message.
- **Effort:** S (dash side), M (app side: step counter, queue, repeats).
- **Conflicts:** none. The GATT contract change must be versioned.
- **Value:** 4.

## 3. Get-back timer: overdue alert held by the phone

- **What:** A ride plan with an expected return time. The rider sets "back by" on the dash (default: sunset minus 30 min, see idea 6). The dash sends it to the phone. **The phone holds the timer**, so a wrecked or dead dash still triggers it. If the rider has not checked in by that time, the phone alerts the rider first. After a grace period (e.g. 15 min) it texts contacts the last known position, last speed, time of last dash contact, and the breadcrumb. Check-in: key-off within 0.2 mi of TRUCK, or a pod button, or the app. The dash sends a keepalive every minute while linked, so the text can say "dash link lost at 3:42 PM at <position>".
- **Seen in:**
  - Twiceme "Get Back Timer" **(verified)**: alerts contacts if someone is late returning. URL above.
  - Specialized ANGi "Ride Time Alert" **(verified)**: enter estimated ride time; contacts alerted if not back; the server sends it from the last known location even without cell service. URL above.
- **Hardware:** current hardware (dash UI, BLE, phone SMS).
- **Effort:** M (mostly the Android app; dash needs a picker and a GATT field).
- **Conflicts:** none. No NVS write while moving: the phone stores the plan.
- **Limit:** a phone with no signal cannot text. ANGi solves this with a server. A server-side option (a tiny cloud function fed by the phone's last upload) is the only fully robust version. See idea 5 for the no-signal fallback.
- **Value:** 5 for solo trail riding.

## 4. Ride start and finish texts, with a live link (phone extension)

- **What:** At the first movement of a ride, the phone texts chosen contacts: "Riding from <START>, back by <time>". At key-off at TRUCK it texts "Done, at truck". Optional live map link while riding.
- **Seen in:** REVER LiveRIDE **(verified)**: "Send Safety SMS" texts contacts at ride start and finish with a location link; "Share a Link" for live following. https://www.advpulse.com/adv-news/rever-liveride
- **Hardware:** current hardware.
- **Effort:** S (texts), M (live link needs a hosted page).
- **Conflicts:** none.
- **Value:** 3. Pairs naturally with idea 3.

## 5. No-signal fallback: "Where am I" emergency screen and satellite handoff

- **What:** When the SOS shows SOS FAILED or NO PHONE, show a full-screen emergency page that a dazed rider or a bystander can read:
  - large coordinates in decimal degrees and in deg-min;
  - nearest named road or trail and the distance to it, from the offline OSM data already on the SD card;
  - distance and bearing to TRUCK;
  - one line: "No cell signal. Use phone Satellite SOS or inReach SOS."

  The app can also raise a full-screen notification with the same text, ready to copy into a satellite message.
- **Seen in:**
  - Garmin zūmo incident detection **(verified)**: without a contact set, the device shows the nearest address or coordinates "which you can share with emergency personnel". https://www8.garmin.com/manuals/webhelp/zumo396/EN-US/GUID-D172B6AF-7FB8-4242-9B96-52ADB6F15B4F.html
  - Galaxy S26 satellite **(verified)**: on Verizon, eSOS and texting on Galaxy flagships from the S25 on. On T-Mobile, T-Satellite texting, data and T911. AT&T not yet. https://news.samsung.com/us/samsung-expands-satellite-communication-support-to-galaxy-smartphones-in-the-u-s and https://9to5google.com/2026/02/27/samsung-confirms-satellite-connectivity-for-galaxy-s26-and-older-galaxy-devices/
  - Garmin zūmo XT2 and Tread 2 pair with an inReach Mini 2 (repo `docs/competitors.md` #47, #48).
- **Unverified:** whether an app's SMS (Android `SmsManager`) is carried over satellite on T-Mobile or Verizon. Samsung's pages name no apps. Test it in a no-signal area before relying on it. I found no public API for Garmin inReach or ZOLEO messaging; the dash cannot drive them.
- **Hardware:** current hardware.
- **Effort:** S (screen), M (nearest-road lookup in the route graph).
- **Conflicts:** panel bus is fine: a static page.
- **Value:** 4.

## 6. Daylight left vs. time back to the truck ("turn-around alert")

- **What:** Example: "LIGHT 0:40 | TRUCK 25 mi, ~0:55". Steps:
  1. Compute sunset and end of civil twilight from the sun-elevation code that drives night dimming. Under tree cover, use sunset minus 20 min as "dark".
  2. Estimate time back: distance back along the breadcrumb (not a straight line) to TRUCK or START, divided by the average moving speed of the last 30 min.
  3. Alert once when time back × 1.25 exceeds the light left, then again at zero margin.

  A tile on CRUISE plus an alert.
- **Seen in:** the task's own brief. Garmin watches and Edge units show sunset or time-to-sunset data fields **(unverified; no page opened)**. The repo already computes sun elevation (night dimming).
- **Hardware:** current hardware (GPS, breadcrumb, waypoints).
- **Effort:** S–M (breadcrumb path length back to a waypoint is the only new piece).
- **Conflicts:** none. GPS at 1 Hz is enough.
- **Value:** 5. This is the most common way a solo trail ride goes wrong.

## 7. Fuel "point of no return" to TRUCK or FUEL (extension of the fuel estimate)

- **What:** Compare the fuel model's remaining range with the distance back along the breadcrumb to TRUCK (or to the nearest fuel, already built). Alert at range < distance × 1.3: "FUEL: TURN BACK — 18 mi left, truck 15 mi". The CRF250F tank is small, and the fuel estimate has no alert today.
- **Seen in:** aviation "bingo fuel" practice **(unverified; no page opened)**. Garmin zūmo fuel tracking **(unverified)**.
- **Hardware:** current hardware. Better with the K-line injector pulse once the adapter firmware exists.
- **Effort:** S.
- **Conflicts:** none.
- **Value:** 4.

## 8. Group rider-down and buddy tracking over LoRa (Meshtastic node on BLE)

- **What:** Each rider carries a cheap Meshtastic LoRa node. The dash's C6 connects to the rider's own node over BLE as a client. The dash shows each buddy's distance, bearing and "last heard". On a crash SOS the dash also broadcasts "RIDER DOWN <name> <position>" on the group channel. This needs no cell signal, and it reaches buddies 1–5 km away by terrain. Sweep-rider aid: "Kyle 0.8 mi behind, not moving 6 min".
- **Seen in:**
  - Trail Tech Voyager buddy tracking: up to 20 riders over sub-GHz radio, 0.5–1.5 mi by terrain, push-button emergency beacon to the group. Repo `docs/competitors.md` #27 calls it "the one off-road feature with no equivalent here".
  - Tocsen/Aleck "Heroes Nearby" **(verified)**: alerts other app users within 3 km of a crash. https://bikerumor.com/aleck-tocsen-crash-sensor-punks-make-every-helmet-safer-smith-coming-soon/
  - Meshtastic's BLE client API (protobufs over GATT) and node prices **(unverified; no page opened)**.
- **Hardware:** a separate battery-powered LoRa node, not I2C. Examples: Heltec V3 (~$20) or SenseCAP T1000-E (~$40) **(prices unverified)**. Mount it in a jacket pocket, or under the seat on 12 V. Each buddy needs one too, but they can use the Meshtastic phone app instead of a dash. Cheaper dash-only alternative: an ESP-NOW long-range "buddy puck" (ESP32-C3 + battery). It only works between riders who carry one.
- **Effort:** L.
- **Conflicts:** raise `CONFIG_BT_NIMBLE_MAX_CONNECTIONS` from 2. BLE work stays on core 1. No I2C use.
- **Value:** 4 if he rides with a group; 2 solo.

## 9. Incident clip and GoPro tag

- **What:** Keep a 60 s pre-trigger ring buffer in PSRAM. It holds every blackbox channel plus raw 200 Hz IMU. On a trigger, write the 60 s before and 30 s after to its own file, `incidents/<time>_<type>.csv`. Triggers: crash detector hit, hard brake (> 0.8 g), heavy landing, lockup, or a pod "mark" press. Also add a column in the blackbox so RaceRender can jump to it. The separate file survives if the main log is truncated by a power cut in the crash. If a second impact happens, extend the clip, as Polimi does. Option: send a HiLight tag (or start record) to the GoPro over BLE at the trigger, so the clip is easy to find in the video.
- **Seen in:**
  - Polimi detector **(verified)**: logs the event record and extends it on a second impact. URL in idea 1.
  - Chigee AIO-6 dashcam recordings with braking overlays (repo `docs/competitors.md` #50).
  - I2M starts a GoPro over Wi-Fi (repo `docs/competitors.md`).
  - Open GoPro BLE API HiLight command **(unverified; no page opened)**.
- **Hardware:** current hardware (PSRAM, SD). GoPro via the C6's BLE.
- **Effort:** M (S without the GoPro).
- **Conflicts:** SD writes on core 1 only, which is fine. PSRAM budget: about 90 s × 200 Hz × ~32 B ≈ 0.6 MB plus slow channels. The GoPro link adds a BLE connection (see idea 8).
- **Value:** 4. It serves both safety review and his video habit.

## 10. High-g impact sensor on I2C0 (ADXL375)

- **What:** The ICM-42688-P tops out at ±16 g. Crash impacts and hard flat landings clip it. An ADXL375 (±200 g) in the pod housing would measure the real peak. Use it to grade crash severity in the SOS text ("impact 41 g") and as a third vote in the detector. Its shock-detect logic latches into `INT_SOURCE` until read. Poll that one byte at 20–50 Hz, so the missing interrupt line costs nothing.
- **Seen in:** Apple Crash Detection uses a high-g accelerometer **(unverified; no page opened)**. Dainese D-air fuses 3 accelerometers, 3 gyros and GPS at about 1,000 Hz, and needs about 30 mph to deploy **(verified)**: https://www.thedrive.com/motorcycles/18613/heres-how-the-dainese-d-air-airbag-system-works
- **Hardware:** I2C. Analog Devices ADXL375. Adafruit breakout (product 5374, about $25) **(unverified)**. I2C address 0x53 (or 0x1D with ALT high). About 140 µA. Works at 100 kHz: a 1-byte latched-register read takes about 0.3 ms. Do **not** stream its FIFO over this bus. Bigger catch: the pod is on the handlebar, not the frame, so it reads bar impacts.
- **Effort:** M.
- **Conflicts:** I2C budget is fine at 20 Hz single-byte reads. Current is fine.
- **Value:** 2.

## 11. Air sensor in the pod: ice/frost, fog risk, heat index

- **What:** One SHT45 temperature and humidity sensor in the pod housing, out of the sun and away from engine heat. Three warnings from it:
  - **ICE:** air ≤ 37 °F (3 °C). Cars commonly warn at about 3–4 °C **(unverified)**. Use it for shaded valleys at dawn and for low-water crossings in winter.
  - **FOG risk:** temperature minus dew point < 4–5 °F (2.5 °C), the aviation rule of thumb **(unverified)**.
  - **Heat index:** feeds idea 12.

  No-hardware fallback: the ECU intake-air temperature over K-line, used only above 20 mph. IAT reads high at idle from engine heat.
- **Seen in:** car outside-temperature ice warnings **(unverified)**. No motorcycle source opened.
- **Hardware:** I2C. Sensirion SHT45. Adafruit breakout (product 5665, about $12.50) **(unverified)**. I2C address 0x44. About 0.4 mA while measuring, µA idle. Works at 100 kHz, polled: write 1 command byte, wait about 9 ms, read 6 bytes. At 1 Hz that is about 1 ms of bus per second. Add an ambient-light VEML7700 (0x10) at the same time for real backlight control under tree canopy.
- **Effort:** S (driver plus core logic).
- **Conflicts:** none at 1 Hz. Make the read two separate bus transactions so no transaction blocks the pod poll for 9 ms.
- **Value:** 3 (higher if he rides through winter).

## 12. Heat strain and hydration reminders

- **What:**
  1. A "drink" toast every 20 min when air is above 80 °F, or every 30 min otherwise.
  2. A HEAT warning when heart rate stays above zone 4 for 10 min while air is above 85 °F. Off-road riding in full gear in an Arkansas summer is real heat stress.
  3. Optional: show the cardiac drift (HR rising at the same speed and effort) as an early sign.
- **Seen in:** Garmin Edge eat-and-drink alerts **(unverified)**. The Physiological Strain Index (Moran 1998) uses HR and core temperature **(unverified)**. The repo already has HR zones and recovery (§24).
- **Hardware:** current hardware (watch HR; air temperature from idea 11 or ECU IAT).
- **Effort:** S.
- **Conflicts:** none.
- **Value:** 3.

## 13. Fatigue: break reminder and "sloppiness index"

- **What:**
  1. A break reminder after 90 min of riding without a 10 min stop.
  2. A sloppiness index: compare the rate of hard landings, lockups, slip events and crash-detector "near hits" per 10 min against his own first 30 min of the ride. Add lap-time drift on a track.

  When the rate doubles while HR is high, show "TIRED? errors ×2". Off-road fatigue shows up as arm pump and mistakes, not drowsiness.
- **Seen in:** car driver-drowsiness systems read steering correction patterns, and Garmin zūmo fatigue warnings exist **(both unverified; no page opened)**. All inputs are already computed (stunts, slip bar, jumps, laps).
- **Hardware:** current hardware.
- **Effort:** S–M.
- **Conflicts:** none. All in `logic` on existing Frame fields.
- **Value:** 3.

## 14. Rear radar on the road (Garmin Varia over BLE)

- **What:** For dual-sport road stretches. Shows a vertical strip on the right screen edge with approaching vehicles' distance and closing speed. Flash the top shift lamps when a fast closer is under 30 m.
- **Seen in:**
  - Garmin Varia radar BLE service `6A4E3200-667B-11E3-949A-0800200C9A66` **(verified, reverse-engineered by users)**. Packet: 1 header byte + 3 bytes per threat (ID, distance in m, speed). Range about 140 m. https://forums.garmin.com/developer/connect-iq/f/discussion/240452/bluetooth-profile-for-garmin-varia-rtl515/1225303
  - Garmin's official protocol is gated behind a request **(verified)**: https://developer.garmin.com/radar-data-ble/overview/
  - Chigee SR-1 **(verified)**: a 77 GHz motorcycle radar, 70 m, $219. It does blind-spot, lane-change and rear-collision warnings, runs standalone with mirror lights, and needs 12 V. Its display protocol is not public. https://www.chigee.com/blogs/radar/motorcycle-blind-spot-detection-sr-1-radar
- **Hardware:** a separate battery radar (Varia RTL515/RCT716, own battery) talking BLE to the C6. Varia is a bicycle product; how it performs at road speeds on a motorcycle is **unverified**.
- **Effort:** M.
- **Conflicts:** raise `CONFIG_BT_NIMBLE_MAX_CONNECTIONS`. The strip must be a small widget for the panel bus. Lamp flash goes through `ctrl`, the only PCA9955B writer.
- **Value:** 2 (3 if road use grows). The SR-1 used standalone is the zero-firmware option.

## 15. Brake flash and post-crash hazard flash (ESP-NOW tail module)

- **What:** The dash already measures deceleration at 500 Hz. A small rear module flashes the tail lamp under hard braking (> 0.6 g). After a crash SOS, it flashes as a hazard light so a downed bike is visible at night.
- **Seen in:** Chigee SR-1 flashes all its lights when time-to-collision drops below a threshold **(verified, URL in idea 14)**. Legality of flashing brake lights on a US street-legal motorcycle (FMVSS 108, Arkansas law) is **unverified** and may forbid the braking part. The post-crash hazard flash on a stopped bike is less likely to be a problem.
- **Hardware:** needs an output, which the dash does not have. Option A: a separate ESP32-C3 + logic-level MOSFET + 12 V buck module at the tail, listening on ESP-NOW. Option B: a spare GPIO on the K-line adapter's C6, if one exists, which needs a board change.
- **Effort:** M–L.
- **Conflicts:** none on the dash; ESP-NOW is on core 1. Lighting changes need a legal check first.
- **Value:** 2.

## 16. Weather and flash-flood alerts from the phone

- **What:** The app polls National Weather Service alerts for the dash's position every 10 min, and sends the type and expiry over GATT. The dash shows "FLASH FLOOD WARNING until 6:15 PM". Ozark low-water crossings and creek-bed trails flood fast, and thunderstorms threaten an exposed rider.
- **Seen in:** REVER BARRACUDA hazard alerts for bad weather and slick roads **(verified)**: https://cra.com/rever-and-charles-river-analytics-introduces-first-of-its-kind-in-app-safety-capabilities-for-motorcycle-riders/ . NWS public alerts API at api.weather.gov **(unverified; no page opened)**.
- **Hardware:** current hardware (phone data).
- **Effort:** S–M.
- **Conflicts:** none.
- **Value:** 3.
- **Rejected:** an AS3935 lightning sensor on I2C0. The ignition's spark EMI will very likely swamp it.

## 17. Rider-marked hazards with warning on the next pass (extension of pace notes / MARK)

- **What:** A long press on a pod button drops a hazard point with a type (washout, ledge, downed tree, wire gate, loose gravel). On the next approach within 300 ft and heading the same way, show "HAZARD: WASHOUT 200 ft" like a pace note. Store points on the SD card, which is legal while moving, unlike NVS. Export them in the GPX download.
- **Seen in:** REVER BARRACUDA rider-reported hazards ("Waze for motorcyclists") **(verified)**: https://www.rideapart.com/news/567008/rever-integrates-road-hazard-warnings/
- **Hardware:** current hardware (pod buttons, GPS, SD).
- **Effort:** S–M.
- **Conflicts:** no NVS while moving, so store on SD. GPS at 1 Hz makes the 300 ft warning about 4 s early at 50 mph; fused speed helps.
- **Value:** 4 for repeat trail loops.

## 18. First-responder medical card (screen and NFC)

- **What:** After an SOS, or on a long press, show an ICE card: name, emergency contacts, allergies, medications, blood type. Also offer an NFC tag on the pod that a responder taps with any phone. The simple version is a passive NTAG215 sticker written once from a phone (under $1, no firmware). The dash-written version uses an NXP NT3H2111 (NTAG I2C plus) on I2C0, so the tag also carries the crash time and position.
- **Seen in:** Twiceme **(verified)**: a battery-free NFC chip in the helmet carries allergies, conditions, medications and emergency contacts; responders read it by holding a phone near it. URL in idea 2.
- **Hardware:** sticker: none. Dash-written: NT3H2111, I2C address 0x55 **(unverified)**, Mikroe "NFC Tag 2 click" or similar **(breakout and price unverified)**, under 1 mA. Works at 100 kHz polled, since writes happen only after a crash.
- **Effort:** S (screen + sticker), M (I2C tag).
- **Conflicts:** medical data is sensitive. Enter it in the app, keep it on the phone and SD, never in logs. No NVS while moving.
- **Value:** 3.

## 19. Deer and animal warning at dusk (road only)

- **What:** Show a DEER icon and an optional toast on paved roads above 35 mph during the hour around sunrise and sunset, with stronger weight in October–December (rut season). Uses the existing sun-elevation code and the OSM road class.
- **Seen in:** deer-collision seasonality from insurer and state data **(unverified; no page opened)**.
- **Hardware:** current hardware.
- **Effort:** S.
- **Conflicts:** none.
- **Value:** 2.

---

## Sources opened or seen

- Polimi crash detection paper: https://re.public.polimi.it/retrieve/e0c31c10-5add-4599-e053-1705fe0aef77/1-s2.0-S2405896319307025-main.pdf
- Specialized ANGi (DC Rainmaker): https://dcrainmaker.com/2018/11/specialized-helmet-sensor.html
- Twiceme on Smith helmets: https://bikerumor.com/twiceme-digital-safety-technology-now-available-on-select-smith-cycling-helmets/
- Tocsen/Aleck Heroes Nearby: https://bikerumor.com/aleck-tocsen-crash-sensor-punks-make-every-helmet-safer-smith-coming-soon/
- REALRIDER: https://apps.apple.com/us/app/id1080699050
- REVER LiveRIDE: https://www.advpulse.com/adv-news/rever-liveride
- REVER BARRACUDA: https://cra.com/rever-and-charles-river-analytics-introduces-first-of-its-kind-in-app-safety-capabilities-for-motorcycle-riders/ and https://www.rideapart.com/news/567008/rever-integrates-road-hazard-warnings/
- Garmin zūmo incident detection: https://www8.garmin.com/manuals/webhelp/zumo396/EN-US/GUID-D172B6AF-7FB8-4242-9B96-52ADB6F15B4F.html
- Garmin Edge incident detection: https://www8.garmin.com/manuals/webhelp/edgeexplore820/EN-US/GUID-F109FB24-B55D-49D2-B388-D042E7FBA965.html
- Samsung satellite (US): https://news.samsung.com/us/samsung-expands-satellite-communication-support-to-galaxy-smartphones-in-the-u-s
- 9to5Google S26 satellite: https://9to5google.com/2026/02/27/samsung-confirms-satellite-connectivity-for-galaxy-s26-and-older-galaxy-devices/
- Varia BLE profile thread: https://forums.garmin.com/developer/connect-iq/f/discussion/240452/bluetooth-profile-for-garmin-varia-rtl515/1225303
- Garmin radar BLE program: https://developer.garmin.com/radar-data-ble/overview/
- Chigee SR-1: https://www.chigee.com/blogs/radar/motorcycle-blind-spot-detection-sr-1-radar
- Dainese D-air (The Drive): https://www.thedrive.com/motorcycles/18613/heres-how-the-dainese-d-air-airbag-system-works
- Dainese Smart Air FAQ: https://www.dainese.com/demonerosso/moto/sport/dainese-smart-air-motorcycle-airbag-vest-frequently-asked-questions/682237814.html

## Best 5

1. Daylight left vs. time back to the truck: current hardware, S–M, value 5.
2. Get-back timer held by the phone: Twiceme/ANGi pattern, M, value 5.
3. Low-speed "bike down, not righted" crash path plus a replay harness: S, value 5.
4. Incident clip (60 s pre-trigger to its own SD file) with optional GoPro tag: M, value 4.
5. "Where am I" no-signal emergency screen with satellite handoff, plus fuel point-of-no-return: S, value 4.
