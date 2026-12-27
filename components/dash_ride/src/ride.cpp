// Riding features: one object per feature, all on the ride task.
#include "common.h"
#include "perf.h"

namespace dash {
static Standing s_standing;
static Perf s_perf;

void ride_init() {}
void ride_step(const RideInput& in) {
    const uint32_t stop = s_standing.update(in);
    s_perf.step(in, stop);
}
}  // namespace dash
