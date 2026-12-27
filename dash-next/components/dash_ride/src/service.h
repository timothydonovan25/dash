// Service interval in engine hours.
#pragma once
#include "common.h"

namespace dash {
class Service {
public:
    void load() { done_.load(); }
    void step(const RideInput& in, uint32_t stop);
    const ServiceState& state() const { return s_; }
private:
    Stored done_{"service_s"};        // engine seconds at the last service. Never stored = 0: due since the engine was new
    int64_t published_ = 0;
    ServiceState s_{};
};
}  // namespace dash
