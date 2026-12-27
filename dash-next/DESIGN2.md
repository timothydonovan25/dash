# dash-next: design for phase 2, the riding features

An addition to `DESIGN.md`; nothing there changes. All numbers are **computed** unless marked otherwise. The contract is
`dash/ride.h` (types, topics, commands), `trace.h`, `geo.h`, `kv.h` and the end of the data part in `parts.h`.

## 1. The idea

One new task, `ride`, reads a snapshot of phase 1's topics 100 times per second and publishes phase 2's topics. The display and the log
read those. Nothing in the real-time path waits for it, calls it or knows it.

```
tach, speed, gear, attitude, gps, clock, totals, log, settings        commands (atomic bit mask)
        |  ride_input_read()                                                 ^ ride_command()
        v                                                                    |
  ride task: lap_step() -> g_lap, g_lap_table, g_lap_trace ------------->  UI (Model)
             ride_step() -> g_perf, g_stunt, g_slip, ... g_trip_trace -->  UI
             g_popups (ring) ------------------------------------------->  UI
             g_lap_events (ring), g_lap_decided_us -> log task -> CSV
             CardJob -> storage task -> dn/ on the card       ride_store() -> NVS dn_ride
             g_dim_pct -> lamp tick (one relaxed load)
```

| Alternative | Verdict |
|---|---|
| **One task, two calls** (`main/ride_task.cpp`) | chosen: one stack, one snapshot, one writer for popups |
| One task per feature | 8 kB of internal RAM each, and rings with several writers |
| Work inside `rt` (1 kHz, core 1) | puts float64 geometry and card logic next to the lamps. Nothing here needs 1 ms |
| Work inside the UI task | laps would depend on drawing |

## 2. Where each feature runs

| Feature | Where | Period | Input time base |
|---|---|---|---|
| Laps, sectors, delta | `lap_step`, core 0, prio 10 | each new fix | `fix_us`; crossings interpolated, so the period does not matter |
| Lap peaks (speed, rpm, lean) | `lap_step` | 100 Hz | now |
| Track memory | `lap_step` decides, storage task (prio 5) does the card work | at a fix, a line, a record | - |
| Lap columns and lap line in the CSV | log task (prio 11) | each row | row time against `LapEvent.t_us` |
| Performance timers | `ride_step` | 100 Hz, thresholds interpolated | `SpeedState.t_us`, `distance_mm` |
| Stunts, slip, session, gear calibration | `ride_step` | 100 Hz | `sample_us`, `t_us` |
| Fuel, service, sun, waypoints, trip map | `ride_step` | 1-2 Hz | now |
| Screens, popups, sweep, splash | UI task, core 1, prio 10 | as phase 1 | running lap = `now - start_us` |
| Night limit | lamp tick, core 1 | 1 kHz | - |

`ride` is below `log` (11) and `gps` (12) and above `store` (5). A late pass costs nothing: every sample carries its own time.
The display sees a new value at its next look, at most 10 ms later. So the ride task never calls `ui_wake()`.

## 3. Effect on the latency of phase 1

| Path | Change | Cost |
|---|---|---|
| Tach edge to lamp | one atomic load and two compares for the night limit, before the I2C start | < 0.1 us |
| Settings change | the tick copies 164 instead of 108 bytes, once per change | < 0.2 us |
| IMU, wheels, buttons | none. `ride` is on core 0 | 0 |
| SD bus | track files use the same driver: one block per hold | no longer hold, a few more holds |
| rpm to pixel, slip bar shown | at most 474 x 8 px at 13.33 MHz | +0.6 ms while it changes |
| rpm to pixel, popup appears or goes | 480 x 42 px | +3.0 ms, twice per popup |
| rpm to pixel, map | a new scale redraws the map: at most once per second, only on the map screens | up to one full redraw |
| Log rows | formatted later (section 5); their times are exact as before | `LogRow` is still taken at the snapshot |

If the slip bar and popups are off, SPEED draws exactly what phase 1 drew. The probe `ride step` (limit 5 ms) watches the new task.
**To be measured on the board:** `tach edge>latch`, `imu sample>attitude`, `rpm>pixel` before and after, with `sim sweep 5500 9500 second 30 30`.

