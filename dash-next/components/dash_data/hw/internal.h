// Calls between the driver files of this package.
#pragma once
#include <atomic>
#include <cstdint>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "byte_queue.h"
#include "dash/tasks.h"

namespace dash {
inline TaskHandle_t start_task(const task::Spec& s, TaskFunction_t f) {
    TaskHandle_t h = nullptr;
    xTaskCreatePinnedToCore(f, s.name, s.stack, nullptr, s.priority, &h, s.core);
    return h;
}
// nvs.cpp. Every function is safe in any task. Nothing here ever erases NVS.
void storage_load();                     // boot: publishes settings and totals
void storage_poll();                     // storage task, 2 Hz: totals topic, saves at a stop, trip resets
bool storage_save_key_off();             // power task: the odometer entry; true = safe
bool storage_get(const char* key, uint64_t& v);   // other values in dn_tot
bool storage_set(const char* key, uint64_t v);

// sd.cpp, storage task only. After sd_mount() the card is the default FatFs drive.
bool sd_card_in();
bool sd_mount();
void sd_unmount();
bool sd_other_card();                    // the last mount found another card than the one before
uint32_t sd_errors();

// log.cpp. Takes rows and tuning records into PSRAM queues; never touches the card.
extern ByteQueue g_csv_queue, g_tune_queue;               // producer: log task, consumer: storage task
extern std::atomic<bool> g_take_rows;                     // false = no card: rows are not made, so not "dropped"
struct LogCounts { uint32_t rows, dropped_rows, tune_dropped; };
LogCounts log_counts();
void log_start();

void system_start();                     // system.cpp: records the reset reason
void system_poll();                      // storage task, 1 Hz

void files_poll(bool mounted);            // files.cpp, storage task: does the waiting CardJob
void store_start();                      // store.cpp
const char* store_log_excerpt();         // console: start and end of the ride log, read back from the card
void power_start();                      // power.cpp
void gps_start();                        // gps.cpp
void console_start();                    // console.cpp
}  // namespace dash
