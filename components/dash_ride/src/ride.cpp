// Riding features: one object per feature, all on the ride task.
#include "common.h"
#include "dash/parts.h"
#include "gear_cal.h"
#include "perf.h"
#include "session.h"

namespace dash {
static Standing s_standing;
static Perf s_perf;
static Session s_session;
static GearCal s_gear_cal;

void ride_init() {
    g_trip_trace.init(static_cast<TracePoint*>(big_alloc(Trace::CAP * sizeof(TracePoint))), tune::TRIP_UNIT_M, tune::TRIP_STEP_M);
    s_gear_cal.load();
}
void ride_step(const RideInput& in) {
    const uint32_t stop = s_standing.update(in);
    s_perf.step(in, stop);
    s_session.step(in);
    s_gear_cal.step(in, stop);
}
}  // namespace dash
