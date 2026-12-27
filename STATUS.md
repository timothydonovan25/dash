# Status

All three parts run on the board: see `BOARD.md` for the measurements. Update only your own section.

## Architect (done)
- `DESIGN.md`, `WORK.md`, `OPEN.md`; shared headers and core code; stubs for all three parts.
- Host: 4 test programs pass, with address and undefined-behaviour checks. The core has 6 tests.
- Board: builds with IDF v6.0.2 for silicon v3.x, 400 MHz, code in PSRAM. No warnings in our code.

## A. Real-time
Steps 1-7 are written, build without warnings and are committed. 58 host tests pass.
First board run (coordinator, commit 75a58b0): a capture channel was refused, "user context not in internal RAM". Fixed in
b3300df: the argument now points to internal RAM. The other registrations were checked: GPTimer and
GPIO pass no argument and all callbacks are in IRAM; a refused registration now becomes a health state.

Measured on the host (laptop, with address and undefined-behaviour checks, so slower than a release build):
`Tach::edge` 16 ns, `Lamps::update` 17 ns, `Speed::step` 124 ns, `Attitude::sample` 263 ns.

Different from `DESIGN.md`:
- **SPI**: the FIFO is written directly in 64-byte pieces, no DMA. IDF's driver would allocate memory for each 15-byte
  read, because receive buffers must be whole cache lines. Any buffer of any alignment works.
- **Lamp write**: only the changed range is sent. Computed: 38 us of wire for two lamps, 92 us for eight. A spark that changes
  nothing rewrites all eight, so `TachLatch` shows the long case.
- **Fault read**: one register every 200 ms (~40 us of bus), five registers in 1 s. The fifth proves that the chip kept its registers.
- **Rpm cap**: starts when a spark is 12.5 % late, else normal jitter would pull the reading down. At one spark in two turns a stopped
  engine reads 0 after 4.5 turns, because one missed spark already takes 4.
- **Early spark** (less than 3/4 of the period): the reading waits for the next edge, which tells an extra spark from a real jump.
- **Speed**: a wheel without edges is never a measurement of 0, it only limits the speed when both wheels are silent.
- Without an IMU, hard braking (8 m/s2) reads up to 1.7 m/s high (host test). With it the error is below 0.6 m/s.
- Core additions: `EventId`, `g_imu_temp_c`. Package C already copies the latter.

**Board run 1, lamps and tach** (USB, b3300df or later; the log must show no `E mcpwm` or `E gptimer` line):
1. `health`: LAMPS and IMU `ok`, BUTTONS `absent`, `no reply`.
2. `hist reset`, `sim 9000 second`, wait 60 s, `hist`. Success: `tach edge>latch` count ~9000, p99 < 300 us, max < 1000 us;
   screen shows 9000 rpm, lamps flash. If the count is 0, the capture or the lamp bus did not start: `health` tells which.
3. `sim 7000`: 3 lamps lit and the 4th dim. `sim off`: lamps out, 500 ms after that the last one.
4. Repeat 2 with `set tune_log 1`, `set log_hz 50` and one `set lead_ms 0` per second.

**Board run 2, IMU**: `hist`: `imu sample>attitude` ~1880 samples/s, max < 2000 us. Missed samples (DIAG) stay 0 during run 1.4.
Tilt the board to the right: lean > 0. Nose up: pitch > 0.

**Board run 3, speed and buttons**: `sim 4350 30 30`: both wheels and the shown speed 30 mph, 4350/30 = 145 rpm per mph fits no gear,
so gear `--`; `sim 6450 30 30` must show gear 3. `sim 6450 0 30`: speed must stay 30 and FRONT WHEEL becomes `quiet`
after 3 s. `btn B`: one screen change; `button>accept` < 3 ms.

## B. Display
All eight steps of package B are written. The logic is tested on the host. The driver and the task run on the board; nobody has looked at the picture yet.

**Measured on the host** (laptop, -O2, no sanitizers): slowest SPEED strip 5 us to render, layout and compare 0.9 us. The P4 is slower; to be measured.
**Counted in a host test, wire time computed at 80 ns per pixel**: one digit 19,422 px = 1.58 ms; rpm only 1,796 px = 0.19 ms; riding update 22,319 px = 1.91 ms.

