// Storage task: everything that may wait for flash or the card.
#include <algorithm>
#include <cstring>
#include <sys/time.h>
#include "esp_heap_caps.h"
#include "esp_task_wdt.h"
#include "ff.h"
#include "csv.h"
#include "dash/health.h"
#include "dash/settings.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "internal.h"

namespace dash {
namespace {
constexpr uint32_t CHUNK = 16 * 1024;
constexpr int64_t SYNC_US = 4'000'000 /* with LapRows::HOLD_US at most 6.5 s are lost */, RETRY_US = 1'000'000;
constexpr uint32_t PATH = 48;

// One log file, fed from a queue. Bytes leave the queue only after f_sync.
struct LogFile {
    ByteQueue& q;
    const char* ext;
    FIL f;
    bool open, dated, no_rename;
    uint32_t safe;                       // file size at the last sync
    char path[PATH];

    FRESULT start_file(uint32_t session, int64_t utc_ms, int32_t offset_min);
    FRESULT header();
    FRESULT write(bool everything);
    FRESULT sync();
    FRESULT rename(uint32_t session, int64_t utc_ms, int32_t offset_min);
    void lost() {                                         // after the unmount: write again from `safe`
        if (open) f_close(&f);                            // fails, but frees the buffer
        open = false;
        q.rewind();
    }
};
FRESULT LogFile::header() {
    UINT n;
    const TuneMark m = tune_mark(now_us());
    return &q == &g_csv_queue ? f_write(&f, CSV_HEADER, strlen(CSV_HEADER), &n) : f_write(&f, &m, sizeof m, &n);
}
// Goes on with this session's file if the card still has it, else makes it. FR_EXIST: the number is taken.
FRESULT LogFile::start_file(uint32_t session, int64_t utc_ms, int32_t offset_min) {
    FRESULT r = path[0] ? f_open(&f, path, FA_WRITE | FA_OPEN_EXISTING) : FR_NO_FILE;
    open = r == FR_OK;
    if (open) {
        safe = std::min(safe, uint32_t(f_size(&f)));      // smaller: the card forgot data it had confirmed
        r = f_lseek(&f, safe);
        if (r == FR_OK) r = f_truncate(&f);
    } else {
        if (r != FR_NO_FILE && r != FR_NO_PATH) return r;
        f_mkdir("logs");
        log_path(path, PATH, session, utc_ms, offset_min, ext);
        dated = utc_ms != 0;
        no_rename = false;
        safe = 0;
        r = f_open(&f, path, FA_WRITE | FA_CREATE_NEW);
        open = r == FR_OK;
    }
    return r == FR_OK && safe == 0 ? header() : r;
}
FRESULT LogFile::write(bool everything) {
    while (q.unread() >= CHUNK || (everything && q.unread())) {
        if (g_supply_failing) return FR_OK;
        uint32_t n;
        const uint8_t* p = q.read_ptr(n);
        n = std::min<uint32_t>(n, CHUNK - uint32_t(f_tell(&f)) % CHUNK);   // stay on whole sectors
        UINT done = 0;
        if (const FRESULT r = f_write(&f, p, n, &done); r != FR_OK) return r;
        if (done != n) return FR_DENIED;                  // full
        q.advance(n);
    }
    return FR_OK;
}
FRESULT LogFile::sync() {
    const FRESULT r = f_sync(&f);
    if (r == FR_OK) {
        q.commit();
        safe = uint32_t(f_size(&f));
    }
    return r;
}
FRESULT LogFile::rename(uint32_t session, int64_t utc_ms, int32_t offset_min) {
    char to[PATH];
    log_path(to, PATH, session, utc_ms, offset_min, ext);
    if (const FRESULT r = sync(); r != FR_OK) return r;
    open = false;
    if (const FRESULT r = f_close(&f); r != FR_OK) return r;
    if (f_rename(path, to) == FR_OK) strcpy(path, to), dated = true;
    else no_rename = true;                                // keep the plain name rather than try for ever
    return start_file(session, utc_ms, offset_min);
}

LogFile s_csv{g_csv_queue, "csv", {}, false, false, false, 0, {}};
LogFile s_tune{g_tune_queue, "tun", {}, false, false, false, 0, {}};
bool s_mounted, s_full;
uint32_t s_session;
int64_t s_retry_us, s_sync_us;
uint64_t s_free_mb;

// At once if the card keeps a valid count (FSINFO), else FatFs reads the whole FAT the first time.
void count_free() {
    DWORD clusters;
    FATFS* fs;
    if (f_getfree("", &clusters, &fs) == FR_OK) s_free_mb = uint64_t(clusters) * fs->csize / 2048;
}
void drop_card(DevState st, Reason why) {
    if (s_mounted) sd_unmount();
    s_csv.lost();
    s_tune.lost();
    s_mounted = false;
    s_free_mb = 0;
    s_retry_us = now_us() + RETRY_US;
    health_set(Dev::Card, st, why);
}
// Numbers never repeat: above the stored one and above every log on this card, the old firmware's too.
uint32_t new_session() {
    uint64_t stored = 0;
    storage_get("session", stored);
    uint32_t n = uint32_t(stored);
    f_mkdir("logs");
    FF_DIR d;
    static FILINFO i;
    if (f_opendir(&d, "logs") == FR_OK) {
        while (f_readdir(&d, &i) == FR_OK && i.fname[0]) n = std::max(n, session_of(i.fname));
        f_closedir(&d);
    }
    storage_set("session", ++n);
    return n;
}
// Another card: its files with our names are not ours. New number, new files; the queues keep what was not safe yet.
void forget_files() {
    s_session = 0;
    s_csv.path[0] = s_tune.path[0] = 0;
}
// One pass of card work. False = the card failed.
bool write_logs(int64_t now) {
    const Settings set = g_settings.get();
    const ClockState c = g_clock.get();
    const int64_t utc_ms = c.valid ? (now + c.utc_offset_us) / 1000 : 0;
    const bool tune = set.tune_log && !s_full;
    if (!s_session && (tune || g_csv_queue.unread())) s_session = new_session();
    const bool sync = now >= s_sync_us;
    FRESULT r = FR_OK;
    const auto step = [&](LogFile& l, bool wanted) {
        if (!l.open && (wanted || l.q.unread())) r = l.start_file(s_session, utc_ms, set.utc_offset_min);
        if (r != FR_OK || !l.open) return;
        if (utc_ms && !l.dated && !l.no_rename) r = l.rename(s_session, utc_ms, set.utc_offset_min);
        if (r == FR_OK) r = l.write(sync);
        if (r == FR_OK && sync) r = l.sync();
    };
    step(s_csv, false);
    if (r == FR_OK) step(s_tune, tune);
    g_tune_on.store(tune && s_tune.open);
    if (sync) {
        s_sync_us = now + SYNC_US;
        if (r == FR_OK) count_free();
    }
    if (r == FR_OK) {
        health_set(Dev::Card, s_full ? DevState::Fault : DevState::Ok, s_full ? Reason::Full : Reason::None);
        return true;
    }
    if (r == FR_EXIST) forget_files();                    // the number is taken after all
    s_full = r == FR_DENIED;
    drop_card(DevState::Fault, s_full ? Reason::Full : Reason::WriteFailed);
    return false;
}
void card_step(int64_t now) {
    if (!sd_card_in()) {
        if (s_mounted || health_get(Dev::Card).state != DevState::Absent) drop_card(DevState::Absent, Reason::None);
        s_full = false;
        g_take_rows.store(false);
        g_tune_on.store(false);
        return;
    }
    // A full card takes no more rows. A failing one does: they wait in PSRAM for the retry.
    g_take_rows.store(!s_full);
    if (s_full) {
        g_tune_on.store(false);
        g_csv_queue.clear();
        g_tune_queue.clear();
        return;
    }
    if (g_supply_failing) return;
    if (!s_mounted) {
        if (now < s_retry_us) return;
        s_mounted = sd_mount();
        if (!s_mounted) return drop_card(DevState::Fault, Reason::NoReply);
        if (sd_other_card()) forget_files();
        s_sync_us = now_us() + SYNC_US;
        count_free();
    }
    write_logs(now);
}

// ---- Console `log`: the storage task reads, because only it may use the card ----
std::atomic<TaskHandle_t> s_reader;
char s_excerpt[1400];
void read_excerpt() {
    const TaskHandle_t t = s_reader.load();
    if (!t) return;
    static FIL f;
    UINT n = 0, m = 0;
    int at = 0;
    if (!s_mounted || !s_csv.path[0] || (s_csv.open && s_csv.sync() != FR_OK) || f_open(&f, s_csv.path, FA_READ) != FR_OK) {
        strcpy(s_excerpt, "no log file on the card\n");
    } else {
        const uint32_t size = uint32_t(f_size(&f));
        at = snprintf(s_excerpt, 100, "%s, %lu bytes\n", s_csv.path, (unsigned long)size);
        if (f_read(&f, s_excerpt + at, std::min<uint32_t>(size, 600), &n) != FR_OK) n = 0;
        at += int(n);
        if (size > 1200) {
            at += snprintf(s_excerpt + at, 16, "\n...\n");
            if (f_lseek(&f, size - 600) != FR_OK || f_read(&f, s_excerpt + at, 600, &m) != FR_OK) m = 0;
            at += int(m);
        }
        s_excerpt[at] = 0;
        f_close(&f);
    }
    s_reader.store(nullptr);
    xTaskNotifyGive(t);
}
void publish_log() {
    const LogCounts n = log_counts();
    g_log.publish({sd_card_in(), s_mounted, s_csv.open && g_settings.get().log_hz > 0, s_session, n.rows, n.dropped_rows, n.tune_dropped,
                   sd_errors(), s_free_mb});
}
// File times on the card are local time.
void set_file_clock() {
    static bool done;
    const ClockState c = g_clock.get();
    if (done || !c.valid) return;
    const int64_t local = now_us() + c.utc_offset_us + int64_t(g_settings.get().utc_offset_min) * 60'000'000;
    const timeval tv{.tv_sec = time_t(local / 1'000'000), .tv_usec = suseconds_t(local % 1'000'000)};
    done = settimeofday(&tv, nullptr) == 0;
}
void store_task(void*) {
    esp_task_wdt_add(nullptr);
    int64_t totals_us = 0, system_us = 0;
    for (;;) {
        esp_task_wdt_reset();
        const int64_t now = now_us();
        if (now >= totals_us) {
            totals_us = now + 500'000;
            set_file_clock();
            storage_poll();
            publish_log();
        }
        if (now >= system_us) {
            system_us = now + 1'000'000;
            system_poll();
        }
        card_step(now);
        files_poll(s_mounted);
        read_excerpt();
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
}  // namespace

const char* store_log_excerpt() {
    ulTaskNotifyTake(pdTRUE, 0);
    s_reader.store(xTaskGetCurrentTaskHandle());
    return ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(3000)) ? s_excerpt : "storage task is busy\n";
}
void store_start() { start_task(task::STORE, store_task); }
}  // namespace dash
