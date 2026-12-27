#include <cstdlib>
#include "dash/parts.h"
#include "dash/time.h"
namespace dash {
static int64_t s_now = 1;
int64_t now_us() { return s_now; }
void host_set_time_us(int64_t t) { s_now = t; }
void* big_alloc(uint32_t bytes) { return calloc(1, bytes); }
}
