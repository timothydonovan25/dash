// STUB, package A replaces it.
#include "driver/gptimer.h"
#include "esp_attr.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "dash/parts.h"
#include "dash/tasks.h"
#include <atomic>

namespace dash {
static std::atomic<uint32_t> s_ticks;
static bool IRAM_ATTR on_tick(gptimer_handle_t, const gptimer_alarm_event_data_t*, void*) {
    s_ticks.fetch_add(1, std::memory_order_relaxed);
    return false;
}
// An IDF interrupt runs on the core that installs it, so this happens in a core 1 task.
static void rt_task(void*) {
    gptimer_handle_t t;
    gptimer_config_t c{};
    c.clk_src = GPTIMER_CLK_SRC_DEFAULT;
    c.direction = GPTIMER_COUNT_UP;
    c.resolution_hz = 1'000'000;
    c.intr_priority = 3;
    gptimer_alarm_config_t a{};
    a.alarm_count = 1000;
    a.flags.auto_reload_on_alarm = true;
    gptimer_event_callbacks_t cb{};
    cb.on_alarm = on_tick;
    ESP_ERROR_CHECK(gptimer_new_timer(&c, &t));
    ESP_ERROR_CHECK(gptimer_set_alarm_action(t, &a));
    ESP_ERROR_CHECK(gptimer_register_event_callbacks(t, &cb, nullptr));
    ESP_ERROR_CHECK(gptimer_enable(t));
    ESP_ERROR_CHECK(gptimer_start(t));
    vTaskDelete(nullptr);
}
void rt_start() {
    spi_init();
    xTaskCreatePinnedToCore(rt_task, task::RT.name, task::RT.stack, nullptr, task::RT.priority, nullptr, task::RT.core);
}
uint32_t rt_tick_count() { return s_ticks.load(std::memory_order_relaxed); }
void rt_command(RtCommand) {}
void rt_backlight_on() {}
void rt_test_signal(const TestSignal&) {}
void rt_test_button(Button, uint32_t) {}
bool rt_test_used() { return false; }
}  // namespace dash
