# Phase 2: riding features

Requirements only; the design is yours. Everything here is new to dash-next. Phase 1's latency numbers must not get worse.
All thresholds marked (guess) have never seen a real ride: keep them as named constants in one place.

## 1. Lap timing (most valuable)
- The **finish line** is a segment through the bike's position when it is set, at right angles to its heading. Half-width is a
  setting, 10–200 ft, default 50. Set by holding E on RACE or LAP, or from CONFIG.
- Crossings are interpolated between two fixes, using `fix_us`, so timing error is a few ms and not one GPS period. It must work
  at 1 Hz and at 10 Hz. Phone or missing GPS never times a lap.
- A crossing counts only above the arming speed (0–60 mph, default 10), after the minimum lap (2–600 s, default 10) and without a
  long GPS gap across the line. One lost fix at 1 Hz is not a gap.
- Tap E arms again. "Clear laps" drops the session's laps.
- **Sectors**: two split lines placed by themselves at 1/3 and 2/3 of the first clean lap's distance. Best of each sector, and the
  ideal lap, which is their sum.
- **Live delta** to the best clean lap known, matched by position along the reference lap, shown in tenths.
- Each lap keeps top speed, top rpm and peak lean each way (lean counts only above 10 mph).
- **Track memory**: 16 tracks on the card in a format of your own, below `dn/`. A good fix within 1500 ft of a saved line brings back the line,
  the splits, the record and the reference lap. A line set within 300 ft of a saved one moves that track's line and starts its
  record over. "Forget track" deletes it.
- The CSV gets Lap, LapTime, flag bit 3 (timing) and the lap line in the right place (BRIEF 5.6).
- Screens, mode TRACK: **RACE** (full-width rev bar in lamp colours, very large gear, running lap, delta, last, best), **LAP** (current, last,
  best, ideal, delta bar, count, state, sectors; last lap flashes 5 s on a new best), **LAPS** (table with peaks, best marked),
  **MAP** (track trace, bike, line, delta), **SESSION** (best, ideal, record, distance, riding time, top and average speed, jumps, altitude).

## 2. Performance timers
- 0–30 and 0–60 mph, 60 ft, 330 ft and 1/8 mile with trap speed, braking 30–0 and 60–0 as distance. From the fused speed. A run starts from a
  stop of at least 1 s. Interpolate thresholds between samples; distance comes from integrated speed.
- Session bests, a popup on a new best, screen **PERF**, E clears.

## 3. Stunts
- Wheelies and stoppies. The angle is IMU pitch minus the slope of the road, so a hill does not count. Suspend the slope estimate in the air: a
  jump does not count.
- (guess) Starts at 20° held 400 ms, ends below 4° for 120 ms, under 0.5 s scores nothing, over 70° is a loop-out.
- (guess) Points grow with angle and speed, ×1.5 between 30° and 50°. Smooth landing +20 %, hard −30 %. Tricks within 4 s chain, +0.5× each, up to 4×.
- Time, distance and grade. Screen **STUNT**, a live popup during a trick and a result popup of 3.5 s. Session only.

## 4. Gears, fuel, service
- **Guided gear calibration**: one gear at a time, ten steady seconds each (rpm, speed and their ratio still, in gear), tells the rider when to shift,
  E starts or moves on, long E skips, B cancels; then shows the error of each gear before the rider accepts.
- **Automatic**: at most 1 % per power cycle, after eight agreeing stretches at least 30 s apart, never over 5 % from the calibrated value. Can be off.
- **Fuel estimate**: burn between an idle rate (0.18 gal/h) and a full-load rate (1.40), tank 1.60 gal, all settings. There is no throttle sensor, so say in
  `OPEN.md` what load you use. Shown as an estimate; it never raises an alert. "Filled up" restarts the tank.
- **Service**: interval in engine hours (0 = off), an alert when it is due, "mark done" asks twice.

## 5. Ride extras
- **Trip map**: trace of the ride with distance and heading.
- **Slip bar** over the top of any screen: wheelspin and lock-up from each wheel against road speed, holds its peak for 0.7 s, can be off.
- **Five waypoints**: START, TRUCK, CAMP, FUEL, MARK. START sets itself at the first good fix of a ride, unless it is under 6 h old and from the same day. Drop, clear, and
  show bearing and distance.
- **Night dimming** by the sun's position from GPS place and time. Off by default. **Start sweep** 1 s and **splash**: off by default; live data always wins.
- **Popups**: a strip at the bottom, below alerts in priority; can be off.

## Rules
- Settings: extend the one table. Never reuse or renumber a key.
- Totals and settings stay in the `dn_` namespaces. Files of your own go below `dn/` on the card.
- Everything has host tests, including replayed synthetic rides with noise, lost fixes and wrap-around.
