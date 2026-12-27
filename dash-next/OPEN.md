# Assumptions and open questions

## Architect
1. **Hold-up time after key-off is unknown.** Assumed ≥ 6 ms. The save at each stop limits the loss to the distance since then.
2. **Small NVS writes** are assumed to take 0.2–0.6 ms each on the Boya flash. To be measured (`KeyOffSave`).
3. **Scan direction.** Panel row 0 is assumed to be scanned first and to sit at the rider's right (from "swap_xy and mirror on both axes"). If wrong, tearing appears: flip one constant.
4. **SD cards accept CS high between blocks of a multi-block write.** The standard allows it during busy. The driver has a single-block fallback.
5. **Port B of the pod's MCP23017 is unconnected.** It is used only as an input with pull-ups, so a wrong guess does no harm. If it is wired, take the signature read at start.
6. **Critical sections on core 1 are assumed ≤ 25 µs.** `TachIsr` will show it.
7. **The old bootloader** is used, not ours. It must boot an image that needs chip revision ≥ v3.1 and has 64 kB memory pages. Its start time is unknown.
8. **Crash dumps** go to the shared `coredump` partition and overwrite the old firmware's dump. After a crash the old firmware runs, so read the dump over USB.
9. **Clock offset**: the clock needs a time zone, which the brief does not mention. Setting `utc_offset_min`, default 0.
10. **Battery alert limits** 11.8 V and 15.2 V are chosen, not given.
11. **Speeds and distances are shown in mph and miles only**, as in the CSV and gear table.
12. The brief gives the panel's limit as ~15 MHz. The ILI9488 table gives 40 ns (25 MHz) for the parallel bus and 66 ns for the serial one. 30 MHz is outside the datasheet.
13. `log_hz` = 50 with the tuning log needs ~45 kB/s, more than the ~32 kB/s the present firmware was known to sustain. The own SD driver must prove it.
14. **Pad and glitch filter are not covered by `sim`.** Driving GPIO21 as an output would cover them, but the clamp circuit behind it is unknown.

## A. Real-time
1. **Lean at standstill follows the handlebars.** The steering axis is raked, so turning the bars really tilts the IMU. Not corrected: the steering angle is unknown.
2. **`lat_g` > 0** is the force that pushes the bike to the left (left corner without lean, or standing leaned to the right).
3. **Pull-ups**: on for wheels and neutral, off for the tach, whose clamp circuit is unknown.
4. **Two dead wheel sensors without GPS** read 0 until GPS shows more than 3 m/s for 1 s (3 fixes). Nothing else can prove motion.
5. **A wheel silent for 3 s above 3 m/s counts as dead** (a wheelie does not count for the front). Four edges bring it back.
6. **Repeat of C and D**: first after 400 ms, then every 100 ms. They send no Long. A button held for 20 s counts as stuck.
7. **PCA9955B error registers** are read one at a time, as the datasheet does not say that auto-increment reaches 46h-49h.
8. **Pitch above 12 degrees is taken as a wheelie** when the wheels disagree. On a steep hill the rear wheel then decides, which is harmless.

## B. Display
1. **TE edge**: the rising edge is assumed to start the blanking, 24 lines before row 0 is read. Wrong values show as a moving split in a full redraw; the constants are in `scan.h`.
2. **Lamp colours** are not in the brief. The screen copy uses green for lamps 1-3, yellow for 4-6, red for 7-8.
3. **Alert delays** are chosen: onset 0.5 s (lamps), 1 s (IMU, wheels), 2 s (battery high, card), 5 s (battery low); clear 2 s, with 0.2 V of hysteresis.
4. **E dismisses an alert first**; the next E reaches the screen. Trip B has no button in the brief, so its reset is in CONFIG SYSTEM. Long E on IMU resets the peaks.
5. **A long B first acts as a short B.** The list then opens on the screen the rider came from.
6. Rpm is shown in steps of 50, so that the last digits do not churn.
7. **ST7365 orientation.** "One mirror" allows two pictures, 180 degrees apart. The one that matches the ILI9488 is assumed; the other value is in `panel.cpp`.
8. **ST7365 refresh**: measured, 483 lines with 3 blank ones. That the scan starts at row 0 right after the TE pulse is assumed.
9. **ST7365 start-up values** are sent 5 ms after SLPOUT, not the manufacturer's 120 ms. One of them was proven to arrive. If colours or contrast are wrong after a cold start, wait the full 120 ms first.

