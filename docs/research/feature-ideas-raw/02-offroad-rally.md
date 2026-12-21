# 02 — Off-road, enduro, hare scramble and rally instruments

Angle: what Trail Tech, ICO Racing, RNS, F2R, enduro timekeeping apps and
roadbook apps (DMD2) do that the CRF250F dash v2 does not, and how to build
each on the current board or with a part on the external I2C bus (I2C0, CN1).

**Research limits (honest note).** The shared web-search budget ran out
after 13 searches. Every "Seen in" URL below was opened with WebFetch or
appeared in a search result, unless it is marked *unverified*. I could not
search Koso RX2N / DB-03, RNS TripMaster, Rally Navigator, RallyBlitz,
Terra Pirata, Speedo Cap, Trail Tech Striker/Vapor manuals, or KTM /
Husqvarna / Beta / GasGas off-road dashes. `docs/competitors.md` already
notes the same gaps for Koso DB-EX, KTM EXC and Striker. Part prices,
addresses and currents marked *(memory)* come from my knowledge, not a page.

Checked against the repo so the ideas are new: `docs/features.md` has a ride
summary with riding time and average speed (§ near line 536), five fixed
waypoints routed over OSM (§18), a breadcrumb trip map (§6.4), trip A/B with
a long-press reset only (§6.3), a compass widget (heading-up rose), and a
single engine-hours service interval. Engine temperature from the ECU is
displayed, but no alert in the alert list uses it.

---

## 1. Timekeeping-enduro computer (AMA "minute" mode)

**What.** A screen that keeps a rider on schedule in a timekeeping or
restart enduro. The rider enters key time, row (minute) number and the
route sheet: speed averages by mileage, resets and free time. The screen
shows: on-time mileage (where you should be now), ahead/behind in seconds,
current required speed, the next possible check mileage with a "CHECK
AHEAD" flag 15–20 s before it, and a countdown at each reset. Riders aim for
"the middle of the minute" (:30). Possibles are spaced by distance at the
section's speed average (for example every 0.4 mi at 24 mph), so the dash
can compute them from the route sheet.

**Why for this rider.** It is the classic off-road event computer (ICO,
Trail Tech and phone apps). The dash already has every input it needs:
wheel odometer, fused speed and GPS UTC time. Riding a local enduro then
needs no extra device and no paper roll chart.

**Seen in:**
- Enduro CheckPoint (iOS): route sheet entry for key time, row, speed changes, resets, free time; "Stop – Reset" alert with countdown; "Check Ahead" 15 s before a possible, then "GO". https://apps.apple.com/us/app/id673856607
- Enduro CheckPoint Two: GPS or Bluetooth wheel-sensor mileage, ahead/behind in seconds with colour per state, possibles alert 20 s ahead, triple tap clears the next 3 mi of possibles, handlebar remote advances mileage. https://apps.apple.com/us/app/id1476197435
- Method (key time, rider N one minute behind key time, 0.333 mi/min at 20 mph, "+30 s is perfect time", known/secret/tie-breaker checks, 2.9-mile speedometer check): https://badcurator.org/resources/Magazines/MC-Jun75/How-to-Ride-Enduros-Part-2.pdf
- Possibles spaced by speed average, reset length in minutes, no-check zone after known controls: https://dirtrider.net/forums3/threads/how-to-read-a-roll-jart-chart-and-what%E2%80%99s-really-g.26266/?amp=1
- Known control / secret check / emergency check (seconds recorded): https://americanmotorcyclist.com/road-enduro

**Hardware:** current hardware. Wheel Hall sensor (front) for mileage,
`FusedMPH` for speed, GPS UTC for the clock (1 Hz is enough for a
minute-scale schedule; interpolate seconds with the P4's timer between
fixes). Route sheet entered on the Wi-Fi settings page or as a CSV on the
SD card. Pod buttons for mileage ±0.1 and "next row".

**How to build.**
1. Add `core/enduro/` (pure logic, host-tested): input is time, odometer and a route-sheet table; output is on-time mileage, delta seconds, required mph, next reset, next possible.
2. Load the route sheet from `enduro/route.csv` on SD (storage task, core 1) at mode entry, never while moving.
3. Add a custom-screen preset and Frame fields `EnduroDeltaS`, `EnduroOnTimeMi`, `EnduroNextPossMi` (run `tools/frame_fields.py`).
4. Append blackbox columns `EnduroDeltaS,EnduroOnTimeMi` at the end.

