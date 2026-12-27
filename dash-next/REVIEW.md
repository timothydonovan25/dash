# Independent review, 2026-12-27

Read: all code in `components/`, `main/` and `tools/`, the host tests, and every screenshot. The CSV header, column order, flags and row
format match BRIEF 5.6. One full row and the header were also read back from the card on the board.

## Fixed

| # | Finding | Proof | Fix |
|---|---|---|---|
| 1 | **One false tach edge made the reading fall to 41-42 % of the truth.** The edge must come 3.9 ms or more after a spark and in the first 3/4 of the period. The real spark then came within the refractory time of the false one and was rejected. It affects high rpm, where the shift lamps matter: 7000 rpm read 2880, 9000 read 3814. | `tach_extra_spark_just_before_the_real_one` failed | A spark at its expected time counts, also right behind an early edge |
| 2 | **A swapped card could lose an old log.** The dash opened a file with the same name on the other card, cut it and wrote on. | Found by reading `store.cpp`. `sd_other_card_is_noticed` tests the detection only | The card's serial number is read at each mount. Another card gets a new session number and new files |
| 3 | **A wandering GPS fix at standstill** marked both good wheel sensors dead, showed a speed and added distance to the odometer. | `speed_wandering_fix_at_standstill` failed (5 mph drift) | GPS must show more than 3 m/s (6.7 mph), was 1.5 m/s |
| 4 | Rpm froze if the signal stopped right after "Turns per spark" was changed. | `tach_setting_changed_then_signal_lost` failed | The last spark time is kept, so the reading falls to 0 |
| 5 | Rpm showed 0, not `--`, when the capture hardware did not start. This start failure happened on the first board run. | `unknown_values_are_dashes` failed | `--` in that state |
| 6 | The screenshots showed lean, pitch and g as `--`, and once the speed. Nobody could judge them. | Seen in the pictures | `host/shots.cpp` publishes fresh values |

## Tests that passed with broken code
I broke the code in 444 small ways (sample, not every place). 129 were not noticed. Most of those change nothing or only a limit by one step.
These gaps were real and now have tests: trips after a restart, only a new top speed to save, first start on flash that refuses writes,
sag with the engine running, dates in March and January, the result of `Tach::edge`, a chattering neutral switch, one stray edge of a
dead wheel sensor, and the shown rpm.

Still without a test: the delay compensation of GPS speed (`past_v`), and all of `hw/`.

## Removed
`csv_lap` (nothing calls it; phase 2 needs it again), `rt_test_mark_used`, `GpsLink::baud`, and three unused build dependencies.
`espcoredump` looks unused but is needed: without it the image has no crash dump. A comment says so now.

## Board
Two trials with this code, results in `BOARD.md` section 8. No crash, no lost rows, no bus errors.

## Known and not changed
- **`rpm>pixel` is over its 5 ms limit** during a full redraw (6.4 ms here, 11.6 ms in the soak). A full redraw takes 23.6 ms on this panel.
  The `full screen` limit of 14 ms is for the ILI9488, so DIAG always shows it in red.
- **A card that stops answering can hold the SPI bus for 200 ms** if it is one that refuses pauses, like the bench card. Lean and speed
  then stand still for that time. The tach and the lamps go on.
- **Cranking below 9 V** blanks lamps and screen for up to 0.5 s. If the lamp chip loses its registers, it can take 1 s more.
- With both wheel sensors dead, the speed reads 0 until GPS shows more than 6.7 mph for 1 s.
- A false tach edge in the last quarter of a period still gives one wrong reading.
- A setting changed less than 2 s before key-off, or while riding without a later stop, is lost.
- "Calibrate level" gives no message when it fails because the bike moves or the engine shakes it.

## Not checked
- The picture itself: orientation, colours, speckles, tearing, sunlight.
- Key-off and hold-up time, a crank dip, a 12 V supply.
- A real spark, wheel signal, neutral switch or button pod. `sim` starts behind the pin and its filter.
- Pulling or swapping a real card, a full card, a card with exFAT.
- Lean, pitch and jumps on a ride.
- The `crash` command, because it overwrites the stored crash dump. So the time from a hang to the restart is not measured.
- The CSV in RaceRender, or beside a file of the present firmware.
