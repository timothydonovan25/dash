# 05 — Dual-sport / street-legal use, and maintenance

Angle: what a street-legal CRF250F needs from its instruments, what the dash can add for road use, and smarter maintenance tracking.

Research note: the shared web-search budget ran out partway through. Facts below come from pages actually opened unless marked **unverified**. Fuelly, Simply Auto, Moto Logbook, rpm-weighted oil-life products and I2C MOSFET boards were not opened.

## Key facts found

- **Arkansas equipment law (§27-20-104)** requires for a motorcycle: white headlight (500 ft), red rear reflector (300 ft) and red rear lamp (500 ft), brakes, a horn, a muffler, turn signals meeting §27-36-216(b), and helmet/eye protection rules. It does **not** mention a speedometer, odometer, mirror or any dash indicator. https://law.justia.com/codes/arkansas/2020/title-27/subtitle-2/chapter-20/subchapter-1/section-27-20-104/
- **§27-36-216**: turn signals are mandatory on motorcycles manufactured after 27 July 2011 (the 2023 CRF250F is). Front white/amber, rear red/amber, visible 100 ft in sunlight, flash on the turning side. Nothing about dash indicators or hazards. https://law.justia.com/codes/arkansas/2015/title-27/subtitle-3/chapter-36/subchapter-2/section-27-36-216/
- **Arkansas DFA "Affidavit of Vehicle Requirements"** (signed when registering a modified vehicle) lists head lamps, tail lamps/reflectors, signal lamps, horn, **rear-view mirrors**, pneumatic tires, brakes (plus car-only items). No speedometer. https://www.dfa.arkansas.gov/wp-content/uploads/Affidavit_ofVehicleRequirements.pdf
- **FMVSS 123** (federal, binds manufacturers) wants the speedometer lit with the headlamp and a green neutral lamp; Table 3 (turn/high-beam indicators) was not in the fetched text, so that part is **unverified** here. https://www.law.cornell.edu/cfr/text/49/571.123
- **Dual-sport kits**: Baja Designs electric-start kit ($459.95) has key switch, handlebar switch, hi/lo headlight, taillight + plate mount, turn signals, horn, **hydraulic and mechanical brake switches**, harness; no dash indicators listed. https://www.revzilla.com/motorcycle/baja-designs-dual-sport-kit-for-electric-start — Tusk enduro kit for CRF250F 2019-2025 ($182.99): LED signals + flasher relay, horn, hydraulic brake switch, LED tail/brake lamp, mirror, on/off and control switch; needs the existing headlight; no indicators. https://adventurepartsllc.com/products/tusk-motorcycle-enduro-lighting-kit-honda-crf250f-x-crf450x-2004-2025
- **Brake-light flashing**: NHTSA interpretation (1982) says FMVSS 108 S4.6(b) "in essence requires that brake lamps ... be steady burning", so a brake-flash device "would appear to [be precluded]". https://www.nhtsa.gov/node/47891 — Treat brake-light flash as **do not build** for road use.
- **CRF250F owner's manual (2021)**: schedule is by **miles and months**, yet the stock bike has **no odometer**. Initial 100 mi / 1 month; then every **600 mi (1,000 km) / 6 months**: replace oil + oil filter, inspect valve clearance, clean air cleaner, inspect spark plug, idle speed, brakes, clutch, wheels/tires. **Chain lube every 300 mi (500 km) or 3 months**. **Spark arrester clean every 1,000 mi or 100 operating hours.** Fuel filter 4,800 mi. Brake fluid replace every 2 years. "Service more frequently when ridden in wet or dusty conditions" (air cleaner, chain). Oil 1.5 US qt; tires 15 psi cold. Chain slack 30-40 mm; wear limit 638 mm over 41 pins. https://cdn.powersports.honda.com/documentum/MWOM/ml.remawmom.2021_31k99q20_crf250f.pdf (the column for each item was read by a tool from a PDF table; check page 43 before hard-coding).
- **Maintenance apps**: DirtTime tracks per bike by hours, miles or rides, with "environment multipliers for sand, mud, and racing" that shorten intervals. https://apps.apple.com/app/id6752694574 — MotoMind: Honda defaults from owner's manuals, by hours or date, rides tagged dusty/sandy/muddy/wet bring air filter and chain due sooner; Pro tracks valve clearance, chain wear, compression over time. https://apps.apple.com/ca/app/id6759178145 — Hardline hour meter: total hours, trip hours, reminders air filter 5 h, oil 10 h, valves 20 h. https://www.dirtrider.com/tests/parts-accessories/141_1105_hardline_products_resettable_hourmeter_review/
- **Trail Tech Voyager Pro**: engine hours, ambient temperature, voltage, but **no maintenance reminders, no fuel tracking** found in its page or manual. https://www.trailtech.net/en-us/voyager-pro/ , https://cdn1.polaris.com/globalassets/trail-tech/2020/home/pdf/9200-manual.pdf
- **Self-cancelling signals**:
  - Motogadget mo.unit blue: auto-off **after 50 m** with a speed sensor; basic/blue also 10/20/30 s timers. https://motogadget.helpscoutdocs.com/article/281-mo-unit-flasher-function
  - Zero Motorcycles patent **US11970179** (granted 2024): integrate distance and IMU yaw from switch-on; if yaw > ~45° treat as a turn and cancel after ~100 m, else a lane change, cancel after ~800 m. https://patents.google.com/patent/US11970179
  - Smart Turn System (€149): accel, inclination, heading, vibration; cancels after the manoeuvre; 14 s fail-safe. https://www.webbikeworld.com/smart-turn-system-review/
  - Signal Dynamics ($79.95): time by press length: 1 s press = 7 s, 2 s = 20 s, 4 s = 75 s. https://www.revzilla.com/motorcycle/signal-dynamics-self-canceling-turn-signal-module
