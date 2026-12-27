#include "dash/topics.h"

namespace dash {
Topic<TachState> g_tach;
Topic<LampState> g_lamps;
Topic<LampFaults> g_lamp_faults;
Topic<SpeedState> g_speed;
Topic<GearState> g_gear;
Topic<AttitudeState> g_attitude;
Topic<GpsState> g_gps;
Topic<ClockState> g_clock;
Topic<PowerState> g_power;
Topic<Totals> g_totals;
Topic<LogState> g_log;
Topic<SystemState> g_system;
Topic<BusErrors> g_bus_errors;
std::atomic<bool> g_supply_failing{false};
std::atomic<bool> g_usb_power{true};
std::atomic<float> g_imu_temp_c{0};
Ring<TuneRecord, 128> g_tune_isr;
Ring<TuneRecord, 512> g_tune_rt;
std::atomic<bool> g_tune_on{false};
std::atomic<uint32_t> g_tune_lost{0};
}  // namespace dash
