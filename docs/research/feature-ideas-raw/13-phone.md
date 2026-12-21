# 13 — Phone-assisted features (Galaxy S26 companion app over the §11.1 GATT link)

Angle: what the Android app on the S26 (LTE, GNSS, barometer, TTS, Maps intents) can feed the dash, or do for it.

## What the link already does (read from `docs/radio-and-updates.md` §11.1, Dec 2026)

Feed (phone to dash) tags in use: `T A L Y S D P N K G B U Q H W`.
Ctrl (dash to phone) lines in use: media controls, `X` (SOS), `F 1/0` (ask for phone GPS), `W <password>`, `R` (ride summary every 30 s).

Already built, so treated below only as extensions:
- `Q`: the phone's GPS at 1 Hz, used **only while the dash receiver has no fix**. The lap timer and IMU heading ignore it.
- `U`: the phone's clock. `H`: phone battery, charging, signal 0..4.
- `W 1`: the phone starts the dash hotspot and pulls `logs/*.csv` over `/api/logs`.
- `core/sun` already computes sun elevation for night dimming.

Free single-letter Feed tags today: `C E F I J M O R V X Z` (and lower case). Every tag proposed below must be checked against `parseCtrl` and the Feed parser before it is fixed. Unknown tags are ignored by rule, so an old app or old dash keeps working.

## Correction to the brief: phone GPS is probably 1 Hz too

