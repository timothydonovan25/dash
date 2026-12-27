#include "dash/parts.h"
#include "esp_heap_caps.h"

namespace dash {
void* big_alloc(uint32_t bytes) { return heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM); }
}