- **I2C load switching**: SparkFun Qwiic Quad Relay: ATtiny84A, address 0x6D (0x6C jumper), 5 A @ 30 VDC per relay, **~250 mA with all 4 on**, 7-12 V barrel jack for the relay side. https://learn.sparkfun.com/tutorials/qwiic-quad-relay-hookup-guide/all — The Qwiic Quad **SSR** kit (0x08) is **AC-only (24-380 VAC)**, unusable for 12 V DC. https://learn.sparkfun.com/tutorials/sparkfun-qwiic-quad-solid-state-relay-kit-hookup-guide/all

## Ideas

### 1. Honda's own multi-item service schedule (extension of the service reminder)
**Name** — Replace the single engine-hours interval with a per-item list, each due by miles, hours **or** months, whichever comes first, preloaded from the CRF250F manual. The stock bike has no odometer, so the dash is the only thing that can follow Honda's mileage schedule.
- Defaults: oil + filter 100 mi first, then 600 mi / 6 mo; valve clearance same; air cleaner 600 mi; spark plug 600 mi; chain lube 300 mi / 3 mo; spark arrester 1,000 mi / 100 h; brake fluid 24 mo; fuel filter 4,800 mi. Optional "trail/race" preset from Hardline (air 5 h, oil 10 h, valves 20 h).
- "Done" by pod button on a SERVICE screen, or from the web page; history line appended to an SD CSV.
- **Seen in:** Honda manual (above); MotoMind, DirtTime (per-item intervals, hours or date); Hardline hour meter.
- **Hardware:** current hardware (odometer, engine hours, GPS date for months, SD, NVS).
- **Effort:** M.
- **Conflicts:** NVS writes for "done"/counters only when parked (`core::flash::still`); counters accumulate in RAM and save at key-off like the odometer. CONFIG keys are permanent IDs: add new ones.
- **Value:** 5.

### 2. Severity-weighted oil and valve life (rpm and heat weighted hours)
**Name** — Count "wear hours" instead of clock hours: each second weighted by rpm band (idle 0.5×, cruise 1×, near limiter 2×) and by ECU engine temperature (air-cooled engine; hot running thins oil). Show oil life as % left. A rider who wheelies and bounces off the limiter gets earlier oil changes than a trail putterer.
- **Seen in:** DirtTime "environment multipliers"; MotoMind ride tags; Honda's "service more frequently" severe-use note. An rpm/temperature-weighted counter on a dirt bike was **not found** (search budget); car oil-life monitors do this (**unverified**, not opened). Weights are a guess; start conservative and let the rider tune them.
- **Hardware:** current hardware (tach on core 0 already counts rpm; ECU temp via K-line adapter when its firmware exists; fall back to rpm only).
- **Effort:** S (core module + test) once idea 1 exists.
- **Conflicts:** accumulate on `logic` (core 0, cheap integer math), never in the tach ISR path. Save only parked.
- **Value:** 4.

