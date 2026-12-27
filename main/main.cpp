// Boot order: what the rider needs first starts first. See DESIGN.md section 5.
// This image never marks itself valid, so any restart returns to the old firmware.
#include "dash/parts.h"
#include "dash/ride.h"

extern "C" void app_main() {
    dash::rt_start();
    dash::ui_start();
    dash::data_start();
    dash::ride_start();       // last: it reads stored values
}
