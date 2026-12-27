// STUB, package A replaces it first (package C depends on it).
#include "dash/parts.h"

namespace dash {
bool spi_init() { return false; }
bool spi_xfer(const void*, void*, uint32_t, uint32_t) { return false; }
SpiGuard::SpiGuard(int cs_pin) : cs_(cs_pin) {}
SpiGuard::~SpiGuard() { (void)cs_; }
}  // namespace dash
