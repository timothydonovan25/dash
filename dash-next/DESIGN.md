# dash-next: design for phase 1

Every latency here is **computed** unless marked otherwise. dash-next has not run on the board yet.
Sources: TRM = `hardware/ESP32-P4-TRM.pdf`; IDF = ESP-IDF v6.0.2 `components/`; other names are PDFs in `hardware/`.

## 1. The result

| Path | Choice | Typical | Worst | Target |
|---|---|---|---|---|
| Tach edge → lamps latched | Capture interrupt computes and starts I2C itself | 0.10 ms | 0.25 ms | p99 0.3, worst 1 ms |
| Button contact → accepted | 1 kHz poll, 3-byte read, one confirming read | 1.1 ms | 1.7 ms | 3 ms |
| Button contact → first pixel | Strip renderer, restartable between strips | 2.5 ms | 5 ms | 10 / 20 ms |
| New rpm or speed → pixels | Event-driven, only changed glyph cells | 0.5–1.5 ms | 3 ms | 5 ms |
| Full-screen change | 15 strips at 25 MHz, started at the panel's scan line | 12.4 ms | 12.5 ms + 1 strip | 1 frame (12.3 ms) |
| IMU sample → attitude | 2 kHz, data-ready interrupt, register read | 0.05 ms | 0.35 ms | 2 ms, now also during SD writes |
| GPS sentence end → used | Interrupt on each byte | 0.1 ms | 0.5 ms | 2 ms |
| Power → first useful frame | Panel first, no splash, no memory test | ~0.35 s | to be measured | 0.5 s |
| Key-off → odometer safe | Saved at every stop; one NVS entry at key-off | 4 ms | 6 ms | hold-up unknown |

The full-screen figure misses "≤ 1 wire time" by about 1 % of command overhead. At 30 MHz it is 10.3 ms.

## 2. The latency paths

### 2.1 Tach edge → lamp latch

| Step | Typical | Worst | What disturbs it |
|---|---|---|---|
| Edge → capture register (MCPWM, hardware timestamp) | < 0.1 µs | 0.1 µs | nothing; the time stays exact even if the interrupt is late |
| Edge → our callback, core 1, level 3 | 2 µs | 25 µs | a critical section on core 1 (LCD queue, FreeRTOS); another level 3 handler |
| Refractory test, rpm, smoothing, lamp state (integers) | 2 µs | 5 µs | L2 cache miss: none, code is in internal RAM |
| Wait for the lamp bus | 0 | 120 µs | our own tick writing 11 PWMs, or the 1 Hz fault read (~75 µs) |
| Fill 10 FIFO bytes, start | 1 µs | 3 µs | |
| I2C: address, control, 8 PWM = 90 bits + start/stop | 92 µs | 97 µs | slow SCL rise |
| Outputs change on STOP | 0 | 0 | PCA9955B MODE2 bit 3 = 0 (default) |
| **Total** | **~100 µs** | **~250 µs** | |

Alternatives:

| | Typical | Worst | Verdict |
|---|---|---|---|
| **A. All in the interrupt, own register-level I2C** | 100 µs | 250 µs | **chosen** |
| B. Interrupt → priority 24 task → IDF `i2c_master` | ~135 µs | ~400 µs, plus the task never runs during a non-XIP flash write | simpler driver, but has a scheduler and a driver lock in the path |
| C. ETM without CPU | – | – | impossible: the P4 ETM has no I2C task (IDF `soc_etm_source.h` has zero I2C entries), and the PWM values must be computed |
| D. Interrupt above level 3 | saves ≤ 20 µs worst | – | `esp_intr_alloc` refuses C handlers above level 3 (`intr_alloc.c`, "non-C-callable"); assembly is not worth 20 µs |

The I2C block runs a whole transaction from its command list and 32-byte FIFO after one start bit
(TRM ch. 47, p. 2990–2993; `I2C_LL_FIFO_LEN` 32, `I2C_LL_CMD_REG_NUM` 8). A test file with this
sequence compiled against IDF's `i2c_ll.h`. IDF functions used in the interrupt are `always_inline`.

**The estimator is slower than the transport.** At 9000 rpm an interval is 6.7 ms. It describes the
rpm half an interval ago (3.3 ms), and the 5 ms default smoothing adds up to 5 ms. During a
10,000 rpm/s rise the lamps lag 83 rpm at default and 33 rpm with smoothing 0. `lead_ms` cancels it.
Smoothing uses `alpha = dt / (tau + dt)`: integer, correct for uneven intervals.

