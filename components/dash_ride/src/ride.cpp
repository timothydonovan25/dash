// Riding features: one object per feature, all on the ride task.
#include "common.h"
#include "dash/parts.h"
#include "gear_cal.h"
#include "perf.h"
#include "session.h"
#include "slip.h"
#include "waypoints.h"

namespace dash {
static Standing s_standing;
static Perf s_perf;
static Session s_session;
static GearCal s_gear_cal;
static Slip s_slip;
static Waypoints s_waypoints;

void ride_init() {
    g_trip_trace.init(static_cast<TracePoint*>(big_alloc(Trace::CAP * sizeof(TracePoint))), tune::TRIP_UNIT_M, tune::TRIP_STEP_M);
    s_gear_cal.load();
    s_waypoints.load();
}
void ride_step(const RideInput& in) {
    const uint32_t stop = s_standing.update(in);
    s_perf.step(in, stop);
    s_session.step(in);
    s_gear_cal.step(in, stop);
    s_slip.step(in, 0);
    s_waypoints.step(in, stop);
}
}  // namespace dash
