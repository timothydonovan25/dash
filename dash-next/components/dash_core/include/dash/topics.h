// All shared state. Each topic has exactly one writer context, named in types.h.
#pragma once
#include <atomic>
#include "dash/ring.h"
#include "dash/topic.h"
#include "dash/types.h"

namespace dash {
extern Topic<TachState> g_tach;
extern Topic<LampState> g_lamps;
extern Topic<LampFaults> g_lamp_faults;
extern Topic<SpeedState> g_speed;
extern Topic<GearState> g_gear;
extern Topic<AttitudeState> g_attitude;
extern Topic<GpsState> g_gps;
extern Topic<ClockState> g_clock;
extern Topic<PowerState> g_power;
extern Topic<Totals> g_totals;
extern Topic<LogState> g_log;
extern Topic<SystemState> g_system;
extern Topic<BusErrors> g_bus_errors;

// True while the supply is failing. Writer: the supply sampler (interrupt, core 0).
// The lamp tick blanks lamps and backlight within 1 ms; the SD driver starts no new command.
// It goes back to false if the supply recovers (crank dip).
extern std::atomic<bool> g_supply_failing;
// True on USB power: the lamp code caps PWM at 96. Starts true (the safe side). Writer: power task.
extern std::atomic<bool> g_usb_power;

// IMU chip temperature. Writer: RT task, 1 Hz. The storage task copies it into SystemState.imu_c.
extern std::atomic<float> g_imu_temp_c;

// Tuning records. Two rings because a ring has one producer. Consumer: storage task (>= 20 Hz).
// Producers push only while g_tune_on; a failed push increments g_tune_lost.
extern Ring<TuneRecord, 128> g_tune_isr;   // real-time interrupt: tach and wheel edges
extern Ring<TuneRecord, 512> g_tune_rt;    // RT task: IMU, speed, events; 512 = 270 ms at 1.9 kHz
extern std::atomic<bool> g_tune_on;        // writer: storage task
extern std::atomic<uint32_t> g_tune_lost;
}  // namespace dash