- *Late spark*: the 1 kHz tick caps rpm at `60e6 / (now - last edge)` as soon as the interval is
  overdue. At 9000 rpm a lost spark shows within 1 ms of being late. Below 100 rpm reads 0.
- *Missed spark*: an interval within 12 % of twice the last one counts as two, so the next edge restores
  the reading. In between, the cap can dim lamps for up to one interval. That is the price of "lower at once".
- *Ringing*: the first edge counts; edges in the next 4 ms are ignored. The GPIO glitch filter
  (P4 has 8 flexible ones) removes pulses under ~0.5 µs. If edges storm, the callback disables the
  capture interrupt and the tick enables it again after the window.

### 2.2 Button → pixel

| Step | Typical | Worst |
|---|---|---|
| Contact → next sample (1 kHz poll) | 0.5 ms | 1.0 ms |
| Read: address, port A, port B = 29 bits at 100 kHz | 0.29 ms | 0.3 ms |
| Confirming read at once | 0.29 ms | 0.3 ms |
| **Accepted** | **1.1 ms** | **1.7 ms** |
| Wake UI (core 1), finish the strip being sent | 0.8 ms | 1.7 ms |
| Lay out, render first strip | 0.5 ms | 1.5 ms (RT tasks pre-empt) |
| **First changed pixel** | **2.4 ms** | **4.9 ms** |

Alternatives for the pod:

| | Bus time | Verdict |
|---|---|---|
| Register read each time (write pointer, restart, read) | 0.38–0.45 ms, 45 % of the bus at 1 kHz | works; no proof that the sample is sound |
| **Pointer parked, read A and B** | 0.29 ms, 29 % | **chosen** |
| Endless streaming read | 0.09 ms per sample | 11,000 interrupts/s, and one lost bit corrupts all that follows |

MCP23017 §3.2.1: with `BANK = 0` and `SEQOP = 1` the pointer toggles between GPIOA and GPIOB. So a
plain two-byte read returns A, B and parks the pointer on A again. Port B is unused: with pull-ups on
and `IPOLB = 0x5A` it reads a fixed signature. After a supply dip the pull-ups and IPOLB are gone, so the
signature is wrong: the sample is dropped and the chip is written again. "Every button pressed" is
therefore never believed. Release needs 8 ms of steady high.

### 2.3 Value → pixel, and full screens

The bus takes 2 bytes per pixel at 25 MB/s: 80 ns per pixel. The datasheet allows it: the 8080 write
cycle minimum is 40 ns (ILI9488 AC table, `twc`); the "15 MHz" (66 ns) is the *serial* clock.

| Redraw on SPEED | Pixels | Wire |
|---|---|---|
| One large speed digit, 110 × 170 | 18,700 | 1.50 ms |
| All three digits | 56,100 | 4.49 ms |
| Rpm digits (4 × 24 × 36) and 40 px of bar | 4,700 | 0.38 ms |
| Lean gauge | 7,200 | 0.58 ms |

Step by step for a new speed: wheel edge → RT tick ≤ 1 ms → publish → UI wake 0.02 ms → strip in flight
≤ 0.82 ms → render ≤ 0.4 ms → queued. Value → first pixels: ~0.5–1.5 ms, worst 3 ms.

Alternatives for memory:

| | Internal RAM | Added delay | Verdict |
|---|---|---|---|
| Full framebuffer in PSRAM, send dirty rows | ~0 | cache write-back; a partial-width area needs a copy; PSRAM shared with code | simple drawing, more bandwidth |
| Full framebuffer in internal RAM | 307 kB of 640 | none | leaves too little for the radio and maps |
| **Two strips of 320 × 32, drawn from state** | 41 kB | none | **chosen** |
| PPA for fills and blends | – | tens of µs per job, cache-line alignment | areas here are too small to gain |

**Strip renderer.** A screen is a function `draw(Canvas&)` that draws everything for its state, clipped to
the canvas. For each damaged rectangle the UI runs it per strip, one strip rendering while the other
is on the bus. Rendering must beat the wire: 0.82 ms for 10,240 pixels = 32 CPU cycles per pixel at
400 MHz, against ~2 for fills and ~10 for antialiased glyphs. The same code writes the PNGs on the host.

**Order of pixels.** The panel scans along the *long* side, which is horizontal for the rider. Landscape
order (`swap_xy`) writes across the scan, so every full redraw tears diagonally. We therefore leave
`swap_xy` off and store strips as columns: panel column = screen y, panel row = 479 − screen x. The renderer
hides this in one function. Glyphs are stored column by column as well.

