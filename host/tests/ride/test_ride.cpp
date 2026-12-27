#include "dash/ride.h"
#include "test.h"
using namespace dash;

TEST(ride_runs_without_any_data) {
    static RideInput in;
    ride_init();
    for (int i = 0; i < 300; i++) {
        in.now_us += 10'000;
        ride_step(in);
    }
}
