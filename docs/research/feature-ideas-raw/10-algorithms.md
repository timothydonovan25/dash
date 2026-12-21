# 10 — New algorithms on the current sensors

Angle: new algorithms that use only the sensors already on the bike: the 200 Hz 6-axis IMU (handlebar-mounted, steers with the bars), front and rear wheel Halls, tach edges, neutral, VIN, 1 Hz GPS, ECU data over the K-line adapter, and the phone.

**Search limit.** The shared web-search budget ran out partway through this task (after 17 searches and about 20 page reads). Ideas 4, 12, 17 and 20 have no product source opened; those entries say so. No idea relies on an unread source for its method.

**Already built, so not proposed** (checked in `docs/features.md`):
- GPS-free lean from yaw rate × speed: lean already comes from `v·Ω` (§14.1).
- Compass without a magnetometer: the compass widget already takes `att.heading_deg` or `gnss.course_deg` (§36).
- Front-wheel lift: stunt scoring already uses pitch minus path angle (§20).

Where an idea extends a built feature, its entry says so.

---

## 1. Trail roughness index and trail difficulty score
**What:** A roughness number per 100 m of trail, plus a difficulty score that combines roughness, grade and how often the trail turns. It can colour the breadcrumb map and be a blackbox column (`RoughG`, appended at the end). It answers "how gnarly was that section?" and lets the rider compare trails.
**Method:**
- Band-pass vertical acceleration to 0.5–15 Hz. This stays below the first engine order at idle (about 28 Hz).
- Take the RMS over each distance bin, using the fused speed.
- Normalise by speed^γ. SmartRoadSense measured γ ≈ 0.8 on most road types.
- Optionally use SmartRoadSense's linear-prediction residual power instead of plain RMS. It removes gravity, vehicle acceleration and engine vibration first.
**Seen in:**
- Garmin Edge **Grit** ("difficulty … based on elevation, gradient, and rapid changes in direction") and **Flow**: https://www8.garmin.com/manuals/webhelp/edge830/EN-US/GUID-53FC7978-187F-4E53-AA33-04853F86B05F.html. Garmin does not publish its formula. A forum thread gives its ranges (0–20 easy, 20–40 moderate, 40+ hard) but no inputs: https://forums.garmin.com/sports-fitness/cycling/f/edge-1030/208043/how-is-grit-and-flow-calculated
- SmartRoadSense (Alessandroni et al., *Sensors* 2017), which gives the LPC method and the speed law: https://pmc.ncbi.nlm.nih.gov/articles/PMC5336061
**Hardware:** current hardware (IMU, wheels, GPS altitude).
**Effort:** M.
**Conflicts:** none. It runs in `logic` or a core-1 task. The handlebar mount and the isolated pod mount filter some high-frequency content, so treat absolute values as relative to this bike.
**Value:** 5.

## 2. Corner detection with entry, apex and exit speed
**What:** Find each corner automatically and record entry speed, apex (minimum) speed, apex lean, exit speed and time in the corner. Show a per-corner table after a lap, and the delta to the best lap at each corner. This fits the go-kart track and favourite trail loops.
**Method:**
- A corner starts when |world yaw rate| stays above about 8°/s for at least 0.7 s, or lean stays above 10°.
- The apex is the minimum speed or the maximum lean.
- Locate corners along the lap by distance (wheel-integrated, reset at the finish line), not by 1 Hz GPS position.
**Seen in:**
- LITPro "corner analysis" (competitors.md §21): https://apps.apple.com/us/app/litpro-mx-gps-lap-timer/id940870782
- Yamaha SmartRiding, which scores each corner and plots the scores on the route map: https://www.motorcycle.com/2013/10/04/products/yamaha-smartriding-app-measures-riding-habits/
- Bartolozzi et al. 2023, who cluster corner entries by roll and speed statistics: https://arpi.unipi.it/retrieve/74471326-31be-403c-be6c-e9c6638e53d6/motorcycle%20riders.pdf
**Hardware:** current hardware (gyro, lean, fused speed).
**Effort:** M.
**Conflicts:** none. It extends the lap timer, which already has sectors.
**Value:** 4.

