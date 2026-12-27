# Work packages

Three agents, disjoint paths. Read `BRIEF.md`, `DESIGN.md`, then your package. Work top to bottom:
each numbered step is a commit that builds. If your work is cut short, what exists must be useful.

## Rules for all

- **You own only the paths listed.** `components/dash_core/`, `main/`, the CMake files, `sdkconfig.defaults` and
  `partitions.csv` are frozen. If a shared header blocks you, add the smallest possible *addition* (never a rename or a
  changed meaning), commit it alone with the prefix `core:`, and note it in `STATUS.md`.
- Two exceptions: package C may add `components/dash_data/idf_component.yml`; each owner may add `PRIV_REQUIRES` in the
  `CMakeLists.txt` of their own component.
- Units, ownership, threading and time base are in the comments of `dash_core/include/dash/*.h`. They are the contract.
- Logic goes in `src/` (plain C++, no IDF header), drivers and tasks in `hw/`. Tests go in `host/tests/<rt|ui|data>/`.
- Delete `placeholder.cpp` and `test_placeholder.cpp` with your first real file.
- Drive every probe you own (`latency.h`). Label numbers as computed, measured on the host, or to be measured on the board.
- Update your own section in `STATUS.md`, and add assumptions under your own heading in `OPEN.md`.
- **One board is on USB, and only the coordinator uses it.** Per step that needs it, put a "Board run" note in your `STATUS.md` section:
  the commit, the exact console commands, and the output that means success. Never flash or open the port yourself.
- Datasheet text: run `pdftotext -layout hardware/X.pdf ~/.cache/dash-next-txt/X.txt` if it is not there, then `grep -n`.

Host build and tests (a broken package does not stop the others):
```sh
cmake -S host -B build-host-<you> -G Ninja && cmake --build build-host-<you> --target test_rt && build-host-<you>/test_rt
```
Board build (no warnings in our code; run `reconfigure` after adding a file):
```sh
export IDF_TOOLS_PATH=~/.local/share/espressif; . ~/.local/share/espressif/v6.0.2/esp-idf/export.sh
idf.py -B build-<you> -DSDKCONFIG=build-<you>/sdkconfig build
```
If another package breaks the board build, build only yours: `ninja -C build-<you> esp-idf/dash_rt/libdash_rt.a`.

---

## A. Real-time

**Owns** `components/dash_rt/**`, `host/tests/rt/**`.
**Provides** `rt_*`, `spi_*`, `SpiGuard`; topics `g_tach g_lamps g_lamp_faults g_speed g_gear g_attitude g_bus_errors`;
rings `g_tune_isr g_tune_rt`; health `Lamps Imu WheelFront WheelRear Pod Tach`.
**Uses** `g_settings g_gps g_supply_failing g_usb_power g_tune_on`, `ui_button()`, `ui_wake()`, `ui_wake_from_isr()`.

1. **`hw/spi_bus.cpp`** (package C waits for it): SPI2, one device without CS, interrupt affinity core 0, polled transfers,
   FreeRTOS mutex. `override_freq_hz` for the card's 400 kHz start. Both CS pins high before anything else.
2. **Tach and lamps, logic**: `src/tach.*` (edge in, tick in → `TachState`) and `src/lamps.*` (rpm, settings, time → 8 PWM). Integers only.
   Tests: steady 1000–15,000 rpm at 1 and 2 turns per spark; second edge at 1.5 ms; ringing bursts; one missed spark: the reading
   sinks while the spark is late, never below half, and is right again at the next edge; extra spark; engine stop reaches 0 within 4 turns; counter wrap at 2^32; sequence, hysteresis, fade-in,
   flash, peak hold, lead time; USB cap 96 and brightness applied after `LampState`.
3. **Tach and lamps, hardware**: MCPWM capture (3 channels, one timer, priority 3), 1 kHz GPTimer, register-level I2C0
   as an interrupt-driven transaction with one pending slot (the newest lamp data wins). Write all PCA9955B registers at start:
   MODE1, MODE2, LEDOUT, IREF 255, PWM. Backlight on OUT8–10 only after `rt_backlight_on()`. Blank within one tick when
   `g_supply_failing`. Lamp test. Put the interrupt path in internal RAM with `linker.lf` for the plain sources. Fault read at 1 Hz.
   In the same step: `rt_test_signal()` (`mcpwm_capture_channel_trigger_soft_catch` from a GPTimer interrupt on core 0). It is how the
   board proves `TachLatch`, as there is no spark on the bench. This board once had SDA shorted to BOOT: a lamp bus error may be real,
   so count it, report it and keep retrying without blocking.