Choices that differ from `DESIGN.md`:
- **Scene list instead of widgets.** Screen code lists what it shows; comparing two lists gives the damage. No widget keeps state. ~20 kB of static internal RAM.
- **No wait for the scan, on a fast or a slow bus.** Each rectangle starts at a row from which the scan crosses neither half of the write (`start_row` in `scan.cpp`). A slow bus starts just behind the scan and must end before the scan comes round. A host test simulates 5 areas, 6 clocks from 10 to 26.67 MHz and every scan phase: no crossing. Below 10 MHz a full redraw tears. At 10 MHz the margin for late strips is smallest.
- **TE without interrupt.** The ETM lets a GPTimer capture the TE edge. It costs no CPU, and the GPIO interrupt service stays free for the IMU.
- **Two panels.** After a restart the start looks for a panel that is still awake (TEON and TEOFF switch its pulses) and does not reset it. Else it guesses the ST7365, draws, and checks its TE when the panel is awake; without TE it tries the ILI9488. No answer: it keeps the ST7365 guess. The last panel is not stored: NVS is not open yet at that moment.
- **Pixel clock.** IDF gives 80 MHz divided by a whole number, nothing in between. Set `ST7365_CLOCK_DIV` in `components/dash_ui/hw/panel.cpp`:

| Divider | Real clock | Full frame (computed, wire only) | Note |
|---|---|---|---|
| 8 | 10 MHz | 30.7 ms | ST7365 until 2026-12-27 |
| 7 | 11.43 MHz | 26.9 ms | |
| 6 | 13.33 MHz | 23.0 ms | ST7365 now; 23.4 ms *measured on the board* |
| 5 | 16 MHz | 19.2 ms | |
| 4 | 20 MHz | 15.4 ms | |
| 3 | 26.67 MHz | 11.5 ms | ILI9488; 37.5 ns per byte, its datasheet asks 40 |

- **Scan of the ST7365**: 483 lines, 3 blank, 16.88 ms (*measured on the board*).
- **TE period**: with TE on, the ILI9488 datasheet gives 58.35 Hz and 504 lines. The code learns the real period.
- Not made because nothing uses them: rounded bars, lines.
- Looks at values that do not wake it (lean, health) every 10 ms, not 50.

Fonts: Noto Sans, SIL Open Font License 1.1, 115 kB in total (`tools/fonts`).
See every screen: `cmake --build build-host --target shots && build-host/shots <folder>`.

**Board run** (needs parts A and C in the same image):
1. Look at the first picture. Success: SPEED upright, not mirrored, black background, green bar and lamps. The log prints `panel: ST7365`, and DIAG SYSTEM shows it too. Upside down: `0x36` in the ST7365 table 0x08 -> 0xD8. Red and blue swapped: clear bit 0x08 there.
2. `hist reset`, `sim 9000 second 30 30`, then `btn B` 20 times. `hist`: `button>pixel` p50 < 10 ms and max < 20 ms; `rpm>pixel` and `speed>pixel` max < 5 ms; `full screen` max < 31.5 ms at 10 MHz, < 20 ms at 16, < 16 ms at 20, < 12.5 ms at 26.67. The printed limit of 14 ms fits only 26.67 MHz.
3. `btn A 700` goes to SPEED. `btn B 700` opens the list.
4. Film `btn B` at 240 fps. Success: one clean change per refresh, no diagonal split. If a split moves, the scan runs the other way (OPEN B1).
5. After a power-on `boot>first frame` < 500 ms. After a restart it is 64 ms (*measured on the board*).
6. Step `ST7365_CLOCK_DIV` 6, 5, 4, 3. At each step look for speckles on SPEED and DIAG, cold and warm. Stay one step slower than the first bad one.

## C. Data
Steps 1-9 are written and build. The logic is tested on the host and all of it runs on the board, except key-off.

| Step | Where | Host tests |
|---|---|---|
| Totals, settings | `src/totals`, `hw/nvs` | failed reads and writes, first start, trips, limits |
| Supply, key-off | `src/power`, `hw/power` | filter decay, crank dip, sag, noise, USB, verdicts |
| Console | `src/command`, `hw/console` | words and limits |
| SD | `src/sd_proto`, `hw/sd` | a simulated card at byte level: SDHC, SDSC, v1, CRC errors, pulled out, 250 ms busy, strict cards |
| Ride log | `src/csv`, `src/byte_queue`, `hw/log`, `hw/store` | exact text, spacing, 10 s stall, loss since the last sync. `hw/store` itself is not tested |
| GPS | `src/nmea`, `hw/gps` | damaged lines, midnight, leap seconds, jitter and drift, deaf module, lost command |
| Tuning log | `hw/log`, `tools/tune2csv.py` | `python3 host/tests/data/test_tune2csv.py` |
| Health, restart | `hw/system`, `hw/store` | none |
| Install | `INSTALL.md`, `tools/otadata.py` | `python3 host/tests/data/test_otadata.py` |

