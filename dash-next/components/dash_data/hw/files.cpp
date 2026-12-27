// Card files for other tasks (parts.h, CardJob). The storage task does the work, because only it may use the card.
#include "card_file.h"
#include "dash/topics.h"
#include "ff.h"
#include "internal.h"

namespace dash {
namespace {
std::atomic<CardJob*> s_job;
struct Fat {
    FIL f;
    Found find(const char* path) {
        const FRESULT r = f_stat(path, nullptr);
        return r == FR_OK ? Found::Yes : r == FR_NO_FILE || r == FR_NO_PATH ? Found::No : Found::Error;
    }
    bool read(const char* path, void* buf, uint32_t& bytes) {
        if (f_open(&f, path, FA_READ) != FR_OK) return false;
        UINT n = 0;
        const bool ok = f_read(&f, buf, bytes, &n) == FR_OK;
        f_close(&f);
        bytes = n;
        return ok;
    }
    bool write(const char* path, const void* buf, uint32_t bytes) {
        f_mkdir("dn");                                    // it is there already after the first time
        if (f_open(&f, path, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
        UINT n = 0;
        const bool ok = f_write(&f, buf, bytes, &n) == FR_OK && n == bytes;
        return f_close(&f) == FR_OK && ok;                // f_close syncs
    }
    bool remove(const char* path) {
        const FRESULT r = f_unlink(path);
        return r == FR_OK || r == FR_NO_FILE || r == FR_NO_PATH;
    }
    bool rename(const char* from, const char* to) { return f_rename(from, to) == FR_OK; }
};
}  // namespace

bool card_job(CardJob& j) {
    if (s_job.load()) return false;
    j.state.store(CardJob::Busy);
    s_job.store(&j);
    return true;
}
void files_poll(bool mounted) {
    CardJob* const j = s_job.load();
    if (!j || g_supply_failing) return;                   // the job waits: the supply may come back
    static Fat fat;
    const CardJob::State r = mounted ? run_card_job(*j, fat) : CardJob::Failed;
    s_job.store(nullptr);                                 // first: with the state the owner may start the next one
    j->state.store(r);
}
}  // namespace dash
