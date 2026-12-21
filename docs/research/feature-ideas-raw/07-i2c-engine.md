# 07 — Engine and chassis sensors on I2C (and where each should live)

Angle: the sensors that data-logging racers add (engine temperatures, analog
transducers, suspension travel, power monitoring, IR temperature), and which
**home** each one should use on this bike.

Research note: the shared web-search budget ran out partway through. Facts
marked *(unverified)* come from memory of datasheets, not from a page opened
in this session. Every "Seen in" URL below was opened or appeared in search
results in this session.

---

## 0. First decision: three homes for a sensor

Every idea below names one of these homes.

| Home | What it is | Good for | Limits |
|---|---|---|---|
| **A. CN1 / pod (I2C0)** | A breakout spliced into the 0.5 m pod cable, or inside the pod housing | Sensors at the handlebar or steering head, and thermocouples (the thermocouple wire, not the I2C, makes the long run) | 100 kHz, polled, ~10% busy already; ~30–40 mA spare through F2; **owned by the `input` task on core 0** (architecture §: "I2C0 — handlebar pod only, owned by `input`"). A crushed sensor cable takes the pod down with it. |
| **B. Sensor node under the seat (ESP-NOW)** | A second small ESP32-C6 board (for example a Seeed XIAO ESP32-C6 class board, ~$5–7 *(unverified price)*) with a Qwiic/STEMMA hub, its own 3.3 V regulator from bike 12 V, broadcasting frames on channel 6 like the K-line adapter | Anything near the engine, shock, battery or exhaust; anything needing 200–500 Hz | One more board to power and seal. Dash must accept a second ESP-NOW sender (the dash side today "takes the first adapter it hears"). |
| **C. The existing K-line adapter** | The delivered ESP32-C6 adapter (IO2 noted unused in `kline-adapter/review.md` §12) | Not recommended for this rev | **No I2C header was designed in**; spare C6 pins are module pads only. Its regulator is already tight: the review notes the C6 peaks at 382 mA against the TPS7B82's 310 mA minimum limit. Adding sensors to that rail makes it worse. A **next revision** could add a Qwiic header and a separate sensor LDO — then B and C merge. |

**Recommendation:** use home **A** only for handlebar-area sensors and
thermocouples. Put everything else on home **B**. Do not run raw I2C 1.5 m
to the shock or battery on the pod's bus.

**If you still want wired I2C to the rear:** a PCA9615 differential pair
(SparkFun QwiicBus EndPoint, $14.95 each, two needed; SparkFun claims 100 ft
over Ethernet cable and powers 3.0–5.5 V) works at 100 kHz.
Seen in: https://www.sparkfun.com/products/16988 ,
https://learn.sparkfun.com/tutorials/qwiic-differential-i2c-bus-extender-pca9615-hookup-guide/all .
Put it behind a TCA9548A mux channel so a cut rear cable cannot hold the
pod's SDA low. Even so, home B is safer: a radio link has no connector in
the mud and fails without touching the pod.

**Firmware fit for home A (applies to every A idea):** `input` owns I2C0
(one owner per bus). Add a "slow slot": after every Nth pod read, do one
sensor transaction (for example one per 10 pod cycles = 20 Hz). Publish the
result through a new `Published<T>` slot written only by `input`. Each
transaction is under 1 ms at 100 kHz, so the 200 Hz pod poll and the 3 ms
tach path (on `ctrl`, priority 18, above `input` at 9) are unaffected.

---

## 1. Cylinder-head temperature (CHT) under the spark plug

**Name** — A K-type thermocouple washer under the spark plug plus an
MCP9600 amplifier. The bike is air-cooled with no coolant, and it overheats
in slow, technical trail sections. CHT responds faster to the head than the
ECU's engine-temperature reading. Show a CHT gauge, a CHT over-limit alert,
peak CHT per ride, and a "let it idle / shut it off" cool-down hint at
stops.

**Seen in:** AiM under-plug CHT thermocouple, K type, 10 mm or 14 mm,
0–300 °C, £70 — https://www.aimshop.com/products/aim-under-plug-temp-mignon-plug-motorcycle .
Trail Tech TTO spark-plug sensor —
https://www.revzilla.com/dirt-bike/trail-tech-tto-temperature-meter-spark-plug-sensor-surface-mount .
KOSO spark-plug temperature sensor — https://www.fc-moto.de/en/KOSO-Temperature-sensor-for-spark-plug .
Starlane Corsaro and Alfano units list temperature inputs (`docs/competitors.md` §6, §14, §15).

