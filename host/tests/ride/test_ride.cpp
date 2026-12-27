#include "bike.h"
using namespace dash;

namespace dash {
FakeStore g_store;
bool g_test_used = false;
KvStore& ride_store() { return g_store; }
bool rt_test_used() { return g_test_used; }
}

TEST(ride_runs_without_any_data) {
    static RideInput in;
    ride_init();
    for (int i = 0; i < 300; i++) {
        in.now_us += 10'000;
        ride_step(in);
    }
}
