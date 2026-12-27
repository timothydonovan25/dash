# Work packages, phase 2

Three agents, disjoint paths, at the same time. Read `CLAUDE.md`, `PHASE2.md`, `DESIGN2.md`, `components/dash_core/include/dash/ride.h`, then your
package. `PHASE2.md` is the requirement; this file only divides it. Work top to bottom: each step is a commit that builds, the most
valuable first. If your work is cut short, what exists must be useful.

## Who owns what

| Path | Owner |
|---|---|
| `components/dash_lap/**`, `components/dash_data/**`, `host/tests/lap/**`, `host/tests/data/**`, `host/replay.cpp`, `host/synth/**` | **D** |
| `components/dash_ride/**`, `host/tests/ride/**` | **E** |
| `components/dash_ui/**`, `host/tests/ui/**`, `host/shots.cpp`, `tools/fonts/**` | **F** |
| `components/dash_core/**`, `host/tests/core/**`, `main/**` (with the wiring `ride_task.cpp`), `host/CMakeLists.txt`, `host/host_time.cpp`, `host/test*`, `sdkconfig.defaults`, `partitions.csv` | frozen |
| `components/dash_rt/**` | frozen: phase 1's latency lives there |
| `DESIGN.md`, `DESIGN2.md`, `WORK*.md`, `PHASE2.md`, `BRIEF.md`, `CLAUDE.md`, `BOARD.md` | frozen, only the coordinator |
| `STATUS.md`, `OPEN.md` | your own section, `## D.`, `## E.` or `## F.` under a phase 2 heading |

- The wiring is done: the task runs, calls your `*_init` and `*_step`, and CMake finds new files by itself (board: run `idf.py reconfigure`).
- If a frozen header blocks you, add the smallest possible *addition*, never a rename or a changed meaning. Commit it alone with the prefix
  `core:` and note it in `STATUS.md`. New settings go at the end of the table and need an entry in one of the existing groups.
- Do not wait for another package. A topic that is not published yet reads as zeros. Tests publish or build the state they need.
- Your steps never wait, never allocate after init and never log. Budget for each of `lap_step` and `ride_step`: 1 ms on the board.
- Thresholds marked (guess) in `PHASE2.md` are named constants in one header of your package, each with its unit.
- Every feature gets host tests: normal, noise, lost data, wrap-around. Label numbers *computed*, *measured on the host* or *to be measured on the board*.
- Board: no run is needed for your commits. Put a "Board run" note in your `STATUS.md` section: exact commands and the output that means success.

Builds, with `<x>` = `d`, `e` or `f`. Use only your own directories, `build-host-<x>` and `build-<x>`:
```sh
cmake -S host -B build-host-<x> -G Ninja && cmake --build build-host-<x> --target test_<lap|ride|ui> && build-host-<x>/test_<lap|ride|ui>
export IDF_TOOLS_PATH=~/.local/share/espressif; . ~/.local/share/espressif/v6.0.2/esp-idf/export.sh
idf.py -B build-<x> -DSDKCONFIG=build-<x>/sdkconfig build
```
If another package breaks the board build, build only yours: `ninja -C build-<x> esp-idf/dash_lap/libdash_lap.a` (or `dash_ride`, `dash_ui`).
Before your last commit: all host tests, and the whole board build without warnings in our code.

---

## D. Laps and the ride log

**Publishes** `g_lap g_lap_table g_lap_trace g_lap_events g_lap_decided_us`; popups `BestLap LineSet LineRefused TrackFound TrackForgotten LapsCleared SaveFailed`.
**Takes** `SetLine ArmLap ClearLaps ForgetTrack`. **Provides** `card_job()`.

1. **Synthetic rides and line crossing.** `host/synth/`: a track shape with a speed profile, sampled as `GpsState` at 1 or 10 Hz with noise, output delay,
   jitter and lost fixes; the true crossing times come with it. `src/lap*`: finish line, interpolated crossing with `fix_us`, right direction only,
   arming speed, minimum lap, GPS gap, running lap, last, best, count. One lost fix at 1 Hz is not a gap. `fix_us == 0` times nothing.
   A line needs a good fix and a known heading: at standstill use the last course from riding, else `LineRefused`.
   Tests: both rates, delay, noise, one and many lost fixes, crossing the wrong way, stopping on the line, passing beside it, date line.
2. **`host/replay.cpp`**: `replay [--hz 1|10] [--noise ft] [--lost %] [--laps n] ...` prints each lap, its error against the truth and the delta. Exit code 1
   if the error passes the goal in `DESIGN2.md` section 6, so that it is a check as well.
3. **CSV** (`dash_data/src/csv.*`, `hw/log.cpp`, `hw/store.cpp`): Lap, LapTime, flag bit 3 and the line `# Lap 0: 00:02:43.08` between the right rows.
   Hold rows back as `DESIGN2.md` section 5 says; put the holding queue in `src/` with tests: 1 Hz, a lost fix, GPS lost for good, line set and cleared, 50 Hz
   for an hour without a dropped row. Sync interval 4 s. The formatted rows without laps stay byte for byte as they are.
4. **Reference lap, delta, sectors**: running lap recorded with times; delta by position along the best clean lap, searched forward from the last match so
   that a track that crosses itself works; splits at 1/3 and 2/3 of the first clean lap; best sectors, ideal lap. Peaks of each lap, `g_lap_table`.
   A lap longer than the buffer gets coarser, like `Trace`. `g_lap_trace` for the map.