**Effort:** M. **Conflicts:** none (logic task on core 0 is pure math;
file load on core 1; no flash writes). **Value:** 4 if he enters enduros,
2 otherwise. (Whether Arkansas/AMA District clubs run timekeeping or
restart enduros near Benton County is *unverified*.)

---

## 2. Restart / time-control (TC) countdown and test-section timer

**What.** The modern format: transfer sections are "free time" with a
flip-card schedule; tests start on the minute and are scored to the
second. The screen shows the next TC time, a countdown to it, alerts at
16, 8, 4 and 0 minutes, and a stopwatch that starts at the top of the
rider's minute at a test start and stops at the check-out. A timetable
list holds the day's TCs and penalties.

**Why.** Simpler than item 1 and used by restart enduros, sprint enduros
and ISDE-style events. It also works for a group ride with a lunch
deadline ("back at TRUCK by 16:00").

**Seen in:**
- Garmin Connect IQ "enduro timekeeper": countdown to next TC, auto-advance, timetable, alerts at 16/8/4/0 min, penalty input. https://forums.garmin.com/developer/connect-iq/f/showcase/5956/app-df-an-enduro-timekeeper
- RMEC restart format: key time, flip card time, up to 5 riders a minute, tests scored "to the minute and seconds from the top of the riders minute", transfer = free time, 15 min gas stops, disqualified over 1 h 59 s late. https://static1.squarespace.com/static/51c351f0e4b0c89ff2b61cb8/t/587573b6d1758e6efbf9eaab/1484092344395/Section+2.2+RMEC+RACE+FORMATS+-+2017.pdf
- Emergency-check lateness scored in minutes and seconds from the top of the due minute: https://adfcc.memberclicks.net/2023-enduro-rules

**Hardware:** current hardware (GPS UTC clock, pod buttons, shift lamps as
a visual alert since there is no buzzer).

**Effort:** S. **Conflicts:** none. Lamp alerts go through `ctrl` as a
pattern request, the lamps' only writer. **Value:** 3.

---

## 3. Rally odometer: trip ±, OdoPause, OdoQuick and AutoCal (extension of trip A/B and speed fusion)

**What.** Today trip A only resets (long E). A roadbook or route-sheet
odometer needs:
- **Bump up/down** in 0.01 or 0.1 steps to match the book at a landmark.
- **OdoPause:** while the rider is adjusting at speed, distance ridden is held back and added again when the adjustment ends, so the set value is exact.
- **OdoQuick:** one tap on any other screen flashes the distance for 1 s and allows adjustment inside that window.
- **AutoCal:** after each manual correction, learn the ratio between the dash's distance and the route's distance and apply it to later distance; ignore corrections after the rider was lost; reset the learned ratio at the start of each day.
- **Pause meters** for a ferry or trailer stretch; precision 00.00 / 000.0.

**Why.** Every rally, roadbook, dual-sport event and enduro route sheet is
measured with a different wheel and GPS. A ±0.1 every few miles is how
riders stay on the book. AutoCal removes most of those corrections.

**Seen in:**
- ICO Rallye MAX-G manual (AutoCal, OdoPause, OdoQuick, lost-and-return safeguard, reset each day): https://cdn.shopify.com/s/files/1/0369/4061/files/ICO_Rallye_MAX-G_manual_FINAL_EN_PRINT.pdf
- ICO Rallye MAX-2 (wheel-sensor version, same features, 7-stage backup power): https://cdn.shopify.com/s/files/1/0369/4061/files/ICO_Rallye_MAX-2_manual_r6.0.2_EN.pdf
- ICO Rallye CAP manual: https://cdn.shopify.com/s/files/1/0369/4061/files/ICO_Rallye_CAP_manual_EN.pdf
- Trail Tech Endurance II trip adjust up/down on two trips: https://manualmachine.com/trailtech/enduranceii/2497849-user-manual
- DMD2 "Pause meters" and "adjust total & partial to top row": https://docs.dmdnavigation.com/dmdnext/roadbook/

**Hardware:** current hardware (fused wheel + GPS distance, pod buttons;
item 4 adds dedicated buttons).

