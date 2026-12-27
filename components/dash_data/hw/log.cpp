// Log task: ride log rows at exact times, and the tuning rings, into PSRAM. It never waits for the card.
#include <algorithm>
#include "esp_heap_caps.h"
#include "esp_task_wdt.h"
#include "csv.h"
#include "dash/latency.h"
#include "dash/settings.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "internal.h"

namespace dash {
ByteQueue g_csv_queue, g_tune_queue;
std::atomic<bool> g_take_rows{true};
namespace {
constexpr uint32_t CSV_QUEUE = 256 * 1024, TUNE_QUEUE = 1024 * 1024;   // 30 s at 50 Hz; 25 s of tuning log
constexpr int64_t MARK_US = 60'000'000;
std::atomic<uint32_t> s_rows, s_dropped, s_tune_dropped;
void add(std::atomic<uint32_t>& c, uint32_t n) { c.store(c.load(std::memory_order_relaxed) + n, std::memory_order_relaxed); }

template <uint32_t N>
void drain(Ring<TuneRecord, N>& ring, bool keep) {
    static TuneRecord batch[32];
    for (;;) {
        uint32_t n = 0;
        while (n < 32 && ring.pop(batch[n])) n++;
        if (n && keep && !g_tune_queue.push(batch, n * sizeof(TuneRecord))) add(s_tune_dropped, n);
        if (n < 32) return;
    }
}
void take_row(int64_t t) {
    static RowInput r;
    static char text[CSV_ROW_MAX];
    r.t_us = t;
    g_tach.read(r.tach);
    g_lamps.read(r.lamps);
    g_speed.read(r.speed);
    g_gear.read(r.gear);
    g_attitude.read(r.attitude);
    g_gps.read(r.gps);
    g_power.read(r.power);
    probe(Probe::LogRow, now_us() - t);
    add(g_csv_queue.push(text, uint32_t(csv_row(text, r))) ? s_rows : s_dropped, 1);
}
void log_task(void*) {
    esp_task_wdt_add(nullptr);
    RowClock clock;
    int64_t mark = 0;
    for (;;) {
        esp_task_wdt_reset();
        const bool tune = g_tune_on.load();
        if (!tune) {
            mark = 0;
        } else if (const int64_t now = now_us(); now >= mark) {
            const TuneMark m = tune_mark(now);
            if (g_tune_queue.push(&m, sizeof m)) mark = now + MARK_US;
        }
        drain(g_tune_isr, tune);
        drain(g_tune_rt, tune);

        const int32_t hz = g_take_rows.load(std::memory_order_relaxed) ? g_settings.get().log_hz : 0;
        uint32_t skipped;
        if (const int64_t t = clock.due(now_us(), hz, skipped)) {
            take_row(t);
            add(s_dropped, skipped);
        }
        // Sleep to the next row, but empty the rings at least every 20 ms (the ISR ring holds 128 edges)
        int64_t wait = 20'000;
        if (clock.next_us()) wait = std::clamp<int64_t>(clock.next_us() - now_us(), 1, wait);
        vTaskDelay(TickType_t((wait + 999) / 1000));
    }
}
}  // namespace

LogCounts log_counts() { return {s_rows.load(), s_dropped.load(), s_tune_dropped.load() + g_tune_lost.load()}; }
void log_start() {
    g_csv_queue.init(static_cast<uint8_t*>(heap_caps_malloc(CSV_QUEUE, MALLOC_CAP_SPIRAM)), CSV_QUEUE);
    g_tune_queue.init(static_cast<uint8_t*>(heap_caps_malloc(TUNE_QUEUE, MALLOC_CAP_SPIRAM)), TUNE_QUEUE);
    start_task(task::LOG, log_task);
}
}  // namespace dash
