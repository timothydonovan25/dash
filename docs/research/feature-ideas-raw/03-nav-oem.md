# 03 — Navigation units and OEM TFT dashboards: features to copy

Angle: Garmin zūmo XT2 / Tread 2, Beeline Moto II, Chigee AIO-6, Carpe Iter, Thork (DMD), and OEM apps/TFTs (Honda RoadSync, KTM TFT/KTMconnect, BMW Motorrad Connected, Ducati DMS/Link, Yamaha Y-Connect, My Triumph, Harley Skyline OS, Kawasaki Rideology).

Checked against `docs/features.md` before writing (read-only). Already built and so not proposed: phone GPS backup, phone battery/signal on the PHONE screen, ride summary sent to the phone every 30 s (2.34), L/R lean peaks, SESSION summary, five waypoints, offline routing with off-route reroute, speed limit, pace notes, sun-elevation dimming, crash SOS, TPMS. Noted gaps the repo states itself: **no low-fuel alert** (§33, "the burn model is a guess and there is no fuel-reset action"), **the old arrow-to-waypoint NAV was removed** (navigation.md line 9), **single service interval by engine hours**.

Limits of this research: the shared web-search budget ran out partway through. Honda Africa Twin/CRF450RL TFT, Yamaha Ténéré World Raid and the KTM Connect app page were not reached. I2C part prices, addresses and currents below come from my own knowledge of the parts, not from pages opened in this session; treat them as unverified and check the vendor page before buying.

---

