#include "dash/parts.h"
#include "internal.h"

namespace dash {
void data_start() {
    storage_load();
    power_start();
    store_start();
}
}  // namespace dash