**Hardware:** MCP9600 — Adafruit #4101 ($15.95,
https://www.adafruit.com/products/4101) or SparkFun Qwiic MCP9600
(https://www.sparkfun.com/sparkfun-qwiic-thermocouple-amplifier-mcp9600-screw-terminals.html).
I2C 0x60–0x67 (Adafruit default 0x67). Datasheet: 1.5 mA typ / 2.5 mA max
while converting; **I2C maximum is 100 kHz** (matches I2C0 exactly);
14-bit conversion 20 ms, 12-bit 5 ms; it **clock-stretches at least 60 µs**
after a read ACK (https://cdn.sparkfun.com/assets/9/0/b/0/3/MCP9600_Datasheet.pdf).
Adafruit notes it NAKs zero-length writes, so it can hide from bus scans.
Polled at 4 Hz with no interrupt is fine.
**Spark plug size:** search results point to NGK SIMR8A9 for recent
CRF250F/R models (10 mm thread) — *unverified for the 2023 CRF250F; check
the owner's manual before buying the 10 mm washer.*
**Home: A.** Run K-type extension wire from the head to a small MCP9600
breakout at the handlebar or in the pod housing. Thermocouple wire
tolerates the 1 m run; the I2C stays short.

**Effort:** S (driver + slow slot + gauge widget + alert + blackbox column
`CHT_C`).

**Conflicts:** The ESP-IDF I2C master must allow the 60 µs clock stretch
(check the bus's SCL wait timeout). Otherwise none: ~1.5 mA from F2.

**Value:** 4.

---

## 2. Exhaust gas temperature (EGT)

**Name** — A K-type EGT probe in the head pipe on a second MCP9600. Shows
lean running after exhaust, airbox or map changes, and at altitude. Logged
beside throttle and rpm, it shows when the stock map runs lean.

**Seen in:** Starlane Corsaro-II lists "exhaust temperature" as an input
(`docs/competitors.md` §6). EGT/CHT under-plug data sheet (Shopify-hosted,
search result) — https://cdn.shopify.com/s/files/1/0214/9392/files/Cylinder_Head_Therocouple_Data_Sheet.pdf .

**Hardware:** Second MCP9600 at another address (for example 0x66 with an
ADDR divider). EGT probe: exposed-tip K type, 0–1000 °C class *(price and
model unverified)*. Needs a weld-in bung in the head pipe.
**Home: A** (thermocouple wire to the bars), or B if the node exists.

**Effort:** S for firmware; the welding is the work.

**Conflicts:** none in firmware. A hole in the head pipe is permanent.

**Value:** 2 on the stock bike; 3 after engine modifications.

---

## 3. Suspension travel: fork and shock, with sag and histograms

**Name** — Measure fork and shock position at 200–500 Hz. Give the rider
static and race **sag** (a garage screen with a "measure" button), percent
travel used, bottom-out count per ride, compression and rebound velocity
histograms, and front/rear balance. Tie it to the existing jump detector:
"landing 3.1 g, rear bottomed". A suspension travel trace is also a strong
RaceRender overlay.

**Seen in:**
- BYB Telemetry MX kits: fork and shock sensors, 3-axis accelerometer and
  gyro, €1,649–€1,899 —
  https://www.rideapart.com/news/508922/byb-telemetry-suspension-system-motocross/
- Motion Instruments Moto Kit (about $2,300; fork "tracer" plus shock
  sensor; compression/rebound strokes by speed and %, front/rear balance,
  sag assistant, axle-position chart, handlebar marker button) —
  https://www.vitalmx.com/features/Factory-Suspension-For-All-Motion-Instruments-Data-Acquisition,7121 .
  Its MTB System 2 ($499) replaced linear potentiometers with non-contact
  sensors and measures rear-link rotation —
  https://blisterreview.com/gear-reviews/motion-instruments-system-2-suspension-data-acquisition
- Sufni suspension telemetry (open source): Raspberry Pi Pico W, rotary
  encoders, travel plots synced to GPX and MP4 video —
  https://github.com/Finnitio/sst
- Pico DAQ with potentiometers, SD CSV, shock-to-wheel travel through the
  leverage curve, synced to action-camera video —
  https://hackaday.com/2026/01/18/making-a-mountain-bike-data-acquisition-system
- Starlane Davinci-II R: 4 analog inputs at 500 Hz for throttle,
  suspension and brake pressure (`docs/competitors.md` §5).

**Hardware (two options):**
- **Rear: rotary magnet sensor on the linkage.** AS5600 (Adafruit #6357,
  https://learn.adafruit.com/adafruit-as5600-magnetic-angle-sensor.md?view=all):
  12-bit, I2C **0x36 fixed**, 0.4° accuracy. Shock travel comes from link
  angle through a lookup table (the CRF250F's Pro-Link leverage curve,
  measured once on the stand). Current ~6.5 mA *(unverified)*. AS5048B
  (14-bit, addressable) and TMAG5273 (3-axis Hall) are alternatives
  *(specs unverified)*.
- **Front: linear potentiometer** along the fork leg into an ADS1115
  (16-bit, 4 channels, up to 860 samples/s, I2C 0x48–0x4B, ~0.15 mA
  *(unverified)*). The CRF250F's front travel is about 280 mm
  *(unverified)*, so the pot stroke must cover it.

**Home: B.** Both sensors are 1–1.5 m from the bars and need 200+ Hz with
both ends time-aligned. The node samples at 500 Hz, computes sag,
histograms and bottom-out counts, and sends 20 Hz summaries plus a raw
stream to the dash over ESP-NOW. The dash logs travel columns to the
blackbox and shows the summary. Wiring the rear on I2C0 would add ~10% bus
load per sensor at 200 Hz and a long cable on the pod's bus.

**Effort:** L (mechanical mounts, leverage table, node firmware, analysis
screen, web-page histograms).

**Conflicts:** None if on home B. On home A it would roughly double I2C0
load and put a 1.5 m stub on the pod bus.

**Value:** 4 (the rider jumps and does stunts; this is the data
professional MX teams buy).

---

## 4. Steering angle at the steering head

**Name** — An AS5600 under the top clamp with a magnet on the stem nut.
Steering angle plus the existing yaw rate and speed gives **slide angle**
(the bike rotating more than the bars say): a drift meter for flat-track
style corners, a "slide" trick for the stunt scorer, and a steering trace
for RaceRender. It also lets the gear-and-lean logic tell a tight
switchback from a slide.

**Seen in:** No motorcycle product with this was found in this session's
searches *(unverified gap)*. Motion Instruments measures linkage rotation
with a non-contact sensor (Blister link above), which is the same sensor
idea. AS5600: https://learn.adafruit.com/adafruit-as5600-magnetic-angle-sensor.md?view=all .

**Hardware:** AS5600, I2C 0x36 (no clash with the pod's 0x20), 12-bit.
Polled at 50 Hz in the slow slot is enough.
**Home: A.** The steering head is within the pod cable's reach.

**Effort:** M (mount, calibration of straight-ahead, slide-angle logic in
`core/` with a host test).

**Conflicts:** Adds ~5% I2C0 load at 50 Hz. AS5600 current
~6.5 mA *(unverified)* from F2: fine.

**Value:** 3.

---

## 5. Front brake and clutch lever switches on the pod's spare GPIOs

**Name** — Small lever microswitches on the front brake and clutch, wired
into the pod MCP23017's spare GPA0..2. Brake on/off and clutch in/out
become blackbox columns and overlay icons. Uses: brake points per lap,
"rode the rear brake down the hill", clutch-slip detection (rpm rising
while wheel speed does not, clutch held), launch detection for the
performance timers, and shift counting. Street-legal kits usually add a
front brake light switch anyway.

**Seen in:** Starlane Davinci-II R logs brake pressure on an analog input
(`docs/competitors.md` §5). AiM motorcycle brake pressure sensor (shows
racers log braking) — https://www.aimshop.com/products/aim-brake-pressure-for-motorcycle .
The on/off switch is a cheaper version of the same channel.

**Hardware:** Current hardware — the pod's MCP23017 (0x20), GPA0..2 are
spare. Switches must be dry contacts to pod GND, or go through an opto if
they also carry the 12 V brake-light current. No extra I2C traffic: the
200 Hz pod read already returns these bits.
**Home: A** (the levers are at the pod).

**Effort:** S.

**Conflicts:** none. Reads ride the existing pod poll.

**Value:** 3.

---

## 6. Brake pressure transducers (front and rear)

**Name** — Line-pressure sensors instead of on/off switches. Gives brake
force as a curve: trail-braking, peak pressure, and a classic brake bar on
the RaceRender overlay. Extends the existing 30–0 / 60–0 braking timers
with "peak pressure" and "time to peak".

**Seen in:** AiM motorcycle brake pressure sensor, 0–100 bar, 0.5–4.5 V
out, 8–16 V supply, M10 or 3/8-24, £190 —
https://www.aimshop.com/products/aim-brake-pressure-for-motorcycle .
AiM bike data logging kit — https://www.aimshop.com/products/bike-data-logging-kit .
Starlane Davinci-II R (`docs/competitors.md` §5).

**Hardware:** Two 0.5–4.5 V transducers into an ADS1115 (0x48), with a
divider because the ADS1115 input must stay inside its 3.3 V supply. The
AiM sensor needs 8–16 V, so it takes bike 12 V. Generic 0.5–4.5 V
transducers are cheaper *(price unverified)*. Needs a banjo or T-fitting
in each line and a brake bleed.
**Home:** front sensor could be A (ADS1115 at the bars, sensor at the
master cylinder); rear must be B. Simplest is both on B.

**Effort:** M.

**Conflicts:** Opening the brake system is safety-critical; bleed and test
before riding. 12 V sensor supply does not come from CN1.

**Value:** 2 (trail riding); 3 at the go-kart track or a track day.

---

## 7. Charging and load current monitor (INA228 / INA226)

**Name** — A shunt in the battery lead plus an INA228. The dash already
reads battery voltage; current adds **charge in vs. load out**. The rider
sees whether the small stator keeps up once street-legal lights are added,
amp-hours used per ride, a "stator/regulator failing" alert (charge current
falling at the same rpm), and accessory load. INA228's energy and charge
accumulator counts amp-hours in hardware.

**Seen in:** TI INA228: 0–85 V bus, 20-bit ADC, integrated power, energy
and charge accumulator, 16 I2C addresses, 640 µA typ —
https://www.ti.com/product/ina228 . INA219/INA226/INA260 comparison
(INA226: 36 V, 16-bit, external shunt; INA260: 15 A with a 2 mΩ internal
shunt) — https://esp32.co.uk/ina219-vs-ina226-vs-ina260-best-current-sensor-esp32/ .
Battery monitoring is already in the dash (built list); current is the
missing half.

**Hardware:** INA228 or INA226 breakout (Adafruit and others; ~$10–20
*(unverified)*), I2C 0x40–0x4F, 1 mA or less. A 1–2 mΩ shunt sized for
the starter current, or measure only the charging and accessory branch to
avoid the starter surge. Polled at 10 Hz is fine.
**Home: B** (shunt and INA at the battery under the seat; Kelvin sense
lines stay short). The node also reports "parked drain" if it stays
powered.

**Effort:** M (shunt install, calibration, health verdict logic in
`core/` extending the existing battery monitor).

**Conflicts:** Starter current through the shunt: size it, or bypass the
starter. Do not put this on CN1.

**Value:** 3 (4 once headlight and signals are fitted for the street
plate).

---

## 8. Wideband lambda (air-fuel ratio)

**Name** — A Bosch LSU 4.9 wideband sensor with its own controller, read by
the dash. Shows AFR live and logs it against throttle, rpm and MAP from the
K-line. It tells whether the stock map runs lean after an exhaust or
airbox change, or at altitude.

**Seen in:** 14Point7 Spartan 3: 0–5 V linear output (0.68–1.36 lambda by
default), narrowband simulation, CAN at 500 kbit/s and 50 Hz; **no I2C** —
https://cdn.shopify.com/s/files/1/0189/1312/files/Spartan_3_User_Manual_05f586d2-18ff-4d86-b72b-8c1d7818e26d.pdf .
BL49 open-source controller (CJ125 + LSU 4.9): 0–5 V analog and
AEM X-series-compatible CAN, 10 ms refresh — https://github.com/oelprinz-org/BL49 .
I2M Chrome Pro 2 ships an LSU 4.9 (`docs/competitors.md` §7).

**Hardware:** Wideband controller (Spartan 3 or BL49) on bike 12 V; its
analog output into an ADS1115 through a divider. No controller found with
I2C output. CAN would need a transceiver the dash does not have.
Sensor heater current is high *(amps; figure unverified)* and comes from
the bike, not CN1.
**Home: B** (sensor and controller near the exhaust).

**Effort:** M, plus a weld-in M18 bung in the head pipe.

**Conflicts:** none in firmware. Hole in the exhaust; heater load on a
small stator (watch with idea 7).

**Value:** 2 stock; 3–4 if the rider modifies intake, exhaust or map.

---

## 9. Sensor node itself: an ESP-NOW "rear I2C hub"

**Name** — The infrastructure that makes ideas 3, 6, 7 and 8 possible
without long I2C runs. A small ESP32-C6 under the seat with a Qwiic hub,
sampling its sensors, sending a fixed binary frame on channel 6, with
health bits per sensor. The dash shows each sensor's health on the
existing device-health screens and logs columns only when the node is
present (written as 0 when missing, per the blackbox rule).

**Seen in:** The project's own K-line adapter design (ESP-NOW broadcast,
raw frames) — `kline-adapter/review.md`. RejsaRubberTrac sends sensor
data over Bluetooth to RaceChrono and Harry's Laptimer —
https://www.pcbway.com/project/shareproject/RejsaRubberTrac_____v1_3.html .
BYB's MX unit is likewise one box under the seat with fork and shock
leads (RideApart link in idea 3).

**Hardware:** ESP32-C6 dev board with a Qwiic connector *(model and price
unverified)*, a 12 V→3.3 V buck sized for sensors plus the C6's ~380 mA
radio peak, a sealed box. Alternatively, a **next revision of the K-line
adapter** with a Qwiic header and its own sensor LDO, so one board does
both jobs.

**Effort:** M (board, firmware, dash-side second sender and frame type).

**Conflicts:** The dash's ESP-NOW path runs on the C6 co-processor and
must stay on channel 6 while the hotspot runs (review notes the hotspot
must switch APSTA↔STA, not stop Wi-Fi). Dash side must accept two senders.

**Value:** 4 as an enabler (0 by itself).

---

## 10. Air density / density altitude for the engine

**Name** — A BME280 or BMP390 in the pod housing gives barometric pressure
and ambient temperature (the board has no barometer). The dash computes
density altitude and shows "engine has ~N% less air than sea level", logs
elevation gain and climb rate, and gives a better altitude than the 1 Hz
GPS. Useful for Ozark climbs and for judging whether the ECU's map copes.

**Seen in:** No motorcycle dash in this session's sources lists it *(gap,
unverified)*. The K-line adapter already gives IAT and MAP; MAP at
key-on before crank is a free barometer reading too (software only).

**Hardware:** BME280 (0x76/0x77) or BMP390 (0x76/0x77) breakout,
~$10–15, under 1 mA *(unverified)*. Polled at 5–10 Hz in the slow slot.
Needs a vent to outside air, out of the wind.
**Home: A** (pod housing).

**Effort:** S.

**Conflicts:** none; tiny I2C load. Another research angle (baro/altitude)
may overlap — merge if so.

**Value:** 3.

---

## 11. BLE infrared tyre temperature (RejsaRubberTrac-style)

**Name** — Read a self-contained BLE IR tyre-temperature unit (16 points
across the tyre) with the C6, the same way the dash already reads BLE TPMS.
No wires to the dash. More useful at the go-kart track and on road days
than on knobby trail tyres.

**Seen in:** RejsaRubberTrac: 16 points across each tyre, optional
distance sensor for suspension movement, data to RaceChrono and Harry's
Laptimer over Bluetooth —
https://www.pcbway.com/project/shareproject/RejsaRubberTrac_____v1_3.html .
ESP32 + MLX90640 32×24 tyre camera logging to SD at 3 Hz —
https://www.hackster.io/news/an-esp32-and-thermal-camera-help-improve-lap-times-by-monitoring-tire-temperature-a6fc77684448 .

**Hardware:** The sensor unit carries its own MCU and battery. The dash
needs only a BLE decoder on the C6 path (extension of the built BLE TPMS).
An MLX90640 directly on I2C0 is **not** workable: it wants 400 kHz+ and
large frame reads *(datasheet detail unverified)*, far beyond the 100 kHz
pod bus. A single-point MLX90614 (0x5A) is light enough for I2C0 but is
mounted far from the bars.

**Effort:** M (BLE decoder, screen, blackbox columns).

**Conflicts:** BLE scan time on the C6 shares with phone, watch and TPMS;
keep scans windowed.

**Value:** 2 (bike); 3 for the go-kart.

---

## 12. Rear brake rotor temperature (MLX90614)

**Name** — A single-point IR sensor aimed at the rear rotor. Long downhill
trail descents dragging the rear brake can fade it; a rotor-temperature
alert warns before the pedal goes long.

**Seen in:** IR tyre and brake temperature DIY work in the Instructables
contactless sensor — https://www.instructables.com/CONTACTLESS-TIRE-TEMPERATURE-SENSOR
and the GRM DIY tyre logger thread —
https://classicmotorsports.com/forum/grm/diy-stupidly-cheap-tire-temp-logger-16-meas-points/146207/page3 .
No dirt-bike product found *(gap)*.

**Hardware:** MLX90614 (0x5A, SMBus, ~1–2 mA, object range up to about
380 °C *(unverified)*); a medical/narrow-FOV variant to see only the
rotor. Mud on the lens is the real problem.
**Home: B.**

**Effort:** S on the node, M with mounting and mud shield.

**Conflicts:** none in firmware.

**Value:** 2.

---

## 13. Separate oil temperature sensor — low value, listed to rule it out

**Name** — A dipstick or drain-bolt temperature sensor read by an
NTC divider into an ADS1115 or MCP3421.

**Seen in:** KOSO oil dipstick with digital temperature gauge (0–150 °C,
battery powered, no wiring) —
https://motorcycleid.com/koso/oil-dipstick-with-digital-temperature-gauge-mpn-ba053101.html .
Trail Tech engine temperature meters —
https://www.crfsonly.com/crf300f-trail-tech-engine-temp-meter .

**Why low:** The K-line decoder already reads an "engine temperature"
sensor (`kline-adapter/ecu-findings.md` byte 5, value − 40 = °C). On
air-cooled fuel-injected Hondas this sensor is usually in the oil *(unverified
for the CRF250F)*. CHT (idea 1) adds a faster, different signal; a second
oil sensor mostly repeats the ECU.

**Hardware:** ADS1115 or MCP3421 (0x68) on home B.

**Effort:** S. **Conflicts:** none. **Value:** 1.

---

## Rejected or not worth it

- **Fuel level sender.** The CRF250F tank has no level sender, and the
  pump sits in the tank. A capacitive strip on the tank's outside might
  work on a translucent tank *(unverified)*. The built fuel-estimate model
  plus a low-fuel alert (software) covers most of the value.
- **Chain slack.** No sensor approach found. A chain-lube and adjust
  reminder by distance is a software extension of the service reminder.
- **ShockWiz-style air-pressure tuning.** ShockWiz reads air-spring
  pressure (https://www.bikeradar.com/news/tune-your-air-suspension-with-shockwiz);
  the CRF250F uses coil springs, so it does not apply. Its "advice from
  data" idea transfers to idea 3's sag screen.
- **MLX90640 on I2C0.** Too much data for a 100 kHz shared bus (idea 11).

---

## I2C0 budget if all home-A ideas are fitted

| Device | Address | Rate | Approx. bus load | Current |
|---|---|---|---|---|
| Pod MCP23017 (existing) | 0x20 | 200 Hz | ~10% | — |
| MCP9600 CHT | 0x67 | 4 Hz | <1% | 1.5 mA typ |
| MCP9600 EGT | 0x66 | 4 Hz | <1% | 1.5 mA typ |
| AS5600 steering | 0x36 | 50 Hz | ~5% | ~6.5 mA *(unverified)* |
| BME280 / BMP390 | 0x76 | 10 Hz | ~1% | <1 mA |
| **Total** | no clashes | | **~17%** | **~11 mA of ~30–40 mA spare** |

Lever switches (idea 5) add no traffic. INA2xx (0x40–0x4F) would clash
with an AS5600L at 0x40 if both were on one bus *(AS5600L address
unverified)*; they are on different homes here.

---

## Best five

1. CHT under the plug, MCP9600 at the bars (home A) — S, value 4.
2. Suspension travel with sag screen and histograms, on a rear node (home B) — L, value 4.
3. ESP-NOW rear sensor node (or K-line adapter rev with Qwiic) — M, enabler for 3, 6, 7, 8.
4. Charging/load current with INA228 at the battery (home B) — M, value 3–4 for the street plate.
5. Brake and clutch lever switches on the pod's spare GPIOs (home A) — S, value 3.