4. **Pod**: `src/buttons.*` (samples in → events) and `hw/pod.cpp` (IDF `i2c_master`, I2C1). DESIGN 2.2. `rt_test_button()` too: the bench has no pod, so its absence must cost nothing.
   Tests: bounce, 1-sample glitch, wrong signature, long press while held, repeat for C and D, two buttons, a stuck button.
5. **Wheels, speed, gear**: `src/speed.*`, `src/gear.*`. Edges from the interrupt through a `Ring`. The filter is yours: prefer one
   small estimator with a documented state to many rules. `distance_mm` must not grow at standstill.
   Tests: constant speed, braking to 0, wheelie (front slows), locked rear, wheelspin, **front dead at 0, rear dead at 0, both dead with GPS**,
   GPS lost, contact bounce, gear with clutch in, neutral.
6. **IMU, attitude, airtime**: `hw/imu.cpp` (INTF_CONFIG0 = 0x33 first, WHO_AM_I 0x47, 2 kHz, INT1 data-ready,
   INT_ASYNC_RESET = 0) and `src/attitude.*`. Chip axes: forward = +Z, left = +X, up = +Y.
   Tests: static, steady 40° corner with accelerometer near zero, long corner drift, engine vibration, bumps, a jump, sample gaps,
   handlebar turn at standstill, level calibration.
7. Tuning records, `g_bus_errors`, self-healing of every device, task watchdog.

**Defends** `TachIsr`, `TachLatch` (worst < 1 ms; computed 0.25), `LampBusWait`, `PodPeriod`, `ButtonAccept` (< 3 ms), `SpeedEdge`,
`ImuAge` (< 2 ms). Report the host-measured cost of each logic step in ns.

---

## B. Display

**Owns** `components/dash_ui/**`, `host/tests/ui/**`, `host/shots.cpp`, `tools/fonts/**`.
**Provides** `ui_*`. **Uses** all topics (read only), `settings_set`, `setting_step`, `rt_command`, `rt_backlight_on`, `data_command`, health, `g_latency`.

1. **Canvas and PNG**: `src/canvas.*`: a clipped view of one strip in panel order (DESIGN 2.3), fill, rounded bar, line, text. `host/shots.cpp` renders
   any screen strip by strip and writes PNG (stored deflate blocks need no library). Test: strip borders leave no seam; clipping.
2. **Fonts**: a Python script in `tools/fonts` turns an open-licence font into 4-bit coverage tables, stored by columns, committed as `.cpp`.
   Sizes: ~170 px digits, ~60, ~28, ~18. Name font and licence. Keep the total under 300 kB.
3. **SPEED** and the damage tracker: each widget keeps the value it last drew and damages its rectangle when that changes.
   Numbers get hysteresis against flicker (test it). Unknown values are `--`.
4. **Panel driver** `hw/panel.cpp`: `esp_lcd` i80, 8 bit, 25 MHz, `swap_color_bytes`, two internal strips, RAMWR then RAMWRC (3Ch).
   IPS initialisation values from `atanisoft/esp_lcd_ili9488` 1.1.1 (MIT; copy the table with its notice, do not add the dependency), but with
   `swap_xy` off. TE interrupt → scan phase; the scan maths in `src/` with tests. Reset waits: DESIGN 5.
   Install from the UI task so that the interrupt is on core 1, below level 3.
5. **UI task** `hw/ui_start.cpp`: wake on event, 50 ms timeout, button queue, restart a redraw when the screen changes. Backlight after the first frame.
   Watchdog.
6. **Navigation** `src/nav.*` (BRIEF 5.4) with tests: next mode, next screen, long A home, long B list, E on release, C/D fallback, repeat.
7. MINIMAL, TRIP, ENGINE, IMU, **DIAG with the histograms**, then **CONFIG** generated from `SETTING[]`, including calibrate level and lamp test.
8. **Alerts** `src/alerts.*`: priority, onset and clear delay, dismissal until the fault clears. Tests for each rule.

