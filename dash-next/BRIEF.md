# Dash: project brief for a from-scratch firmware

This brief describes the machine, the hardware and the goals. It does not
describe how the existing firmware is built. That firmware works, and you are
here to find out whether a fresh design can beat it. Design freely.

**Clean room.** Do not open the existing Dash source, its design documents or
its git history. This brief, `hardware/`, ESP-IDF and public documentation are
your sources.

## 1. What Dash is

Dash is a motorcycle dashboard for a 2023 Honda CRF250F, a 250 cc trail bike.
A custom circuit board and a 3.5" screen sit on the handlebars. It shows speed,
rpm, gear, lean and time. It drives eight shift lamps, logs every ride, times
laps, navigates offline and talks to a phone.

The rider wears gloves, sits in sunlight, shakes a lot and glances for under
half a second. The bike is ridden on roads, trails and tracks. The battery is
small, and the supply sags while cranking and vanishes at key-off.

## 2. The goal

**Do everything in this brief, with extremely low latency and high general
performance.** In order:

1. **Latency from the physical world to the rider's eye.** Tach edge to lamp
   first, then button to screen, then sensor to screen.
2. **Determinism.** The worst case matters more than the average. SD writes,
   radio traffic, flash writes and screen changes must not disturb item 1.
3. **Throughput and headroom.** Smooth screens, high sample rates and low CPU
   load, with room left for the later phases.
4. **Correct and robust.** A failed sensor, card, radio or panel never takes
   down the rest. No hang, no boot loop, no lost odometer.
5. **Small, readable code.** Speed comes from design, not from cleverness
   nobody can maintain. The present firmware is about 65,000 lines without its
   tests. Smaller at equal function is a win.

**Use the hardware.** The ESP32-P4 has a lot of silicon that is easy to leave
idle (section 4). For each block, decide whether it lowers latency or load, and
write down why it is used or not. Using a block for its own sake is not a goal.

### Targets

The first column is what the present firmware is known to do or was designed
for. **Most of it was never measured on the bike.** The second column is the
target. Beat it if physics allows. If a target is impossible, show the
arithmetic.

| Path | Present firmware | Target |
|---|---|---|
| Tach edge → lamp data latched in the LED driver | Budget < 3 ms | p99 < 300 µs, worst < 1 ms, with SD, radio and screen all busy |
| Button contact → press accepted | 5–10 ms (200 Hz poll, 4 ms debounce) | < 3 ms typical; act on the first sound edge, debounce the release |
| Button contact → first changed pixel on the bus | Not measured | < 10 ms typical, < 20 ms worst |
| New rpm or speed value → pixels on the bus | 120 Hz render loop | < 5 ms for a normal riding update |
| Full-screen change | 6–26 ms at a 10 MHz bus clock; ~12 ms wire time per full frame at 25 MHz | ≤ 1 full-frame wire time, no visible tearing |
| IMU sample → attitude output | 200 Hz sampling; report age p99 8 ms | ≥ 1 kHz sampling; output age < 2 ms outside SD holds |
| GPS sentence end → position used | Event driven | < 2 ms |
| Power applied → live gauges | 1 s splash plus 1 s gauge sweep, on by default | First useful frame < 500 ms, tach live before it; sweep must never delay live data |
| Ride log | 10 Hz default, 50 Hz maximum; ~32 kB/s of all logs sustained | Same rates or better, zero dropped rows, no effect on row 1 |
| Key-off → odometer safe | Designed, never tested | Inside the hold-up time (a few ms) |

A useful bound: writing eight PWM registers over I2C at 1 MHz takes about
90–100 µs. At 9,000 rpm with one spark per turn, sparks are 6.7 ms apart, so
the estimator's delay matters as much as the transport's.

**Label every latency number** as *computed*, *measured on the host* or *to be
measured on the board*. Never present one as another. Build the probes that
will measure them on the real board from the start: cheap timestamps,
histograms with p50, p99 and max, and a console command to print them.

## 3. The board

One custom board around a Guition **JC-ESP32P4-M3-C6** module. The hardware is
fixed. All pins below follow the copper and are correct.

