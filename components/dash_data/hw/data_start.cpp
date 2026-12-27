#include "dash/parts.h"
#include "internal.h"

namespace dash {
void data_start() {
    storage_load();
    system_start();
    power_start();
    gps_start();
    log_start();
    store_start();
    console_start();
}
}  // namespace dash