### 3. Dust/roughness factor for the air filter
**Name** — Air-filter interval shortened by trail riding: weight miles by IMU vertical vibration RMS and by whether the bike is on a mapped road or off it (the dash already has OSM data and map matching for routing). Dusty-trail miles count 2-3×, paved miles 1×.
- **Seen in:** Honda note "wet or dusty"; MotoMind dusty/sandy tags; DirtTime sand multiplier. Automatic IMU/map classification is this project's own idea (not seen in a product).
- **Hardware:** current hardware (IMU, OSM tiles on SD, GPS).
- **Effort:** M (road/trail classifier; keep map lookups on core 1).
- **Conflicts:** map lookup must not run on core 0; do it at 1 Hz in the routing/storage task. Dust itself cannot be sensed; this is a proxy, so say so on screen.
- **Value:** 4.

### 4. Key-off ride-condition tag
**Name** — At key-off (or parked > 60 s) a toast asks "Ride was: DRY / DUSTY / WET / MUD" on the pod buttons; the answer scales air-filter and chain counters for that ride. Cheapest way to get honest condition data.
- **Seen in:** MotoMind ("tag rides as dusty, sandy, muddy, or wet").
- **Hardware:** current hardware (pod buttons, power-fail save path).
- **Effort:** S.
- **Conflicts:** VIN cut gives little time; store the tag in the power-fail record or ask at next key-on instead ("Last ride was…?").
- **Value:** 3.

### 5. Chain-lube reminder with wet-ride detection (I2C humidity sensor)
**Name** — Chain lube due at 300 mi or 3 months, or **after any wet ride**, shown at key-off ("Lube chain while warm"). Wet detection from a humidity sensor (near 100% RH plus falling temperature) or the ride tag (idea 4). Also gives ambient temperature for the dash (Voyager Pro shows ambient temperature).
- **Seen in:** Honda manual (300 mi / 3 mo, more often wet); Voyager Pro (ambient temperature).
- **Hardware:** Sensirion **SHT41/SHT45** on a small breakout (Adafruit and SparkFun sell them; about USD 6-13, **unverified price**). I2C address 0x44. Current ~0.4 mA while measuring, µA idle (**datasheet not opened**). Works at 100 kHz polled: send "measure", read 10 ms later, once per second; no interrupt needed. Mount in the pod housing with a vent, out of spray. Humidity alone detects rain poorly (**unverified** reliability); keep the manual tag as backup.
- **Effort:** S (driver) + S (logic).
- **Conflicts:** adds 2 short transactions/s on I2C0, negligible against the 200 Hz pod poll. Within the 50 mA polyfuse.
- **Value:** 3.

### 6. Fuel log and true MPG; calibrate the fuel model; low-fuel alert (extension of fuel estimate)
**Name** — At a fill-up the rider marks FUEL (existing waypoint) and enters litres/gallons from the phone app or with pod +/-. The dash logs odometer, hours, GPS place to an SD CSV, computes real MPG and range, and rescales the existing fuel model. Add the missing low-fuel/range alert ("~12 mi left"), which matters on long dual-sport road stretches with sparse fuel.
- Better source when the K-line adapter runs: integrate **injector pulse width × rpm** to get fuel used directly; fill-ups calibrate the injector flow constant.
- **Seen in:** Fuelly / Simply Auto style fill-up logs (**not opened**, search budget); Voyager Pro has **no** fuel tracking (opened). Injector-integration is this project's idea.
- **Hardware:** current hardware (+ K-line adapter for injector data); phone app gets one new GATT write for litres.
- **Effort:** M.
- **Conflicts:** none; logs go to SD. GATT contract change goes in `docs/radio-and-updates.md` §11.1 and the backpack app.
- **Value:** 5.

### 7. Street indicator inputs: turn L/R, high beam, brake, horn on the pod expander
**Name** — The dual-sport handlebar switch sits next to the pod. Wire its lamp outputs to 4-6 of the 11 spare MCP23017 pins so the dash shows a green turn arrow, blue high-beam symbol and brake symbol, and logs them. FMVSS 123-style indicators; Arkansas law does not require them, but they stop "signal left on" and "high beam blinding traffic".
- **Seen in:** dual-sport kits add signals, brake switches and hi/lo beams but no indicators (Baja Designs, Tusk pages above); Voyager Pro offers only an add-on indicator bar.
- **Hardware:** current hardware (MCP23017 GPA0..2, GPB0..7 on the pod). The lamp wires are 12-14 V, so each input needs an optocoupler (PC817-class, about USD 0.10 each) or a divider + clamp to 3.3 V; opto is better on a bike harness (ground offsets, load-dump spikes). Use MCP internal pull-ups with the opto pulling low. No extra I2C traffic beyond reading GPIOB as well as GPIOA (1 more byte per poll, or read GPIOB at 50 Hz).
- **Effort:** S (firmware) + S (a small opto board in the pod).
- **Conflicts:** pod poll time rises slightly; keep the burst read. Turn signals flash ~1.5 Hz, so 200 Hz or even 50 Hz sampling is ample. Do not let 12 V reach the pod board.
- **Value:** 5 (once street legal).

