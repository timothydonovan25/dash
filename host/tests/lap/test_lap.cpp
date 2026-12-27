#include "dash/ride.h"
#include "test.h"
using namespace dash;

TEST(lap_runs_without_any_data) {
    static RideInput in;
    lap_init();
    for (int i = 0; i < 300; i++) {
        in.now_us += 10'000;
        lap_step(in);
    }
}
