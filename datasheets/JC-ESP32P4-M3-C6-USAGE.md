# JC-ESP32P4-M3-C6 (U16) — usage

Guition module, 27 × 27 mm, 80 castellated pins, **hand-fitted** after JLC
assembly (not in the BOM). Inside: ESP32-P4NRW32 (32 MB PSRAM in package,
16 MB flash) and an ESP32-C6-MINI-1U-N4 joined by internal SDIO.

Datasheets: `ESP32-P4.pdf` (chip, the current v3.x edition),
`ESP32-P4-TRM.pdf` (registers), `ESP32-C6-MINI-1U.pdf` (the radio module). No
module datasheet exists; the pinout comes from Guition's dev-board schematic.

- **Silicon:** the bike board's P4 is **v3.2 (400 MHz)**, the demo board's
  v1.3. Images are not interchangeable.
- **Temperature:** rated to 70 °C ambient, the thermal limit of the whole
  board.
- **C6:** reset on GPIO54 (10 kΩ + 1 µF on the board). The first module's came
  with **blank flash**. It needs an external antenna on its IPEX.

| For | Read |
|---|---|
| Pin numbers | `components/bsp/include/bsp/pins.hpp` |
| The 80 pins, and the ones nothing may use | `docs/p4-board-pin-map.md` §1–§2 |
| Buses, their owners and the SPI2 rules | `docs/system-architecture.md` §5.1 |
| Internal RAM ceiling, flash writes freezing core 0 | `docs/features.md` §28 |
| Flashing a blank C6; what has run | `docs/bringup.md` §9.2; its status table |
| The ROM SHA boot loop | `components/p4_restart_fix` |
