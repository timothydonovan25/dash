// Shared SPI2 bus of the IMU and the microSD card. IDF sets up pins, clock and mode. The transfers
// themselves use the 64-byte FIFO directly: for a 15-byte IMU read, IDF's driver would add DMA setup, a cache
// sync and (because 15 is not a multiple of a cache line) a malloc.
#include <cstring>
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "hal/spi_ll.h"
#include "dash/parts.h"
#include "dash/pins.h"

namespace dash {
// Not a mutex: with inheritance the storage task would keep the priority of the RT task for as long as it holds any
// other mutex, and FatFs holds one for a whole 16 kB write. GPS and log rows then came up to 9 ms late.
static StaticSemaphore_t s_free_mem;
static SemaphoreHandle_t s_free;
static spi_device_handle_t s_dev;
static spi_dev_t* const HW = SPI_LL_GET_HW(SPI2_HOST);
static uint32_t s_hz;                   // clock now set in the hardware; guarded by the semaphore
static constexpr uint32_t FIFO = 64;

static int s_cs = -1;                   // chip select that is low now

// The driver keeps an overridden clock until the next override (spi_setup_device()). It needs a real byte,
// which no chip may see: so the chip select goes high around it.
static bool set_clock(uint32_t hz) {
    uint8_t b[4] = {0xff, 0xff, 0xff, 0xff};
    spi_transaction_t t{};
    t.length = 8;
    t.tx_buffer = b;
    t.rx_buffer = b;                    // both data phases stay enabled for the transfers below
    t.override_freq_hz = hz;
    if (s_cs >= 0) gpio_set_level(gpio_num_t(s_cs), 1);
    const bool ok = spi_device_polling_transmit(s_dev, &t) == ESP_OK;
    if (s_cs >= 0) gpio_set_level(gpio_num_t(s_cs), 0);
    s_hz = ok ? hz : 0;
    return ok;
}

bool spi_init() {
    s_free = xSemaphoreCreateBinaryStatic(&s_free_mem);
    xSemaphoreGive(s_free);
    // Both chips deselected before the clock can move
    gpio_set_level(gpio_num_t(pin::IMU_CS), 1);
    gpio_set_level(gpio_num_t(pin::SD_CS), 1);
    gpio_config_t g{};
    g.pin_bit_mask = 1ULL << pin::IMU_CS | 1ULL << pin::SD_CS;
    g.mode = GPIO_MODE_OUTPUT;
    if (gpio_config(&g) != ESP_OK) return false;

    spi_bus_config_t b{};
    b.mosi_io_num = pin::SPI_MOSI;
    b.miso_io_num = pin::SPI_MISO;
    b.sclk_io_num = pin::SPI_SCLK;
    b.quadwp_io_num = b.quadhd_io_num = -1;
    b.data4_io_num = b.data5_io_num = b.data6_io_num = b.data7_io_num = -1;
    b.isr_cpu_id = ESP_INTR_CPU_AFFINITY_0;     // never fires: every transfer is polled
    if (spi_bus_initialize(SPI2_HOST, &b, SPI_DMA_DISABLED) != ESP_OK) return false;
    gpio_pullup_en(gpio_num_t(pin::SPI_MISO));  // no card and no IMU driving reads as 0xFF
    spi_device_interface_config_t d{};
    d.mode = 0;
    d.clock_speed_hz = 20'000'000;
    d.spics_io_num = -1;
    d.queue_size = 1;
    if (spi_bus_add_device(SPI2_HOST, &d, &s_dev) != ESP_OK) { s_dev = nullptr; return false; }
    if (spi_device_acquire_bus(s_dev, portMAX_DELAY) != ESP_OK || !set_clock(20'000'000)) {
        s_dev = nullptr;
        return false;
    }
    return true;
}

// 64 bytes at 400 kHz take 1.3 ms. Longer means that the peripheral is stuck: never spin on it.
static bool wait_done() {
    if (spi_ll_usr_is_done(HW)) return true;
    const int64_t limit = esp_timer_get_time() + 3000;
    while (!spi_ll_usr_is_done(HW))
        if (esp_timer_get_time() > limit) return false;
    return true;
}

IRAM_ATTR bool spi_xfer(const void* tx, void* rx, uint32_t bytes, uint32_t hz) {
    if (!s_dev || (hz != s_hz && !set_clock(hz))) return false;
    const uint8_t* out = static_cast<const uint8_t*>(tx);
    uint8_t* in = static_cast<uint8_t*>(rx);
    uint32_t w[FIFO / 4]{};
    while (bytes) {
        const uint32_t n = bytes < FIFO ? bytes : FIFO, words = (n + 3) / 4;
        if (out) { memcpy(w, out, n); out += n; }
        // Without data send 0xFF: an SD card needs MOSI high while it answers. Every time, because the
        // received bytes replace the sent ones in the FIFO.
        for (uint32_t i = 0; i < words; i++) HW->data_buf[i].buf = out ? w[i] : 0xffffffff;
        spi_ll_set_mosi_bitlen(HW, n * 8);
        spi_ll_clear_int_stat(HW);
        spi_ll_apply_config(HW);
        spi_ll_user_start(HW);
        if (!wait_done()) { s_hz = 0; return false; }
        if (in) {
            for (uint32_t i = 0; i < words; i++) w[i] = HW->data_buf[i].buf;
            memcpy(in, w, n);
            in += n;
        }
        bytes -= n;
    }
    return true;
}

SpiGuard::SpiGuard(int cs_pin) : cs_(cs_pin) {
    xSemaphoreTake(s_free, portMAX_DELAY);
    gpio_set_level(gpio_num_t(cs_), 0);
    s_cs = cs_;
}
SpiGuard::~SpiGuard() {
    gpio_set_level(gpio_num_t(cs_), 1);
    s_cs = -1;
    if (cs_ == pin::SD_CS) spi_xfer(nullptr, nullptr, 1, s_hz ? s_hz : 20'000'000);  // the card lets go of MISO after 8 clocks
    xSemaphoreGive(s_free);
}
}  // namespace dash
