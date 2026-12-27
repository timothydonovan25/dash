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

### 3. SD bus, late GPS and log rows
Same load before and after: `sim 9000 second 30 30`, 50 Hz log, tuning log, ~15 s. All in us.

| | Before p50 / p99 / max | After p50 / p99 / max |
|---|---|---|
| sd holds spi | 8 / 287 / 901 | 255 / 287 / 583 |
| gps end > published | 43 / 59 / 5807 | 39 / 47 / 49 |
| log row lateness | 191 / 7167 / 9553 | 255 / 447 / 494 |
| imu sample > attitude | 25 / 191 / 509 | 25 / 191 / 287 |
| IMU samples missed since the start | 11-17 | 1-2 |
| Dropped rows | 1-4 | 0 |

Causes, found by sampling core 0 every 50 us:
- **Late rows and GPS**: the storage task ran at the priority of the RT task for a whole 16 kB write. It had inherited it over the SPI mutex. FreeRTOS
  takes it back only when the task holds no mutex at all, and FatFs holds one. The bus lock is now a semaphore without inheritance.
- **Long holds**: card *reads*. This card damages a read when the bus is given away before the data (first byte 00 or C0), so
  the driver keeps the bus for the access time, 0.16-0.9 ms. FatFs read the same few sectors for every cluster and every sync. A 32 kB cache now answers those.
- A read of a sector that is not in the cache still holds the bus up to 0.9 ms: at the start, and computed once per 4 MB of log.
- `free 0 MB` was a bug in the display of a value, not of the card: the free space was first read 5 s after the mount. It is now read at the mount.

### 4. Start time after a warm restart
| Step | Time (measured with the start log) |
|---|---|
| Old bootloader until it starts the app | 138 ms, of which ~115 ms check the 640 kB image |
| PSRAM timing tuning in ESP-IDF | **159 ms** |
| Copy of code and constants to PSRAM | 33 ms |
| Rest until our first line | ~16 ms |
| Our first line > first frame | 64 ms (before: 426 ms) |
| **Restart > first frame** | **~410 ms** (before: ~770 ms) |

- The tuning is a fixed loop in ESP-IDF (31 delays x 100 reads). PSRAM at 80 MHz runs the same loop: 350 ms instead of 346, so nothing is gained.
- Only a patched ESP-IDF could shorten it. Not done: the program runs from this memory.
- The bootloader belongs to the present firmware and stays. A smaller image shortens its check.

### 5. Flash writes: code in PSRAM or in flash
`sim 9000 second`, tuning log, 50 Hz log, 6 changed settings and one `btn B` every 1.5 s, 38 s. All in us, p50 / p99 / max.

| | Code in PSRAM (now) | Code in flash (*) |
|---|---|---|
| tach edge > latch | 111 / 111 / 117 | 111 / 111 / 116 |
| imu sample > attitude | 25 / 191 / 286 | 25 / 191 / 296 |
| button > pixel | 351 / 1426 / 1426 | 639 / 768 / 768 |
| log row lateness | 255 / 447 / 498 | 7 / 175 / **15501** |
| sd holds spi, max | 267 | 595 |
| Restart > our first line | 346 ms | 308 ms |
| Free internal memory | 394 kB | 378 kB |

(*) **As committed, the code crashes at the first flash writes without `CONFIG_SPIRAM_XIP_FROM_PSRAM`**: the 1 kHz tick calls `health_set`, which is in flash.
The numbers come from a private build with all of `dash_rt` and `dash_core` in internal RAM.
**Code in PSRAM stays.** It costs 38 ms at the start and removes a whole class of crashes. Not known: whether the ~150 writes included a sector erase.

### 6. Sweeping rpm and a 5-minute soak
New: `sim sweep <rpm> <rpm> [second] [front mph] [rear mph]`, 4 s each way. All in us, p50 / p99 / max.

| `sim sweep 5500 9500 second 30 30` | Before | After |
|---|---|---|
| rpm > pixel, 1100 samples, with `btn B` | 223 / 8191 / 10097 | 191 / 1279 / 9579 |

Cause: the tach interrupt woke the display only for a change of 10 rpm. Smaller ones waited for its own look every 10 ms. Now every spark that changes rpm wakes it.

Soak, 273 s measured: the sweep, both wheels, tuning log, 50 Hz log, GPS with a fix, one `btn B` every 4.5 s, panel at 13.33 MHz (section 7).

