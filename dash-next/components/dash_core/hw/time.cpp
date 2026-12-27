#include "dash/time.h"
#include "esp_attr.h"
#include "esp_timer.h"

namespace dash {
IRAM_ATTR int64_t now_us() { return esp_timer_get_time(); }
}
