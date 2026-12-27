// Riding features: one object per feature, all on the ride task.
#include "common.h"
#include "dash/parts.h"
#include "fuel.h"
#include "gear_cal.h"
#include "perf.h"
#include "service.h"
#include "session.h"
#include "slip.h"
#include "stunts.h"
#include "sun.h"
#include "waypoints.h"

namespace dash {
static Standing s_standing;
static Perf s_perf;
static Session s_session;
static GearCal s_gear_cal;
static Stunts s_stunts;
static Slip s_slip;
static Waypoints s_waypoints;
static Fuel s_fuel;
static Service s_service;
static Night s_night;

void ride_init() {
    g_trip_trace.init(static_cast<TracePoint*>(big_alloc(Trace::CAP * sizeof(TracePoint))), tune::TRIP_UNIT_M, tune::TRIP_STEP_M);
    s_gear_cal.load();
    s_waypoints.load();
    s_fuel.load();
    s_service.load();
}
void ride_step(const RideInput& in) {
    const uint32_t stop = s_standing.update(in);
    s_perf.step(in, stop);
    s_session.step(in);
    s_gear_cal.step(in, stop);
    s_stunts.step(in);
    s_slip.step(in, s_stunts.tilt_deg());
    s_waypoints.step(in, stop);
    s_fuel.step(in, stop);
    s_service.step(in, stop);
    s_night.step(in);
}
}  // namespace dash