**Effort:** S. **Conflicts:** the learned ratio must stay in RAM while
moving (no NVS write); save it at stop through `keeper` like the odometer.
**Value:** 4.

---

## 4. Rally thumb switch on the pod's spare expander pins

**What.** A 3-button rally remote (trip up, trip down, mode/reset) wired to
the pod MCP23017's spare GPA0..GPA2. Optional "flip" setting for clutch or
throttle side. A second set on GPB could carry a roadbook scroll switch
(item 5).

**Why.** Rally riders correct the trip with the left thumb without
looking. The dash pod's current buttons are shared with menus, so a
dedicated switch makes item 3 and item 5 usable at speed.

**Seen in:**
- ICO MAX-2 remote thumbswitch, default clutch side, "Flip Thumbswitch" for throttle side: https://cdn.shopify.com/s/files/1/0369/4061/files/ICO_Rallye_MAX-2_manual_r6.0.2_EN.pdf
- DMD2 remote controller menu (Remote 1–4, assignable double tap and long press; generic BLE HID remotes): https://docs.dmdnavigation.com/dmdnext/remote-menu/
- Enduro CheckPoint Two handlebar remote advances mileage and row: https://apps.apple.com/us/app/id1476197435

**Hardware:** current hardware. The pod's MCP23017 at 0x20 already has 11
spare pins with internal pull-ups; the existing 200 Hz poll reads GPIOA and
GPIOB in the same transaction, so **no extra I2C traffic**. Needs a
3-button handlebar switch (any momentary rally switch or a generic
waterproof 3-button switch) and a cable into the pod.

**Effort:** S. **Conflicts:** none (no new I2C bytes; debounce already in
`input`). **Value:** 4 (with item 3).

---

## 5. Digital roadbook on the dash (OpenRally GPX or PDF pages)

**What.** A ROADBOOK screen that scrolls tulip boxes by trip distance:
each row shows total distance, partial distance, the tulip image and a
notes box, plus a CAP box when the book gives one. "Next box on top" when
reached / halfway / right after passing. Day and dimmed-paper night modes.
A host tool (`tools/roadbook`) converts a roadbook (OpenRally GPX, or PDF
pages from Rally Navigator / DMD HUB) into RGB565 tiles on the SD card.

**Why.** Replaces a paper roll and an F2R holder for local rally-raid
training, dual-sport events that hand out roadbooks, and ADV rally events.
The rider likes data and builds tools; a roadbook generator from his own
GPX trails is a fun host-side project.

**Seen in:**
- DMD2 roadbook: PDF, GPX and OpenRally formats; tulip strip beside a data column; partial and total per box; auto-follow by trip; dimmed day paper at 25/40/55 %; remote pages and adjusts trips. https://docs.dmdnavigation.com/dmdnext/roadbook/
- DMD HUB roadbook generator from a route or track: https://docs.dmdnavigation.com/hubweb/roadbook-generator/
- F2R RB850 paper holder + ICO kits (in `docs/competitors.md` §44).
- Rally Navigator, RallyBlitz, Terra Pirata: *unverified* (search budget ran out).

**Hardware:** current hardware (SD for tiles, 480×320 panel shows 2–3
rows). The tulip column is a widget redrawn only on scroll.

**Effort:** L (format parsing on host, tile cache, scroll widget).
**Conflicts:** panel bus: a scroll redraws a large area (~⅓ frame, ~4 ms);
do it only on a box change, never every frame. SD reads on core 1. The
OpenRally file format spec itself was not readable (site's robots.txt
failed), so its exact fields are *unverified*. **Value:** 3.

---

## 6. Rally waypoint validation and speed zones (training mode)

**What.** Load a GPX/OpenRally route with typed waypoints. The dash marks
each waypoint Validated or Missed inside its radius, hides masked
waypoints (WPM) until within the opening radius (DMD2 uses about 800 m),
shows DZ/FZ speed-zone limit, current speed and distance to zone end, and
tallies penalties for a results page shared over Wi-Fi.

**Why.** Turns any trail loop into a scored navigation game, like the
stunt scoring the dash already has. Good for practising for a rally-raid
or a dual-sport navigation event.

**Seen in:** DMD2 roadbook: validated/missed waypoints, penalties, masked
waypoints with ~800 m reveal, zone limit and distance to end, results view.
https://docs.dmdnavigation.com/dmdnext/roadbook/