### 8. Blackbox brake and signal columns for RaceRender
**Name** — With idea 7, append `BrakeFront`, `BrakeRear`, `TurnLeft`, `TurnRight`, `HighBeam` (0/1) columns to the blackbox; RaceRender shows brake application over the GoPro video. Also brake-on count and brake-on distance as a pad-wear proxy for the service list.
- **Seen in:** Baja Designs and Tusk kits include hydraulic (and Baja mechanical rear) brake switches, so the signal exists after conversion. Overlay use is this project's idea.
- **Hardware:** current hardware + idea 7.
- **Effort:** S.
- **Conflicts:** columns appended at the end, never renamed (logging rule).
- **Value:** 4.

### 9. "Signal left on" warning using IMU yaw + distance (no outputs needed)
**Name** — If a turn signal (idea 7) is still flashing after the manoeuvre, warn on screen and pulse a shift lamp. Logic from Zero's patent: from switch-on integrate distance and yaw; yaw > 45° means a turn, warn after 100 m; otherwise a lane change, warn after 800 m; plus a 14 s moving fail-safe like Smart Turn System. Classic new-rider street mistake; costs nothing in hardware.
- **Seen in:** Zero patent US11970179; Smart Turn System; mo.unit blue 50 m auto-off.
- **Hardware:** current hardware (IMU yaw rate, wheel distance, shift lamps, idea 7 inputs).
- **Effort:** S.
- **Conflicts:** shift lamps are owned by `ctrl`; the warning must go through `ctrl`'s pattern selection, not a second writer. A warning is not the patented auto-cancel; for a personal build the patent is unlikely to matter, but this is **not legal advice**.
- **Value:** 4.

### 10. True self-cancelling signals, flasher and hazards via a separate output node
**Name** — Let the dash *switch* the signals: momentary left/right/hazard buttons on the pod, the dash runs the flasher, cancels by yaw+distance (idea 9) or mo.unit-style 50 m, and can run hazards automatically after a detected crash (extension of crash detection) or when the bike is stopped on the road shoulder.
- **Seen in:** Motogadget mo.unit (flasher, 50 m distance off, 10/20/30 s timer, hazard via button); Signal Dynamics (press-length timing); Zero patent.
- **Hardware:** the dash has **no outputs**. Two routes:
  1. **Separate ESP-NOW lighting node** under the seat (ESP32-C3/C6 + automotive high-side switches such as an Infineon PROFET or ST VIPower part, **part choice and price unverified**). It powers from 12 V, fails safe to the bike's own flasher relay if the link drops, and could share a board with the K-line adapter. Preferred.
  2. **I2C relay board** on CN1: SparkFun Qwiic Quad Relay (0x6D, 5 A @ 30 VDC). It draws **~250 mA with all relays on**, so its relay side must take its own 7-12 V; only the 3.3 V logic rides CN1. Mechanical relays clicking at 1.5 Hz for years on a vibrating bike is a poor fit. Do **not** use the Qwiic SSR kit (AC-only).
- **Effort:** L (new board + fail-safe design + harness).
- **Conflicts:** no outputs on the dash today; I2C0 relay board adds polled writes (fine at 100 kHz) but its power cannot come from the 50 mA polyfuse. Safety: a dash crash must never leave signals stuck on or dead; the node needs a watchdog and a manual fallback. Turn signals are legally required equipment, so a failure mode matters.
- **Value:** 3 (nice, but the Tusk/Baja flasher relay already works).

### 11. Tire wear counter per tire
**Name** — Miles per tire since fitted (front and rear separately), split into road miles (wear knobbies fast) and trail miles (idea 3 classifier), plus accumulated wheelspin distance from the existing slip bar and burnout/wheelie time. Prompt "check rear knobs" at a set road-mile total; log tire changes.
- **Seen in:** Honda schedule (inspect wheels/tires every 600 mi); MotoMind/DirtTime parts tracking. Road/trail split and spin-distance are this project's idea.
- **Hardware:** current hardware (wheel sensors, slip calculation, OSM).
- **Effort:** S (counters) to M (with road/trail split).
- **Conflicts:** save only parked.
- **Value:** 3.

