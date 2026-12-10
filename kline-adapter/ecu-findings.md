# K-line adapter: first contact with the ECU (2026-12-06)

The adapter talks to the CRF250F's ECU. The ECU answers the Honda init and
serves live data in **table 0x15**, not table 0x11. The test firmware is in
`test_fw/` (ESP-IDF v6.0.2, target `esp32c6`).

## 1. Hazard: USB and bike 12 V together

The USB 5 V pin (`USB1-1`) and the bike's 12 V (through D2) share the `VIN`
net. With both connected, bike 12 V reaches the laptop's USB port.

- On the bench, connect only the K-line and ground pins. USB powers the board.
- The K-line works with `VSUP` at USB 5 V. Every test below ran this way.

## 2. The diagnostic connector

Measured against bike ground, with the adapter connected:

| Pin | Key off | Key on | What it is |
|---|---|---|---|
| K-line | about 3 V (the adapter's own pull-up) | about 10 V, then 9 V | K-line. The ECU pulls it up when powered. |
| Second signal | about 0 V | 4.6 V | Most likely Honda's service check (SCS) line. Leave it unconnected. |
| 12 V | — | 11.25 V | Battery |
| Ground | — | 0 V | Ground. Must join the adapter's ground. |

## 3. The board as built

- **RX is GPIO21, not GPIO3.** The board follows the rev (1) schematic, not
  `gen_sch.py`'s final one (`KL_RX` on `U1-6`).
- TX is GPIO20. TLIN1029 EN is GPIO1. Wake transistor Q1's gate is GPIO22.
- With EN high, TX echoes cleanly on RX. Q1 pulls the K-line low.
- No external K-line pull-up is fitted (R9, D3 not fitted). None is needed:
  the ECU provides one.

## 4. Wake and init

The ECU replies `02 04 00 FA` to `72 05 00 F0 99`, checksum correct.

| Wake sequence | Result |
|---|---|
| K low 70 ms, high 120–130 ms, `FE 04 72 8C`, init within 20 ms | **Works** |
| Same, but init 250 ms after the wake message | No reply |
| K low 100 ms or 200 ms | No reply |
| No low pulse, on a sleeping ECU | No reply |

- The ECU stays awake for more than 2.5 s without traffic. A shorter pulse
  or none works only on an ECU that is already awake.
- The ECU only answers with the key on and the engine stop switch on run.

## 5. Tables

Scanned with `72 05 71 TT cs` for every TT from 0x00 to 0xFF. Every request
got a reply. Seven tables had data:

| Table | Data bytes | Content |
|---|---|---|
| 0x00 | 10 | Fixed: `01 03 0C 05 51 FF 00 00 00 00`. Probably the ECU's ID. |
| 0x11 | 0 | **Empty** (`02 05 71 11 77`). The dash's `core/ecu` reads this table today. |
| **0x15** | 21 | **Live engine data** (§6) |
| 0x20 | 3 | Fixed: `FA 80 00` |
| 0x65 | 21 | Fixed, mostly zeros |
| 0x70 | 3 | All zeros |
| 0xD0 | 21 | Bytes 12 and 15–16 change. Bytes 15–16 track table 0x15's bytes 18–19. |
| 0xD1 | 6 | Fixed: `01 00 00 00 01 10` |

## 6. Table 0x15

Byte numbers count from the first data byte, after `02 1A 71 15`.

| Bytes | Meaning | Status | Evidence |
|---|---|---|---|
| 0–1 | Engine rpm, big-endian | **Confirmed** | 1792–1931 cold idle, 1395–1406 warm idle, 5309 peak on a blip |
| 2 | Throttle sensor, raw | **Confirmed** | `1A` closed, up to `23` open |
| 3 | Throttle opening, % | **Confirmed** | 0 closed, up to 7 on short blips |
| 4 | Engine temperature sensor, raw | Likely | Falls as the engine warms: A3 cold, 2D warm |
| 5 | Engine temperature, value − 40 = °C | Likely | 20 °C cold, 80 °C warm idle, 87 °C after blips |
| 6 | Intake air temperature sensor, raw | Likely | `BB` cold, `AF`–`B2` warm |
| 7 | Intake air temperature, value − 40 = °C | Likely | 10–15 °C |
| 8 | Intake pressure sensor, raw | Likely | Moves with byte 9 |
| 9 | Intake pressure (MAP), kPa | **Confirmed** | 91 with the throttle open at low rpm, 16 closed at high rpm |
| 10–11 | — | Unknown | Always `FF FF` |
| 12 | Battery voltage, × 0.1 V | Likely | 127–136 = 12.7–13.6 V, engine running |
| 13 | — | Unknown | Always `FF` |
| 14–15 | Injector pulse, big-endian, scale unknown | **Confirmed** | `00 00` with the throttle closed above about 3600 rpm (fuel cut) |
| 16 | Ignition timing? | Guess | 92–CD, changes with load |
| 17 | — | Unknown | Fell as the engine warmed (96 → 55), then steady |
| 18–19 | — | Unknown | Fell 40% during warm-up, then steady. Not the injector pulse. |
| 20 | — | Unknown | Always `01` |

## 7. Read rate

Table 0x15 alone, 5 s per step, engine idling warm:

| Target | Achieved | Failed | Round trip avg | Round trip max |
|---|---|---|---|---|
| 5–20 Hz | as targeted | 0 | 46.8–47.2 ms | 49.4 ms |
| 25 Hz and up | 22.2 Hz | 0 | 45.0 ms | 46.7 ms |

- The ceiling is 22.2 Hz, set by the 45 ms round trip.
- 31 bytes at 10400 baud take about 30 ms. The ECU adds about 15 ms before it replies.
- 20 Hz works with no failures, but uses 94% of the bus time.
- Not tested: a partial-table request, which could raise the rate.

## 8. Open items

1. Change `core/ecu` to decode table 0x15 with the byte positions in §6. Today it expects table 0x11.
2. Confirm bytes 4–8, 12 and 16–19 against a reference: a Honda scan tool, or the sensors' own voltages.
3. Write the adapter's real firmware: wake, read table 0x15, broadcast to the dash over ESP-NOW (`review.md` §16).
4. Choose the read rate: 20 Hz, or test a partial-table request first.
5. Fix the USB/12 V shared net on the next board revision (§1).
6. Update `gen_sch.py` and `review.md` with RX on GPIO21, or confirm which revision was ordered.
7. Add the adapter's results to `docs/bringup.md`'s status table.
