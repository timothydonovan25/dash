#include "dash/tasks.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "rt_hw.h"

namespace dash {
static void rt_task(void*) {
    rt_irq_init();
    int64_t next_s = 0;
    for (;;) {
        uint32_t why = 0;
        xTaskNotifyWait(0, UINT32_MAX, &why, pdMS_TO_TICKS(100));
        const int64_t now = now_us();
        if (now >= next_s) {
            next_s = now + 1'000'000;
            BusErrors e{};
            e.lamp_i2c = g_lamp_errors.load(std::memory_order_relaxed);
            e.pod_i2c = g_pod_errors.load(std::memory_order_relaxed);
            e.pod_resets = g_pod_resets.load(std::memory_order_relaxed);
            g_bus_errors.publish(e);
        }
    }
}
void rt_start() {
    spi_init();
    xTaskCreatePinnedToCore(rt_task, task::RT.name, task::RT.stack, nullptr, task::RT.priority, nullptr, task::RT.core);
    pod_start();
}
void rt_command(RtCommand c) {
    if (c == RtCommand::LampTest) rt_lamp_test();
}
}  // namespace dash
