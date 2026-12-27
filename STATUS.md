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
- Stub.
