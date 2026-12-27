# Status

dash-next has not run on the board yet. Update only your own section.

## Architect (done)
- `DESIGN.md`, `WORK.md`, `OPEN.md`; shared headers and core code; stubs for all three parts.
- Host: 4 test programs pass, with address and undefined-behaviour checks. The core has 6 tests.
- Board: builds with IDF v6.0.2 for silicon v3.x, 400 MHz, code in PSRAM. No warnings in our code.

## A. Real-time
- Stub: the 1 kHz tick runs, nothing else. `spi_init()` returns false.

## B. Display
All eight steps of package B are written. The logic is tested on the host. The driver and the task only compile: they have not run on the board.

**Measured on the host** (laptop, -O2, no sanitizers): slowest SPEED strip 5 us to render, layout and compare 0.9 us. The P4 is slower; to be measured.
**Counted in a host test, wire time computed at 80 ns per pixel**: one digit 19,422 px = 1.58 ms; rpm only 1,796 px = 0.19 ms; riding update 22,319 px = 1.91 ms.

Choices that differ from `DESIGN.md`:
- **Scene list instead of widgets.** Screen code lists what it shows; comparing two lists gives the damage. No widget keeps state. ~20 kB of static internal RAM.
- **No wait for the scan on small updates.** Each rectangle starts 40 rows ahead of the scan and wraps, like a full redraw. A host test simulates reader and writer for every scan phase: no crossing. The 1.5 ms wait is gone.
- **TE without interrupt.** The ETM lets a GPTimer capture the TE edge. It costs no CPU, and the GPIO interrupt service stays free for the IMU.
- **Pixel clock is 26.67 MHz.** IDF divides 80 MHz by a whole number, so asking for 25 MHz gives 26.67. That is 37.5 ns per byte against 40 ns in the datasheet. Full frame: 11.5 ms (computed). Asking for 30 MHz would give 40 MHz.
- **TE period**: with TE on, the datasheet gives 58.35 Hz and 504 lines. The code learns the real period.
- Not made because nothing uses them: rounded bars, lines.
- Looks at values that do not wake it (lean, health) every 10 ms, not 50.

Fonts: Noto Sans, SIL Open Font License 1.1, 115 kB in total (`tools/fonts`).
See every screen: `cmake --build build-host --target shots && build-host/shots <folder>`.

**Board run** (needs parts A and C in the same image):
1. Look at the first picture. Success: SPEED upright, not mirrored, black background, green bar and lamps. Speckles: ask for 20 MHz in `panel.cpp`. Red and blue swapped: `0x36` value 0x08 -> 0x00.
2. `hist reset`, `sim 9000 second 30 30`, then `btn B` 20 times. `hist`: `button>pixel` p50 < 10 ms and max < 20 ms; `rpm>pixel` and `speed>pixel` max < 5 ms; `full screen` max < 12.5 ms.
3. `btn A 700` goes to SPEED. `btn B 700` opens the list.
4. Film `btn B` at 240 fps. Success: one clean change per refresh, no diagonal split. If a split moves, the scan runs the other way (OPEN B1).
5. After a power-on `boot>first frame` < 500 ms. After a restart it is ~115 ms longer, because the panel needs 120 ms before it wakes.

## C. Data
Steps 1-9 are written and build. The logic is tested on the host. Nothing has run on the board.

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
- SD bus hold: 223 us per block (*computed* by the simulated card: 20 MHz, 2 us per call).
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

Open: `SystemState.imu_c` is always 0, because no topic carries the IMU temperature. DIAG must not show it as a reading.

**Board run** (last `data:` commit). `set` writes flash only while the wheels stand still, so use `sim` without speeds for the flash test.
1. `health`, `stat`: SUPPLY ok, `kind 1` (USB), ~4-5 V. TOTALS ok. CARD ok and `mounted 1` within ~2 s. GPS ok, `baud 115200 rate 10 Hz`, `bad` no longer rising.
2. `hist reset`, `set tune_log 1`, `set log_hz 50`, `sim 9000 second 30 30`, wait 60 s, `hist`, `stat`: `sd holds spi` p99 < 300 us, `gps end>published` max < 2 ms,
   `dropped_rows 0`, `tune_dropped 0`, `card_errors 0`, `imu_missed 0`, rows +3000.
3. `log`: header lines 1 and 2, then rows 0.020 s apart, RPM near 9000.
4. `sim 9000 second`, then `set lead_ms 10` and `set lead_ms 0` once a second for 30 s, `hist`: `tach edge>latch` max unchanged.
5. `top`: cpu per task and free stack. Send `hist reset` after it, because `top` holds a kernel lock.
6. Last, `crash`: the old firmware must start (`INSTALL.md` step 6).
