// The calls between the three parts. Everything else goes through topics.h, settings.h, health.h.
#pragma once
#include <cstdint>
#include "dash/types.h"

namespace dash {
// ---- Real-time part (dash_rt) ----
// Calls spi_init(), creates the RT and pod tasks on core 1 and returns. The RT task installs all
// real-time interrupts itself, because IDF ties an interrupt to the core that installs it.
// Never fails: a dead device becomes a health state and is retried. Runs before NVS is read,
// so it starts on default settings.
void rt_start();
enum class RtCommand : uint8_t { CalibrateLevel, LampTest, ResetPeaks };
void rt_command(RtCommand c);           // any task, returns at once
// First useful frame is on the panel: the lamp tick may now light the backlight. Any task.
void rt_backlight_on();
// Interrupt ticks since boot (1 kHz). A task on core 0 uses it to prove core 1 is alive.
uint32_t rt_tick_count();

// Bench only (console command `sim`): test edges through the capture hardware's software trigger, so
// all but the pad and its glitch filter is real. Paced by a timer interrupt on core 0, so that the
// edges are independent of core 1. The pins are never driven. {} stops it. Any task.
struct TestSignal {
    int32_t rpm;              // sparks at the turns_per_spark setting, 0 = none
    bool second_edge;         // add the false edge 1.5 ms after each spark
    int32_t front_mph, rear_mph;
    int32_t to_rpm;           // above 0: sweep between rpm and to_rpm and back, 4 s each way
};
void rt_test_signal(const TestSignal& s);
void rt_test_button(Button b, uint32_t hold_ms);  // fed to the pod task as samples; works without a pod
// True from the first test signal until restart: totals and engine hours must then not be saved.
bool rt_test_used();

// ---- Display part (dash_ui) ----
void ui_start();                        // creates the UI task and returns
void ui_button(const ButtonEvent& e);   // pod task only; queues and wakes the UI
void ui_wake();                         // any task: a value that the rider sees has changed
void ui_wake_from_isr();                // the same from the real-time interrupt

// ---- Data part (dash_data) ----
void data_start();                      // loads settings and totals, starts its tasks, returns
enum class DataCommand : uint8_t { ResetTripA, ResetTripB };
void data_command(DataCommand c);       // any task, returns at once

// ---- Shared SPI bus (dash_rt/hw/spi_bus.cpp), used by the IMU and the SD driver ----
// One IDF device without chip select on SPI2. Chip selects are plain GPIOs. All transfers are
// polled. Tasks only. Hold the bus for ONE bounded piece: an IMU burst, or one SD command, or
// one 512-byte SD block. During card busy: raise CS, send 8 clocks, release, sleep, try again.
struct SpiGuard {                       // unlocked by the destructor. No priority inheritance
    explicit SpiGuard(int cs_pin);      // waits, then drives cs_pin low
    ~SpiGuard();                        // drives cs_pin high, sends 8 clocks for SD, unlocks
    SpiGuard(const SpiGuard&) = delete;
private:
    int cs_;
};
bool spi_init();                        // rt_start() calls it; false = no bus
// tx or rx may be null. Internal DMA-capable memory, <= 516 bytes. Only inside a SpiGuard.
bool spi_xfer(const void* tx, void* rx, uint32_t bytes, uint32_t hz);
}  // namespace dash