**Hardware:** current hardware. 1 Hz GPS is acceptable for radius checks
of tens of metres at trail speed; dead-reckon position between fixes from
fused speed and heading.

**Effort:** M (standalone) or S on top of item 5. **Conflicts:** none. The
speed-zone warning is an extension of the existing over-limit warning;
reuse its alert. **Value:** 3.

---

## 7. CAP / steer-to-bearing cue (extension of the compass widget)

**What.** A large "CAP" number (course over ground, degrees) like a rally
CAP repeater, plus a steering cue "L 15°" / "R 40°" towards the next
waypoint or the roadbook's CAP. Hold the last CAP, flashing, when GPS is
lost.

**Seen in:**
- ICO Rallye MAX-G CAP page; holds last CAP when GPS is lost: https://cdn.shopify.com/s/files/1/0369/4061/files/ICO_Rallye_MAX-G_manual_FINAL_EN_PRINT.pdf
- Rally Raid Products MAX-G listing (CAP, 5 Hz GPS): https://www.rallyraidproducts.co.uk/products/rrp-387-ico-racing-rallye-max-g
- DMD2 live steering cue with L/R degrees and bearing to next point: https://docs.dmdnavigation.com/dmdnext/roadbook/

**Hardware:** current hardware (GPS course; gyro yaw fills the 1 s gaps).

**Effort:** S. **Conflicts:** none. **Value:** 3.

---

## 8. Magnetometer for heading when stopped or crawling

**What.** A 3-axis magnetometer, tilt-compensated with the IMU, so the
compass and CAP are right at a standstill and at walking pace, where GPS
course is noise (and at 1 Hz, slow).

**Why.** In hard-enduro and tight woods, the rider is often stopped at a
fork. GPS course needs motion.

**Seen in:** compass on Beeline Moto II (accelerometer, gyro, magnetometer;
`docs/competitors.md` §49). ICO and RNS use GPS course only.

**Hardware:** Adafruit LIS3MDL triple-axis magnetometer, STEMMA QT, $9.95,
I2C 0x1C or 0x1E. https://www.adafruit.com/product/4479 Current under
1 mA *(memory)*. 100 kHz polled at 10–20 Hz, 6 bytes a read, under 1 % of
the bus; no interrupt needed.

**Effort:** M (hard- and soft-iron calibration routine, tilt
compensation in `core/`, health reporting).

**Conflicts:** **mount location.** The pod is on the handlebar and turns
with the steering, so a magnetometer there measures bar heading, not bike
heading. Mount it on a fixed part through a breakout spliced into the CN1
cable, away from the steel frame, ignition coil and the wheel-sensor
magnets. If the dash itself rides on the bars, this idea fails. Whether
the dash is bar- or frame-mounted is *unverified*. **Value:** 2.

---

## 9. Buddy tracking over LoRa (Meshtastic node paired by BLE)

**What.** Show riding buddies on the MAP screen: name, colour arrow,
distance and bearing, a "last seen" age, "signal lost" after 5 min, and a
buddy beacon / "need a hand" state that flashes on everyone's screen.
Positions come from a Meshtastic LoRa node on the bike (or in a pack),
read by the dash's C6 as a BLE central, or relayed by the backpack app.

**Why.** `docs/competitors.md` names Trail Tech's buddy tracking as "the
one off-road feature with no equivalent here". Ozark trails have little
cell coverage; testers say it cut waiting for friends.

**Seen in:**
- Trail Tech Voyager Pro manual: sub-GHz radio, groups, call-tags, buddy beacon (flashing red marker, "not a rescue beacon"), buddy zoom, last-known position for out-of-range buddies, external antenna required. https://cdn1.polaris.com/globalassets/trail-tech/2020/home/pdf/9200-manual.pdf
- Dirtbiketest review: about 4–5 mi range in open terrain, units relay positions through a mesh, high power draw. https://dirtbiketest.com/product-tests/trail-tech-voyager-pro-gps/
- Voyager Pro launch (up to 20 buddies, no cell service, $599.95): https://www.advpulse.com/adv-products/trail-tech-voyager-pro/
- DMD2 Live Event states (Active, Break, Need a hand, Finish safe) and "Signal lost" after 5 min: https://docs.dmdnavigation.com/dmdnext/hub-live-event/
- Meshtastic BLE client API: service 6ba1b218-15a8-461f-9fa8-5dcae273eafd; ToRadio / FromRadio / FromNum; NodeDB download keeps the latest Position per node. https://meshtastic.org/docs/development/device/client-api/