5. **`card_job()`** in `hw/files.cpp`, run by the storage task between log writes, with the `.new` rule. No job starts while `g_supply_failing`.
6. **Track memory**: 16 files `dn/trackNN.bin` with version and checksum. After each mount read the headers, then match by position (1500 ft). A line set
   within 300 ft of a saved one moves it and starts its record over. All 16 used: replace the one not used for longest. Forget. A swapped card must
   not receive the old card's list. Tests with a card in memory: power cut in a write, bad checksum, no card, card swapped.
7. **Console** `ride`: prints every phase 2 topic, one line each, like `stat`. The coordinator needs it for E and F as well, so do it early if a step waits.
8. If time is left: console `sim lap`, a synthetic oval in place of GPS inside `lap_step`, to measure `ride step` on the board. It must never save a track.

## E. Riding features

**Publishes** `g_perf g_stunt g_slip g_gear_cal g_fuel g_service g_session g_guide g_trip_trace g_dim_pct`; popups `PerfBest Waypoint* GearsSaved TankFilled
ServiceDone SaveFailed`. **Takes** all commands from `ClearPerf` on. One small class per feature in `src/`, each with its own test file; `ride.cpp` only calls them.

1. **Performance timers.** Fused speed, thresholds interpolated between samples by `SpeedState.t_us`, distance from `distance_mm`. A run starts from a stop
   of at least 1 s; the start is the first movement, not the end of the stop. Trap speed at 1/8 mile. Braking counts as a run only if the speed
   passes 60 (or 30) on the way down and reaches 0. A dead sensor or `fused_valid == false` ends the run without a result.
2. **Session** (screen SESSION needs it) and the **trip map** trace (unit 4 m, first step 10 m; origin = first good fix; no points at standstill).
3. **Gear calibration**: guided first, then automatic. Keep the calibrated values in `ride_store()`; if a gear setting is neither the calibrated nor the
   last automatic value, the rider changed it: it becomes the new base. No automatic change once `rt_test_used()`. "One per cent per power cycle" is a
   total for each gear. `settings_set()` once per change, not per sample.
4. **Slip**: worst case of phase 1's `*_slip_pct`; zero when airborne, below a small speed, or with a dead wheel.
5. **Waypoints**: position in one `u64` (two `int32`, 1e-7 degrees), time of START in another. START rule of `PHASE2.md` with local date from `utc_offset_min`.
6. **Fuel and service**: burn from rpm and an estimated load; write the load model in `OPEN.md`. Service from `Totals.engine_s`. `Totals.valid == false` means
   unknown, never due. Tests: failed read is never overwritten, tank empty, refill, interval changed.
7. **Stunts**: slope of the road from slow pitch while both wheels are on the ground, frozen in the air and during a trick. Tests: wheelie, stoppie, long
   hill, jump, loop-out, chain, speed bump, hard braking without a stoppie.
8. **Sun**: `src/sun.*` from place and UTC, tested against published sunrise times. Slow fade over some minutes. Unknown place or time = 100 %.

## F. Display

**Reads** the topics above through `Model`; formats, never computes a feature. **Sends** `ride_command()`. Drives every picture from states
that `host/shots.cpp` publishes, so nothing here waits for D or E. The wire time of SPEED with slip bar and popups off must not change: the test that counts pixels proves it.

1. **Mode TRACK**: RACE, LAP, LAPS, MAP, SESSION. RACE and LAP: tap E = `ArmLap`, hold E = `SetLine`. The running lap is `now - start_us`, in tenths.
   RACE also needs `rpm>pixel` < 5 ms: its bar has the damage behaviour of SPEED's bar.
2. **Popups**: `src/popups.*`, a strip at the bottom below alerts, one after the other, words per kind, 3.5 s. Setting `popups` = 0 still empties the ring.
   Live strip during a stunt, result strip after it. Tests for order, time and alert priority.
3. **CONFIG additions**: TRACK (set line, clear laps, forget track), GEARS (calibrate), FUEL (filled up, service done), EXTRAS. A screen now needs several
   actions, so `cfg_row` returns a list. "Forget track" and "service done" ask twice.
4. **Guided calibration screen** from `g_gear_cal`: over any screen while phase is not Idle. E = start, next or accept, long E = skip, B = cancel. A keeps no meaning there.
5. **PERF** (E clears) and **STUNT**, in a new mode SPORT.
6. **Slip bar** over the top of any screen, only while a peak is shown; setting `slip_bar`.
7. **Trip map** and **WAYPOINTS** in mode RIDE. C and D select a waypoint, E drops, hold E clears. Needs a line item in `Scene` and `Canvas`: antialiasing only if a strip
   still renders faster than its wire time. North is up. A new scale redraws the map at most once per second. A trace copy that fails draws nothing that time.
   RACE's MAP uses the same code, so build it here or in step 1, whichever comes first.
8. **Fuel and service** as rows on TRIP or a screen FUEL; the service alert, lowest priority. Fuel never alerts.
9. **Splash** and **start sweep** (screen only, 1 s, after the settings are loaded): off by default. The first real value or button ends them. `BootFrame` with both off must not change.

Say in `STATUS.md` which pictures you looked at. Print the wire time per update for RACE and for a popup.
