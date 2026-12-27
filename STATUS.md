# Status

dash-next has not run on the board yet. Update only your own section.

## Architect (done)
- `DESIGN.md`, `WORK.md`, `OPEN.md`; shared headers and core code; stubs for all three parts.
- Host: 4 test programs pass, with address and undefined-behaviour checks. The core has 6 tests.
- Board: builds with IDF v6.0.2 for silicon v3.x, 400 MHz, code in PSRAM. No warnings in our code.

## A. Real-time
- Stub: the 1 kHz tick runs, nothing else. `spi_init()` returns false.

## B. Display
- Stub.

## C. Data
- Stub.
