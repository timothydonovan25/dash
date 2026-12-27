// The one task behind all riding features: a snapshot of phase 1 in, phase 2 topics out, 100 times per second.
#include "dash/latency.h"
#include "dash/ride.h"
#include "dash/tasks.h"
#include "dash/time.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace dash {
static void ride_task(void*) {
    esp_task_wdt_add(nullptr);
    static RideInput in;
    lap_init();
    ride_init();
    for (;;) {
        esp_task_wdt_reset();
        const int64_t start = now_us();
        ride_input_read(in);
        lap_step(in);
        ride_step(in);
        probe(Probe::RideStep, now_us() - start);
        vTaskDelay(pdMS_TO_TICKS(10));    // samples carry their own times, so the period need not be exact
    }
}
void ride_start() {
    xTaskCreatePinnedToCore(ride_task, task::RIDE.name, task::RIDE.stack, nullptr, task::RIDE.priority, nullptr, task::RIDE.core);
}
}  // namespace dash
