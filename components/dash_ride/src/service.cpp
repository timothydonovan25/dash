#include "service.h"

namespace dash {
void Service::step(const RideInput& in, uint32_t stop) {
    bool changed = false;
    if (in.has(RideCommand::ServiceDone)) {
        bool ok = false;
        if (in.totals.valid) {
            done_.put(in.totals.engine_s);
            ok = done_.save();
        }
        popup(in, ok ? PopupKind::ServiceDone : PopupKind::SaveFailed);
        changed = true;
    }
    done_.save_at_stop(stop);
    if (!changed && in.now_us - published_ < 1'000'000) return;
    published_ = in.now_us;
    // Unknown hours look like "off": the state has no word for unknown, and a false alert is worse
    s_.enabled = in.set.service_h > 0 && in.totals.valid && done_.readable;
    const int64_t since = int64_t(in.totals.engine_s) - int64_t(done_.value);
    s_.left_h = s_.enabled ? float(in.set.service_h) - float(since > 0 ? since : 0) / 3600 : 0;
    s_.due = s_.enabled && s_.left_h <= 0;
    g_service.publish(s_);
}
}  // namespace dash
