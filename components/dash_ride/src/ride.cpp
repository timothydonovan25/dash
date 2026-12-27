// Riding features: one object per feature, all on the ride task.
#include "common.h"
#include "dash/parts.h"
#include "perf.h"
#include "session.h"

namespace dash {
static Standing s_standing;
static Perf s_perf;
static Session s_session;

void ride_init() {
    g_trip_trace.init(static_cast<TracePoint*>(big_alloc(Trace::CAP * sizeof(TracePoint))), tune::TRIP_UNIT_M, tune::TRIP_STEP_M);
}
void ride_step(const RideInput& in) {
    const uint32_t stop = s_standing.update(in);
    s_perf.step(in, stop);
    s_session.step(in);
}
}  // namespace dash