### 12. Air-filter restriction estimate from ECU MAP (hypothesis)
**Name** — Track manifold pressure at wide-open throttle and high rpm against the baro reading the MAP sensor gives at key-on before cranking. As the filter clogs, WOT MAP should sag relative to baro. Trend it per filter change and flag "filter restricting". Turns idea 3's guess into a measurement.
- **Seen in:** not found in a product; **unverified engineering hypothesis**. The effect may be small on a 250 single and noisy; test with a clean vs dirty filter before trusting it.
- **Hardware:** K-line adapter (MAP, throttle, rpm). Needs the adapter's firmware.
- **Effort:** M.
- **Conflicts:** none on the dash; ECU poll rate decides sample quality.
- **Value:** 3 (5 if it works).

### 13. Idle-speed and hot-start trend (extension of ECU idle variability)
**Name** — Honda lists "inspect idle speed" every 600 mi. Log warm idle rpm and its variability per ride; plot weekly on the web page; alert when idle drifts more than ~150 rpm from the post-service baseline. Drift can hint at intake leaks or valve clearance change (**unverified** link for this engine).
- **Seen in:** Honda manual (idle speed inspection); dash already shows idle variability.
- **Hardware:** current hardware (tach) + K-line ECU rpm/temp.
- **Effort:** S.
- **Conflicts:** none (log to SD, analyse on core 1).
- **Value:** 2.

### 14. Service history and measurements on the web page (extension of hotspot page)
**Name** — A SERVICE tab on the Wi-Fi page: due list, history CSV, and fields to record valve clearance (IN/EX mm), chain 41-pin length (Honda wear limit 638 mm), slack, plug condition. Charts them over time; chain length auto-flags "replace" at 638 mm.
- **Seen in:** MotoMind Pro (valve clearance, chain wear, compression over time); Honda chain spec.
- **Hardware:** current hardware (Wi-Fi via C6, SD).
- **Effort:** M.
- **Conflicts:** edits are settings writes: must go through `logic` (`ConfigSet`) or straight to SD; only while parked (Wi-Fi is parked-only anyway).
- **Value:** 3.

### 15. Sprocket-change detector (extension of gear auto-learn)
**Name** — Many dual-sport conversions gear up for road speed. If the learned rpm-to-rear-wheel ratios shift by the same factor in every gear, the dash says "Final drive changed (13/50 → 14/50?) — recalibrate gears" and logs the change as a service event (new chain/sprocket counters start).
- **Seen in:** not seen in a product; follows from the existing auto-learn.
- **Hardware:** current hardware (tach, rear wheel sensor).
- **Effort:** S.
- **Conflicts:** none; any saved ratio waits for parked.
- **Value:** 2.

### Do not build: flashing brake light
NHTSA reads FMVSS 108 as requiring steady-burning stop lamps and says a flash device "would appear to [be precluded]" (https://www.nhtsa.gov/node/47891). It also needs an output the dash lacks. Skip it for road use.

## Notes on street-legal scope
- Arkansas law does not require a speedometer, odometer or indicators, so the dash is not a legal must-have; turn signals, horn, mirror, head/tail/brake lamps are, and those are kit items (Tusk/Baja). The dash's value is the odometer (registration paperwork and Honda's mileage schedule), the indicators (idea 7) and the reminders.
- Lighting load: the Baja kit adds a hi/lo headlight; watch charging with the existing battery monitor (charging verdict) after conversion. Stator output of the CRF250F was not checked (**unverified**).
- Titling an off-road-only model for road use in Arkansas (MSO / "off-road use only" stickers) was not researched here.

## Best 5
1. Honda's multi-item service schedule by miles/hours/months (current hardware, M, value 5) — the stock bike cannot follow its own mileage schedule without it.
2. Fuel log + injector-integrated MPG + low-fuel/range alert (current hardware + K-line adapter, M, value 5).
3. Turn/high-beam/brake indicators via opto inputs on the 11 spare pod pins (S, value 5 once street legal).
4. "Signal left on" warning by IMU yaw + distance, Zero-patent thresholds 45°/100 m/800 m (current hardware + idea 7, S, value 4).
5. Severity-weighted oil life (rpm and ECU-temperature weighted hours) plus dust/road-vs-trail factor for the air filter (current hardware, S-M, value 4).