## 4. Memory

| | Internal RAM | PSRAM |
|---|---|---|
| Topics and rings of phase 2, snapshot (*measured on the host*) | 5.2 kB | |
| Stack of `ride` | 8 kB | |
| Probe `ride step` | 0.6 kB | |
| Two traces of 2048 points, and the display's copies | | 32 kB |
| Reference lap, running lap, one track file buffer | | ~100 kB |
| 16 track headers | | ~4 kB |
| Log rows held back: 2.5 s at 50 Hz | | ~70 kB |

About 14 of ~380 kB free internal RAM. Large buffers come from `big_alloc()` (PSRAM, null is possible), never static. No allocation after `*_init()`.

## 5. Decisions

**Crossings and rows.** A crossing at time T is known only when the next fix arrives: 0.1 s later at 10 Hz, over 1 s at 1 Hz, 2 s with a lost
fix. Rows after T would then already be text with the old lap number. So while a line is set and GPS works, the log task keeps raw rows until
`g_lap_decided_us` reaches their time, at most 2.5 s. Then it applies the `LapEvent`s in order of time and formats. With no line, nothing is held.
"At most 7 s lost" still holds if the sync interval goes from 5 to 4 s: 4 + 2.5 = 6.5 s.

**Constant GPS delay.** `fix_us` is late by an unknown constant (OPEN C5). It cancels in lap times. It shifts the lap line in the CSV by that amount.

**Local plane.** `geo_local()` maps to metres around an origin with a cosine. Its error is under 0.6 % and is the same on every lap.
Work in float metres relative to the line; keep double only for latitude and longitude.

**Traces.** `Trace` has a fixed size. When it is full, every second point goes and the spacing doubles. The display copies only new points, and
notices a rebuild by `generation`. No lock, and the writer never waits.

**Commands** are bits, as for the trips in phase 1: any task may set one, none is lost, pressing twice before the next pass counts once.

**Popups** carry a kind and a number, not words. The display owns the words and the time on screen.

**Storage.** Two places, each with one rule:
- `ride_store()`, NVS `dn_ride`, `u64` values: fuel, service, gear calibration, waypoints. Its `set()` refuses by itself when the supply is failing
  or test signals were used. Write at a stop or on a request of the rider, so key-off has nothing new to save. What is lost at key-off
  is the change since the last stop. `Error` from `get()` means: show unknown and never write that key.
- `CardJob`, whole files below `dn/`: tracks. Only the storage task touches the card. A write goes to `<name>.new`, is synced, then replaces the old
  file. A read that finds only `.new` returns that. A checksum in the file rejects a torn one.

**Settings** are 14 new rows in the one table, in the new groups Track, Fuel and Extras and one in Gears. CONFIG shows them already.
Guided and automatic calibration change `gear1`-`gear5` through `settings_set()`, the same path as CONFIG.

**Night** is a limit, not a factor: the interrupt uses the lower of the setting and `g_dim_pct`. The result is never below 5 %, and never
brighter than the rider's day setting. It applies to lamps and screen.

**Failure.** No GPS: laps say so and time nothing. No card: laps work, tracks are not kept. No PSRAM: the feature stays off. A hang of the
ride task ends in the watchdog, like any other task, because at priority 10 it would also block the card.

**Phone GPS** (phase 3) must stay out of `g_gps`, or it would time laps.

## 6. Proof

Every feature is plain C++ in `src/`, driven by a `RideInput`, so the host replays rides without a task.
`host/replay` makes synthetic rides: shape, speed, GPS rate, noise, delay and jitter, lost fixes, wrong turns. The true crossing times are known, so it
prints the timing error. Goal on the host, without position noise: error below 5 ms at 10 Hz and below 20 ms at 1 Hz.
The line is straight between two fixes: on a bend at 1 Hz the error is larger, and replay must show by how much.

Not provable on the bench: stunts, slip, fuel and gear calibration need a ride. Their thresholds are guesses, kept as named constants in one place.
