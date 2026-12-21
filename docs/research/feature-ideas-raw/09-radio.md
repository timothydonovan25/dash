# 09 — Wireless features on the ESP32-C6 (BLE 5, Wi-Fi, ESP-NOW, 802.15.4)

Scope: new features that use the C6 radio, or a second radio board that the
dash reaches over BLE or ESP-NOW. Already-built radio features (phone media,
calls, SOS text, TPMS, watch heart rate, hotspot, ECU adapter link) are not
re-proposed. Extensions are marked as such.

Research note: the shared web-search budget ran out partway through. Facts
marked **(unverified)** come from general knowledge and were not opened in
this run.

## 0. Radio rules every idea below must respect

These come from the repo (`docs/radio-and-updates.md` §11.3, `features.md`
§35) and the Espressif coexistence guide.

- **BLE connection slots: 2.** `CONFIG_BT_NIMBLE_MAX_CONNECTIONS=2` = phone +
  watch. Any new GATT link (GoPro, radar, Meshtastic node, BLE remote) needs
  a 3rd slot (C6 RAM, not P4 RAM) or must take the watch's slot.
- **The bond store belongs to phones.** A bond made outside the 60 s
  pairing window is deleted (`core/ble/pairing.hpp`). A device that needs
  bonding (GoPro) needs its own bond path.
- **ESP-NOW listens on channel 6** as a Wi-Fi station that joins nothing.
  Joining any access point (a GoPro's Wi-Fi, home Wi-Fi) moves the station
  to that AP's channel. The ECU link then goes deaf until it returns.
- **Espressif's coexistence table (IDF v6.0.1):** ESP-NOW receive with BLE is
  "supported and the performance is stable in STA mode, otherwise not
  supported". SoftAP with a BLE connection is "unstable". So the hotspot and
  BLE together are already the weak case.
  https://docs.espressif.com/projects/esp-idf/en/v6.0.1/esp32/api-guides/coexist.html
- **Passive scanning is cheap.** The observer role already exists for TPMS
  (300 ms / 30 ms). Anything that only advertises (beacons, BTHome, Ruuvi)
  costs no connection slot.
- **Nothing radio touches core 0.** All of this lives in `ble`/`wifi` on
  core 1 and publishes a slot; the shift-lamp path is untouched.
- **ESP-NOW range numbers.** Espressif's own outdoor test (ESP32-C6-DevKitM-1,
  ESP-NOW-LR): about 100 % packet success to 450 m in open fields, 40 % at
  900 m; under 50 % at 400 m in forest; about 100 kbps at 150 m, 10 kbps at
  900 m. https://developer.espressif.com/blog/esp-now-for-outdoor-applications/
  A hobby walk test got 320 m normal and 500 m in LR mode.
  https://makiuto.github.io/p/esp-now-range-test-real-world-results-for-esp32-devices.html
  Trail Tech's sub-GHz buddy tracking claims 0.5–1.5 miles by terrain
  (`docs/competitors.md` §27). Expect ESP-NOW to reach about a third of that
  in woods.
- **LR mode and the hotspot (unverified).** LR is a per-interface protocol
  bit. Phones cannot hear LR rates. Setting LR on the station side only, and
  keeping 802.11b/g/n on the AP side, should keep the hotspot working. Test
  it before relying on it.

---

## 1. GoPro control over BLE (Open GoPro): auto record, time sync, HiLights, status

**What:** The dash pairs with the rider's GoPro (Hero 9 and newer) over BLE.
It (a) sends Set Shutter on when logging starts or speed passes a threshold,
and off after parking; (b) sends **Set Local Date Time** from GPS UTC on every
connect, so the video clock matches the blackbox `GpsUtc` column; (c) sends
**Hilight Moment** at each jump, stunt grade, PB, lap and crash; (d) shows a
recording dot, camera battery and SD space on the dash, with an alert if the
camera stopped. This removes the manual RaceRender alignment and the "rode
the whole trail with the camera off" failure.

- **Seen in:** I2M Chrome Pro 2 starts a GoPro with the data
  (`docs/competitors.md` §7). Official spec: Set Shutter, Set Date Time, Set
  Local Date Time (with UTC offset and DST), Sleep, Keep Alive (0x42 every
  3 s) — https://gopro.github.io/OpenGoPro/docs/ble/control . Hilight Moment
  "can only be used during encoding" —
  https://gopro.github.io/OpenGoPro/docs/ble/hilights . Pairing once per
  client; the camera advertises while on and for 8 h after sleep; connecting
  wakes it; service 0xFEA6; characteristics GP-0072..0077 —
  https://gopro.github.io/OpenGoPro/docs/ble/protocol/ble_setup . Only one
  BLE client at a time; Hero 9+ — https://gopro.github.io/OpenGoPro/faq