**Hardware:** a separate board, not I2C. Any Meshtastic LoRa node
(Heltec, RAK, LilyGO class; roughly $20–40 *(memory)*) on its own battery
or a 5 V supply from the bike, plus an antenna. Each buddy needs a node
too (with the Meshtastic phone app, they need no dash). Two paths:
1. **Dash C6 as BLE central** to the node (NimBLE can run central and peripheral together; on this board that is *untested*).
2. **Backpack app** connects to the node and forwards buddy positions over the existing GATT contract (new Feed tag). Easier, but needs the phone on.

An all-ESP-NOW alternative (friends carry small ESP32 + GPS tags) avoids
LoRa but needs custom hardware for every buddy; ESP-NOW long-range mode on
the C6 and its real range in woods are *unverified*.

**Effort:** M (path 2) to L (path 1). **Conflicts:** radio work stays on
core 1 (`ble` task); BLE central + phone link concurrency on the C6 over
ESP-Hosted needs a bench test; no I2C load. **Value:** 4.

---

## 10. Off-grid SOS over the mesh (extension of crash SOS)

**What.** When the crash countdown expires and the phone has no cell
signal (or no phone link), send the crash position over the Meshtastic
node (item 9) to the group, and keep re-sending until cancelled. Show
"SOS SENT (mesh)" and buddies' acknowledgements.

**Seen in:** DMD2 Live Event: SOS crosses from the event to the group and
state changes "wait for signal" (the weakness this fixes):
https://docs.dmdnavigation.com/dmdnext/hub-live-event/ — Voyager Pro buddy
beacon: https://cdn1.polaris.com/globalassets/trail-tech/2020/home/pdf/9200-manual.pdf

**Hardware:** item 9's node. **Effort:** S after item 9. **Conflicts:**
none. **Value:** 4 (depends on item 9).

---

## 11. GPX track import, follow and retrace-to-start ("track back")

