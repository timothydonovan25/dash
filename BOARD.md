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

## To do
1. SD hold up to 912 us and the 16 missed IMU samples (package C, with A).
2. GPS and log lateness of 4-10 ms on core 0: find what blocks it (package C).
3. Repeat with flash writes (`set` once a second), once with code in PSRAM and once without: is XIP worth it?
4. `sim` with changing rpm, for enough `rpm>pixel` samples.
5. Panel UEED035HV: picture, orientation, clock steps, tearing.
6. An independent review of all three packages. None has been done.