| | Count | p50 / p99 / max | Target |
|---|---|---|---|
| tach edge > latch (lamps change all the time) | 34103 | 111 / 111 / 193 | max 1000, met |
| rpm > pixel | 6149 | 191 / 4607 / **11589** | max 5000, **over** during screen changes |
| speed > pixel | 556 | 479 / 3583 / 3650 | max 5000, met |
| button > pixel | 58 | 447 / 9421 / 9421 | max 20000, met |
| imu sample > attitude | 550914 | 25 / 191 / 489 | max 2000, met |
| sd holds spi | 47560 | 255 / 287 / **726** | 300, met by p99, **max over** |
| gps end > published | 2731 | 39 / 55 / 55 | max 2000, met |
| log row lateness | 13654 | 351 / 511 / 611 | |

- 0 dropped rows, 0 tuning drops, 0 card errors, 0 missed IMU samples, 0 bus errors. 14 MB written.
- Free memory was the same at 12 s and at 285 s: internal 394347, lowest 390131, PSRAM 31667476 bytes. Load 5 % and 10 %.
- `rpm > pixel` over 5 ms comes with a full redraw (23 ms). In a sweep, gears also change, which redraws the large gear digit.

### 7. Panel clock: 13.33 MHz (divider 6), was 10 MHz
The bus cannot be read back. What can be measured: command 44h moves the TE pulse to a given line, so its two data bytes can be checked by time.
Each check came right after 20 kB of random pixels.

| Clock | 10 | 13.33 | 16 | 20 | 26.67 | 40 MHz |
|---|---|---|---|---|---|---|
| Checks | 169 | 178 | 183 | 182 | 182 | 188 |
| Wrong bytes | 0 | 0 | 0 | 0 | 0 | 0 |

(All pulses were within 1.5 lines of the right place, at every clock. A wrong bit moves it by 2 lines or more, but a wrong lowest bit only by 1.)

- Full screen: 31.1 ms > **23.4 ms**.
- **This proves commands, not stored pixels.** So the step is small: 75 ns per byte, slower than the ~15 MHz limit in the brief. Three times that clock still
  decoded commands.
- A person must look, cold and warm: SPEED upright and not mirrored; red lamps red; no speckles or shifted rows on SPEED and DIAG; no diagonal split
  while `btn B` changes screens (film at 240 fps). If the picture is clean, try divider 5 and 4. If it speckles, go back to 8.

### 8. After the independent review (commit 46b8ffd), warm restart, USB power
`sim sweep 5500 9500 second 30 30`, 50 Hz log, tuning log, two `btn B`, ~14 s measured. All in us, p50 / p99 / max.

| tach edge > latch | rpm > pixel | speed > pixel | imu > attitude | sd holds spi | gps end > published | log row lateness |
|---|---|---|---|---|---|---|
| 111 / 111 / 148 | 223 / 6143 / **6436** | 511 / 3264 / 3264 | 25 / 191 / 278 | 255 / 265 / 265 | 39 / 55 / 59 | 255 / 479 / 492 |

- 0 dropped rows, 0 tuning drops, 0 card errors, 1 IMU sample missed since the start. The card's serial number register (CMD10) reads without an error.
- An earlier trial (steady 9000 rpm, commit 54f7de4) gave `sd holds spi` max 588. The CSV header and rows were read back from the card.
- Present firmware afterwards: record ok, running, no crash.

### 9. Soak with phase 2 running (about 5 minutes, ended before 08:17, USB power)
Written by the coordinator from the last agent's console output; the usage limit ended that agent before it wrote this section.

| In us | p50 / p99 / max | Target |
|---|---|---|
| tach edge > latch, 33794 samples | 111 / 111 / 199 | max 1000, met |
| rpm > pixel, 2543 samples | 175 / 4607 / **8250** | max 5000, **over** (phase 1 soak: 11589) |
| ride step, 26999 samples | 25 / 79 / 474 | max 5000, met |

- 13941 rows, 0 dropped, 0 tuning drops, 0 card errors, no crash. Present firmware afterwards: record ok, running, GPS ok.
- The integrator's review was cut off: there is no list of met, partly met and missing phase 2 requirements.

## To do
1. Panel UEED035HV: a person must look at picture, orientation, colours, speckles and tearing.
2. Key-off, crank dip, pod, real sensors and a card swap: see `REVIEW.md`, "Not checked".
