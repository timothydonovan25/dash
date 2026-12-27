// Once a second, in the storage task: temperatures, memory, load, and proof that core 1 is alive.
#include <algorithm>
#include <cstdlib>
#include "driver/temperature_sensor.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "dash/parts.h"
#include "internal.h"

namespace dash {
static uint8_t s_reason;

// The reason of this start, and how many starts a crash caused. The old firmware's restarts are not seen.
void system_start() {
    const esp_reset_reason_t r = esp_reset_reason();
    s_reason = uint8_t(r);
    storage_set("reset", s_reason);
    if (r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT) {
        uint64_t n = 0;
        storage_get("crashes", n);
        storage_set("crashes", n + 1);
    }
}
void system_poll() {
    // The 1 kHz tick runs above every critical section's tasks: if it stops, no lamp works any more.
    // abort() writes the core dump and restarts.
    static uint32_t ticks;
    static int stuck;
    const uint32_t t = rt_tick_count();
    stuck = t == ticks ? stuck + 1 : 0;
    ticks = t;
    if (stuck >= 3) abort();

    static temperature_sensor_handle_t sensor;
    static bool tried;
    if (!tried) {
        tried = true;
        temperature_sensor_config_t c = TEMPERATURE_SENSOR_CONFIG_DEFAULT(20, 100);
        if (temperature_sensor_install(&c, &sensor) == ESP_OK && temperature_sensor_enable(sensor) != ESP_OK) {
            temperature_sensor_uninstall(sensor);
            sensor = nullptr;
        }
    }
    SystemState s{};
    if (!sensor || temperature_sensor_get_celsius(sensor, &s.chip_c) != ESP_OK) s.chip_c = 0;
    s.free_internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    s.min_free_internal = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    s.free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    s.reset_reason = s_reason;
    s.imu_c = g_imu_temp_c.load(std::memory_order_relaxed);

    static uint32_t idle_before[2];
    static int64_t before;
    const int64_t now = now_us();
    for (int core = 0; core < 2; core++) {
        const uint32_t idle = ulTaskGetIdleRunTimeCounterForCore(core);
        const int64_t span = now - before;
        if (before && span > 0)
            s.core_load_pct[core] = uint8_t(std::clamp<int64_t>(100 - int64_t(idle - idle_before[core]) * 100 / span, 0, 100));
        idle_before[core] = idle;
    }
    before = now;
    g_system.publish(s);
}
}  // namespace dash