## 3. Interpolated position and dead reckoning between and without GPS fixes
**What:** Move the position forward at 50 Hz between 1 Hz fixes, and through GPS dropouts (trees, canyons, tunnels), using wheel distance and gyro heading.
**Why it matters here:** With the GPS stuck at 1 Hz, a finish-line crossing is only known to within one fix interval. Interpolation could bring it to about 20 ms. Check first whether the lap timer already interpolates; this was not checked.
**Method:**
- Smaiah et al. built a motorcycle INS plus odometer with a roll-dependent rolling radius: a tyre's rolling radius shrinks at lean.
- That correction cut their distance error from about 10 m to about 1 m.
- Their INS plus odometer RMS error was 49 m over a 1.9 km loop with no GPS. That is about 2.6 %, my arithmetic, not a figure from the paper.
- Source: https://pmc.ncbi.nlm.nih.gov/articles/PMC6069380
- The roll-dependent radius correction is also a cheap extension of speed fusion (`docs/fusion.md`).
**Hardware:** current hardware.
**Effort:** M.
**Conflicts:** none. Heading from a bar-mounted IMU picks up steering at low speed. Hold dead reckoning below about 5 mph.
**Value:** 4.

## 4. Gear-shift detection, shift time and over-rev on downshift
**What:** Log every shift:
- the gear before and after,
- the shift time (from leaving one gear's rpm/wheel ratio to settling on the next),
- the rpm drop,
- shifts per ride,
- a **money-shift warning**: a downshift whose rpm right after the shift exceeds the redline. This protects the engine.
A false-neutral event (the neutral switch closes, or the ratio drops between gears with rpm flaring) is also worth logging. Results go to `_evt`. A blackbox column is optional.
**Seen in:** No product source was opened (search budget). Quickshifter literature discusses shift duration as a metric (https://en.wikipedia.com/wiki/Quickshifter). The arXiv paper on motorcycle gearshift control is at https://arxiv.org/pdf/2412.03989; it was seen in search results only, not read.
**Hardware:** current hardware (tach, rear wheel, gear estimate, neutral).
**Effort:** S.
**Conflicts:** none. It runs in `logic`, which already has the gear estimate.
**Value:** 4.

## 5. Clutch-slip estimate and clutch-wear trend
**What:** In a known gear, clutch slip shows as rpm above rear-wheel speed × gear ratio, while the rear wheel matches the front. This tells it apart from wheelspin, where the rear wheel runs faster than the front.
- **Clutch use per ride:** seconds slipping and an estimate of slip energy (rpm excess × time). Trail riders slip the clutch a lot and burn clutches.
- **Wear flag:** slip at high throttle (ECU TPS) in 3rd gear or higher with no rider launch. A worn clutch slips under load.
**Seen in:** Patents found in search: "Clutch slip identification systems and methods" (US 9080619) and "Method for detecting the clutch condition" (US 8972133), https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/9080619. Titles seen only; the PDFs are scanned images and were not read. The rpm-versus-output-speed principle is standard.
**Hardware:** current hardware (tach, both wheels, gear table). ECU throttle makes the wear flag reliable.
**Effort:** M.
**Conflicts:** none.
**Value:** 4.

## 6. Braking analysis and brake-force estimate
**What:** Split each braking event into start, peak deceleration (g), duration, speed in and out, and jerk at brake onset. The front/rear balance is inferred from:
- **pitch dive**, which comes mostly from the front brake and fork,
- **rear slip**, which the slip bar already measures.
Total brake force ≈ (bike + rider mass) × deceleration, minus drag and engine braking. Engine braking is estimated when the throttle is closed (ECU TPS) and a gear is engaged.
**Limit:** Brake *pressure* cannot be estimated without caliper and pad constants. Report force or g, not psi.
**Seen in:**
- AiM-class loggers take a brake pressure sensor (competitors.md, AiM entry).
- Yamaha Y-TRAC Rev uses Acc-X to "quantify vehicle behavior during braking": https://global.yamaha-motor.com/business/mc/connectivity/ytracrev/ridingdata/
- Bartolozzi et al. 2023 found that negative longitudinal jerk under braking varied most between riders (link in idea 2).
**Hardware:** current hardware (IMU X axis, wheels, pitch, ECU TPS).
**Effort:** S–M.
**Conflicts:** none. It extends the built 30-0 and 60-0 timers and the slip bar.
**Value:** 4.

## 7. Rider smoothness score (like Garmin Flow)
**What:** A score out of 100 per corner and per ride, built from:
- longitudinal and lateral jerk RMS, using a Savitzky–Golay derivative,
- how much of the g-g envelope the rider uses,
- the combined-dynamics angle φxy: braking or accelerating while leaned, versus one at a time.
**Seen in:**
- Bartolozzi et al. 2023 (metric definitions: g-g area, J-J envelope, φxy, confidence factor): link in idea 2.
- Yamaha SmartRiding (per-corner score out of 100): link in idea 2.
- Garmin Flow: link in idea 1.
**Hardware:** current hardware.
**Effort:** M.
**Conflicts:** none. Off-road, terrain dominates jerk. Low-pass below about 2 Hz, or score only where the roughness index (idea 1) is low.
**Value:** 3.

## 8. Suspension activity proxy
**What:** From sprung-mass vertical acceleration:
- **hits per mile**: compression spikes above about 2.5 g with the wheels on the ground, which separates them from jump landings (already built);
- **body-mode versus wheel-hop energy split**: roughly 1–3 Hz versus 8–15 Hz. Too much high-frequency energy suggests harsh damping; large low-frequency swings suggest wallowing.
**Limit:** Without travel sensors this is a proxy. It cannot give sag or bottom-outs.
**Seen in:** BYB Telemetry V3 Pro (accelerometer, gyro, two linear potentiometers; dynamic sag, travel use, compression and rebound speed): https://enduro-mtb.com/en/byb-tech-telemetry-v3-pro-test/. Motion Instruments (https://www.pinkbike.com/news/review-motion-instruments-system-2-data-aquisition-kit.html) was seen in search only.
**Hardware:** current hardware for the proxy. Real travel needs an ADS1115 (Adafruit 1085, about $15, I2C 0x48, about 150 µA, works polled at 100 kHz) and two linear potentiometers ($40–100 each), with wiring to the forks and shock.
**Effort:** M for the proxy. L with travel sensors.
**Conflicts:** none for the proxy. The I2C ADC would add a few % of bus load at 50 Hz.
**Value:** 3.

## 9. Indirect tyre-pressure loss (front/rear rolling-radius ratio)
**What:** Learn the front/rear wheel-speed ratio after the rider sets tyre pressures. Alert when it drifts, because a deflating tyre's rolling radius shrinks. This is the ABS-based indirect TPMS used in cars. It is useful when the BLE TPMS sensors are not fitted, or as a cross-check.
**Method:** Sample only when all of these hold:
- the bike runs straight (|lean| under 5°, yaw rate small),
- acceleration is steady (|a_x| under 0.05 g),
- there is no slip,
- speed is above about 15 mph.
Average over kilometres.
**Seen in:**
- Sumitomo Rubber, US 7333008 (drive/non-drive wheel speed ratio against a value learned at normal pressure): https://patents.google.com/patent/US7333008
- A Sumitomo two-wheel version exists, "detecting decrease in air-pressure for use in two-wheeled vehicle" (US 6530271). Its PDF is a scanned image, so the method is unverified: https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/6530271
**Hardware:** current hardware (both Halls).
**Effort:** M.
**Conflicts:** none.
**Value:** 3.
**Unverified:** Knobby off-road tyres run at about 12 psi and may change radius too little per psi. Test with a bench step: let out 3 psi and watch the ratio.

## 10. Driveline ratio monitor: sprocket change, rear-tyre wear and chain lash
**What:** Watch the learned rpm-to-rear-wheel ratio of each gear over weeks.
- **All gears shift by the same factor:** the sprockets or the rear tyre changed. Prompt "Sprocket changed? Recalibrate gears".
- **Slow drift in every gear:** rear-tyre radius loss from wear. Cross-check against the front/rear ratio in idea 9.
- **Not chain wear:** a stretched chain does **not** change the average ratio, which the tooth counts fix. So ratio drift cannot detect chain wear. One possible proxy is driveline lash: the lag between an rpm step and the wheel response when the throttle goes on or off. It is speculative and needs a test.
**Seen in:** A patent titled "Chain wear monitoring device" (US 7540374) appeared in search; its method was not read: https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/7540374. Rally devices auto-calibrate wheel circumference against GPS (ICO AutoCal, competitors.md).
**Hardware:** current hardware.
**Effort:** S for the sprocket and tyre parts. M for the lash experiment.
**Conflicts:** The ratio history must be saved only when parked. Save at key-off, as the odometer is.
**Value:** 3.

## 11. Per-cycle misfire and idle-roughness index from tach edge timing
**What:** `ctrl` already timestamps every tach edge. On a single cylinder with a spark every revolution, compare consecutive revolution periods. A misfire shows as a longer power-stroke revolution. Report:
- a misfire count per 1000 revolutions,
- a per-cycle roughness coefficient of variation (CoV).
This is finer than the built ECU-based idle variability (3 s standard deviation of ECU rpm). It works without the adapter and hints at plug, fuel or valve-clearance trouble.
**Seen in:**
- SAE 2019-32-0511 (OBD Stage II misfire detection for small single-cylinder motorcycles, from crank angular velocity in the 0–180° combustion window): https://saemobilus.sae.org/content/2019-32-0511
- SAE 2013-32-9058 (motorcycle misfire from instantaneous crank speed; weak signal at idle): https://saemobilus.sae.org/content/2013-32-9058
**Hardware:** current hardware (tach). One edge per revolution is a much coarser signal than a toothed crank wheel. Expect detection mainly above idle. The 2013 paper notes the idle signal is "barely noticeable".
**Effort:** M.
**Conflicts:** Keep `ctrl`'s work to pushing timestamps into a ring buffer; do the maths in `logic`. Then the 3 ms tach-to-lamp path is untouched.
**Value:** 3.

## 12. Stall detection and stall counter
**What:** A stall is all of these:
- rpm falls through idle to 0,
- in gear (the neutral switch is open),
- at low speed,
- VIN still on.
Count stalls per ride and log each to `_evt` with gear, speed and rpm slope. A slow lugging decay in gear with the throttle open (ECU TPS) suggests a stall. A drop from steady idle with the throttle closed suggests the kill switch.
**Seen in:** No product source was opened (search budget). This is a rule-based idea.
**Hardware:** current hardware (tach, neutral, VIN, wheels; the ECU improves it).
**Effort:** S.
**Conflicts:** none.
**Value:** 3. Useful for learning technical trail sections.

## 13. Tip-over (drop) detection and drop counter (extends crash detection)
**What:** The crash detector deliberately ignores a tip-over with no speed before it, and the BIKE DOWN alert was retired. A separate **drop** event would cover that case: lean over 60° for more than 2 s at under 3 mph with no 10 mph run-up. Log it, count drops per ride, and on the next upright start show "Dropped — check levers and shifter". The rider can also tag the spot as a waypoint.
**Seen in:** Patents found in search: "Tip-over detection device for motor vehicle" (US 6941206) and "Vehicle falling-over detection device" (US 11472355), https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/11472355. Titles seen only.
**Hardware:** current hardware (IMU).
**Effort:** S.
**Conflicts:** none.
**Value:** 3.

## 14. "Moved or tipped while parked" check at key-on (theft and tamper, feasible version)
**Feasibility of a true motion alarm:**
- The dash is powered from switched VIN, and `power` shuts down at key-off.
- The IMU's interrupt pin is not wired to the P4 (`pins.hpp` has only CS).
- So the ICM-42688-P's Wake-on-Motion (0–1 g threshold in 1/256 g steps, per TDK AN-000173: https://www.cdiweb.com/datasheets/invensense/AN-000173-ICM-426xx-Motion-Functions-Description-and-Usage-v1.pdf) cannot wake anything.
- **A live motion alarm is not possible on the dash as built.**
**What is possible now:**
- At key-off, `power` already writes NVS. Add the last GPS fix and the gravity vector to that write.
- At the next key-on, compare them with the first fix and the attitude.
- Show "Bike moved 1.4 mi while off" or "Bike was tipped while parked".
**Hardware:** current hardware.
**Effort:** S.
**Conflicts:** Uses the existing key-off flash write, so no write happens while moving. The hold-up capacitor allows about 9 ms; check that the extra bytes fit in the existing save.
**Value:** 3.
**Live alarm options (not current hardware):**
- **(a)** The K-line adapter is designed to stay powered when parked (80–120 µA, per `kline-adapter/review.md`). It could report an unexpected ECU wake (key-on) to the phone over BLE. But the review notes the adapter has no wake source wired yet, and BLE only reaches a nearby phone.
- **(b)** A real parked motion alarm needs an always-powered accelerometer on the adapter, for example an LIS3DH (Adafruit 2809, about $5, I2C 0x18/0x19, about 2 µA in low-power mode, interrupt to an LP GPIO). That is an adapter board change.

## 15. Road and trail grade readout (extends the stunt climb filter)
**What:** Grade % = asin((measured a_x − dv/dt − offset) / g). Measured a_x comes from the IMU; dv/dt comes from wheel speed. Show it as a gauge, add a blackbox column, and record the max climb and descent per ride. The stunt code already runs an inertial plus GPS-altitude climb filter, so this mostly exposes and logs it.
**Seen in:** GM, US 9340212 (grade from the longitudinal accelerometer minus the wheel-speed derivative minus an offset learned when parked): https://patents.google.com/patent/US9340212
**Hardware:** current hardware.
**Effort:** S.
**Conflicts:** none. The steering-coupled bar mount adds error only in turns.
**Value:** 3.

## 16. Engine-order vibration tracking, with rpm from vibration as a backup
**What:**
- **(a) Order tracking:** Use the tach rpm to read IMU vibration amplitude at the 1st and 2nd engine orders, and store a baseline per rpm band. A rise means a loose mount, a worn balancer or a loose part.
- **(b) Rpm from vibration:** Track the dominant engine-order peak when the tach signal is lost.
**Methods:**
- The tacholess-speed review (phase demodulation, MOPA, Vold-Kalman) finds no single best method: https://emsg.mit.edu/dev_site/wp-content/uploads/2024/05/77_paper.pdf
- SAE 960714, "Measurement of Engine Speed by the Analysis of Vibration": https://saemobilus.sae.org/papers/measurement-engine-speed-analysis-vibration-960714 (abstract only).
**Hardware:** current IMU, but with tight limits:
- At 200 Hz the Nyquist limit is 100 Hz, so the 1st order covers only about 1,700–6,000 rpm.
- Higher orders alias (`docs/imu-vibration.md` §1).
- The isolated pod mount damps exactly this signal.
- It needs a higher IMU ODR burst or the unbuilt vibration plan.
**Effort:** L.
**Conflicts:** A higher IMU rate adds SPI2 traffic beside the SD host, and adds load on core 0's `imu` task. The ECU rpm fallback already exists, so (b) matters only without the adapter.
**Value:** 2.

## 17. Launch analysis (extends the performance timers)
**What:** For each launch from standstill, record:
- rpm at release,
- clutch-dump sharpness (rpm drop rate in the first 200 ms),
- peak rear slip % against the front wheel,
- pitch, which shows a front lift,
- time to 30 mph.
Give a short verdict: "bogged", "spun", "wheelied" or "clean".
**Seen in:** LITPro "gate-drop analysis" (competitors.md §21): https://apps.apple.com/us/app/litpro-mx-gps-lap-timer/id940870782. No other source was opened (search budget).
**Hardware:** current hardware.
**Effort:** S.
**Conflicts:** none.
**Value:** 3.

## 18. Jump take-off speed and distance (extends jump detection)
**What:** Jump detection already records airtime and landing g. Add:
- take-off speed (fused speed at lift-off),
- landing speed,
- distance ≈ speed × airtime, integrated from the fused speed,
- the take-off pitch angle.
**Seen in:** LITPro (airtime, launch speed, landing speed; competitors.md §21): https://apps.apple.com/us/app/litpro-mx-gps-lap-timer/id940870782
**Hardware:** current hardware.
**Effort:** S.
**Conflicts:** none. The rear wheel spins free in the air, so use the fused speed (or the front wheel) at lift-off.
**Value:** 4.

---

## Not proposed, and why
- **Chain wear from the rpm/wheel ratio:** not physically detectable; see idea 10.
- **Brake pressure in psi:** not identifiable without caliper constants; idea 6 reports force or g instead.
- **Compass, GPS-free lean, front-lift detection:** already built (see the top of this file).

## Best 5
1. Trail roughness and difficulty index (idea 1): IMU and wheels only. Colours the map and the RaceRender overlay. Value 5, M.
2. Corner entry, apex and exit analysis with lap deltas (idea 2): fits the go-kart track. Value 4, M.
3. Gear-shift log with money-shift (over-rev) warning and clutch-slip/clutch-wear estimate (ideas 4 and 5): tach and wheels. Value 4, S–M.
4. Interpolated position and dead reckoning between 1 Hz fixes (idea 3): sharper lap-line timing while the GPS is stuck at 1 Hz. Value 4, M.
5. Jump take-off speed and distance, plus braking-event analysis (ideas 18 and 6): cheap extensions of built detectors. Value 4, S.