**Tearing.** Refresh is ~60.8 Hz nominal (ILI9488 B1h, FRS = 1010), so the scan needs ~16 ms and the bus
12.3 ms. The bus is faster. A TE interrupt gives the scan phase. A full redraw starts at the line now
being scanned, runs to the end, then wraps to the start. The scan never crosses the writer, and each line
changes exactly once. So no wait for TE is needed: that saves 0–16 ms (mean 8). Small updates start at
once, except when the scan would cross that rectangle during its write: then wait ≤ 1.5 ms. Without TE,
start at line 0.

A full redraw checks for a newer screen after every strip. A button during a redraw restarts it, so it
never waits for 12 ms.

### 2.4 Shared SPI: IMU and SD

| | IMU blocked by SD | Verdict |
|---|---|---|
| IDF SDSPI host | a whole command including busy: up to 250 ms (`sdspi_host.c:500–539` acquires, polls busy, then releases) | needs the FIFO, reports stale attitude |
| IDF host in short writes | still the busy time | no |
| Second SPI controller | – | same copper: impossible |
| **Own SD protocol, bus released between blocks and during busy** | **one block: 516 bytes at 20 MHz = 206 µs + ~15 µs** | **chosen** |

The SD standard lets the host raise CS while the card programs; the card frees the data line after more
clocks and carries on. So the driver sends one block, reads the data response, raises CS, sends 8 clocks
and unlocks. It sleeps 1 ms between busy checks. Bus rules are in `parts.h`: one IDF device without
chip select, polled transfers only, one priority-inheriting mutex. There is no queue and no
arbitration between IDF devices, which is where the known deadlock was. While the RT task waits, the
SD task inherits priority 24, so the radio cannot stretch the hold.

If a card rejects CS changes inside a multi-block write, the driver falls back to single-block writes.

**IMU.** ODR 2 kHz (really ~1880 Hz, 532 µs; 1 kHz would give ~940 Hz and miss the target). One hold of
222 µs is shorter than one period, so no sample is lost and the FIFO is not needed. A lost sample is counted.

| Step | Typical | Worst |
|---|---|---|
| Data-ready → GPIO interrupt, P4 timestamp | 2 µs | 25 µs |
| Wake RT task | 5 µs | 20 µs |
| Wait for SPI | 0 | 230 µs |
| Read 15 bytes at 20 MHz, plus driver | 6 + 12 µs | 30 µs |
| Attitude and publish | 10 µs | 30 µs |
| **Output age** | **~35–50 µs** | **~335 µs** |

The chip's own filter adds 0.8 ms at 2 kHz (ICM-42688-P group-delay tables). It is physical delay, not
output age. With it, movement → attitude is ~0.85 ms. INT_ASYNC_RESET must be 0 (§12.6).

### 2.5 GPS

At 9600 baud one character lasts 1.04 ms. An idle timeout alone would cost ~2 ms. So the receive threshold is
one byte: 960 interrupts/s, core 0. At the running rate, 57600, use 8 bytes plus a 2-character timeout (0.35 ms).
The RT task looks at `g_gps` every 1 ms. The larger delay is inside the receiver; `fix_us` corrects for
it with the smallest arrival delay seen against UTC.

### 2.6 Key-off

The input filter is (100 k ∥ 22.1 k) × 100 nF = 1.8 ms. A step from 12.6 V to 0 crosses 9 V after 0.6 ms.

| Step | Time |
|---|---|
| Filter reaches 9 V | 0.6 ms |
| 2 consecutive 1 ms averages below | 2–3 ms |
| Lamps and backlight off (lamp tick) | ≤ 1 ms, in parallel |
| Save: one NVS `u64` (3 small flash writes) | 0.5–2 ms, assumed; to be measured |
| **Total** | **~4–6 ms** |

The real protection is elsewhere: **totals are saved at every stop** (wheels still for 2 s). A rider stops
before turning the key, so at key-off there is normally nothing to write. Odometer (0.1 m) and
engine seconds share one `u64`, so they are one atomic entry. Trips are stored as start values and written only on reset.
An NVS page erase (~40 ms) can hit any write; the save at the stop absorbs it.
If the supply returns, everything resumes. That is how a crank dip differs from key-off.

## 3. Cores, priorities, interrupts

| Core 1: only our code | Priority | Work | Load |
|---|---|---|---|
| Interrupts, level 3 | – | tach, wheels, 1 kHz lamp tick, lamp I2C, IMU data-ready | ~1.5 % |
| `rt` | 24 | IMU, wheels, speed, gear, attitude, airtime | ~7 % |
| `pod` | 22 | button poll | ~1 % |
| `ui` | 10 | drawing | ~5–15 % riding |