**What.**
- Load a GPX track from the SD card (a friend's ride, an event loop, or a past ride), draw it under the breadcrumb on MAP, and show distance off-track and distance along it.
- **Track back:** reverse the current ride's breadcrumb and guide back along it to START or TRUCK, with turn arrows from the trace's own bends, when the way back is a trail the OSM router does not know.

**Why.** The existing router (§18, `docs/navigation.md`) routes on OSM ways;
single-track and private land are not in it. Retracing the ridden trace is
the off-road "get me back to the truck". GPX following is what Voyager
testers used most.

**Seen in:**
- Voyager Pro: GPX tracks, routes and waypoints from microSD, track recording with auto-split, reverse or hide track arrows. https://cdn1.polaris.com/globalassets/trail-tech/2020/home/pdf/9200-manual.pdf
- Dirtbiketest: "reliable tracking and easy GPX file following", track-up map most used. https://dirtbiketest.com/product-tests/trail-tech-voyager-pro-gps/
- DMD2 GPX tracks & routes: https://docs.dmdnavigation.com/dmdnext/map-gpx/
- A named "TracBack" feature (Garmin) was not opened: *unverified*. The Voyager manual does not name track back.

**Hardware:** current hardware (SD, MAP widget, trace ring). Store the full
ride trace to SD on core 1 so track back works past the ring's length.

**Effort:** M. **Conflicts:** none (simplify the trace with
Douglas-Peucker on core 1; the map widget already exists). **Value:** 5.

---

## 12. Trail surface and difficulty from OSM tags

**What.** Keep `tracktype` (grade1 solid … grade5 soft), `smoothness` and
`surface` in the routegraph. Show the current way's grade on NAV/MAP, colour
dirt roads by grade, add a route option "avoid grade4–5" (or "prefer
dirt" for dual-sport fun), and log `TrackGrade` in the blackbox.

**Why.** On a 250 trail bike in the Ozarks, knowing that the next county
road is grade5 clay (or paved) changes the route choice, especially after
rain.

**Seen in:** OSM tracktype grades and the related smoothness / surface
keys: https://wiki.openstreetmap.org/wiki/Key:tracktype. `navigation.md`
already routes `highway=track` and unpaved surfaces but does not show them.
No competitor page opened shows this (*unverified* for products).

**Hardware:** current hardware (map builder change, `map.rgf` format bump).

**Effort:** M. **Conflicts:** map file grows a few bits per edge; RAM and
SD budget to check. **Value:** 3.

---

## 13. Engine over-temperature warning with heat-soak trend (extension of ECU display)

**What.** Yellow and red engine-temperature thresholds from the ECU's
engine temperature, an alert box, and a shift-lamp pattern. Add a trend:
"minutes to red at this rate" during slow technical riding, and a
"let it cool" hint when stopped with the engine idling hot.

**Why.** The CRF250F is air-cooled. Hard-enduro crawling and long idling
heat it with little airflow. Trail computers make this their main alert.

**Seen in:**
- Voyager Pro: adjustable yellow and red temperature alert lights, CHT sensor for air-cooled engines: https://cdn1.polaris.com/globalassets/trail-tech/2020/home/pdf/9200-manual.pdf
- Trail Tech Vapor LEDs blink on over-temperature (`docs/competitors.md` §29).
- Dirtbiketest: "temperature monitoring and programmable warning lights": https://dirtbiketest.com/product-tests/trail-tech-voyager-pro-gps/

**Hardware:** current hardware once the K-line adapter firmware sends
engine temperature (ESP-NOW). Shift lamps as the visible alert (no buzzer).

**Effort:** S. **Conflicts:** lamp pattern goes through `ctrl` (only
writer); the alert must not override shift-lamp timing at high rpm (give
shift priority). Thresholds are guesses until measured on this bike.
**Value:** 4.

---

## 14. Multi-item maintenance by hours OR distance (extension of the service reminder)

**What.** Several service items, each by engine hours or by miles: oil,
oil filter screen, air filter (with a "dusty ride" shorten option), chain,
valve check, spark plug. A list screen with remaining hours/miles per item
and "done" to reset each one while parked.

**Why.** The dash has a single interval by engine hours. A trail bike
needs air-filter and chain care on a different cycle from oil.

**Seen in:** Trail Tech Endurance II maintenance countdown, selectable by
distance (ODO) or ride time (ART): https://manualmachine.com/trailtech/enduranceii/2497849-user-manual
— ICO MAX-G resettable hour meter for maintenance:
https://www.rallyraidproducts.co.uk/products/rrp-387-ico-racing-rallye-max-g

**Hardware:** current hardware. **Effort:** S. **Conflicts:** resets write
NVS: allow them only when `core::flash::still`. New CONFIG keys get new
permanent IDs. Honda's CRF250F service intervals are *unverified* here.
**Value:** 4.

---

## 15. Barometric altimeter and ambient temperature in the pod

**What.** A barometer gives smooth altitude, total climb and descent per
ride, a better climb rate for the existing jump/lift filter, and density
altitude. Its temperature reading gives ambient air temperature like the
Voyager's cluster screen.

**Why.** GPS altitude at 1 Hz is noisy and slow. Climb totals and hill
profiles are good RaceRender overlay columns (`AltBaroFt`, `ClimbFt`,
`AmbientF`, appended at the end).

**Seen in:** Voyager Pro cluster shows elevation and ambient temperature:
https://cdn1.polaris.com/globalassets/trail-tech/2020/home/pdf/9200-manual.pdf

**Hardware:** Adafruit BMP390 STEMMA QT, $10.95, relative accuracy ±3 Pa
(about ±0.25 m): https://www.adafruit.com/product/4816 . I2C address 0x77
(0x76 with a jumper) and current well under 1 mA *(memory)*. 100 kHz polled
at 25 Hz: about 9 bytes a read, roughly 0.8 ms, about 2 % of the bus. No
interrupt needed.

**Effort:** S–M (driver, health, fusion into the existing climb filter).
**Conflicts:** sun on the pod heats the sensor (wrong ambient reading;
mount it shaded, in the cable splice). Needs a vented, waterproof housing
(a membrane vent). Driver must be polled from the task that owns I2C0 and
must not stretch a pod poll. **Value:** 3.

---

## 16. Hare-scramble race mode (extension of the lap timer)

**What.** A race clock that counts down the race length (for example 2 h),
lap count, last lap against average, laps left at this pace before the
checkered flag, a pit-stop timer, and laps left on fuel from the fuel
model.

**Why.** Hare scrambles are the most common amateur off-road race in the
US Midsouth. The lap timer already finds the finish line; this adds the
race context a rider needs in a timed race.

**Seen in:** no product page opened (search budget ran out): *unverified*.
The RMEC rules above cover enduro formats, not hare scrambles.

**Hardware:** current hardware. **Effort:** S. **Conflicts:** none.
**Value:** 3.

---

## 17. Cylinder-head temperature by thermocouple (independent of the ECU)

**What.** A K-type ring thermocouple under the spark plug read by an I2C
amplifier, for a head temperature that works without the K-line adapter.

**Seen in:** Voyager Pro supports a cylinder-head/CHT sensor for air-cooled
engines: https://cdn1.polaris.com/globalassets/trail-tech/2020/home/pdf/9200-manual.pdf

**Hardware:** Adafruit MCP9600 I2C thermocouple amplifier, $15.95, K/J/T/N/S/E/B/R,
3.3 V: https://www.adafruit.com/product/4101 . Default address 0x67 and a
current near 1.5 mA *(memory)*. Known to clock-stretch on some hosts
*(memory, unverified)*; 100 kHz polled at 2–5 Hz is fine if the ESP-IDF
I2C master's timeout tolerates the stretch. The thermocouple wire must run
from the head to the I2C breakout.

**Effort:** S. **Conflicts:** clock stretching could delay a pod poll;
bench-test it. Redundant once the K-line adapter works (item 13).
**Value:** 2.

---

## Not proposed, and why

- **Paper roadbook holder motor (F2R RB850):** needs a motor output and power; the dash has no outputs.
- **Speedo Cap / second CAP repeater:** the dash panel already shows CAP (item 7).
- **KTM / Husqvarna / Beta / GasGas off-road dashes:** could not research (search budget); `docs/competitors.md` §54 also found nothing for the EXC.

## Sources opened

- https://cdn1.polaris.com/globalassets/trail-tech/2020/home/pdf/9200-manual.pdf
- https://dirtbiketest.com/product-tests/trail-tech-voyager-pro-gps/
- https://www.advpulse.com/adv-products/trail-tech-voyager-pro/
- https://manualmachine.com/trailtech/enduranceii/2497849-user-manual
- https://fortnine.ca/assets/pdf/trail-tech/010-elv-197.pdf
- https://cdn.shopify.com/s/files/1/0369/4061/files/ICO_Rallye_MAX-G_manual_FINAL_EN_PRINT.pdf
- https://cdn.shopify.com/s/files/1/0369/4061/files/ICO_Rallye_MAX-2_manual_r6.0.2_EN.pdf
- https://cdn.shopify.com/s/files/1/0369/4061/files/ICO_Rallye_CAP_manual_EN.pdf
- https://www.rallyraidproducts.co.uk/products/rrp-387-ico-racing-rallye-max-g
- https://crosscountryadv.com/?p=346
- https://docs.dmdnavigation.com/dmdnext/roadbook/
- https://docs.dmdnavigation.com/dmdnext/remote-menu/
- https://docs.dmdnavigation.com/dmdnext/hub-live-event/
- https://docs.dmdnavigation.com/ (index; roadbook generator and GPX pages listed)
- https://apps.apple.com/us/app/id673856607
- https://apps.apple.com/us/app/id1476197435
- https://forums.garmin.com/developer/connect-iq/f/showcase/5956/app-df-an-enduro-timekeeper
- https://badcurator.org/resources/Magazines/MC-Jun75/How-to-Ride-Enduros-Part-2.pdf
- https://dirtrider.net/forums3/threads/how-to-read-a-roll-jart-chart-and-what%E2%80%99s-really-g.26266/?amp=1
- https://americanmotorcyclist.com/road-enduro
- https://adfcc.memberclicks.net/2023-enduro-rules
- https://static1.squarespace.com/static/51c351f0e4b0c89ff2b61cb8/t/587573b6d1758e6efbf9eaab/1484092344395/Section+2.2+RMEC+RACE+FORMATS+-+2017.pdf
- https://meshtastic.org/docs/development/device/client-api/
- https://wiki.openstreetmap.org/wiki/Key:tracktype
- https://www.adafruit.com/product/4816 · https://www.adafruit.com/product/4479 · https://www.adafruit.com/product/4101