| Function | Part | Connection |
|---|---|---|
| CPU | ESP32-P4NRW32, silicon **v3.2**, 400 MHz | 32 MB in-package PSRAM (hex, 200 MHz), 16 MB quad flash (Boya) |
| Radio | ESP32-C6-MINI-1U on the module | 4-bit SDIO at 40 MHz: CLK 18, CMD 19, D0–D3 on 14–17; reset GPIO54, active high |
| Screen | 3.5" ILI9488 IPS, 320×480, used landscape 480×320 | 8-bit 8080 bus, RGB565: D0..D7 = GPIO 33,32,31,30,29,28,27,26; RST 53, WR 52, DC 51, CS 50, TE 49 |
| Lamps and backlight | PCA9955B at 0x15 | I2C at 1 MHz (Fm+): SDA 34, SCL 0. OUT0–7 lamps 1–8, OUT8–10 backlight |
| IMU | ICM-42688-P | SPI: MOSI 8, SCLK 9, MISO 10, CS 7, up to 24 MHz; INT1 on GPIO13 |
| microSD | SPI mode only | The **same SPI pins** as the IMU, CS 11, 20 MHz; card detect GPIO1, low = card in |
| GPS | PA1616D (MT3333) | UART: P4 RX GPIO2, P4 TX GPIO3. Starts at 9600 baud, 1 Hz. PPS is not wired |
| Button pod | MCP23017 at 0x20, on ~0.5 m of cable | I2C at **100 kHz**: SDA 4, SCL 5. **No interrupt line** |
| Tach | Inductive wrap on the plug lead, 5–10 V, clamped | GPIO21, rising edge |
| Wheel speed | Hall sensors | Front GPIO22, rear GPIO23 |
| Neutral | Opto-isolated switch | GPIO12, **low in neutral** |
| Supply sense | 100 kΩ over 22.1 kΩ, 100 nF | GPIO20, ADC1 channel 4 |
| USB-C | The P4's USB-Serial/JTAG, GPIO24/25 | Flashing, console, debug. High-speed USB is not connected |

**Do not use** GPIO6 (may be wired to the C6), 14–19 and 54 (C6 link),
35/36 (boot straps), 37/38 (UART0 test pads) or 39–48 (a rail that firmware
must set). There are no spare pins. TE and card detect are the only inputs you
could repurpose, and neither is routed anywhere else.

### Facts learned on the bench

These cost real time to find. They are facts, not design advice.

- **Panel.** The IPS initialisation is required
  (`atanisoft/esp_lcd_ili9488` 1.1.1 has an `_ips` variant); the default one
  gives a crawling negative image. It needs `swap_xy` and a mirror on both
  axes. The datasheet's write clock is ~15 MHz. This panel ran clean at 25 and
  30 MHz; 25 MHz has been used since, and it is the first thing to lower if
  the picture speckles. A full RGB565 frame is 307,200 bytes, 12.3 ms at
  25 MHz. TE pulses once per panel refresh.
- **A second panel** may be fitted one day: VIEWE UEED035HV (ST7365), with WR
  and DC swapped on the connector. Support is optional.
- **PCA9955B.** Its reset is on the P4's EN line, so a software restart does
  not reset it. Write every register at start. Address bit 7 is
  auto-increment. External resistor 1.91 kΩ makes IREF 255 = 30 mA, which is
  the rated maximum for lamps and backlight alike. Open/short detection
  only works on an output lit at PWM 8–254, so use 254 as full. If this chip
  dies, the lamps and the backlight both go dark.
- **USB power is weak.** Cap lamp PWM at 96 of 255 when the supply is USB. The
  sense pin reads ~0.8 V on USB, ~2.3 V at 12.6 V and ~2.6 V when running. The
  SD card did not mount on USB power alone; it did on 12 V.
- **SPI bus.** Queued or interrupt-driven IMU transfers beside ESP-IDF's SD
  SPI host deadlocked the bus. IDF's SD host holds the bus for a whole command,
  including the card's busy time, which can be many milliseconds.
  The IMU's 2 kB FIFO is what survives those holds. A better scheme for this
  shared bus is a prize.
- **IMU.** WHO_AM_I is 0x47. Turn off its I2C side first (INTF_CONFIG0 = 0x33),
  or SD traffic on the shared lines can confuse it until power is removed. Its
  clock runs ~6 % slow against the P4's, so timestamp from the P4. The
  board stands upright facing the rider: bike forward = chip +Z, bike left =
  chip +X, bike up = chip +Y. This was checked on the bench, not on a ride.
  The IMU is on the **handlebars**, so it turns with the steering.