**Defends** `ButtonPixel` (< 10 ms typical, < 20 worst), `RpmPixel`, `SpeedPixel` (< 5 ms), `FullScreen` (≤ 12.5 ms), `BootFrame`.
Print pixels and wire time per update for SPEED in a host test: a one-digit change ≤ 1.6 ms, a normal riding update ≤ 3 ms of wire.
Measure render time per strip on the host and state it as such.

---

## C. Data

**Owns** `components/dash_data/**`, `host/tests/data/**`, `tools/tune2csv.py`, `INSTALL.md`.
**Provides** `data_*`; topics `g_gps g_clock g_power g_totals g_log g_system`; `g_supply_failing g_usb_power g_tune_on`; health `Gps Card Supply Totals`.
**Uses** `SpiGuard`, `spi_xfer`, `g_settings`, `settings_load`, `ui_wake`, `rt_tick_count`, the tuning rings, all topics.

1. **Totals and settings**: `src/totals.*`, `hw/nvs.cpp`. Namespaces `dn_tot` and `dn_cfg` only. An init error never erases. A failed read means
   `valid = false` and no write. DESIGN 2.6 for the packed `u64`, saves at stops, trips as start values. Hide NVS behind a few functions so tests can fail them.
   Tests: first start ever, read failure, reset of a trip, distance counter restart, settings out of range.
2. **Power and key-off**: `src/power.*` (1 ms millivolt averages in → state), `hw/power.cpp` (ADC continuous, 20 kHz, calibrated, frame callback).
   Tests: key-off, crank dip to 7 V and back, slow sag, USB start, noise around 9 V, rest voltage, charging, verdict.
3. **Console** `hw/console.cpp` on USB-Serial/JTAG: `hist`, `hist reset`, `health`, `top`, `set <key> <value>`, `crash`,
   `sim <rpm> [second] [front mph] [rear mph]`, `sim off`, `btn <A-E> [hold ms]`. Totals are not saved once `rt_test_used()`. It must not block when no PC reads.
4. **SD driver** `src/sd_proto.*` (card protocol over an abstract transfer, testable with a simulated card), `hw/sd.cpp` (FatFs disk functions).
   The bus rules in `parts.h` are absolute: one block per hold, never hold during busy. Until A delivers `spi_bus.cpp`, test on the host. The connected card mounts on USB power.
   Tests: SDHC and SDSC start, CRC error, card pulled mid-write, 250 ms busy, multi-block with CS toggles and its fallback.
5. **Ride log** `src/csv.*`, `hw/log.cpp`, `hw/store.cpp`: header lines byte for byte, rows evenly spaced from `now_us()`, snapshots into a PSRAM
   queue, 16 kB writes, `f_sync` every 5 s, rename when the date is known, session number in `dn_tot`. No card writes while `g_supply_failing`.
   Tests: exact header, exact row for a known state, missing values are 0, milliseconds, lap line, no lost row through a 10 s card stall.
6. **GPS** `src/nmea.*`, `hw/gps.cpp`: RMC, GGA, both talker IDs; checksum; epoch assembly; find the present baud and rate first (the connected board sends ~20 sentences/s, so probably 10 Hz); stay at 9600/1 Hz if the module does not answer, else 115200/10 Hz and
   prove it by listening. `fix_us` and `g_clock`. Tests: bad checksum, truncated line, midnight, no fix, one missed second, clock mapping with jitter.
7. **Tuning log** (file `logs/sNNN.tun`, records of 20 bytes after a versioned header) and `tools/tune2csv.py` with a test file.
8. **Health and restart**: `g_system`, watchdog on own tasks, `rt_tick_count()` check, reset reason in `dn_tot`.
9. **`INSTALL.md`**: write only `ota_1` at 0x640000, select it once as *pending verify*, prove that a restart returns to the old firmware, save a copy of
   NVS and `otadata` first. Do not run any of it.

**Defends** `SpiHold` (< 300 µs; computed 222), `SdBusy`, `GpsUse` (< 2 ms), `LogRow`, `KeyOffSave`; zero dropped rows at 50 Hz with the tuning log on (computed 45 kB/s).
