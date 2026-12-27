// One time base for everything: signed 64-bit microseconds since boot (esp_timer).
// Any context, including interrupts. "t_us == 0" means "never".
#pragma once
#include <cstdint>

namespace dash {
int64_t now_us();
#ifndef ESP_PLATFORM
void host_set_time_us(int64_t t);  // tests and the screenshot tool own the clock
#endif
}  // namespace dash
