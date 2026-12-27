# Board results

Real runs on board C2:03, by the coordinator. USB power, no pod, no real spark or wheel signals.

## 2026-12-27, commit 46c743f, `sim 9000 second 30 30`, 50 Hz log + tuning log, 10 × `btn B`, ~21 s

`sim` triggers the capture hardware from software: pad, glitch filter and pickup are not included.

| Probe (us) | Count | p50 | p99 | Max | Target | |
|---|---|---|---|---|---|---|
| tach edge > lamp latch | 2481 | 111 | 111 | 112 | p99 300, max 1000 | met |
| tach edge > interrupt | 4962 | 3 | 5 | 17 | | |
| imu sample > attitude | 36404 | 25 | 191 | 428 | 2000 | met; 16 samples missed |
| boot > first frame | 1 | 251 ms | | | 500 ms | met; starts after the bootloader |
| button > pixel | 10 | 351 | 543 | 543 | 20000 | met; injected button, excludes the pod poll |
| speed > pixel | 4 | 479 | 500 | 500 | 5000 | too few samples |
| rpm > pixel | 2 | 1791 | 2668 | 2668 | 5000 | too few samples |
| full screen | 10 | 11896 | 11896 | 11896 | 12500 | met for the ILI9488 clock only |
| **sd holds spi** | 5352 | 8 | 255 | **912** | 300 | **over** |
| **gps end > published** | 180 | 23 | **3839** | **4594** | 2000 | **over** |
| log row lateness | 903 | 191 | 6143 | 9555 | | high; same cause as GPS? |

- 0 dropped rows, 0 tuning drops, 0 card errors, 0 lamp bus errors. CPU load: core 0 5 %, core 1 9 %.
- Rpm 8999, both wheels 30.0 mph, gear 2. GPS answers at 115200 baud and 10 Hz; no fix indoors.
- **The pixel numbers are times to the bus, not proof of a picture.** The board has the UEED035HV panel, and this
  commit drove the ILI9488 wiring. That panel's bus is slower, so expect larger numbers.
- Restart returned to the old firmware (rollback works).

## 2026-12-27, comparison with the present firmware (2.42.1), same board, one run of ~18 s each

Commit 44d0abc. USB power, 10 screen changes each. All in us.

| Path | Present p50 / p99 / max | dash-next p50 / p99 / max |
|---|---|---|
| Tach edge > lamp latch | 182 / 347 / 405 | 111 / 111 / 117 |
| IMU data ready > attitude | 85 / 210 / 1623 | 25 / 191 / 441 |
| IMU samples per second | ~200 | ~1900 |
| Button > first strip | 1691 / 2254 / 2254 | 383 / 504 / 504 |
| Screen change, first > last strip | 21130 / 32502 / 32502 | 31097 / 31097 / 31097 |
| CPU load, core 0 / core 1 | 4.9 % / 23.0 % | 3.7 % / 8.0 % |

Not equal: the present firmware had a real edge on GPIO21 (its own pull-up) and rpm sweeping 6000-8700, and writes lamps
only on a change (200 writes; 36 more came from its periodic pass, not included). dash-next had software capture at a steady
9000 rpm and wrote on every spark. The present firmware also ran BLE and drew at an unlimited frame rate. Buttons were
injected on both, so the pod is not in either number.

Found in dash-next:
- **`panel: ST7365 (guess, no TE)`**: detection got no TE pulse, while the present firmware does detect this panel. Nobody has
  confirmed a picture yet.
- **The GPS stays at 115200 baud after a trial**, and the present firmware then cannot hear it until power is removed.
  Leave the GPS at a rate the other firmware tries, or set it back.
- First frame 426 ms after a warm restart (target 500). A cold start is not measured.
- `sd holds spi` max 933 and `gps end>published` max 8374 are still over target.

Open: the present firmware printed one crash dump at the restart after this trial. Cause unknown, dump not saved. Later restarts were clean.

## 2026-12-27, bench session: fixes one by one, `tools/board.py`, warm restart, USB power

### 1. GPS speed (57600 baud)
| | Before (115200) | After (57600) |
|---|---|---|
| Present firmware after our trial | "GPS absent" until power is removed | "GPS ok, stuck at 1 Hz", in 5 of 5 trials |
| dash-next | 115200 baud, 10 Hz | 57600 baud, 10 Hz, found at the first or second rate |

- The answer is real: the present firmware now counts sentences from the module. "Stuck at 1 Hz" is its own reading and was not checked further.
- The first trial found the module at 115200 and moved it. Later trials found it at 57600 within 1.8 s of the start.
- The module had a fix during these trials, so GPS speed is a real source next to `sim`.

### 2. Panel detection
Cause: this panel sends its first TE pulse 94 ms after TEON (~100 ms after SLPOUT). The search stopped listening after 75 ms.

| | Before | After |
|---|---|---|
| Panel | "ST7365 (guess, no TE)" | "ST7365", found by its TE pulses |
| boot > first frame, warm restart | 426 ms | **64 ms** |
| The same, reset and wake-up forced | - | 250 ms, of which 120 ms is the wait that only a restart needs |
| The same, wrong panel guessed first | - | 526 ms (simulated: the ILI9488 wiring was tried first) |

Measured with probes on this panel:
- TE period **16.87-16.90 ms (59.2 Hz)**, pulse 104 us. In TEON mode 1 there are 479 line pulses of 34.95 us and one of 104 us per refresh.
  So the scan has **483 lines, 3 of them blank**. The code assumed 504 and 24, which put row 0 up to 0.7 ms too late.
- After a restart the panel is still awake: TEON alone starts TE within 17 ms. So the driver no longer resets it.
- Start-up values work 5 ms after SLPOUT: a frame rate written then (B1h) was kept.
- Only a restart can be tested through `tools/board.py`. A real power-on is not measured (computed: ~130 ms after app start).

## To do
1. SD hold up to 912 us and the 16 missed IMU samples (package C, with A).
2. GPS and log lateness of 4-10 ms on core 0: find what blocks it (package C).
3. Repeat with flash writes (`set` once a second), once with code in PSRAM and once without: is XIP worth it?
4. `sim` with changing rpm, for enough `rpm>pixel` samples.
5. Panel UEED035HV: a person must look at picture, orientation, colours, speckles and tearing.
6. An independent review of all three packages. None has been done.
