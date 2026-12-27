// Card files for other tasks (parts.h, CardJob). Stub: package D writes it.
#include "dash/parts.h"

namespace dash {
bool card_job(CardJob& j) {
    j.state.store(CardJob::Failed);
    return true;
}
}  // namespace dash
