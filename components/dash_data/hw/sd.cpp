// SD card on the bus shared with the IMU, and the disk functions of FatFs. Storage task only.
#include <atomic>
#include <cstring>
#include <optional>
#include "diskio_impl.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_rom_sys.h"
#include "esp_task_wdt.h"
#include "ff.h"
#include "dash/latency.h"
#include "dash/parts.h"
#include "dash/pins.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "internal.h"
#include "sd_proto.h"
#include "sector_cache.h"

namespace dash {
namespace {
struct Bus final : SdBus {
    std::optional<SpiGuard> guard;
    uint32_t hz = 400'000;
    int64_t since = 0;
    // Without inheritance (spi_bus.cpp) other tasks of this core could stop us while the IMU waits: rise for each hold.
    void select() override {
        vTaskPrioritySet(nullptr, task::POWER.priority - 1);
        guard.emplace(pin::SD_CS);
        since = now_us();
    }
    void release() override {
        guard.reset();
        probe(Probe::SpiHold, now_us() - since);
        // Time for the IMU task to wake and take the bus. Without it this task could take it straight back.
        esp_rom_delay_us(10);
        vTaskPrioritySet(nullptr, task::STORE.priority);
    }
    bool xfer(const uint8_t* tx, uint8_t* rx, uint32_t n) override { return spi_xfer(tx, rx, n, hz); }
    void wake_clocks() override {
        SpiGuard g(pin::SD_CS);
        spi_xfer(nullptr, nullptr, 1, 400'000);           // sets the clock
        gpio_set_level(gpio_num_t(pin::SD_CS), 1);
        spi_xfer(nullptr, nullptr, 10, 400'000);
    }
    void set_fast(bool fast) override { hz = fast ? 20'000'000 : 400'000; }
    void sleep_ms(uint32_t ms) override {
        vTaskDelay(pdMS_TO_TICKS(ms));
        esp_task_wdt_reset();                             // every wait of the protocol has its own limit
    }
    int64_t time_us() override { return now_us(); }
    void wait_supply() override {
        while (g_supply_failing.load(std::memory_order_relaxed)) vTaskDelay(1);   // at most KeyOff::GIVE_UP_MS
    }
    void busy_was(int64_t us) override { probe(Probe::SdBusy, us); }
};
Bus s_bus;
SdCard s_card(s_bus);
FATFS* s_fs;
SectorCache* s_cache;
BYTE s_drive = FF_DRV_NOT_USED;
bool s_ready;
uint32_t s_errors;

DRESULT done(SdError e) {
    esp_task_wdt_reset();                                 // a scan of a large FAT is thousands of quick reads
    if (e == SdError::None) return RES_OK;
    s_errors++;
    return RES_ERROR;
}
DSTATUS d_status(BYTE) { return s_ready ? 0 : STA_NOINIT; }
DRESULT d_read(BYTE, BYTE* b, uint32_t at, UINT n) {
    if (!s_ready) return RES_NOTRDY;
    if (n > 1) return done(s_card.read(at, b, n));        // file data
    if (const uint8_t* have = s_cache->find(at)) return memcpy(b, have, 512), RES_OK;
    const DRESULT r = done(s_card.read(at, b, 1));
    if (r == RES_OK) s_cache->keep(at, b);
    return r;
}
DRESULT d_write(BYTE, const BYTE* b, uint32_t at, UINT n) {
    if (!s_ready) return RES_NOTRDY;
    const DRESULT r = done(s_card.write(at, b, n));
    s_cache->written(at, b, n, r == RES_OK);
    return r;
}
DRESULT d_ioctl(BYTE, BYTE cmd, void* p) {
    switch (cmd) {
        case CTRL_SYNC: return s_ready ? RES_OK : RES_NOTRDY;   // a write returns when the card has finished
        case GET_SECTOR_COUNT: *static_cast<LBA_t*>(p) = s_card.sectors(); return RES_OK;
        case GET_SECTOR_SIZE: *static_cast<WORD*>(p) = 512; return RES_OK;
        case GET_BLOCK_SIZE: *static_cast<DWORD*>(p) = 1; return RES_OK;
        default: return RES_PARERR;
    }
}
}  // namespace

bool sd_card_in() {
    static bool ready;
    if (!ready) {
        gpio_config_t g{};
        g.pin_bit_mask = 1ULL << pin::SD_DETECT;
        g.mode = GPIO_MODE_INPUT;
        g.pull_up_en = GPIO_PULLUP_ENABLE;
        ready = gpio_config(&g) == ESP_OK;
        esp_rom_delay_us(50);
    }
    return gpio_get_level(gpio_num_t(pin::SD_DETECT)) == 0;
}
bool sd_mount() {
    if (s_drive == FF_DRV_NOT_USED) {
        if (!s_fs) s_fs = static_cast<FATFS*>(heap_caps_calloc(1, sizeof(FATFS), MALLOC_CAP_SPIRAM));
        if (!s_cache) s_cache = static_cast<SectorCache*>(heap_caps_calloc(1, sizeof(SectorCache), MALLOC_CAP_SPIRAM));
        BYTE d;
        if (!s_fs || !s_cache || ff_diskio_get_drive(&d) != ESP_OK) return false;
        static const ff_diskio_impl_t impl{d_status, d_status, d_read, d_write, d_ioctl};
        ff_diskio_register(d, &impl);
        s_drive = d;                                      // the first free drive: 0, the default drive of FatFs paths
    }
    s_cache->clear();                                     // it may be another card
    const SdError e = s_card.init();
    s_ready = e == SdError::None;
    if (!s_ready) {
        s_errors++;
        return false;
    }
    if (f_mount(s_fs, "", 1) == FR_OK) return true;
    sd_unmount();
    return false;
}
void sd_unmount() {
    f_mount(nullptr, "", 0);
    s_ready = false;
}
bool sd_other_card() { return s_card.other_card(); }
uint32_t sd_errors() { return s_errors; }
}  // namespace dash
