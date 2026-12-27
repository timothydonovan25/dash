// Storage task: everything that may wait for flash or the card.
#include "internal.h"

namespace dash {
static void store_task(void*) {
    for (;;) {
        storage_poll();
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}
void store_start() { start_task(task::STORE, store_task); }
}  // namespace dash