Numbers:
- SD bus hold: 255 us per block, p99 287 us (*measured on the board*); up to 0.9 ms for a read that is not in the sector cache.
- Key-off flag: 3 ms after the supply stops at 12.6 V (*computed*, 1.8 ms input filter).
- CSV row: 154 bytes, ~1 us (*measured on the host*, with sanitizers).
- `GpsUse` starts when the task has the byte. The UART interrupt and the task switch before it are not included.
- `SpiHold` also counts the card start at 400 kHz (up to ~320 us per command, *computed*). Run `hist reset` after the mount.

Changes to the design:
- The log task, not the storage task, empties the tuning rings: a busy card can block the storage task longer than the 270 ms that a ring holds.
- Queued bytes are freed only after `f_sync`. After a card failure the file is cut to its last synced size and written again from there.
- Key-off that lasts 500 ms was no key-off: the flag clears and the display comes back (long crank, sag, USB).
- Reads release the bus during the card's access time, with a fallback for cards that refuse.
- `tools/otadata.py` is an extra file. The first start needs the state NEW: the bootloader aborts an entry written as PENDING_VERIFY.

**Board run** (last `data:` commit). `set` writes flash only while the wheels stand still, so use `sim` without speeds for the flash test.
1. `health`, `stat`: SUPPLY ok, `kind 1` (USB), ~4-5 V. TOTALS ok. CARD ok and `mounted 1` within ~2 s. GPS ok, `baud 57600 rate 10 Hz`, `bad` no longer rising.
2. `hist reset`, `set tune_log 1`, `set log_hz 50`, `sim 9000 second 30 30`, wait 60 s, `hist`, `stat`: `sd holds spi` p99 < 300 us, `gps end>published` max < 2 ms,
   `dropped_rows 0`, `tune_dropped 0`, `card_errors 0`, `imu_missed 0`, rows +3000.
3. `log`: header lines 1 and 2, then rows 0.020 s apart, RPM near 9000.
4. `sim 9000 second`, then `set lead_ms 10` and `set lead_ms 0` once a second for 30 s, `hist`: `tach edge>latch` max unchanged.
5. `top`: cpu per task and free stack. Send `hist reset` after it, because `top` holds a kernel lock.
6. Last, `crash`: the old firmware must start (`INSTALL.md` step 6).

# Phase 2

## Architect (done)
- `DESIGN2.md`, `WORK2.md`; `dash/ride.h`, `trace.h`, `geo.h`, `kv.h`; 14 settings; the ride task with stubs `dash_lap` and `dash_ride`.
- Real already: snapshot, commands, traces, night limit in the lamp tick, NVS namespace `dn_ride`. Stubs: `lap_*`, `ride_*`, `card_job()`.
- Host: 6 test programs pass. Board: builds without warnings. **Not run on the board**: the lamp tick changed (night limit), so measure `tach edge>latch` again.

## E. Riding features
All eight steps are written, one class per feature in `components/dash_ride/src`. Every threshold is in `tuning.h`, guesses are marked. 51 host tests pass.
Never tried on a ride: stunts, slip, fuel, gear calibration and the start of a timer run.

| Feature | How it works, where the requirement left it open |
|---|---|
| Timers | A run starts when the push of the IMU starts, because the wheels show nothing before the first magnet. Without an IMU it starts at the first speed. Braking slower than 0.2 g on average is coasting: no result |
| A dead wheel | One that dies ends the run. If one wheel was dead before, runs work with the other |
| Session | Time and distance since power-on. Altitude and trip map take good fixes only (HDOP <= 3, 5 satellites) |
| Guided gears | Time stands still while something moves. Another ratio for 2 s starts the gear again. Skip after a finished gear skips the next one |
| Automatic gears | New values are applied at a stop only. One rpm/mph is the smallest step, so a value below 100 never changes |
| Slip | Under 8 % or 8 mph = 0. The front is ignored in a wheelie, the rear in a stoppie |
| Waypoints | A drop is written at once, START at the next stop |
| Fuel | Stored once at the start of each stop. What idles away during that stop is lost at key-off |
| Service | Unknown hours or an unreadable store: `enabled` = false. Nothing stored: hours count from engine hour 0 |
| Stunts | `angle_deg` counts in the direction of the trick, so it is positive for a stoppie too. A jump during a trick cancels it |
| Steep hill that starts suddenly | Looks like a wheelie at first. Found out when the pitch stands still for 3 s or the front wheel speeds up. Until then the live strip shows |
| Night | Full brightness until sunset, night value from 6 degrees below. At most 0.4 % per second. Off works at once |

