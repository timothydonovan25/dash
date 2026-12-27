// ICM-42688-P: 2 kHz data-ready interrupt, one 15-byte read per sample. RT task only, except the interrupt.
// Start-up is a small state machine driven by imu_poll(), so that a missing chip never holds up the RT task.
#include <cstring>
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_rom_sys.h"
#include "dash/health.h"
#include "dash/pins.h"
#include "dash/time.h"
#include "rt_hw.h"

namespace dash {
std::atomic<uint32_t> g_imu_errors, g_imu_missed;
static constexpr uint32_t SPI_HZ = 20'000'000;
enum class Step : uint8_t { Off, Reset, Settle, Run };
static Step s_step;
static int64_t s_due;                        // next action of the start-up, or time of the last good sample
static uint32_t s_seen;                      // s_ready_n of the last sample read
static int s_frozen;
static uint8_t s_last[12];
// Written by the interrupt on this same core: s_ready_n is written last
static volatile int64_t s_ready_us;
static volatile uint32_t s_ready_n;

static IRAM_ATTR void on_ready(void*) {
    s_ready_us = now_us();
    s_ready_n = s_ready_n + 1;
    BaseType_t woken = pdFALSE;
    xTaskNotifyFromISR(g_rt_task, WAKE_IMU, eSetBits, &woken);
    if (woken) portYIELD_FROM_ISR();
}
static bool write_reg(uint8_t reg, uint8_t v) {
    const uint8_t b[2] = {reg, v};
    SpiGuard g(pin::IMU_CS);
    return spi_xfer(b, nullptr, 2, SPI_HZ);
}
static int read_reg(uint8_t reg) {
    uint8_t b[2] = {uint8_t(reg | 0x80), 0xff};
    SpiGuard g(pin::IMU_CS);
    return spi_xfer(b, b, 2, SPI_HZ) ? b[1] : -1;
}
static void fail(Reason why, int64_t now) {
    if (s_step == Step::Run) g_imu_errors.fetch_add(1, std::memory_order_relaxed);
    gpio_intr_disable(gpio_num_t(pin::IMU_INT1));
    s_step = Step::Off;
    s_due = now + 1'000'000;
    health_set(Dev::Imu, DevState::Fault, why);
}
void imu_init() {
    gpio_config_t g{};
    g.pin_bit_mask = 1ULL << pin::IMU_INT1;
    g.mode = GPIO_MODE_INPUT;
    g.pull_down_en = GPIO_PULLDOWN_ENABLE;
    g.intr_type = GPIO_INTR_POSEDGE;
    bool ok = gpio_config(&g) == ESP_OK;
    gpio_intr_disable(gpio_num_t(pin::IMU_INT1));
    // First caller wins; the display's TE handler shares it
    const esp_err_t e = gpio_install_isr_service(ESP_INTR_FLAG_LEVEL3);
    ok = ok && (e == ESP_OK || e == ESP_ERR_INVALID_STATE);
    ok = ok && gpio_isr_handler_add(gpio_num_t(pin::IMU_INT1), on_ready, nullptr) == ESP_OK;
    if (!ok) {
        s_due = INT64_MAX;                            // no interrupt: retries cannot help
        health_set(Dev::Imu, DevState::Fault, Reason::BusError);
    }
}
bool imu_poll(int64_t now) {
    if (s_step != Step::Run && now < s_due) return false;
    switch (s_step) {
    case Step::Off:
        write_reg(0x4c, 0x33);                        // I2C side off first: card traffic could wake it up
        write_reg(0x76, 0x00);                        // register bank 0
        write_reg(0x11, 0x01);                        // software reset
        s_step = Step::Reset;
        s_due = now + 2'000;
        break;
    case Step::Reset: {
        write_reg(0x4c, 0x33);
        const int id = read_reg(0x75);
        if (id != 0x47) { fail(id <= 0 || id == 0xff ? Reason::NoReply : Reason::WrongId, now); break; }
        write_reg(0x14, 0x03);                        // INT1: pulse, push-pull, active high
        write_reg(0x64, 0x00);                        // INT_ASYNC_RESET = 0, as section 12.6 demands
        write_reg(0x65, 0x08);                        // data ready -> INT1
        write_reg(0x4f, 0x05);                        // gyro 2000 dps, 2 kHz
        write_reg(0x50, 0x05);                        // accelerometer 16 g, 2 kHz
        write_reg(0x52, 0x11);                        // bandwidth ODR/4: 500 Hz
        if (read_reg(0x4f) != 0x05 || read_reg(0x50) != 0x05) { fail(Reason::BadData, now); break; }
        write_reg(0x4e, 0x0f);                        // both sensors on, low noise
        esp_rom_delay_us(200);                        // no register writes in this time
        s_step = Step::Settle;
        s_due = now + 50'000;                         // the gyro needs 45 ms
        break;
    }
    case Step::Settle:
        s_seen = s_ready_n;
        s_frozen = 0;
        s_due = now;
        s_step = Step::Run;
        gpio_intr_enable(gpio_num_t(pin::IMU_INT1));
        break;
    case Step::Run:
        if (now - s_due > 20'000) fail(Reason::Timeout, now);
        break;
    }
    return s_step == Step::Run;
}
bool imu_read(ImuSample& out) {
    if (s_step != Step::Run || s_ready_n == s_seen) return false;
    uint8_t b[15];
    memset(b, 0xff, sizeof b);
    b[0] = 0x1d | 0x80;                               // temperature, accelerometer, gyro
    uint32_t n;
    bool ok;
    {
        SpiGuard g(pin::IMU_CS);
        // Inside the guard: after a wait for the card this names the sample that the read will return
        do { n = s_ready_n; out.t_us = s_ready_us; } while (n != s_ready_n);
        ok = spi_xfer(b, b, sizeof b, SPI_HZ);
    }
    if (n - s_seen > 1) g_imu_missed.fetch_add(n - s_seen - 1, std::memory_order_relaxed);
    s_seen = n;
    if (!ok) { fail(Reason::BusError, out.t_us); return false; }
    // Real samples always carry noise. 25 equal ones mean a chip or a bus that no longer works
    s_frozen = memcmp(s_last, b + 3, sizeof s_last) ? 0 : s_frozen + 1;
    memcpy(s_last, b + 3, sizeof s_last);
    if (s_frozen >= 25) { fail(Reason::BadData, out.t_us); return false; }
    auto be = [&](int i) { return int16_t(b[i] << 8 | b[i + 1]); };
    out.temp = be(1);
    for (int i = 0; i < 3; i++) { out.raw.acc[i] = be(3 + 2 * i); out.raw.gyro[i] = be(9 + 2 * i); }
    s_due = out.t_us;
    health_set(Dev::Imu, DevState::Ok);
    return true;
}
}  // namespace dash