| Core 0: may block | Priority | Work |
|---|---|---|
| `power` | 24 | asleep until key-off; above the radio on purpose |
| *(ESP-Hosted 23, esp_timer 22, lwIP: later phases)* | | |
| `gps` 12, `log` 11 | | parse; take row snapshots into PSRAM |
| `store` 5 | | card, NVS, totals, retries, housekeeping: ~2.5 % at 45 kB/s |
| `console` 2 | | |

- The UI sits under the RT tasks on core 1. The radio lives on core 0 at priority 23 and would
  otherwise freeze the screen. Nothing from IDF is pinned to core 1.
- An IDF interrupt runs on the core that installs it. So the RT task installs its own interrupts, and
  the UI task installs the LCD's. That driver asks for level 1–3 and IDF gives the lowest, 1, below the tach.
- Critical sections mask levels up to 3 (`RVHAL_EXCM_LEVEL` 4). This is the main unknown in 2.1, and the `TachIsr` probe measures it.
- No floating point in interrupts. No allocation, logging or blocking in interrupts, `rt` or `pod`.

## 4. Data and memory

### 4.1 Moving data
- `Topic<T>`: latest value, one writer, four slots. Readers never block the writer. An interrupt may read
  what it pre-empted: it gets the previous complete value. An ordinary seqlock would hang there.
- `Ring<T,N>`: one producer, one consumer, for edges, tuning records and button events.
- Everything is timed with `now_us()`. Units are in the names. All shared types are in `types.h`.
- No message bus, no observer lists. The UI is woken with `ui_wake()` and reads topics.

### 4.2 Where memory goes
768 kB L2MEM, minus 128 kB of L2 cache, leaves 640 kB.

| Internal RAM | kB |
|---|---|
| IDF, FreeRTOS, drivers | ~100 |
| Stacks (tasks.h) | 46 |
| Two strips | 41 |
| Topics, rings, histograms | 25 |
| SD sector buffers, FatFs | 20 |
| **Free for the radio (87–125 kB, or PSRAM) and later phases** | **~400** |

PSRAM: the program itself (~1.5 MB), 1 MB log queue (> 20 s at 45 kB/s), later maps, album art and
layouts. Large buffers are allocated after the scheduler starts, never static.

### 4.3 Flash writes
`CONFIG_SPIRAM_XIP_FROM_PSRAM` copies code and constants to PSRAM at boot. IDF then guards a flash write
with a mutex and does **not** disable caches, interrupts or the other core (`spi_flash_os_func_app.c:32`,
`SPI_FLASH_CACHE_NO_DISABLE`). So the 20 ms stall disappears. The cost is ~1.5 MB of 32 and
~40–75 ms of boot. As a second layer, the tach-to-lamp path is in internal RAM, and flash is written only
when stationary, at key-off, or on the rider's request.

## 5. Boot

| Step | Computed end |
|---|---|
| ROM, old bootloader, image check (640 kB) | 138 ms (*measured*) |
| PSRAM start with 159 ms of timing tuning, copy program; no memory test | 346 ms (*measured*; the steps below start here, not at 200 ms) |
| `rt_start`: spi, tach, lamps on default settings | ~210 ms: **tach live** |
| `ui_start`: reset 10 µs, 5 ms, SLPOUT, 5 ms, init, first frame 12.4 ms, DISPON | ~240 ms |
| Backlight, when the panel's 120 ms wake-up is over | **~345 ms** |
| `data_start`: NVS, settings, totals, GPS, supply | in parallel, ~250 ms |
| Card mount | in the background |

After a power-on the panel is in sleep, so SLPOUT may follow 5 ms after reset. After a software restart it may be
awake and then needs 120 ms (ILI9488 table 39, notes 5–7). So an awake panel is found by its TE and not reset.
There is no splash and no sweep in phase 1.

## 6. Hardware blocks

| Block | Used? | Why |
|---|---|---|
| MCPWM capture | yes | exact edge times however late the interrupt is; 3 channels = tach, front, rear |
| GPIO glitch filter | yes | removes sub-µs spikes for free |
| GPTimer | yes | 1 kHz lamp tick at interrupt level |
| I2C FIFO and command list | yes | a full lamp write with one start and one interrupt |
| LCD i80 with DMA | yes | pixels without CPU |
| ADC continuous mode with DMA | yes | 20 kHz, averaged per 1 ms frame; no CPU wait |
| PSRAM execution | yes | removes the flash stall |
| PCA9955B | PWM only | group blink is one rate for all and cannot follow rpm; flashing costs the tick nothing |
| ADC monitor, comparators | no | the 1 ms average already reacts faster than the 1.8 ms input filter |
| ETM | no | no I2C task; nothing else is limited by the CPU |
| PCNT | no | counts, but gives no edge times |
| IMU FIFO | no | SD holds are now shorter than one sample |
| PPA, 2D-DMA | no | areas too small; phase 3 may use PPA for album art |
| JPEG codec | phase 3 | album cover |
| SIMD, BitScrambler, PARLIO | no | i80 already matches the panel; no hot loop needs SIMD |
| 8 kB scratchpad (SPM) | no | saves < 1 µs of 100; use it if the measured interrupt time disappoints |
| LP core | no | cannot react faster than an interrupt on core 1 |