- **Tach.** Each spark gave a second edge ~1.5 ms after the first (the end of
  the spark's burn), read as 79,000 rpm. A 4 ms refractory window fixed it and
  still allows 15,000 rpm at one pulse per turn. The pickup has never been
  seen on an oscilloscope. Expect ringing, missed sparks and extra ones.
- **Wheels.** Six magnets front, four rear; circumference 2130 and 2050 mm.
  Contact debounce of 200 µs is unconfirmed.
- **Pod.** 100 kHz is a limit of the cable, not a choice. The buttons are on
  port A: A = bit 3, B = 5, C = 7, D = 4, E = 6, to ground, needing the chip's
  pull-ups. A one-register read costs ~0.45 ms. A supply dip can
  reset the chip to defaults, which reads as every button pressed.
- **GPS.** In November the receiver never heard the P4 and was stuck at 1 Hz and
  9600 baud. The connected board now seems to run at 10 Hz. Support 10 Hz (PMTK251, PMTK314, PMTK220) and prove
  the baud change by listening. Work well at 1 Hz too. Every start is cold.
- **P4 flash writes** stall code that runs from flash, up to ~20 ms. Do not
  write flash while the bike moves unless the rider asked for it, or prove that
  the real-time path survives it.
- **Internal RAM before the scheduler starts** is small. Large static buffers
  there caused a boot loop. ESP-Hosted takes ~87–125 kB unless its pool is
  put in PSRAM (`CONFIG_ESP_HOSTED_MEMPOOL_PREFER_SPIRAM`).
- **Task priorities in IDF.** `esp_timer` runs at 22 on core 0; ESP-Hosted's
  tasks start at 23; lwIP and `sys_evt` also float. Any of them can pre-empt
  your real-time work unless you plan for it.
- **Crash dumps.** Checking a stored core dump at boot (`COREDUMP_CHECK_BOOT`)
  left the SHA engine gated, and the ROM then boot-looped until power-off.
  Keep that option off.

## 4. Silicon to consider

Check each against `hardware/ESP32-P4-TRM.pdf` and the IDF v6.0.2 drivers for
silicon v3.x. This list is a prompt, not a promise.

- Two 400 MHz RISC-V cores with FPU and Espressif's SIMD extension; a separate
  low-power core; interrupt levels above the FreeRTOS critical section.
- Internal SRAM, a small zero-wait tightly coupled memory, L2 cache settings,
  and code or data placement (`IRAM_ATTR`, linker fragments, XIP from PSRAM).
- MCPWM capture, PCNT with glitch filters, general timers, and the event task
  matrix (ETM), which links events to actions with no CPU.
- I2C and SPI with DMA; the LCD peripheral's i80 mode with DMA from
  internal RAM or PSRAM; PARLIO; BitScrambler.
- The pixel-processing accelerator (fill, blend, scale, rotate), 2D-DMA, and
  the hardware JPEG codec.
- ADC continuous mode with threshold monitors, and the analog comparators, for
  supply failure.
- The IMU's own FIFO, watermark interrupt, filters and rates to 8 kHz or more.
- The PCA9955B's group dimming, blinking and gradation, which can run without
  the CPU.
- The panel's TE line, partial windows and write-continue command.

## 5. Phase 1: the fast core (build this first)

This phase is one complete, installable firmware. Everything in it must exist
before phase 2 starts.

### 5.1 Tach and shift lamps
- Rpm from spark edges, one or two turns per spark (setting). Reject ringing.
  A late spark lowers the reading at once; a lost signal falls to zero within
  a few turns instead of holding. Smoothing is in time, 0–50 ms, default 5.
- Eight lamps light in sequence from **first lamp** (6000 rpm) across a
  **span** (2400), with **hysteresis** (120). All flash above 8800. The next
  lamp fades in as rpm nears it. Peak hold 500 ms. Optional **lead time**
  (0–300 ms, default 0) lights for the rpm predicted from its slope.
- Lamp brightness 5–100 %, USB cap, a lamp test, and a one-second fault read
  (open, short, overheated) that is reported and never acted on.

### 5.2 Speed, gear and attitude
- Front and rear wheel speeds, and one **fused road speed** from both wheels,
  forward acceleration and GPS Doppler. Survive a wheelie, a locked wheel,
  wheelspin and a dead sensor. A dead sensor that reads 0 must never hold the
  fused speed at 0; the present firmware shipped that bug twice.
- The shown speed is the front wheel, unless it disagrees with the fused
  speed; then fused, then rear, then GPS. Slip is each wheel against road speed.
- Gear 1–5 from rpm over **rear** speed, against a table of rpm per mph
  that is a setting (defaults 420, 290, 215, 165, 130). Neutral comes from the switch.
- Lean, pitch, lateral and vertical g, yaw rate. In a corner the accelerometer
  reads near zero lean, so lean must come from speed and turn rate as well as
  gyro integration. Mount offsets and a "calibrate level" action.
- Airtime: detect a jump, its duration and landing g.

### 5.3 GPS and time
- Position, course, speed, altitude, satellites, HDOP, UTC and date. Drop bad
  checksums. A fix older than 2.5 s is no fix; one missed second at 1 Hz is
  normal. Map GPS time onto the P4's clock so that events between fixes can be
  timed to a few milliseconds.

### 5.4 Buttons
Five buttons. **A**: next mode. **B**: next screen. **C** and **D**: up and
down, repeating while held; with nothing to select, previous and next screen.
**E**: accept. A long press is 600 ms and fires while still held. Long A goes
home (SPEED) from anywhere. Long B opens a list to jump to any mode or
screen. A, B, C and D act on the press. E acts on release, because its long
press belongs to the screen.

### 5.5 Screens
Dark background, very large digits, high contrast, no decoration that costs
glance time. Antialiased large digits. Numbers must not flicker between two
values. An unknown value shows `--`, never an old value or a zero.

- **SPEED** (home): speed very large, rpm with a bar and red zone, on-screen
  copy of the lamps, gear, lean gauge, clock, satellites and HDOP, odometer and
  trip, and the name of the worst faulty device if any.
- **MINIMAL**: speed and time only.
- **TRIP**: odometer, trips A and B, engine hours, top speed. Long E resets A.
- **ENGINE** and **IMU**: rpm with a short history graph; lean, pitch, g,
  airtime, session peaks.
- **DIAG**: every sensor with state and reason, GPS details, fusion sources,
  bus error counters, memory, temperatures, supply, and **the latency
  histograms**.
- **CONFIG**: every setting in this phase, grouped, edited with the pod and
  effective at once.

Alerts show on any screen, one at a time by priority, each with an onset and
a clear delay, dismissible until the fault clears: battery too high or too
low, wheel sensor quiet, card stopped, lamp driver lost, IMU lost.

### 5.6 Ride log
CSV at 0, 1, 5, 10 (default), 25 or 50 Hz, evenly spaced, for the RaceRender
video overlay program. **This format is fixed**: overlays depend on it. Line 1
and line 2 are exactly:

```
# RaceRender Data
Time,Latitude,Longitude,MPH,RPM,X,Y,Lap,Heading,Gear,Lean,Pitch,GVert,LapTime,Sats,Flags,FrontMPH,RearMPH,GpsMPH,HDOP,GpsUtc,FusedMPH,FusedSigma,AltFt,HR,NavTurnFt,NavDestMi,LimitMPH,Volts,ShiftLamps,SlipPct,ThrottlePct,MapKpa,EngineTempF,IntakeTempF,InjRaw,FrontPsi,RearPsi,GpsPhone
```

`Time` is seconds with exact milliseconds. X is forward g, Y lateral g. Flags:
bit 0 neutral, 1 airborne, 2 GPS fix, 3 lap timing, 4 engine-computer data. A
missing reading is 0, never the last value. New columns go at the end; no
column moves or changes name. A finished lap adds a line
`# Lap 0: 00:02:43.08` between the right two rows. Files are
`logs/sNNN.csv`, renamed `logs/YYYY-MM-DD_sNNN.csv` once the date is known.
Session numbers never repeat. A power cut may lose at most 7 s.

A second, high-rate log for tuning is wanted: raw IMU, tach intervals, speed
sources and events. Its format is yours; binary is fine if a host tool turns
it into CSV.

### 5.7 Power, settings and health
- Supply monitor: USB or bike, battery volts, rest voltage at key-on, cranking
  dip, charging voltage and a verdict. A setting trims the input diode's drop
  (default +0.35 V).
- **Key-off**: when the supply falls below ~9 V for a few ms, blank the lights,
  stop starting card writes, save odometer and engine hours. There is no time
  to flush files. A crank dip is not a key-off.
- Settings, odometer, trips and engine hours survive power loss. A failed read
  must never lead to overwriting good totals with zero.
- Each device has a health state with a reason. A failed one is retried
  without blocking anything. A stuck critical task restarts the dash
  within 5 s, and the crash is recorded.

### 5.8 Installing beside the present firmware
The first test on the bike will be in the second app slot, with the present
firmware untouched in the other. So these are fixed:

- Partition table at **0x10000**: `nvs` 0x11000 size 0x10000, `otadata`
  0x21000 size 0x2000, `coredump` 0x23000 size 0x1D000, `ota_0` 0x40000 size
  0x600000, `ota_1` 0x640000 size 0x600000, `slave_fw` (data, 0x40) 0xC40000
  size 0x200000.
- Bootloader rollback on. The new image never confirms itself: any restart
  returns to the old firmware. Secure boot and flash encryption stay **off**.
- **NVS is shared with the old firmware.** Use your own namespaces, prefixed
  `dn_`. Never write, erase or reformat anything else there. An NVS init error
  must not trigger an erase.
- The C6 radio image stays as it is: ESP-Hosted **2.12.8**. The P4 side must use
  `espressif/esp_hosted` 2.12.8 and `esp_wifi_remote` 1.6.0. Phase 1 may leave
  the radio off, but its load must be allowed for in the design.

### 5.9 Proof
- Logic builds and runs on a laptop without ESP-IDF, with tests for normal
  cases, noise, dropouts and wrap-around.
- A desktop simulator or screenshot tool runs the real drawing code.
- The firmware builds for the P4 with ESP-IDF v6.0.2 with no warnings in your
  code.
- **One board is on USB** (added 2026-12-27; see below). Only the coordinator
  flashes it and reads its port. Agents give the coordinator an image, the exact
  console commands to run and what the output should show. Claim only what
  such a run has shown. Write a short bench plan that would prove each target.

**The connected board**, seen running the old firmware on USB power: panel,
lamp driver, IMU and SD card all report healthy, and the card does mount on
USB here. GPS sends ~20 sentences/s, which suggests 10 Hz works on this board
(no fix indoors). The pod is not connected. No spark or wheel signal is
present, so the firmware needs a console command that injects test edges as
close to the pin as possible. This board had an intermittent fault on the lamp
I2C bus in November (SDA shorted to BOOT), so treat a bus error as possibly
real. The old firmware runs from `ota_0`; new images go in `ota_1` only.

## 6. Later phases

Not now. The design must leave room for them. Their exact outside formats will
be supplied when each phase starts, and must then be matched.

**Phase 2: riding features.**
- *Lap timing*: finish line set at the bike's position, crossings interpolated
  between fixes, arming speed, minimum lap, two automatic sectors, ideal lap,
  live delta to the best lap, saved tracks recalled by position. Screens RACE,
  LAP, LAPS, MAP, SESSION.
- *Performance timers*: 0–30, 0–60, 60 ft, 330 ft, 1/8 mile, braking. *Stunts*:
  wheelie and stoppie detection and scoring.
- *Gear calibration*, guided and slow automatic. *Fuel* estimate and range,
  service reminder, trip map trace, wheelspin and lockup bar, five waypoints.
- Night dimming from sun position, start sweep and splash, toasts.

**Phase 3: connected.**
- *Phone over BLE*, with the existing Android app unchanged: now playing with
  album cover (JPEG, 208 px) and timed lyrics, media control, calls and
  messages, phone status, phone GPS as a backup, ride summary. iPhone media
  and notifications too.
- Heart rate from a watch, tyre pressure sensors, crash detection with an SOS
  countdown sent through the phone.
- *Wi-Fi hotspot* with a web page for logs and updates. *Updates* from card and
  Wi-Fi into the spare slot, with try-once and promote.
- Engine data by ESP-NOW from a separate adapter that is not built yet.

**Phase 4: maps and extras.**
- *Offline navigation* on an OpenStreetMap file of ~120 MB on the card: search
  by address, routing over 180 miles in under 3 s, turn cues, speed limits,
  rerouting, pace notes for bends.
- *Custom screens*: the rider's existing `.dui` layout files, edited in a
  browser. SD card as a USB drive. Doom.

## 7. Ground rules

- ESP-IDF v6.0.2 on the P4. Language, structure, tasks, scheduling and drawing
  method are yours to choose. Justify an unusual choice in one paragraph.
- Pin numbers live in one file. Units are in names or types.
- No allocation, no blocking and no logging in the real-time path.
- Prefer deleting to adding. No options nobody asked for.
- Record decisions, with the numbers behind them, in `DESIGN.md`.
- When a fact is missing, write the assumption in `OPEN.md` and continue.