- **Hardware:** current hardware (C6 BLE central + GATT client, already used
  for the watch).
- **Effort:** M. GATT client with the TLV protocol, a camera pairing flow in
  CONFIG, a `camera` slot, blackbox column `CamRec`, 3rd connection slot.
- **Conflicts:** needs a 3rd BLE connection (or drop the watch while the
  camera is linked). Needs its own bond, outside the phone pairing policy.
  The GoPro app on the phone cannot hold the camera at the same time (one
  client). Use BLE only; GoPro's Wi-Fi would pull the station off channel 6.
  Camera settings are rejected while recording.
- **Value:** 5.

## 2. On-screen QR clock for GoPro Labs time sync (no radio)

**What:** A CONFIG → Camera → "Sync clock" screen draws a QR code of the
current GPS UTC time, refreshed each second. A GoPro running GoPro Labs
firmware reads it and sets its clock. This gives a precise sync even with a
camera that has no BLE link, and helps cameras without GPS (unverified: Hero
12 and 13 dropped GPS).

- **Seen in:** Open GoPro FAQ: "Multi-cam GPS sync and QR-based time
  calibration require GoPro Labs firmware" — https://gopro.github.io/OpenGoPro/faq
- **Hardware:** current hardware (panel). A QR encoder is small, pure code
  (fits `core/`).
- **Effort:** S.
- **Conflicts:** the time is only as good as the 1 Hz GPS with no PPS; the
  QR must show the time of the fix plus elapsed ms. Exact Labs QR format not
  checked in this run **(unverified)**.
