// Button pod: MCP23017 on I2C1 at 100 kHz, polled at 1 kHz from its own task. DESIGN 2.2.
// The register pointer rests on GPIOA, so a plain two-byte read gives port A, then B, and rests on A again.
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "buttons.h"
#include "dash/health.h"
#include "dash/latency.h"
#include "dash/pins.h"
#include "dash/tasks.h"
#include "dash/time.h"
#include "rt_hw.h"

namespace dash {
std::atomic<uint32_t> g_pod_errors, g_pod_resets;
static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_dev;
static TaskHandle_t s_task;
static constexpr int TIMEOUT_MS = 5;

// Test button: index in bits 0-2, milliseconds from bit 3; 0 = no order
static std::atomic<uint32_t> s_test;
static uint8_t s_test_mask;
static int64_t s_test_until;

static bool chip_init() {
    // 05h is IOCON if a former program left BANK = 1 (then this clears it), else an interrupt enable
    static constexpr uint8_t SETUP[][3] = {
        {0x05, 0x00, 0},                   // length 2
        {0x0a, 0x20, 0},                   // length 2: IOCON, SEQOP = 1: pointer toggles inside a pair
        {0x00, 0xff, 0xff},                // all inputs
        {0x02, 0x00, Buttons::IPOL_B},
        {0x04, 0x00, 0x00},                // no interrupts
        {0x0c, 0xff, 0xff},                // pull-ups
    };
    for (int i = 0; i < 6; i++)
        if (i2c_master_transmit(s_dev, SETUP[i], i < 2 ? 2 : 3, TIMEOUT_MS) != ESP_OK) return false;
    const uint8_t gpio_a = 0x12;
    return i2c_master_transmit(s_dev, &gpio_a, 1, TIMEOUT_MS) == ESP_OK;
}
static bool bus_init() {
    i2c_master_bus_config_t b{};
    b.i2c_port = I2C_NUM_1;
    b.sda_io_num = gpio_num_t(pin::POD_SDA);
    b.scl_io_num = gpio_num_t(pin::POD_SCL);
    b.clk_source = I2C_CLK_SRC_DEFAULT;
    b.glitch_ignore_cnt = 7;
    b.flags.enable_internal_pullup = true;
    if (i2c_new_master_bus(&b, &s_bus) != ESP_OK) return false;
    i2c_device_config_t d{};
    d.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    d.device_address = i2c_addr::POD;
    d.scl_speed_hz = 100'000;
    return i2c_master_bus_add_device(s_bus, &d, &s_dev) == ESP_OK;
}
static uint8_t test_mask(int64_t now) {
    if (const uint32_t o = s_test.exchange(0, std::memory_order_relaxed)) {
        s_test_mask = uint8_t(1u << (o & 7));
        s_test_until = now + int64_t(o >> 3) * 1000;
    }
    return now < s_test_until ? s_test_mask : 0;
}

static void pod_task(void*) {
    esp_log_level_set("i2c.master", ESP_LOG_NONE);    // a missing pod is a health state, not a log line
    static Buttons buttons;
    const bool bus = bus_init();
    if (!bus) health_set(Dev::Pod, DevState::Fault, Reason::BusError);
    bool up = false, seen = false;
    int bad = 0;                                       // failed reads in a row
    Reason why = Reason::NoReply;
    int64_t retry_at = 0, last_sample = 0;
    TickType_t wake = xTaskGetTickCount();

    // False = no sound sample. test = also true without a pod
    auto read = [&](uint8_t& down, int64_t& t) {
        t = now_us();
        const uint8_t test = test_mask(t);
        down = test;
        if (up) {
            uint8_t ab[2], d = 0;
            if (i2c_master_receive(s_dev, ab, 2, TIMEOUT_MS) != ESP_OK) {
                g_pod_errors.fetch_add(1, std::memory_order_relaxed);
                why = Reason::NoReply;
                bad++;
            } else if (!Buttons::decode(ab[0], ab[1], d)) {
                g_pod_resets.fetch_add(1, std::memory_order_relaxed);
                chip_init();
                why = Reason::BadData;
                bad++;
            } else {
                bad = 0;
                down |= d;
                return true;
            }
            if (bad >= 5) {
                up = false;
                buttons.lost();
                i2c_master_bus_reset(s_bus);
                retry_at = now_us() + 1'000'000;
                health_set(Dev::Pod, DevState::Fault, why);
            }
            return false;
        }
        return true;                                   // the test button alone
    };
    auto handle = [&](uint8_t down, int64_t t) {
        const Buttons::Events ev = buttons.sample(down, t);
        for (int i = 0; i < ev.n; i++) {
            ui_button(ev.e[i]);
            if (ev.e[i].action == ButtonAction::Press) probe(Probe::ButtonAccept, now_us() - ev.e[i].t_us);
        }
    };
    int64_t idle_after = 0;                            // without a pod: poll only while a test button acts
    esp_task_wdt_add(nullptr);
    for (;;) {
        esp_task_wdt_reset();
        if (up || now_us() < idle_after) {
            if (xTaskDelayUntil(&wake, 1) == pdFALSE) wake = xTaskGetTickCount();   // late: no burst to catch up
        } else {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
            wake = xTaskGetTickCount();
            last_sample = 0;
            if (s_test.load(std::memory_order_relaxed)) idle_after = INT64_MAX;
        }
        if (!up && bus && now_us() >= retry_at) {
            up = chip_init();
            bad = 0;
            retry_at = now_us() + 1'000'000;
            if (up) {
                seen = true;
                buttons.lost();
            } else {
                health_set(Dev::Pod, seen ? DevState::Fault : DevState::Absent, Reason::NoReply);
            }
        }
        uint8_t down;
        int64_t t;
        if (!read(down, t)) continue;
        if (last_sample) probe(Probe::PodPeriod, t - last_sample);
        last_sample = t;
        handle(down, t);
        if (buttons.wants_confirm() && read(down, t)) handle(down, t);
        if (up) health_set(Dev::Pod, buttons.stuck() ? DevState::Fault : DevState::Ok, buttons.stuck() ? Reason::Stuck : Reason::None);
        if (idle_after == INT64_MAX && t > s_test_until + 50'000) idle_after = 0;
    }
}
void pod_start() {
    xTaskCreatePinnedToCore(pod_task, task::POD.name, task::POD.stack, nullptr, task::POD.priority, &s_task, task::POD.core);
}
void rt_test_button(Button b, uint32_t hold_ms) {
    if (hold_ms < 1) hold_ms = 1;
    if (hold_ms > 60'000) hold_ms = 60'000;
    s_test.store(uint32_t(b) | hold_ms << 3, std::memory_order_relaxed);
    if (s_task) xTaskNotifyGive(s_task);
}
}  // namespace dash