*Measured on the board* (35 s, commit 16b5bee with F's build error corrected in a copy and a temporary console command; `sim` signals, 10 Hz GPS):
`ride step` p50 / p99 / max 25 / 55 / **109 us** (limit 5000), laps included as far as they were then. 6832 bytes of the 8 kB stack stay free.
`tach edge>latch` max 113 us, `imu sample>attitude` max 456 us, 0 dropped rows, no crash.
Seen there: a timer run (60 ft in 4.34 s at a constant 10 mph), guided gear 1 to the end, fuel burn, START set by GPS.
**Not seen on the board**: a write to `dn_ride` (test signals forbid it), stunts, automatic gears, night.

**Board run**, when the console command `ride` of package D exists:
1. `ride`: perf phase 1 (Staged), fuel valid, 1.60 gal.
2. `hist reset`, `sim 4200 10 10`, wait 10 s, `ride`: session distance rises, 60 ft has a time near 4.3 s, burn above 0.18.
3. `sim sweep 5500 9500 second 30 30`, wait 20 s, `hist`: `ride step` max < 1000 us.
4. New start **without** `sim`, with a GPS fix: START is set. Restart: START is still there (first proof of `dn_ride`).

## D. Laps and the ride log
All eight steps of package D are written, with 35 lap tests and 10 new data tests. `host/replay` checks the timing error.

| Part | Where | Host tests |
|---|---|---|
| Line, crossings | `dash_lap/src/lap_timer` | 10 and 1 Hz, noise, lost fixes, wrong way, beside, slow, stop on the line, date line, GPS clock corrected |
| Reference lap, delta, splits | `src/course` | against the true delta, a track that crosses itself, off the track, a gap, learnt from a wrong lap |
| Track memory | `src/tracks`, glue in `src/lap` | power cut at every step, bad or newer files, no card, swapped card, 16 used, forget while writing |
| Rows and lap lines | `dash_data/src/lap_rows` | 1 Hz with a lost fix, GPS lost for good, 50 Hz for an hour, no memory, log off |
| Card files | `dash_data/src/card_file`, `hw/files` | `.new` rule, cut at every step. `hw/files` itself is not tested |
| Bench | console `ride`, `sim lap <mph>` | the oval never reaches the card |

**Measured on the host** (`host/replay`, no position noise, constant GPS delay taken out): worst lap error 0.5 ms at 10 Hz and at 1 Hz; 9.3 ms at 1 Hz with the line
in a bend of 40 m radius. With 3 ft of noise on each fix (one sigma): 74 ms at 22 m/s. So the receiver's noise decides, not the timer.

Choices that differ from `DESIGN2.md` or add to it:
- **Crossing**: the way is straight between two fixes, but the speed changes evenly. Without that, braking or accelerating at the line costs up to 20 ms at 1 Hz (*computed*).
- **Standing on the line** is one crossing: the bike must have been 100 ft away before the line counts again (guess).
- **A line set while riding** lies where the bike is at the press, not at the last fix. Lap 0 starts there at once.
- **Best and record.** A lap that misses a split has a time but is never the best. Only a lap without a GPS gap becomes the record and the reference.
- **Wrong first lap.** If two clean laps miss the splits of a track that no second lap has proven, the splits, the record and the best start over.
- **A new line, another track or "forget"** also drops the session's laps: they belong to another line. Lap numbers go on, so each appears once in a log file.
- **Map**: a new reference lap is copied in over up to 0.5 s (48 points per pass).
- **Core addition**: `g_lap_sim_mph` in `ride.h`, for the console only. From the first `sim lap` until restart no track is read or saved.
- An existing track file is written again once per session if another track was used after it, so that "not used for longest" is right.

**Measured on the board** (USB power, `sim lap 150`, `sim 9000 second 30 30`, 50 Hz log, 35 s; p50 / p99 / max in us):
`ride step` 27 / 95 / **519** (limit 5000, whole ride task), `tach edge>latch` 111 / 118 / 118, `imu sample>attitude` 25 / 191 / 382, `log row lateness` 239 / 383 / 493,
`sd holds spi` 255 / 287 / 602 (max over its target, as in phase 1). 1570 rows, 0 dropped, 0 card errors. The end of the CSV had `Lap` 1, a rising `LapTime` and flag bit 3.
At 150 mph one turn takes 9 s, less than the minimum lap, so each lap was two turns.

**Not run on the board**: writing, reading back, forgetting and replacing a track file (the bench cannot give a real fix that moves), a card pulled out in a write, a lap line in the CSV
(it lay between the two parts that `log` prints).

**Board run**
1. `sim lap 100`, `sim 9000 second 30 30`, `hist reset`, wait 60 s, `ride`, `hist`, `log`. Success: `timing`, 3 to 4 laps of 12 to 15 s, `sectors known`, a delta;
   `ride step` max < 5000 us; the last rows of `log` have a lap number and flag bit 3 (8, or 12 with a GPS fix).
2. `sim lap 0`, `ride`. Success: `no line`, `decided all`.
3. Outdoors, by bike or car, after a restart: ride above 10 mph, hold E on RACE, make two laps, stop. `ride` must show `track 0` or higher. Restart: "track found" within
   some seconds of the first fix, and `record` as before.

## F. Display
All nine steps are written, in `components/dash_ui/src`. 59 host tests pass. The screens are in `track_screens.cpp` and `ride_screens.cpp`.

| What | How it works, where the requirement left it open |
|---|---|
| Modes | RIDE, TRACK, SPORT, ENGINE, DIAG, CONFIG, in the order of button A |
| Maps | One view for both maps, two buffers of 8 kB in PSRAM. No antialiasing. The scale follows the trace, not the bike |
| Delta bar | Left and green = faster. The end is 2 s |
| Popups | One waits while an alert or a stunt has the strip. After 10 s of waiting it is dropped |
| Slip bar | Left half wheelspin, right half lock-up. Red = front wheel, orange = rear. The end is 50 % (guess). The small mark is the peak |
| Calibration | Any screen gives way to it. An alert still shows, and E answers the alert first |
| "Forget track", "Service done" | E twice. Any other button or a long E means no |
| Waypoint arrow | From the direction of travel above 3 mph, otherwise north is up |
| Splash, sweep | They start when the settings are loaded, so SPEED can show for a moment before. Any rpm, speed or button ends them |

**Counted in a host test, wire time computed at 80 ns per pixel** (the panel now runs at 13.33 MHz, 150 ns per pixel: about 1.9 times as long):

| Update | Pixels | Wire time |
|---|---|---|
| SPEED: one digit / rpm only / riding, same as phase 1 | 19,422 / 1,796 / 22,319 | 1.58 / 0.19 / 1.91 ms |
| RACE, rpm only | 264 | 0.05 ms |
| RACE, rpm and a new tenth and delta | 5,872 | 0.54 ms |
| Popup appears or goes | 20,160 | 1.64 ms |
| Slip bar appears or goes | 4,800 | 0.41 ms |

*Measured on the host, with sanitizers*: slowest strip 21 us on SPEED, about 160 us on a map with 2030 points.

*Measured on the board*, `sim sweep 5500 9500 second`, ~10 s each, us, p50 / p99 / max. Wheels at 30 mph for the first two columns:

| | SPEED | RACE | Lap map, `sim lap 60` |
|---|---|---|---|
| `rpm>pixel` | 223 / 4607 / **6461** (limit 5000) | 143 / 223 / 2744 | not on this screen |
| `tach edge>latch` | 111 / 111 / 113 | 111 / 119 / 121 | 111 / 111 / 197 |
| `imu sample>attitude` | 25 / 191 / 285 | 25 / 191 / 285 | 25 / 191 / 281 |

- SPEED's maximum over the limit is as in phase 1 (6436, `BOARD.md` section 8).
- `button>pixel` max 546, 6 presses. Full screen 23.4 ms, as before. The UI task has 10,456 bytes of stack free. No crash.
- **Not seen**: nobody looked at the panel. Popups, slip bar, calibration, splash and sweep were not measured on the board.

Pictures I looked at (`build-host-f/shots`): RACE, LAP, LAPS, MAP, SESSION, PERF, STUNT, TRIP, TRIP MAP, WAYPOINTS, FUEL, five CONFIG groups, jump list,
alert, popup, live and result strip of a stunt, calibration while measuring, after a gear and at the end, slip bar, splash, sweep.

**Board run**
1. `hist reset`, `sim sweep 5500 9500 second 30 30`, `btn A` (RACE), wait 10 s, `hist`: `rpm>pixel` max < 5000.
2. `sim lap 60`, `btn A 700`, `btn A`, `btn E 900`, then `btn B` three times: MAP draws an oval. A new best lap shows a popup.
3. `set splash 1`, `set start_sweep 1`, restart without `sim`: splash 1 s, then the bar and the lamps on the screen go up and down once.
4. A person must look at the text sizes on RACE while riding.