Faster phone GPS is likely **not** available. Two sources report Android phones delivering fixes at about 1 Hz whatever the request interval. One GPSTest maintainer calls it a hardware scheduling limit ([gpstest_android thread](https://groups.google.com/g/gpstest_android/c/pJMOxr5ALpU)); a Stack Overflow thread finds no phone above 1 Hz ([SO archive](https://kiwix.lema.org/stackoverflow.com_en_all_2023-11/questions/42561300/what-is-the-maximum-sampling-rate-for-gps-on-android)). The S26's real rate is **unverified**. The app should measure it (log the gap between fixes) before anyone builds on a faster rate. Idea 1 explains what the phone fix gives even at 1 Hz.

---

## 1. Phone GPS as a full second receiver (extension of `Q`)

**Name.** Send `Q` all the time while riding, not only when the dash has no fix. Let the dash pick, per fix, the source with the better `acc_m`. Let the lap timer use phone fixes. Why: the PA1616D is stuck at 1 Hz with no rework date. A flagship phone usually has dual-frequency L1/L5 GNSS (S26 unverified), so it is often more accurate under trees.
- Two independent 1 Hz sources whose fixes land about 0.5 s apart can be interleaved into roughly 2 Hz of positions. This helps lap-line and sector crossing interpolation. Each source has its own bias, so the interleave needs a per-source offset estimate (median of the difference while both are good).
- Remove BLE latency with the fix's own time: `Q` already carries `unix_ms`. Add the phone's `elapsedRealtimeNanos` age at send time, so the dash back-dates the fix to its true time.
- If the S26 turns out to deliver more than 1 Hz, the same tag carries it unchanged.

**Seen in:** RaceChrono uses phone GPS or external receivers through Android mock location ([RaceChrono forum](https://racechrono.com/forum/d/2706-external-bluetooth-gps-works-at-1-hz-directly-but-4-hz-via-mock-location-why)). Chigee AIO-5 shows speed from GPS, not from the bike ([the-gadgeteer review](https://the-gadgeteer.com/2024/05/13/chigee-aio-5-lite-motorycle-smart-riding-system-review-android-auto-on-my-motorcycle/)). The phone-as-second-source design is my proposal.

**Hardware:** current hardware (C6 BLE, phone GNSS). No I2C.

**GATT / app work:** `Q` gains an optional 9th field `age_ms` (old dash ignores extra fields, so check the parser). New Ctrl `F 2` = "send always". App: keep the location request alive while linked and moving (foreground service already exists for SOS). Dash: source selection in `gnss` merge, lap timer accepts `src=phone` behind a CONFIG switch, per-source bias estimate in `core/phone`. Blackbox: append `GpsPhoneAcc_m` at the end.

**Effort:** M (dash merge + lap timer + tests; app is S).

**Conflicts:** none for the 3 ms path (`ble` and `gnss` are not on the tach path). Phone battery cost of constant GNSS: note it on the PHONE screen.

**Value:** 4. (It would be 5 if the S26 delivered more than 1 Hz; unverified.)

## 2. Voice prompts through the helmet intercom (TTS)

**Name.** The dash has no speaker. The phone speaks for it: turn instructions from the dash's own router, lap time and delta, a jump's airtime, pace notes, and alerts (battery, GPS lost, service due, rain ahead). The phone ducks the music, says the line through the Bluetooth intercom, then restores the music. The rider keeps eyes on the trail.

**Seen in:** Calimoto: turn-by-turn through a Bluetooth headset. Dark Sky: voice weather alerts through a headset ([Cardo's app guide](https://www.cardosystems.com/blog/your-guide-to-the-14-best-motorcycle-apps/)). Chigee AIO-5: voice prompts through headsets or intercoms ([the-gadgeteer](https://the-gadgeteer.com/2024/05/13/chigee-aio-5-lite-motorycle-smart-riding-system-review-android-auto-on-my-motorcycle/)). Beeline Moto II: spoken alerts set up in the app ([beeline.co](https://beeline.co/pages/moto-ii)).

**Hardware:** current hardware (C6 BLE). The intercom pairs with the phone, not the dash.

**GATT / app work:** new Ctrl line `V <prio 0..2> <text ≤ 120 B>` ("say this"). The dash builds the words, so routing and lap logic stay in firmware. App: Android `TextToSpeech` with navigation-guidance audio attributes and transient audio focus with ducking (`setAudioAttributes` exists since API 21; from Android docs, not re-verified line by line). The app drops a line older than 5 s and lets priority 2 cut in. Dash: a `say` queue in `ble`, rate limit (1 line / 3 s), CONFIG → Phone → Voice per category (turns / laps / stunts / alerts).

**Effort:** S for the link and app, M with all categories wired.

**Conflicts:** none. Ctrl is notify on core 1. No flash writes.

**Value:** 5.

## 3. Rain ahead and current weather tile

**Name.** The app polls a weather API every 10 min for the bike's position and for points along the active nav route. The dash shows temperature, wind gust and "Rain in 25 min" or "Rain on route at mile 14". A toast and a voice line (idea 2) fire when rain is due within 30 min. Trail riders on a 250 with no fairing want to know before the clay turns to grease.

**Seen in:** Garmin Tread app: live weather on the navigator ([App Store](https://apps.apple.com/us/app/tread/id1518331465)). MotoMeteo: rain, wind and temperature along the route, timed to arrival ([App Store](https://apps.apple.com/app/id6757950324)). REVER Pro: weather alerts ([SlashGear](https://www.slashgear.com/1755865/motorcycle-apps-find-routes-track-rides)). Chigee AIO-6 LTE: weather on the dash ([Bennetts](https://www.bennetts.co.uk/bikesocial/reviews/products/motorcycle-technology/chigee-aio-6-review-lte-max-carplay-android-auto)). Calimoto **removed** weather and radar in April 2024 ([Calimoto blog](https://www.calimoto.com/en/blog/article/product-updates-april-2024-en)).
- Data source: Open-Meteo, no key for non-commercial use. It has 15-minute precipitation in North America (NOAA RRFS) and daily sunrise/sunset ([docs](https://open-meteo.com/en/docs)). Free tier: 600 calls/min, 10,000/day, CC BY 4.0 attribution ([pricing](https://open-meteo.com/en/pricing)).
- A radar image is too big for the link and the panel budget. Send numbers, not pictures.

**Hardware:** current hardware (phone LTE).

**GATT / app work:** new Feed tag `M <temp_c> <gust_kph> <precip_mm_next60> <mins_to_rain|-1> <code>`, where code is the WMO weather code. Optional `M r <route_mile> <mins>` for rain on route. The route polyline is too big to send, so the dash sends up to 5 points ahead on Ctrl (`O <lat> <lon> <eta_min> …`) while a route is active. App: Open-Meteo client, 10 min timer, only while linked. Dash: `Weather` slot (`ble` writer), a small widget on CRUISE and NAV, an alert in `core/alerts`.

**Effort:** M.

**Conflicts:** none. The weather widget must be a small widget (partial redraw).

**Value:** 4.

## 4. Daylight left and "turn back now" (on-dash, extension of `core/sun`)

**Name.** Show sunset time and minutes of usable light. Warn at 30 min before sunset (or civil dusk). If a TRUCK or CAMP waypoint is set, estimate the time to get back at the ride's average moving speed, and warn "Turn back now" when the return time exceeds the light left. Getting caught in the woods after dark on a bike with a weak headlight is a real risk.

**Seen in:** Open-Meteo returns daily sunrise/sunset ([docs](https://open-meteo.com/en/docs)); MotoMeteo gives sun-glare guidance ([App Store](https://apps.apple.com/app/id6757950324)). The turn-back logic is my proposal.

**Hardware:** current hardware. **No phone needed**: `core/sun` already computes sun elevation from GPS date, time and position. The phone clock (`U`) covers a dash with no fix.

**GATT / app work:** none required. Optional Ctrl `V` line (idea 2) to speak the warning.

**Effort:** S (pure `core/` + test + one widget + one alert).

**Conflicts:** none.

**Value:** 4.

## 5. Overdue check-in (dead-man timer, extension of crash SOS)

**Name.** Before a solo trail ride, set "Back by 5:00 PM" on the dash or in the app. If the ride has not ended (parked at TRUCK, key off at home, or the rider presses OK) by then plus a grace time, the phone texts the SOS contacts with the last known position and time. Crash detection misses a stuck bike, a broken-down bike far from signal, or a slow low-g fall. This covers them.

**Seen in:** BikerSOS: crash alerts plus live location sharing ([Cardo's app guide](https://www.cardosystems.com/blog/your-guide-to-the-14-best-motorcycle-apps/)). Chigee AIO-6: crash countdown, then a call to a contact ([Bennetts](https://www.bennetts.co.uk/bikesocial/reviews/products/motorcycle-technology/chigee-aio-6-review-lte-max-carplay-android-auto)). The overdue timer itself is my proposal (common in hiking beacons; not sourced here).

**Hardware:** current hardware.

**GATT / app work:** new Feed tag `J <unix_ms_due>` (set from app) and Ctrl `J <unix_ms_due|0>` (set or cleared on the dash). The **phone** owns the timer, because the dash may be dead or out of range when it fires. App: an `AlarmManager` exact alarm plus the existing `SosSender` SMS path, with a 2-minute on-phone cancel prompt. Dash: a CONFIG → Phone → Back-by entry and a status icon.

**Effort:** S–M.

**Conflicts:** none. If the phone has no LTE on the trail, the text queues until signal returns. Say so on screen.

**Value:** 4.

## 6. Live location sharing with family

**Name.** While a ride is on, the app shares position every 1–2 min with chosen contacts. At ride start it texts "Out riding, track here"; at ride end it texts "Home, ride over: 34 mi". The dash shows a "SHARING" icon so the rider knows it is on.

**Seen in:** REVER: live friend tracking ([SlashGear](https://www.slashgear.com/1755865/motorcycle-apps-find-routes-track-rides)). Garmin Tread: group ride positions for up to 20 riders ([App Store](https://apps.apple.com/us/app/tread/id1518331465)). Chigee AIO-6 LTE: bike location in the app ([Bennetts](https://www.bennetts.co.uk/bikesocial/reviews/products/motorcycle-technology/chigee-aio-6-review-lte-max-carplay-android-auto)). BikerSOS: live location sharing (Cardo guide above).

**Hardware:** current hardware.

**GATT / app work:** new Ctrl ride-state line `I <0 parked|1 riding|2 ended> <dist_mi>`, sent on change (the `R` line already carries distance every 30 s). App: either periodic SMS with a map link (no server, uses the existing SMS permission), or a small web page the app updates (needs a backend: L). Google Maps location sharing has no public API (from general knowledge; unverified).

**Effort:** S with SMS start/end texts only; L with a live map page.

**Conflicts:** privacy: share only with contacts the rider names in the app. No dash rule conflict.

**Value:** 3.

## 7. Find my bike (parked location to the phone)

**Name.** At key-off (`power` already saves state then), the dash sends its last good fix to the phone. The app stores it and offers "Walk to bike", which opens Google Maps walking directions. Use: you walk away from a stuck or crashed bike to find signal or help, then need to find it again; or a big event lot.

**Seen in:** Chigee AIO-6 LTE: bike location and geofence alerts in the app ([Bennetts](https://www.bennetts.co.uk/bikesocial/reviews/products/motorcycle-technology/chigee-aio-6-review-lte-max-carplay-android-auto)).

**Hardware:** current hardware.

**GATT / app work:** new Ctrl line `Z <lat> <lon> <unix_ms>` at key-off and at BLE disconnect while parked. App: store, show a notification with a `geo:` / `google.navigation:` walking intent (intent format from general Android knowledge). Dash: one line in the key-off path. The phone also records where the link dropped, as a backup.

**Effort:** S.

**Conflicts:** key-off has a short power budget. Send the line **before** the flash save, and do not wait for an answer.

**Value:** 3.

## 8. Phone signal map and "SOS reach" icon (extension of `H`)

**Name.** `H` already carries phone signal 0..4. Append a blackbox column `PhoneSignal` and show a small icon: "No signal: SOS will wait". After a few rides, the GPX/lap web page can colour the trail by signal, so the rider knows where an SOS text would actually go out.

**Seen in:** my proposal. Related: Chigee AIO-6 weather icon goes blank with no 4G ([Bennetts](https://www.bennetts.co.uk/bikesocial/reviews/products/motorcycle-technology/chigee-aio-6-review-lte-max-carplay-android-auto)).

**Hardware:** current hardware.

**GATT / app work:** app sends `H` on every signal change (it may already). Dash: one blackbox column appended at the end, one icon, one colour mode in the web map.

**Effort:** S.

**Conflicts:** none. A missing reading logs 0, per the RaceRender rule.

**Value:** 3.

## 9. Phone barometer for altitude, climb rate and jump height

**Name.** The dash has no barometer, and GPS altitude at 1 Hz is noisy. The app streams phone pressure at 5–10 Hz. The dash gets smooth altitude, climb and descent totals, vertical speed on hill climbs, and possibly jump apex height to pair with airtime.
- Barometer altitude is precise but not accurate. Weather moves it, and phones differ by up to 3 hPa. Use relative altitude, and calibrate with sea-level pressure from a weather service ([SO archive](https://kiwix.lema.org/stackoverflow.com_en_all_2023-11/questions/31541658/android-barometer-altitude-reading-is-wrong)). Open-Meteo gives `pressure_msl` with the weather call in idea 3.
- **Unverified:** whether the Galaxy S26 has a pressure sensor. The app must check `Sensor.TYPE_PRESSURE` and say so.
- A phone in a jacket pocket or backpack sees wind pressure. Jump apex height may be too noisy; climb totals should be fine.

**Seen in:** Chigee AIO-5 Pro Dashboard shows trip elevation difference ([manual](https://www.chigee.com/pages/aio5-evo-manual)); Calimoto shows elevation gain ([SlashGear](https://www.slashgear.com/1755865/motorcycle-apps-find-routes-track-rides)).

**Hardware:** current hardware (phone sensor). The I2C alternative (a BMP390 or similar on the pod bus) belongs to another research angle.

**GATT / app work:** new Feed tag `E <unix_ms> <hPa×100>` at 5 Hz, only while asked (Ctrl `E 1/0`, like `F`). App: sensor listener at the batch rate, low-pass. Dash: fuse into the existing vertical-rate filter in `core/`, with a test; blackbox columns `BaroAlt_ft`, `Climb_ft` appended.

**Effort:** M.

**Conflicts:** BLE traffic: 5 writes/s of about 25 bytes is small next to cover chunks. None otherwise.

**Value:** 3.

## 10. Remote settings over BLE (no hotspot)

**Name.** Change CONFIG items from the app without starting Wi-Fi: shift-lamp rpm, units, voice categories, back-by time. The dash keeps one settings writer (`logic`) and saves to flash only when parked.

**Seen in:** the dash's own hotspot settings editor does this over Wi-Fi. Tread syncs settings-like data wirelessly ([App Store](https://apps.apple.com/us/app/tread/id1518331465)). The BLE path is my proposal.

**Hardware:** current hardware.

**GATT / app work:** new Feed tag `C <key_id> <value>`; `ble` posts `ConfigSet` (the existing path). New Ctrl `C <key_id> <value>` echoes the new value and answers `C ?` with the list. Feed is encrypted-only, so only the bonded phone can change settings. App: a settings screen that reads the list. Dash: parse, range-check in `logic`; `keeper` already defers the flash write until `core::flash::still`.

**Effort:** M.

**Conflicts:** no NVS write while moving: already handled by `keeper`. A key ID is permanent: use the shipped IDs from `test_config`.

**Value:** 3.

## 11. Firmware download through the phone (extension of hotspot upload)

**Name.** The app checks for a new release, downloads the `.bin` over LTE or home Wi-Fi, starts the dash hotspot with `W 1`, and uploads to the existing firmware endpoint. The dash keeps its "parked only" rule and its stable/dev slots. No laptop needed in the garage.

**Seen in:** Chigee AIO-5: firmware updates delivered over Wi-Fi from a connected phone ([the-gadgeteer](https://the-gadgeteer.com/2024/05/13/chigee-aio-5-lite-motorycle-smart-riding-system-review-android-auto-on-my-motorcycle/)). (The AIO-5 EVO manual says SD-card updates instead: [manual](https://www.chigee.com/pages/aio5-evo-manual).)

**Hardware:** current hardware.

**GATT / app work:** no new GATT tag (`W 1` and the hotspot exist). App: a release source. The repo is **private**, so the app needs a GitHub token or a file picker for a `.bin` the rider downloads. Check the image header version against `firmware.txt` before upload. Optional: the C6 `slave_fw` image too.

**Effort:** M (app only).

**Conflicts:** none new; OTA is already parked-only.

**Value:** 3.

## 12. Automatic ride sync and archive (extension of hotspot log pull)

**Name.** When the `R` line stops changing and the bike is parked, the app asks for the hotspot (`W 1`), pulls new logs, and files them as rides with the `R` summary. It then copies them to a chosen Drive folder ready for RaceRender, and frees the rider from the manual step.

**Seen in:** Beeline Moto II: rides logged automatically in the app ([beeline.co](https://beeline.co/pages/moto-ii)). Calimoto: rides saved to a logbook ([SlashGear](https://www.slashgear.com/1755865/motorcycle-apps-find-routes-track-rides)). Motolog: automatic trip start/stop ([Cardo guide](https://www.cardosystems.com/blog/your-guide-to-the-14-best-motorcycle-apps/)).

**Hardware:** current hardware.

**GATT / app work:** none (uses `R`, `W 1`, `/api/logs`). Optional Ctrl `I 2` "ride ended" from idea 6 as the trigger. App: trigger logic, ride list, Storage Access Framework export. Moving logs over BLE alone is possible but slow for 200 Hz detail files; keep Wi-Fi for bulk (BLE throughput numbers not verified here).

**Effort:** S–M (app only).

**Conflicts:** hotspot only when parked (its 3 mph rule already holds).

**Value:** 3.

## 13. Calendar: next event and "leave by"

**Name.** The app reads the next calendar event with a location (for example a work shift) and sends title, start time and destination. The dash shows "Work 2:00 PM, leave in 25 min", using its own router's time from the current position, and offers it as a NAV destination.

**Seen in:** not sourced in this session (Android Auto's calendar app is from general knowledge; unverified). The `G` destination path already exists.

**Hardware:** current hardware.

**GATT / app work:** new Feed tag `c <unix_ms_start> <lat> <lon> <title ≤ 15 B>` (lower case, so it does not clash with settings `C`) (reuse `G` parsing for the coordinates). App: `CalendarContract` read permission, geocode the event location (the app already geocodes for `G`). Dash: one slot, a toast 30 min before, a NAV picker row.

**Effort:** S–M.

**Conflicts:** none. Privacy: only title and place, only to the bonded dash.

**Value:** 2.

## 14. Fuel price next to "nearest fuel" (extension)

**Name.** The dash already finds the nearest fuel from the offline map. The app adds price per gallon for the 3 nearest stations. Low value on a 1.6 gal tank, but useful when choosing between two stations on a dual-sport loop.

**Seen in:** GasBuddy: prices across 150,000+ stations ([Cardo guide](https://www.cardosystems.com/blog/your-guide-to-the-14-best-motorcycle-apps/)); GasBuddy has no public API (general knowledge; unverified). Google Places (New) has a `FUEL_OPTIONS` field, billed at the Enterprise + Atmosphere SKU ([Places data fields](https://developers.google.com/maps/documentation/places/android-sdk/data-fields)). Whether it returns prices in Arkansas is unverified.

**Hardware:** current hardware.

**GATT / app work:** new Feed tag `f <lat> <lon> <price_cents> <name ≤ 15 B>`, up to 3 lines. App: Places Nearby Search with an API key and billing. Dash: match to its own POI by distance, show the price.

**Effort:** M, plus a paid Google API key.

**Conflicts:** none.

**Value:** 2.

## 15. Speed camera alerts (legal note)

**Name.** Warn before a fixed speed camera on road sections of a dual-sport ride.
- Legal: Arkansas permits speed cameras by state or local law ([Stacker/GHSA summary](https://stacker.com/stories/arkansas/more-states-adopt-traffic-enforcement-cameras-heres-where-arkansas-stands)). Radar detectors are legal in private vehicles there, with mounting and military-area limits ([low-offset.com](https://low-offset.com/laws/radar-detectors/arkansas)). That page does not cover camera-alert apps; treat app legality as unverified, not legal advice.
- Better without the phone: OpenStreetMap tags fixed cameras (`highway=speed_camera`, from general OSM knowledge). The map builder could put them in the offline map, and the existing speed-limit warning could fire near them.

**Seen in:** no product in this session's sources showed it (Chigee and Beeline pages do not mention cameras).

**Hardware:** current hardware.

**GATT / app work:** none if done in the offline map. A phone feed would need a paid camera database.

**Effort:** S–M (map builder + one alert).

**Conflicts:** none.

**Value:** 1 (few cameras expected in Benton County; unverified).

## Rejected or weak

- **Phone magnetometer for heading at a stop.** The phone sits in a pocket or backpack, so its orientation to the bike is unknown. Value 1.
- **Weather radar picture on the dash.** Too big for the link and the panel bus; numbers in idea 3 do the job.
- **Live traffic.** Beeline sells a traffic layer ([Beeline newsroom](https://beeline-newsroom.prowly.com/456200-beeline-unveils-spring-2026-updates-for-moto-iidelivering-smarter-smoother-rides)) and Calimoto shows road closures ([Calimoto blog](https://www.calimoto.com/en/blog/article/product-updates-april-2024-en)). Low value on trails; needs a paid routing API. Value 2, effort L.

## Research limits

- The web-search budget ran out partway. RealDash, Torque Pro, OsmAnd, Locus Map, Kurviger detail, Honda RoadSync and Android Auto for motorcycles were not opened. Claims about them are left out.
- Android API details (TTS audio attributes, Maps intents, `CalendarContract`) come from general knowledge, not pages opened today.

## Best 5

1. Voice prompts via the intercom (Ctrl `V`, phone TTS): turns, laps, alerts. S–M, value 5.
2. Phone GPS as a full second receiver (always-on `Q`, accuracy pick, latency fix, lap timer). M, value 4. Phone is likely 1 Hz too.
3. Daylight left and "turn back now" from `core/sun` and the TRUCK waypoint. S, no phone needed, value 4.
4. Rain ahead and weather tile from Open-Meteo (Feed `M`). M, value 4.
5. Overdue check-in: phone-owned back-by timer texts contacts (Feed/Ctrl `J`). S–M, value 4.