## 7. Failure handling

- Each device has a `Health` word. The task that owns the device retries once per second.
- **Lamp driver**: a NACK or timeout resets the I2C state machine and clears the bus. After reconnect all registers
  are written. One frame lost is ≤ 1 ms of light. The bus wait has a 1 ms timeout in the tick.
- **IMU lost**: `rt` runs from the 1 kHz tick instead. Lean shows `--`; speed carries on without acceleration.
- **Dead wheel sensor**: it may never pull the fused speed to 0. A wheel that falls to 0 faster than 1.5 g
  while the other wheel or GPS says "moving" is marked dead and dropped from the fusion.
- **Card**: errors remount in the background; rows wait in PSRAM, then are counted as dropped.
- **Panel**: write only, so its loss cannot be detected. The SPI/I2C/UART timeouts are finite everywhere.
- **NVS**: an init error means default settings, `Totals.valid = false`, and no writes. Never an erase.
- **Stuck task**: task watchdog, 3 s, on `rt`, `pod`, `ui`, `gps`, `log`, `store`. `store` also checks that
  `rt_tick_count()` advances. A panic writes a core dump and restarts within 5 s.
  During the trial that restart lands in the old firmware, by the rollback rule.

## 8. Room for later phases

- Core 0 is ~95 % free and core 1 ~75 % free. ~400 kB internal and ~29 MB of PSRAM are free.
- Radio at priority 23 on core 0 can delay only `gps`, `log`, `store`: a row snapshot moves by its burst
  length, and its `Time` column stays exact.
- Lap timing and navigation read `g_gps` (`fix_us`) and `g_speed`: a new task on core 0, below `log`.
- Map reads go through the same SD driver. At ~230 µs per block with a 1 kHz IMU guest, reading reaches ~1.8 MB/s.
- Custom screens and Doom use the same strip canvas; Doom can fill strips from a PSRAM buffer.
- Engine data and phone values become new topics. CSV columns for them exist already and stay 0.

## 9. Language and build

C++20 without exceptions, RTTI or containers in the real-time path. Templates give `Topic` and `Ring`
without macros. `src/` in each package is plain C++ and builds on the laptop; `hw/` holds everything that needs IDF.

## 10. Bench plan

Every probe is a histogram (`latency.h`); the console command `hist` prints count, p50, p99, max and target.
Only the coordinator flashes the board (`ota_1` only) and runs these.

**On the connected board (USB, no pod, spark or wheels).** `sim` triggers the capture hardware by software, so the
path from capture register to I2C STOP is real. Only the pad and glitch filter (< 1 µs) are left out. The pins are never driven.

1. **Tach**: `set tune_log 1`, `set log_hz 50`, `sim 9000 second 30 30`, screens changing with `btn B`. After 60 s `hist`:
   `TachLatch` p99 < 300 µs, max < 1 ms, and the rpm on screen is 9000. Repeat with `set` once a second (flash writes).
2. **Bus hold**: same run. `SpiHold` max < 300 µs, `ImuAge` max < 2 ms, `imu_missed` 0, `dropped_rows` 0.
3. **Screen**: `ButtonPixel`, `RpmPixel`, `FullScreen`. 240 fps video of a screen change: no split lines. If the split runs
   the wrong way, flip the scan direction constant.
4. **Boot**: `BootFrame`, plus the bootloader's time from the serial log.
5. **GPS**: baud, sentences per second, bad checksums, `GpsUse`.

**Needs 12 V, a pod or a scope.**

6. **Pad to lamp**: scope from GPIO21 to the I2C STOP, with a generator. It must agree with `TachLatch`.
7. **Buttons**: scope from a button line to LCD WR, 50 presses. Dip the pod supply: no button event, `pod_resets` counts up.
8. **Key-off**: cut 12 V 20 times. Scope on 3.3 V for the hold-up; compare with `KeyOffSave`. The odometer never goes back.
9. **Log**: 1 hour at 50 Hz with the tuning log, then 10 power cuts: at most 7 s lost each. Three card brands.
