// Private to dash_rt/hw. "Interrupt" means: level 3 on core 1. All of ours have that one level, so they
// never interrupt each other and need no locks between them.
#pragma once
#include <atomic>
#include <cstdint>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "dash/parts.h"
#include "dash/ring.h"
#include "attitude.h"

namespace dash {
// ---- lamp_bus.cpp: PCA9955B on I2C0 ----
inline constexpr int LAMP_OUTPUTS = 11;               // OUT0-7 lamps, OUT8-10 backlight
void lamp_bus_init();                                 // RT task. The chip itself is set up by the ticks
// Interrupt. New output values. edge_us = spark behind them (0 = none), for the TachLatch probe.
void lamp_bus_set(const uint8_t* pwm, int64_t edge_us);
void lamp_bus_tick(int64_t now, uint32_t tick);       // interrupt, 1 kHz: timeouts, retries, fault read
extern std::atomic<uint32_t> g_lamp_errors;

// ---- rt_irq.cpp: edges, 1 kHz tick, lamps ----
struct WheelEdge { int64_t t_us; bool rear; };
extern Ring<WheelEdge, 64> g_wheel_edges;             // interrupt -> RT task
enum : uint32_t { WAKE_TICK = 1, WAKE_WHEEL = 2, WAKE_IMU = 4 };  // notification bits of the RT task
extern TaskHandle_t g_rt_task;
void rt_irq_init();                                   // RT task: installs everything on this core
enum class Edge : uint8_t { Tach, Front, Rear };
void rt_soft_edge(Edge e);                            // software trigger of the capture hardware, any context
void rt_lamp_test();                                  // any task
void rt_test_mark_used();

// ---- pod.cpp ----
void pod_start();
extern std::atomic<uint32_t> g_pod_errors, g_pod_resets;

// ---- imu.cpp, RT task only ----
struct ImuSample { int64_t t_us; ImuRaw raw; int16_t temp; };   // chip C = temp / 132.48 + 25
void imu_init();
bool imu_poll(int64_t now);                           // each tick: start-up, timeout. True = running
bool imu_read(ImuSample& out);                        // false = no new sample
extern std::atomic<uint32_t> g_imu_errors, g_imu_missed;
}  // namespace dash
