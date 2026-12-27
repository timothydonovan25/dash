// Calls between the driver files of this package.
#pragma once
#include <cstdint>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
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
bool sd_check();                         // asks the card for its status
uint32_t sd_errors();

void store_start();                      // store.cpp
void power_start();                      // power.cpp
void console_start();                    // console.cpp
}  // namespace dash