- **Value:** 3 (a fallback for #1).

## 3. Dash as a RaceChrono BLE sensor (GPS + engine + IMU channels)

**What:** The dash exposes RaceChrono's open "DIY BLE device" service. Rpm,
throttle, MAP, lean, g, fused speed, gear go out as CAN-style PIDs; RaceChrono
on the phone logs them with its own analysis and video overlays. This gives a
second, mature analysis tool for the go-kart track and trail days.

- **Seen in:** RaceChrono DIY API: service 0x1FF8; 0x0001 CAN data (Read,
  Notify, 32-bit ID + 1–16 bytes), 0x0002 filter, 0x0003 GPS main (20 bytes),
  0x0004 GPS time; Android and iOS —
  https://github.com/aollin/racechrono-ble-diy-device . RaceBox Micro speaks
  its own protocol and "NMEA standard over BLE" for 15+ apps (RaceChrono,
  LITPro, MX Buddy…) — https://racebox.pro/products/racebox-micro
- **Hardware:** current hardware (BLE peripheral already advertised).
- **Effort:** S–M. One more GATT service; a PID table; notify rate set by
  RaceChrono's filter writes.
- **Conflicts:** GPS is stuck at 1 Hz, so the GPS characteristic is weak;
  let RaceChrono use the phone GPS and take only the engine/IMU PIDs. Same
  phone link as the backpack app (Android shares one link between apps), so
  no new slot. Notify traffic adds radio time; cap at 10–20 Hz.
- **Value:** 3.

## 4. Voice prompts in the helmet through the phone (intercom route)

**What:** The dash cannot speak to a Cardo or Sena itself: the C6 is BLE
only, with no Bluetooth Classic audio (HFP/A2DP). So the dash sends short
"say" events over the existing GATT link, and the backpack app speaks them
with Android text-to-speech. The phone's audio already goes to the
intercom. Events: lap time and delta, turn-by-turn, "service due", "battery
low", "camera stopped", "buddy down" (#6).

- **Seen in:** no open intercom protocol exists. Cardo and UClear announced
  the Open Bluetooth Intercom standard for cross-brand intercom pairing only;
  Sena declined; no third-party access stated —
  https://ultimatemotorcycling.com/2022/06/17/open-bluetooth-intercom-standard-announced-expert-analysis/
  . Cross-brand pairing between Cardo and Sena came by firmware update —
  https://www.revzilla.com/common-tread/cardo-software-update-unlocks-bluetooth-connectivity-with-sena-devices
  (search result only).
- **Hardware:** current hardware + phone app change (backpack only;
  media-player is deprecated).
- **Effort:** S (one GATT characteristic and an Android TTS call).
- **Conflicts:** §11.1 GATT contract change (shared with the app repo).
  None on the dash side.
- **Value:** 4.

## 5. Dash-to-dash buddy tracking over ESP-NOW

**What:** Each bike broadcasts a 30-byte ESP-NOW frame once a second: rider
ID, position, speed, heading, flags (stopped, crashed, needs help). The dash
shows buddies on the breadcrumb map, plus a distance and bearing arrow to
the nearest or chosen rider. A friend without a dash carries a "buddy puck":
an ESP32-C6 board + GPS + LiPo in a pocket or on the bars (about $25–35,
unverified prices).

- **Seen in:** Trail Tech Voyager Pro: up to 20 riders on the map over
  sub-GHz radio, 0.5–1.5 miles, push-button emergency beacon
  (`docs/competitors.md` §27; https://cyclenews.com/2018/04/article/trail-tech-voyager-pro-gps
  confirms 20 riders and the beacon). Voyager Pro4 adds "Buddy Tails"
  (`docs/competitors.md` §28). Range data: Espressif's C6 LR test above.
- **Hardware:** current hardware (C6 ESP-NOW, already listening on channel 6
  for the ECU adapter). The puck is a separate board.
- **Effort:** M (frame in `core/`, peer table, map widgets, puck firmware).
- **Conflicts:** must use channel 6 (it does already). Expect 300–450 m in
  the open and under 400 m in woods; be honest on-screen with "last heard
  N s ago". Transmit makes the radio busier; 1 Hz broadcast is small. Every
  dash and puck must agree on channel 6 and a frame magic distinct from the
  ECU's `0x4B`. No encryption on broadcast; add a group key if wanted.
- **Value:** 4.

## 6. "Rider down" relay to the group (extension of crash detection)

**What:** When crash detection fires and is not cancelled, the dash
broadcasts a crash flag over ESP-NOW (and over Meshtastic, #12, if fitted).
Every buddy dash shows a full-screen alert with distance and bearing to the
downed rider. This works with no cell service, where the existing SOS text
fails.

- **Seen in:** Trail Tech's group emergency beacon (`docs/competitors.md`
  §27; cyclenews link above).
- **Hardware:** current hardware (needs #5).
- **Effort:** S once #5 exists.
- **Conflicts:** none beyond #5. Must repeat the broadcast (lossy radio) and
  must clear on CrashCancel.
- **Value:** 4.

## 7. Pit board: pit-to-rider and rider-to-pit messages at the go-kart track

**What:** A trackside ESP32 base (a board with a small screen and 3–4
buttons, or a laptop with an ESP32 on USB) receives each lap and sector time
from the dash over ESP-NOW and shows a live timing board. The pit person
presses buttons to send "BOX", "LAST LAP", "+0.8" or a gap; it pops up as a
toast on the dash.

- **Seen in:** classic race pit boards; AiM and Starlane do lap data over
  radio (not confirmed in this run **(unverified)**). The dash already
  publishes lap and sector events (features: lap timer).
- **Hardware:** current hardware on the bike. The base is a separate
  ESP32 board on channel 6.
- **Effort:** S–M.
- **Conflicts:** channel 6. Toasts already exist; keep the message set
  fixed and short (no free text while riding).
- **Value:** 3.

## 8. Trackside timing gate over ESP-NOW (fixes 1 Hz GPS lap timing)

**What:** With the GPS stuck at 1 Hz, the GPS finish line is interpolated
from fixes about 10–20 m apart at speed. A trackside node with a laser or
IR break-beam timestamps the crossing to about 1 ms and sends it to the
dash over ESP-NOW. The dash uses it as the lap edge when heard, and the GPS
line when not.

- **Seen in:** AiM and other lap timers use trackside IR beacons for the
  same reason **(unverified in this run)**; the dash's lap timer and its
  GPS line are in features (lap timer).
- **Hardware:** current hardware on the bike. The gate is a separate ESP32
  with a break-beam sensor (about $10–20, unverified) on the track.
- **Effort:** M (time alignment: the dash must stamp the frame's arrival,
  latency is a few ms; one rider at a time on the backyard track).
- **Conflicts:** radio latency jitter of a few ms (fine for lap time). Not
  usable with several riders unless the gate can tell who crossed.
- **Value:** 4 (for the backyard track).

## 9. Remote I/O node: the outputs the dash does not have

**What:** A small ESP32-C6 node with MOSFETs or relays, wired to the bike
loom, takes ESP-NOW commands from the dash. Uses: self-cancelling turn
signals (cancel from the IMU's yaw and lean, already computed), hazard
flash on a crash, brake-light flashing on hard deceleration (from the IMU),
an auxiliary light or horn. The dash has no outputs, so this is the only
way to add them without a new board.

- **Seen in:** self-cancelling and emergency brake-light flashing are OEM
  features on many street bikes **(unverified in this run)**. The ESP-NOW
  link pattern is the K-line adapter's (`features.md` §35).
- **Hardware:** separate board (C6 + drivers, powered from the loom). The
  harness is being remade anyway (CLAUDE.md), which is the time to add it.
- **Effort:** M.
- **Conflicts:** safety: the brake light and signals must work if the radio
  dies. The node may only add behaviour on top of normally wired lamps, and
  must fail to "off/normal" after 500 ms without frames. Street-legal rules
  for Arkansas not checked **(unverified)**. Channel 6.
- **Value:** 3.

## 10. Phone-left-behind alert (extension of the phone link)

**What:** If the bonded phone was connected this power-on, the link drops,
and the bike then moves above 10 mph for 30 s, the dash raises
"PHONE LEFT?". This catches a phone left on the tailgate. It also tells the
rider that crash SOS (which needs the phone) is not available.

- **Seen in:** BLE proximity alarms on hobby projects —
  https://circuitdigest.com/microcontroller-projects/ble-based-proximity-control-using-esp32
  (search result only). Not seen on a competitor dash.
- **Hardware:** current hardware.
- **Effort:** S (rule in `core/`, one alert).
- **Conflicts:** none. Must not fire when the rider never connected a phone.
- **Value:** 4.

## 11. Last-parked location to the phone ("where is my bike")

**What:** At key-off, the dash sends the last good fix to the backpack app,
which stores it and can navigate back to it. The power-fail save already
keeps the fix; this only sends it. Useful at trailheads and big events.

- **Seen in:** ESP32 Find My tags exist mainly for "where is it"
  (https://www.hackster.io/news/eric-nam-demonstrates-openhaystack-s-esp32-powered-airtag-compatibles-but-raises-privacy-warnings-fa65045568b4).
  Home Assistant motorcycle tracker thread (search result only):
  https://community.home-assistant.io/t/motorcycle-tracker-with-home-assistant-integration/1016886
- **Hardware:** current hardware.
- **Effort:** S (GATT field + app change).
- **Conflicts:** the key-off hold-up window is short; send the fix at
  stop-and-park too, not only at cut. No flash write needed (app stores it).
- **Value:** 3.

## 12. Meshtastic / LoRa via a separate node (long-range group text and positions)

**What:** The C6 cannot do LoRa. A separate Meshtastic node (Heltec, RAK or
LilyGO board with its own battery or bike power) sits on the bike. The dash
connects to it as a BLE client, shows group positions and short preset
messages, and sends the dash's own position and crash flag. This reaches
kilometres where ESP-NOW reaches hundreds of metres, and interoperates with
friends who carry Meshtastic nodes and phones.

- **Seen in:** Meshtastic project (not opened in this run; search budget
  ran out) **(unverified: its BLE client API details)**. Trail Tech buddy
  tracking is the competitor equivalent (`docs/competitors.md` §27).
- **Hardware:** separate LoRa board (about $20–40, unverified), linked over
  BLE. The I2C pod bus is not suitable (Meshtastic has no I2C client mode
  that I know of).
- **Effort:** L (protobuf client on the C6 or P4, UI).
- **Conflicts:** needs a BLE connection slot (3rd or 4th). Alternatively let
  the phone app bridge Meshtastic and the dash, which costs no new slot.
- **Value:** 3 (4 for regular group trail rides).

## 13. Ride summary to Home Assistant, by BLE advertisement (BTHome)

**What:** The dash adds a non-connectable advertisement in BTHome v2 format
with odometer, engine hours, hours to service, battery rest voltage and
"last ride" distance. Home Assistant discovers BTHome devices on its own,
through any ESPHome Bluetooth proxy in the garage. No Wi-Fi join, so the ECU
channel and the hotspot are not touched. HA can then remind about service,
log battery health while parked (if the dash is on) and detect arrival.

- **Seen in:** HA users detecting a motorcycle for garage automation —
  https://community.home-assistant.io/t/presence-detection-for-motorcycle-to-open-garage-door/33292
  (search result). Kawasaki bike telemetry into HA over BLE via an ESP32
  proxy — https://community.home-assistant.io/t/kawasaki-motorcycle-bluetooth-for-home-assistant-now-possible/987809
  . BTHome format itself not opened in this run **(unverified)**.
- **Hardware:** current hardware (C6 BLE advertising). Needs an HA Bluetooth
  proxy in range at home.
- **Effort:** S–M (second advertising set or interleaved legacy adverts).
- **Conflicts:** today advertising stops while a phone is connected; a
  second, non-connectable advertising set is needed (NimBLE extended
  advertising, check C6 image size). Data is public in the clear; do not
  include position.
- **Value:** 3.

## 14. Full log upload to home Wi-Fi when parked (station mode)

**What:** When parked at home (GPS inside a home geofence, home SSID seen in
a scan) and key on or USB power, the dash joins home Wi-Fi as a station and
pushes new SD logs to a NAS or HA (HTTP POST or MQTT for the summary). The
rider never pulls logs off the card for RaceRender.

- **Seen in:** HA motorcycle threads above. Competitors use phone apps for
  download (`docs/competitors.md`). Today the dash only offers its own
  hotspot, and the station mode joins nothing (`features.md` §35).
- **Hardware:** current hardware.
- **Effort:** M (station credentials in CONFIG, upload queue, resume).
- **Conflicts:** joining home Wi-Fi moves the station off channel 6, so the
  ECU link is deaf during upload: allow only when parked. Credentials in NVS
  are written only while still (`core::flash::still`). The dash shuts down at
  key-off, so big uploads need key-on or USB. Throughput over ESP-Hosted
  SDIO is untested.
- **Value:** 3.

## 15. Passive BLE ambient sensor: temperature, humidity, barometer (Ruuvi / Xiaomi)

**What:** The dash has no barometer and no ambient temperature. A RuuviTag
(temperature, humidity, pressure, accelerometer) or a Xiaomi LYWSD03MMC
with open firmware, zip-tied under the seat or on the bars, advertises its
readings. The dash's existing TPMS observer scan decodes them. Gains:
ambient temperature (ice warning, air-cooled engine context), barometric
altitude and trend, blackbox columns for RaceRender.

- **Seen in:** not opened in this run **(unverified: Ruuvi data format 5
  is a published open format; the pvvx custom firmware for Xiaomi
  thermometers is open source)**.
- **Hardware:** current hardware + a $20–45 tag (coin cell, no wiring).
- **Effort:** S (one more decoder beside `core/tpms`).
- **Conflicts:** none (passive scan, no slot). Advertising every 1–5 s, so
  slow data only. Mount out of engine heat.
- **Value:** 3.

## 16. Garmin Varia rear radar on road sections

**What:** For dual-sport road sections, a Garmin Varia RTL515 (battery
powered, no wiring) on the rear fender sends approaching-vehicle distance
and speed. The dash shows a side bar with dots and an alert, and a radar
column in the log.

- **Seen in:** Garmin Radar Data BLE program, spec only on request to Garmin
  business development — https://developer.garmin.com/radar-data-ble/overview/
  . Community decode for RTL515: service 6A4E3200-667B-11E3-949A-0800200C9A66,
  packet 1 + 3×n bytes (threat ID, distance m, speed km/h) —
  https://forums.garmin.com/developer/connect-iq/f/discussion/240452/bluetooth-profile-for-garmin-varia-rtl515/1225303
  . The newer RearVue 820 ($299, about 170 m claimed) uses secured BLE for
  extra data; third parties get basics only —
  https://www.dcrainmaker.com/2026/02/garmi-varia-rearvue-radar-820-in-depth-review.html
  and https://forums.garmin.com/developer/connect-iq/f/discussion/431074/garmin-varia-rearvue-820-radar-development/2014389
  . Garmin's motorcycle radar zūmo R1 ($599, 60 m, hard-wired, protocol not
  stated) — https://www.techradar.com/vehicle-tech/hybrid-electric-vehicles/garmin-brings-its-radar-safety-tech-to-motorbikes-for-the-first-time-but-im-not-convinced
- **Hardware:** current hardware + an RTL515 (about $149 used/sale per DC
  Rainmaker).
- **Effort:** M.
- **Conflicts:** needs a BLE connection slot. Reverse-engineered format may
  change with radar firmware. Built for bicycles: off-road vibration, mud and
  a bike that is often as fast as traffic make its alerts less useful. ANT+
  (the open radar profile) is not available on the C6.
- **Value:** 2.

## 17. Insta360 camera control over BLE

**What:** Same as #1 for an Insta360 (start/stop at ride start, photo on a
button).

- **Seen in:** Insta360 X3 BLE remote with ESP32: service 0000be80-…,
  write be81, notify be82; command header + protobuf; start video 0x04,
  stop 0x05, photo 0x03; GPS injection (0x47) only partly working; no work
  on newer models — https://hackaday.io/project/188975-insta360-x3-ble-remote-control-with-esp32
- **Hardware:** current hardware.
- **Effort:** M (reverse-engineered, per model).
- **Conflicts:** connection slot; no official spec; no HiLight or time-sync
  equivalent known.
- **Value:** 2 (the rider uses GoPro).

## 18. Wireless handlebar buttons (BLE HID remote)

**What:** A cheap BLE media remote or a 2–4-button BLE handlebar remote
acts as extra buttons (lap mark, waypoint MARK, camera HiLight, screen
change). It adds buttons without touching the pod's I2C cable.

- **Seen in:** not opened in this run **(unverified)**. NimBLE supports the
  HID-over-GATT client role.
- **Hardware:** current hardware + a $10–30 remote.
- **Effort:** M (HOGP client, key mapping).
- **Conflicts:** needs a connection slot; remotes sleep and reconnect slowly
  (1–3 s), so never for anything time-critical. The pod still has 11 spare
  expander GPIOs, which is the cheaper route for wired buttons.
- **Value:** 2.

## 19. Anti-theft tracking: Apple Find My / Google Find My Device

**What:** A Find My compatible advertisement so the bike can be found
through other people's phones.

- **Seen in:** OpenHaystack: ESP32 firmware, fixed public key, retrieval
  needs a Mac with Apple Mail plugin, experimental, AGPL —
  https://raw.githubusercontent.com/seemoo-lab/openhaystack/main/README.md .
  Google Find My Device ESP32 firmware: "very experimental", no MAC
  rotation, not shown in Google's app, re-registration every 3 days —
  https://www.hackster.io/news/leon-bottger-s-experimental-firmware-turns-any-espressif-esp32-into-a-google-find-my-device-tag-0cb0ea9c08c1
- **Hardware:** **not the dash.** The dash is off at key-off, which is
  exactly when a tracker matters. It needs a node on constant battery power
  with deep sleep (the K-line adapter's C6 could host it only if fed from
  constant 12 V and redesigned for sleep current).
- **Effort:** M–L (and fragile: unofficial protocols).
- **Conflicts:** fixed keys make the bike itself trackable; unofficial use of
  both networks; a $25–30 commercial AirTag or Google-network tag hidden on
  the bike does the job better today.
- **Value:** 2 (recommend a commercial tag instead).

## Ideas checked and rejected

- **BLE OBD dongles.** ELM327-style dongles speak car OBD-II; the CRF250F's
  Keihin K-line needs Honda's own init, which the planned K-line adapter
  already handles. No gain.
- **BLE cycling sensors (speed/cadence 0x1816, power 0x1818).** The bike has
  Hall wheel sensors and a tach; cycling power and cadence mean nothing on a
  motorcycle.
- **Helmet audio direct from the dash.** Impossible: no Bluetooth Classic on
  the C6 (§11.1). Use #4.
- **GoPro control over Wi-Fi.** Joining the camera's AP moves the station off
  channel 6 and kills the ECU link. Use BLE (#1).
- **802.15.4 (Thread/Zigbee/Matter) to the home.** Possible on the C6 but
  needs commissioning and a border router for little gain over #13/#14.
  Not worth the radio time-share.

## Best 5

1. GoPro BLE control: auto record, GPS time sync, HiLights at jumps (#1) — value 5, effort M.
2. Voice prompts to the helmet intercom through the phone app (#4) — value 4, effort S.
3. Dash-to-dash ESP-NOW buddy tracking plus "rider down" relay (#5, #6) — value 4, effort M.
4. Trackside ESP-NOW timing gate to beat the 1 Hz GPS on the go-kart track (#8) — value 4, effort M.
5. Phone-left-behind alert (#10) — value 4, effort S.