## C. Data
0. **The card on the bench does not accept a pause inside a read** (OPEN Architect 4 is about writes, which work). Other cards may.
1. **CSV details that the brief does not give**: `Time` counts from power-on; `GpsUtc` is Unix seconds with milliseconds; `SlipPct` is the rear wheel;
   `Gear` is 0 for neutral and unknown; decimals are chosen. Compare one row with a file of the old firmware before you rely on an overlay.
2. **Odometer starts at 0** in `dn_tot`. The old firmware's total is not read.
3. **An odometer entry that is missing beside existing trip entries** counts as a failed read. Totals then stay invalid and nothing is written.
4. **Battery verdict limits** are for a 12 V lead-acid battery and are chosen: rest < 12.3 V weak, < 11.8 V bad; cranking < 9.5 V weak, < 8 V bad; charging < 13 V.
5. **GPS time** is late by the receiver's smallest output delay, which is unknown (tens of ms). `fix_us` is late by the same amount.
6. **Card formats**: FAT16 and FAT32 only. exFAT (most cards above 32 GB) needs a reformat.
7. **Session numbers** continue above every log on the card, also those of the old firmware.
8. **The board's bootloader** is assumed to have rollback on. `INSTALL.md` step 6 proves it.

## Phase 2, architect
1. **Night dimming applies to lamps and screen** alike. The brief does not say which.
2. **The start sweep moves the screen only.** The lamp test in `dash_rt` hides live rpm, and live data must win.
3. **Automatic gear calibration is on by default**, because the requirement says "can be off". The service interval is 0 (off).
4. **PERF and STUNT** sit in a mode of their own, SPORT. The requirement names no mode.

## E. Riding features
1. **Fuel load model.** burn = idle rate + (full rate - idle rate) x load. load = 0.2 x (rpm - 1800) / 7200 + 0.8 x power / 25 kW, each part limited to 0-1.
   power = (200 kg x push of the IMU + 40 N rolling + 0.4 x v2 drag) x v. The push contains slope and acceleration. All numbers are guesses.
   Correct it with the two burn settings: compare "used" with a refill.
2. **A new store means a full tank** and a service at engine hour 0.
3. **Stunts**: points, landing limits (40 and 100 degrees per second) and the slope filter are guesses. So is every slip limit.
4. **Pitch comes from the IMU filter of phase 1.** Its error in a long wheelie is unknown.
5. **The rider's own gear value that equals an old automatic one** is taken for the automatic one. The calibrated value then stays the base.
6. **Sunrise test times** (London, New York, Sydney) were written from memory. Published times agree within 1 minute for Sydney (Time Out, same day)
   and London (Diamond Geezer, solstice 2026). New York was not confirmed. The formula agrees with all six to 0.25 degrees.

## D. Laps and the ride log
1. **All limits marked (guess)** are in `dash_lap/src/lap_limits.h`. None has seen a real ride.
2. **Another track is looked for only while no lap runs.** If you leave a track, tap E, or a lap ends by itself after 2 h.
3. **The same place with two layouts** is one track. The record belongs to the layout that was learnt first; laps on the other one that miss a split
   show a time but no best. Set the line again to start over.
4. **`LapTime` in the CSV** is the running time in seconds with milliseconds, and `Lap` is 0 while no lap is timed. The brief does not say. Compare with a file
   of the old firmware before you rely on an overlay.
5. **TrackForgotten with slot 255** means that the line never was on the card.
6. **A card that changes hands within 0.5 s** would not be noticed. The storage task waits 1 s before it mounts again, so this cannot happen now.
