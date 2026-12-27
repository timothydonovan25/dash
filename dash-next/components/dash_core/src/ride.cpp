#include "dash/ride.h"
#include "dash/time.h"
#include "dash/topics.h"

namespace dash {
Topic<LapState> g_lap;
Topic<LapTable> g_lap_table;
Topic<SessionState> g_session;
Topic<PerfState> g_perf;
Topic<StuntState> g_stunt;
Topic<GearCalState> g_gear_cal;
Topic<FuelState> g_fuel;
Topic<ServiceState> g_service;
Topic<SlipState> g_slip;
Topic<GuideState> g_guide;
Trace g_lap_trace, g_trip_trace;
Ring<Popup, 8> g_popups;
Ring<LapEvent, 16> g_lap_events;
Topic<int64_t> g_lap_decided_us;
std::atomic<int32_t> g_dim_pct{100};
std::atomic<int32_t> g_lap_sim_mph{0};
std::atomic<uint32_t> g_ride_commands{0};

void ride_input_read(RideInput& in) {
    static uint32_t gps_seq;
    in.commands = g_ride_commands.exchange(0);
    g_tach.read(in.tach);
    g_speed.read(in.speed);
    if (!g_gear.read(in.gear)) in.gear.gear = -1;
    g_attitude.read(in.attitude);
    const uint32_t seq = g_gps.read(in.gps);
    in.gps_new = seq != gps_seq;
    gps_seq = seq;
    g_clock.read(in.clock);
    g_totals.read(in.totals);
    g_log.read(in.log);
    g_settings.read(in.set);
    in.now_us = now_us();             // last, so that no value is from the future
}
}  // namespace dash