## 1. Fuel log with a refuel action and injector-measured burn (extension of the fuel model)
**What:** A "FUELED" action (pod long-press or CONFIG) resets tank-used to 0; fuel used is integrated from the ECU's injector pulse width × rpm × injector flow rate instead of the idle/WOT guess. Shows mpg for this tank, range left, and a green/orange/red fuel symbol. Each fill is appended to `logs/fuel.csv` (date, odo, engine hours, gallons used by the dash, optional gallons actually pumped entered later on the web page) so the flow constant self-calibrates. This removes both reasons the repo gives for having no low-fuel alert.
**Seen in:** Garmin fuel tracking — symbol green/orange/red, low-fuel warning at a rider-set distance, "Resetting the Fuel Tank Mileage", "Dynamic Fuel Stops" ([fuel tracking](https://www8.garmin.com/manuals/webhelp/zumo395/EN-US/GUID-5C107F8C-9237-4FA7-98F2-1E4EC6997683.html), [low-fuel warning](https://www8.garmin.com/manuals/webhelp/zumo595/EN-US/GUID-FB56B166-950F-4608-97B4-224DDA28B7F5.html)); Yamaha Y-Connect "Fuel Consumption Management" by day/month/year ([Y-Connect](https://global.yamaha-motor.com/business/mc/connectivity/yconnect/sccu.html)); Kawasaki Rideology fuel level, range, average consumption, best mileage ([bike-urious review](https://www.bike-urious.com/tech-review-kawasakis-rideology-app/)).
**Hardware:** Current hardware + the K-line adapter (injector pulse width and ECU rpm already in its ESP-NOW broadcast plan). Falls back to the existing model with no adapter. Pod button for the reset.
**Effort:** M (core module + tests, fuel.csv, web-page entry for pumped gallons).
**Conflicts:** Tank-used must be saved; NVS write only parked/at key-off (power already saves totals at key-off) — fine. None otherwise.
**Value:** 5

## 2. Return-to-truck budget: fuel and daylight "point of no return"
**What:** A single tile that compares the distance back to TRUCK (or START) — along the breadcrumb or a route — with (a) fuel range from idea 1 and (b) time to sunset at the ride's average moving speed. Toast "TURN BACK: 6 mi fuel margin" or "TURN BACK: sunset in 40 min, 55 min to truck". On a trail bike with a small tank, far from roads, this is the most useful thing a nav unit could add.
**Seen in:** Garmin fuel tracking warns "as you approach the maximum estimated fuel distance" and suggests fuel stops by range ([Garmin](https://www8.garmin.com/manuals/webhelp/zumo395/EN-US/GUID-5C107F8C-9237-4FA7-98F2-1E4EC6997683.html)). The daylight half is my own combination: the dash already computes sun elevation (`core/sun/`).
**Hardware:** Current hardware (GPS, waypoints, breadcrumb, sun model).
**Effort:** S–M.
**Conflicts:** None. GPS stuck at 1 Hz is fine for this.
**Value:** 5

## 3. Bring back a straight-line "compass mode" to a waypoint when there is no road graph
**What:** When the destination is off the routing graph (single-track, private land, the truck in a field), show a big bearing arrow and distance to the waypoint, relative to GPS course over ground. Routing needs roads; trails often have none. The repo removed its old arrow NAV when routing landed.
**Seen in:** Beeline Moto II "Compass Mode: points you toward your destination without a route, for exploratory riding" ([Beeline](https://beeline.co/pages/moto-ii)); Tread 2 has a built-in compass ([Garmin newsroom](https://www.garmin.com/en-US/newsroom/?p=5320)).
**Hardware:** Current hardware (GPS course while moving). Optional for heading while stopped: an I2C magnetometer such as MMC5603 (Adafruit 5579, about $7, addr 0x30, under 1 mA) or LIS3MDL (Adafruit 4479, about $10, addr 0x1C/0x1E, about 1 mA). Both work polled at 100 kHz. Caveat: in the pod it turns with the bars and sits near steel; a magnetometer would need hard/soft-iron calibration and is unreliable there.
**Effort:** S (GPS only), M (with magnetometer).
**Conflicts:** None for the GPS version. Magnetometer adds about 1 short read per poll slot to I2C0; fine at 10 Hz.
**Value:** 4

## 4. Per-ride logbook on the dash ("LAST RIDES") and a parked ride summary (extension of SESSION / ride summary)
**What:** At each key-off, append one line per ride to `logs/rides.csv`: date, start/end place, distance, moving time, top speed, L/R peak lean, jumps and best airtime, best wheelie, fuel used, max engine temp. A LAST RIDES screen lists them; an "all-time records" page shows the best of each. When the bike is parked with the engine off for 10 s, show the ride summary card before the rider walks away.
**Seen in:** Rideology riding log (distance, time, average and max speed, max lean each side) ([bike-urious](https://www.bike-urious.com/tech-review-kawasakis-rideology-app/)); Honda RoadSync "Trip History: your driving history is recorded automatically" ([Honda FAQ](https://global.honda/en/voice-control-system/en-top/faq.html)); My Triumph ride summaries ([App Store](https://apps.apple.com/app/my-triumph/id1470040586)); Chigee AIO-6 shows "riding stats for about 10 seconds after the bike is switched off" ([Bennetts](https://www.bennetts.co.uk/bikesocial/reviews/products/motorcycle-technology/chigee-aio-6-review-lte-max-carplay-android-auto)); Garmin automatic ride summaries ([Garmin blog](https://www.garmin.com/en-AU/blog/why-riders-should-use-a-gps-navigator-for-their-motorcycles/)).
**Hardware:** Current hardware (SD card).
**Effort:** S–M.
**Conflicts:** SD only, core 1 — fine. The post-key-off card depends on the dash staying up after VIN cut; if it does not, trigger it on "engine off + stopped" instead.
**Value:** 4

## 5. Last parking location to the phone (extension of waypoints + phone link)
**What:** At key-off, store the position as a PARKED point and push it to Backpack, so the phone can walk the rider back to the bike (trailhead, festival lot, a friend's land). The dash already has TRUCK; this one is automatic and lives on the phone.
**Seen in:** Yamaha Y-Connect "Last Parking Location Record" ([Y-Connect](https://global.yamaha-motor.com/business/mc/connectivity/yconnect/sccu.html)); KTMconnect real-time sharing of "their bike's location" ([KTM](https://www.ktm.com/en-qa/tech-guide/ktmconnect-street-features.html)); Rideology "GPS positions for you and the bike" ([bike-urious](https://www.bike-urious.com/tech-review-kawasakis-rideology-app/)).
**Hardware:** Current hardware (GPS, VIN sense key-off, BLE).
**Effort:** S (one new GATT message + app screen).
**Conflicts:** Key-off NVS write is already allowed. BLE must still be up at key-off; otherwise send on next connect.
**Value:** 3

## 6. ECU fault codes on the dash and on the phone ("malfunction notice")
**What:** The K-line adapter reads Keihin diagnostic trouble codes and the dash shows "ECU FAULT 7: ECT sensor" as an alert, logs it with time and GPS, and the phone shows it. A "clear codes" action, parked only.
**Seen in:** Yamaha Y-Connect "Malfunction Notification … email with the error information … only errors that generate an error code" ([Y-Connect](https://global.yamaha-motor.com/business/mc/connectivity/yconnect/sccu.html)); Thork/DMD OBD dongle "to display live data and monitor vehicle functions" ([MCN](https://motorcyclenews.com/news/2024/september/dmd-motorcycle-navigation-tablet)).
**Hardware:** K-line adapter (ESP-NOW). Unverified: which Honda K-line table holds DTCs on this ECM; the adapter's firmware is not written yet.
**Effort:** M (adapter side mostly).
**Conflicts:** None on the dash. The alert table and health model already exist.
**Value:** 4

## 7. Multi-item maintenance tracker by hours, miles and days (extension of the service reminder)
**What:** Several items, each with its own interval: oil (hours and days), oil filter screen, air filter (hours — dusty trails), valve clearance, spark plug, chain/sprockets (miles), tyres. Each records when it was done (odo, hours, date) to `logs/service.csv`. A SERVICE screen sorts by "most overdue". Web page edits intervals.
**Seen in:** Y-Connect oil-change recommendation "based on mileage and days elapsed" ([Y-Connect](https://global.yamaha-motor.com/business/mc/connectivity/yconnect/sccu.html)); Rideology last service and last oil change, mileage and who did it ([bike-urious](https://www.bike-urious.com/tech-review-kawasakis-rideology-app/)); My Triumph "time or distance to service" ([App Store](https://apps.apple.com/app/my-triumph/id1470040586)); BMW Connected online service scheduling ([App Store](https://apps.apple.com/app/id1250173746)).
**Hardware:** Current hardware. Date from GPS or the phone clock (no RTC needed).
**Effort:** S–M.
**Conflicts:** New CONFIG keys must be appended, never renumbered. "Mark done" writes NVS — parked only, as now.
**Value:** 4

## 8. Weather on the dash from the phone
**What:** Backpack fetches a forecast for the current position (and the nav destination) and sends a small packet: temperature, rain chance next 60 min, wind, sunset time, lightning/storm warning. A weather tile and a toast "RAIN in 25 min". Trail riders in Arkansas get caught by afternoon storms; wet clay trails change the ride.
**Seen in:** Honda RoadSync "forecast for your current location, or for your destination if navigation is active" ([Honda FAQ](https://global.honda/en/voice-control-system/en-top/faq.html)); Y-Connect shows weather on the meter ([Y-Connect](https://global.yamaha-motor.com/business/mc/connectivity/yconnect/iceg/)); Garmin XT2 live weather with satellite view ([Bennetts](https://www.bennetts.co.uk/bikesocial/reviews/products/motorcycle-technology/garmin-zumo-xt2-review-motorcycle-gps)); BMW Connected weather ([App Store](https://apps.apple.com/app/id1250173746)); Chigee LTE weather ([Bennetts](https://www.bennetts.co.uk/bikesocial/reviews/products/motorcycle-technology/chigee-aio-6-review-lte-max-carplay-android-auto)).
**Hardware:** Current hardware (BLE). Work is mostly in the Android app (any free forecast API) plus one GATT message.
**Effort:** M.
**Conflicts:** GATT contract change (§11.1 in radio-and-updates.md). Needs phone data; no signal on many trails, so show the age of the forecast.
**Value:** 4

## 9. Spoken prompts through the phone to the helmet headset
**What:** The dash has no speaker, but the phone does have a Bluetooth headset link. Send short event codes over BLE and let Backpack speak them with Android TextToSpeech: turn-by-turn, **pace notes ("left 3 tightens")**, over-limit, alerts, lap time and delta, "TURN BACK" from idea 2, rain warning. Eyes stay on the trail.
**Seen in:** Honda RoadSync voice guidance and voice feedback ([Honda](https://powersports.honda.com/technology/honda-roadsync)); KTMconnect "turn-by-turn guidance with voice warnings" ([KTM](https://www.ktm.com/en-qa/tech-guide/ktmconnect-street-features.html)); BMW "voice announcements through a communication system" ([App Store](https://apps.apple.com/app/id1250173746)); Beeline audio directions in 9 languages ([Beeline newsroom](https://beeline-newsroom.prowly.com/456200-beeline-unveils-spring-2026-updates-for-moto-iidelivering-smarter-smoother-rides)); Ducati DMS voice directions to the helmet ([Ducati](https://www.ducati.com/ww/en/app-ducati/ducatilink/dms)).
**Hardware:** Current hardware (BLE) + a headset paired to the phone.
**Effort:** S–M (event enum on the dash, TTS + priority queue in the app).
**Conflicts:** None on the dash. Keep messages short to fit BLE notifications.
**Value:** 4

## 10. Map hazard alerts beyond curves: rail crossings, schools, animal crossings, limit drops ahead (extension of pace notes / speed limit)
**What:** The map builder (`tools/routegraph`) also extracts OSM points `railway=level_crossing`, `hazard=animal_crossing` / `deer`, school areas (`amenity=school`), `highway=stop`, and the next lower `maxspeed` on the route. The dash warns 150–300 m ahead: "RAIL X-ING", "SCHOOL", "LIMIT 35 AHEAD". Useful once the bike is street legal on Benton County back roads (deer).
**Seen in:** Garmin rider awareness alerts: school zone, speed limit reduction, speed limit exceeded, railroad crossing, animal crossing, curve, slower traffic, fatigue ([Garmin manual](https://www8.garmin.com/manuals/webhelp/zumo595/EN-US/GUID-EEB783D7-1CEE-47C0-AE49-2380869F02F8.html)); KTMconnect Premium "safety alerts: sharp curves, speed cameras, speed limits, incidents" ([KTM](https://www.ktm.com/en-qa/tech-guide/ktmconnect-street-features.html)).
**Hardware:** Current hardware (SD maps, GPS).
**Effort:** M (map format change + core matcher + tests).
**Conflicts:** Map file format change; keep old maps readable. OSM coverage of these tags is uneven (unverified for NW Arkansas).
**Value:** 3

## 11. Fatigue / break reminder
**What:** After N minutes of riding without a stop of 5+ minutes, a toast "BREAK? 2 h 10 min riding". Can weigh in the watch's heart rate (already received) and air temperature from idea 13 (heat in summer).
**Seen in:** Garmin "Fatigue warning" rider alert ([Garmin manual](https://www8.garmin.com/manuals/webhelp/zumo595/EN-US/GUID-EEB783D7-1CEE-47C0-AE49-2380869F02F8.html)).
**Hardware:** Current hardware.
**Effort:** S.
**Conflicts:** None.
**Value:** 2

## 12. GoPro control from the dash: auto record and highlight tags on tricks
**What:** The C6 connects to the GoPro as a BLE central (Open GoPro API). The dash starts recording when the bike moves, stops when parked, and sends a HiLight tag on every jump, wheelie and lap PB — so finding moments for RaceRender takes seconds. It also puts camera battery and "REC" on the dash and can sync the GoPro clock to GPS time, which helps line up the blackbox with the video.
**Seen in:** My Triumph Connectivity Module "GoPro photo and video control through the TFT system" ([App Store](https://apps.apple.com/app/my-triumph/id1470040586)); Chigee AIO-6 action camera connection, tested with Insta360 X5 ([Bennetts](https://www.bennetts.co.uk/bikesocial/reviews/products/motorcycle-technology/chigee-aio-6-review-lte-max-carplay-android-auto)). Open GoPro BLE commands (shutter, HiLight, set date/time) are from my knowledge of the public Open GoPro spec, not opened in this session.
**Hardware:** Current hardware (C6 BLE as central alongside the phone peripheral link and the TPMS scan).
**Effort:** M.
**Conflicts:** BLE concurrency on the C6 (phone + TPMS scan + GoPro + ESP-NOW from the K-line adapter); check ESP-Hosted forwards a central connection. Not on core 0; no effect on the 3 ms path.
**Value:** 5

## 13. Air temperature, ice/heat warning and barometric elevation gain via an I2C environment sensor
**What:** An environment sensor on the I2C0 cable, outside the hot enclosure: air temperature tile, "ICE?" below 37 °F, a heat note, and barometric altitude for smooth climb rate and total elevation gain per ride (GPS altitude at 1 Hz is noisy). Adds `AirF`, `BaroAltFt` columns to the blackbox for RaceRender.
**Seen in:** Tread 2 "built-in altimeter, barometer, compass, and pitch/roll gauges" ([Garmin newsroom](https://www.garmin.com/en-US/newsroom/?p=5320)); Thork DMD "temperature module" add-on ([MCN](https://motorcyclenews.com/news/2024/september/dmd-motorcycle-navigation-tablet)); Garmin ride summaries include elevation ([Garmin blog](https://www.garmin.com/en-AU/blog/why-riders-should-use-a-gps-navigator-for-their-motorcycles/)).
**Hardware (unverified part data):** BME280 (Adafruit 2652, about $15, addr 0x77 or 0x76, a few µA at 1 Hz, under 1 mA while measuring) or BMP390 (Adafruit 4816, about $11, addr 0x77/0x76, pressure only, better altitude). Plain register reads; 100 kHz polled with no interrupt works. Polling at 1–10 Hz costs well under 1% of I2C0. Mount in a vented spot out of the airflow; ram air pressure at speed biases baro altitude.
**Effort:** S–M (driver + health + Frame fields + `frame_fields.py`).
**Conflicts:** None if polled in the pod's task between pod reads; well within the 50 mA polyfuse.
**Value:** 4

## 14. Enclosure over-temperature protection
**What:** Read the ESP32-P4's internal temperature sensor (and optionally a sensor glued behind the panel). If the dash bakes in the Arkansas sun while parked, dim the backlight and stop non-essential work; warn "DASH HOT". IPS panels and LED drivers age fast when hot.
**Seen in:** Thork DMD "detects bike shutdown, and cuts off the battery in hot conditions to prevent overheating" ([MCN](https://motorcyclenews.com/news/2024/september/dmd-motorcycle-navigation-tablet)).
**Hardware:** Current hardware (P4 on-chip temperature sensor — I believe ESP-IDF supports it on the P4; check the IDF v6 docs). Optional: TMP117 (Adafruit 4821, about $12, addr 0x48, under 0.2 mA) behind the panel.
**Effort:** S.
**Conflicts:** Backlight policy: `keeper` decides the level, `ctrl` writes it — add the thermal cap in `keeper`. None otherwise.
**Value:** 3

## 15. Group ride: friends on the map and preset messages
**What:** Two paths. (a) Phone path: Backpack shares location with friends' phones over the internet and sends their positions to the dash map as dots with name, distance and bearing. (b) Radio path, works with no cell signal: friends carry a cheap ESP32-C6 + GPS "beacon" (or another dash), heard over ESP-NOW, with preset messages from the pod: "STOP", "FUEL", "OK", "HELP". On trails the radio path matters most (sweep rider, lost buddy).
**Seen in:** Garmin Group Ride Radio "location sharing, preset text messages, voice" and Group Ride Mobile via the Tread app ([Garmin manual](https://www8.garmin.com/manuals/webhelp/GUID-5D9F5201-DACC-410E-B525-CCC87BEDACEE/EN-US/GUID-467103BA-F1E0-44D4-98D1-9937FD1A4517.html)); XT2 shows other riders' names, distance and direction, joined by a 6-digit code ([Bennetts](https://www.bennetts.co.uk/bikesocial/reviews/products/motorcycle-technology/garmin-zumo-xt2-review-motorcycle-gps)); KTMconnect real-time route sharing ([KTM](https://www.ktm.com/en-qa/tech-guide/ktmconnect-street-features.html)).
**Hardware:** (a) current hardware + app work. (b) C6 ESP-NOW (already planned for the K-line adapter) + a separate beacon board per friend (ESP32-C6 + GPS, about $25 in parts). ESP-NOW range in the woods is unverified; long-range mode may help.
**Effort:** L.
**Conflicts:** C6 radio time shared with BLE and Wi-Fi; ESP-NOW receive must stay off core 0. Privacy: share only with chosen friends.
**Value:** 3

## 16. Pit board: messages from a phone to the dash at the track
**What:** At the backyard go-kart track or a practice day, a friend's phone (or the rider's own phone at the pit wall over Wi-Fi hotspot web page) sends short messages that flash full-screen: "BOX", "+0.4", "LAST LAP", "P2". Also auto-posts the lap time back to the pit phone.
**Seen in:** Yamaha Y-Connect "Virtual Pit Board: … team members send real-time messages to the rider's meter" with Y-TRAC Rev ([Y-Connect](https://global.yamaha-motor.com/business/mc/connectivity/yconnect/iceg/)).
**Hardware:** Current hardware (BLE via Backpack, or the Wi-Fi hotspot page).
**Effort:** S–M.
**Conflicts:** Wi-Fi hotspot is end-user, not always on — fine for a track session.
**Value:** 3

## 17. Pod indicator LEDs from the MCP23017's spare pins
**What:** Put 2–3 small LEDs in the handlebar pod on spare MCP23017 pins: left/right turn-coming arrows (like Beeline's LED turn alerts), an amber alert LED (fuel, rain, TURN BACK) and a "REC" LED for the GoPro (idea 12). Readable in peripheral vision even when the TFT washes out in sun.
**Seen in:** Beeline Moto II "LED turn alerts" ([Beeline](https://beeline.co/pages/moto-ii)).
**Hardware:** Current hardware: MCP23017 at 0x20, spare GPA0..2 / GPB0..7 set as outputs, LEDs + resistors at 2–5 mA each (3 LEDs about 10–15 mA, inside the 30–40 mA budget). One OLAT write only when a state changes.
**Effort:** S (pod rework + driver output path).
**Conflicts:** Writes share I2C0 with the 200 Hz pod poll — negligible if writes happen only on change. A vibration motor in the grip would draw 60–100 mA and does not fit the polyfuse; it would need its own supply.
**Value:** 3

---

## Considered and left out
- Theft/tamper and geofence alerts while parked (Chigee LTE): the dash is unpowered at key-off; a keep-alive would drain the battery. Not worth it here.
- Live fuel prices (Garmin XT2), image viewer (Y-Connect), CarPlay/Android Auto mirroring (Chigee, Harley), ranking against other users (Y-Connect): little value on this bike or not buildable on this panel.
- Phone notifications, calls, music, phone battery on the dash: already built.

## Best 5
1. GoPro control with auto record and HiLight tags on jumps/wheelies (idea 12) — current hardware, big payoff for RaceRender.
2. Fuel log with refuel action and injector-measured burn (idea 1) — fixes the repo's stated reason for no low-fuel alert.
3. Return-to-truck budget: fuel and daylight "turn back" alert (idea 2) — current hardware, trail-safety feature no OEM has in this form.
4. Spoken prompts (pace notes, turns, alerts) through the phone to the headset (idea 9) — no speaker needed.
5. Straight-line compass mode to a waypoint when off the road graph (idea 3) — restores what trail riding needs.
