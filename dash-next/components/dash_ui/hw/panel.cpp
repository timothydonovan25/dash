#include "panel.h"
#include <algorithm>
#include <atomic>
#include "dash/latency.h"
#include "dash/pins.h"
#include "dash/time.h"
#include "driver/gpio.h"
#include "driver/gpio_etm.h"
#include "driver/gptimer.h"
#include "driver/gptimer_etm.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_etm.h"
#include "esp_heap_caps.h"
#include "esp_lcd_io_i80.h"
#include "esp_lcd_panel_io.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "scan.h"

namespace dash {
static const char* const TAG = "panel";
static esp_lcd_panel_io_handle_t s_io;
static Color* s_buf[2];
static int s_next;
static SemaphoreHandle_t s_free;                       // strip buffers not on the bus
static int64_t s_awake_us;
static uint32_t s_sent;                                // strips queued; the interrupt counts the finished ones
static DRAM_ATTR uint32_t s_done;
static DRAM_ATTR std::atomic<uint32_t> s_frame_start{0}, s_frame_last{0};   // low half of now_us(); strip number

// Values for IPS panels from atanisoft/esp_lcd_ili9488 1.1.1.
// SPDX-FileCopyrightText: 2022 atanisoft (github.com/atanisoft)
// SPDX-License-Identifier: MIT
struct InitCmd { uint8_t cmd, n, data[15]; };
static const InitCmd ILI9488[] = {
    {0xC0, 2, {0x0F, 0x0F}},                           // power
    {0xC1, 1, {0x41}},
    {0xC2, 1, {0x22}},
    {0xC5, 3, {0x00, 0x53, 0x80}},                     // VCOM
    {0x36, 1, {0x08}},                                 // BGR, no swap_xy: rows run along the rider's x (DESIGN 2.3)
    {0x3A, 1, {0x55}},                                 // RGB565
    {0xB1, 1, {0xA0}},                                 // 60 Hz
    {0xB4, 1, {0x02}},
    {0xB6, 3, {0x02, 0x22, 0x3B}},
    {0xB7, 1, {0xC6}},
    {0xF7, 4, {0xA9, 0x51, 0x2C, 0x82}},
    {0xE0, 15, {0x00, 0x08, 0x0C, 0x02, 0x0E, 0x04, 0x30, 0x45, 0x47, 0x04, 0x0C, 0x0A, 0x2E, 0x34, 0x0F}},
    {0xE1, 15, {0x00, 0x11, 0x0D, 0x01, 0x0F, 0x05, 0x39, 0x36, 0x51, 0x06, 0x0F, 0x0D, 0x33, 0x37, 0x0F}},
    {0x21, 0, {}},                                     // inversion on: IPS
};
// The manufacturer's values (hardware/UEED035HV-panel.md), plus MADCTL.
static const InitCmd ST7365[] = {
    {0xF0, 1, {0xC3}}, {0xF0, 1, {0x96}},              // open the extended commands
    // Same picture position as the ILI9488. If it is upside down use 0xD8: both mirrors, and ML so that
    // the refresh turns round with them and the scan maths still holds.
    {0x36, 1, {0x08}},
    {0x3A, 1, {0x55}},
    {0xB4, 1, {0x01}},
    {0xB7, 1, {0xC6}},
    {0xC0, 2, {0x80, 0x04}},
    {0xC1, 1, {0x13}},
    {0xC5, 1, {0xA7}}, {0xC5, 1, {0x16}},
    {0xE8, 8, {0x40, 0x8A, 0x00, 0x00, 0x29, 0x19, 0xA5, 0x33}},
    {0xE0, 14, {0xF0, 0x19, 0x20, 0x10, 0x11, 0x0A, 0x46, 0x44, 0x57, 0x09, 0x1A, 0x1B, 0x2A, 0x2D}},
    {0xE1, 14, {0xF0, 0x12, 0x1A, 0x0A, 0x0C, 0x18, 0x45, 0x44, 0x56, 0x3F, 0x15, 0x11, 0x24, 0x26}},
    {0xF0, 1, {0x3C}}, {0xF0, 1, {0x69}},              // close them
    {0x21, 0, {}},
};
// Pixel clock = 80 MHz / clock_div, exactly; there is nothing in between.
// 8 = 10 MHz, 7 = 11.43, 6 = 13.33, 5 = 16, 4 = 20, 3 = 26.67. Below 10 MHz a full redraw tears.
static constexpr int ST7365_CLOCK_DIV = 6;             // commands arrive right even at 2 (BOARD.md); pixels: step down until the picture speckles
static constexpr int ILI9488_CLOCK_DIV = 3;
struct Panel { const char* name; int wr, dc, clock_div, lines, blank; const InitCmd* init; int n; };   // lines, blank: ScanClock
static const Panel PANEL[] = {
    // 483 and 3 are measured with TEON mode 1, which pulses once per line
    {"ST7365", pin::LCD_DC, pin::LCD_WR, ST7365_CLOCK_DIV, 483, 3, ST7365, sizeof ST7365 / sizeof *ST7365},   // WR and DC swapped
    {"ILI9488", pin::LCD_WR, pin::LCD_DC, ILI9488_CLOCK_DIV, 504, 24, ILI9488, sizeof ILI9488 / sizeof *ILI9488},
};
static const Panel* s_panel = &PANEL[0];
static bool s_te_seen;
static esp_lcd_i80_bus_handle_t s_bus;
static int64_t s_bus_free_us;                          // computed end of the strips already queued
static constexpr int RENDER_US = 500;                  // one strip and the window commands; to be measured
static int32_t px_ns() { return 25 * s_panel->clock_div; }
static constexpr int SLPOUT = 0x11, TEOFF = 0x34, TEON = 0x35, DISPON = 0x29, CASET = 0x2A, PASET = 0x2B, RAMWR = 0x2C, RAMWRC = 0x3C;

// ---- TE: the edge stores a free-running timer in hardware (ETM). No interrupt, no jitter, and no
// claim on the GPIO interrupt service, which the IMU needs at a higher level.
static gptimer_handle_t s_te_timer;
static int64_t s_te_offset_us;                         // now_us() - timer count; both run from the same crystal
static uint64_t s_te_none;                             // the count left by our own calibration, not an edge
static ScanClock s_scan;

static esp_err_t te_start() {
    gptimer_config_t tc = {};
    tc.clk_src = GPTIMER_CLK_SRC_DEFAULT;
    tc.direction = GPTIMER_COUNT_UP;
    tc.resolution_hz = 1'000'000;
    gptimer_handle_t timer;
    ESP_RETURN_ON_ERROR(gptimer_new_timer(&tc, &timer), TAG, "TE timer");
    ESP_RETURN_ON_ERROR(gptimer_enable(timer), TAG, "TE timer");
    ESP_RETURN_ON_ERROR(gptimer_start(timer), TAG, "TE timer");

    gpio_config_t gc = {};
    gc.pin_bit_mask = 1ULL << pin::LCD_TE;
    gc.mode = GPIO_MODE_INPUT;
    ESP_RETURN_ON_ERROR(gpio_config(&gc), TAG, "TE pin");
    esp_etm_event_handle_t edge;
    esp_etm_task_handle_t capture;
    esp_etm_channel_handle_t link;
    gpio_etm_event_config_t ec = {};
    ec.edge = GPIO_ETM_EVENT_EDGE_POS;
    ESP_RETURN_ON_ERROR(gpio_new_etm_event(&ec, &edge), TAG, "TE event");
    ESP_RETURN_ON_ERROR(gpio_etm_event_bind_gpio(edge, pin::LCD_TE), TAG, "TE event");
    gptimer_etm_task_config_t kc = {};
    kc.task_type = GPTIMER_ETM_TASK_CAPTURE;
    ESP_RETURN_ON_ERROR(gptimer_new_etm_task(timer, &kc, &capture), TAG, "TE capture");
    esp_etm_channel_config_t cc = {};
    ESP_RETURN_ON_ERROR(esp_etm_new_channel(&cc, &link), TAG, "TE link");

    // Only here may the count be read directly: that read overwrites the captured value.
    ESP_RETURN_ON_ERROR(gptimer_get_raw_count(timer, &s_te_none), TAG, "TE timer");
    s_te_offset_us = now_us() - int64_t(s_te_none);
    ESP_RETURN_ON_ERROR(esp_etm_channel_connect(link, edge, capture), TAG, "TE link");
    ESP_RETURN_ON_ERROR(esp_etm_channel_enable(link), TAG, "TE link");
    s_te_timer = timer;
    return ESP_OK;
}
static uint64_t te_count() {
    uint64_t count = s_te_none;
    if (s_te_timer) gptimer_get_captured_count(s_te_timer, &count);
    return count;
}
int panel_start_row(const Rect& r) {
    const uint64_t count = te_count();
    if (count != s_te_none) s_scan.te(int64_t(count) + s_te_offset_us);
    return start_row(s_scan, r, std::max(now_us() + RENDER_US, s_bus_free_us), px_ns());
}
static bool te_within(int ms) {
    const uint64_t before = te_count();
    for (const int64_t end = now_us() + ms * 1000; now_us() < end;) {
        if (te_count() != before) return true;
        vTaskDelay(1);
    }
    return te_count() != before;
}

// ---- Bus ----
static IRAM_ATTR bool strip_done(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void*) {
    if (++s_done == s_frame_last.load(std::memory_order_acquire))
        probe(Probe::FullScreen, uint32_t(now_us()) - s_frame_start.load(std::memory_order_relaxed));
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_free, &woken);
    return woken == pdTRUE;
}
void panel_time_frame(bool start) {
    if (start) {
        s_frame_last.store(0, std::memory_order_relaxed);    // an interrupted frame is not measured
        s_frame_start.store(uint32_t(now_us()), std::memory_order_relaxed);
    } else {
        s_frame_last.store(s_sent + 1, std::memory_order_release);
    }
}

static void bus_stop() {
    if (s_io) esp_lcd_panel_io_del(s_io);
    if (s_bus) esp_lcd_del_i80_bus(s_bus);
    s_io = nullptr, s_bus = nullptr;
}
static esp_err_t bus_start() {
    esp_lcd_i80_bus_config_t bc = {};
    bc.clk_src = LCD_CLK_SRC_PLL160M;
    bc.dc_gpio_num = gpio_num_t(s_panel->dc);
    bc.wr_gpio_num = gpio_num_t(s_panel->wr);
    for (int i = 0; i < 8; i++) bc.data_gpio_nums[i] = gpio_num_t(pin::LCD_D[i]);
    bc.bus_width = 8;
    bc.max_transfer_bytes = STRIP_PX * sizeof(Color);
    bc.dma_burst_size = 64;
    ESP_RETURN_ON_ERROR(esp_lcd_new_i80_bus(&bc, &s_bus), TAG, "bus");

    esp_lcd_panel_io_i80_config_t ic = {};
    ic.cs_gpio_num = gpio_num_t(pin::LCD_CS);
    ic.pclk_hz = uint32_t(80'000'000 / s_panel->clock_div);  // the driver divides 80 MHz by this and cuts
    ic.trans_queue_depth = 2;
    ic.on_color_trans_done = strip_done;
    ic.lcd_cmd_bits = 8;
    ic.lcd_param_bits = 8;
    ic.dc_levels.dc_data_level = 1;
    ic.flags.swap_color_bytes = 1;
    return esp_lcd_new_panel_io_i80(s_bus, &ic, &s_io);
}
static esp_err_t cmd(int c, const void* data = nullptr, size_t n = 0) { return esp_lcd_panel_io_tx_param(s_io, c, data, n); }
static void wait_ms(int ms) { vTaskDelay(pdMS_TO_TICKS(ms) + 1); }

static bool use(const Panel& p) {
    bus_stop();                                             // also after a failed try
    s_panel = &p;
    s_scan = ScanClock(p.lines, p.blank);
    return bus_start() == ESP_OK;
}
static bool tear_on() {
    const uint8_t blanking_only = 0;
    return cmd(TEON, &blanking_only, 1) == ESP_OK;
}
static bool send_init() {
    for (int i = 0; i < s_panel->n; i++)
        if (cmd(s_panel->init[i].cmd, s_panel->init[i].data, s_panel->init[i].n) != ESP_OK) return false;
    return true;
}
// Only the right wiring can switch the TE pulses. They may still be on from before the restart: so also off.
static bool awake_on(const Panel& p) {
    return use(p) && tear_on() && te_within(20) && cmd(TEOFF) == ESP_OK && (wait_ms(1), !te_within(20)) && tear_on();
}
// Resets and wakes the panel through the wiring of `p`. False = the driver failed, not the panel.
// The values are accepted 5 ms after SLPOUT (measured with B1h), the first TE pulse comes after ~100 ms.
static uint64_t s_te_before;
static bool wake(const Panel& p, int reset_ms) {
    if (!use(p)) return false;
    gpio_set_level(gpio_num_t(pin::LCD_RST), 0);
    esp_rom_delay_us(20);                                   // reset pulse, 10 us minimum
    gpio_set_level(gpio_num_t(pin::LCD_RST), 1);
    wait_ms(reset_ms);
    if (cmd(SLPOUT) != ESP_OK) return false;
    s_awake_us = now_us() + 120'000;
    wait_ms(5);
    s_te_before = te_count();
    return tear_on() && send_init();
}

bool panel_start() {
    gpio_set_level(gpio_num_t(pin::LCD_RST), 1);            // before it is an output: no reset by accident
    gpio_config_t gc = {};
    gc.pin_bit_mask = 1ULL << pin::LCD_RST;
    gc.mode = GPIO_MODE_OUTPUT;
    if (gpio_config(&gc) != ESP_OK) return false;
    if (!s_free && !(s_free = xSemaphoreCreateCounting(2, 2))) return false;
    if (!s_te_timer && te_start() != ESP_OK) ESP_LOGW(TAG, "no TE: panel guessed, full redraws may tear");

    // After a restart the panel is usually still awake: then no reset, which would cost 240 ms.
    const bool cold = esp_reset_reason() == ESP_RST_POWERON;
    for (const Panel& p : PANEL)
        if (!cold && !s_te_seen && awake_on(p)) s_te_seen = true, s_awake_us = now_us();
    // Else guess the first panel and draw. panel_confirm() looks for its TE pulses when it is awake.
    // One that was awake needs 120 ms from reset to SLPOUT (ILI9488 table 39).
    if (s_te_seen ? !send_init() : !wake(PANEL[0], cold ? 5 : 120)) return false;
    for (Color*& b : s_buf)
        if (!b && !(b = static_cast<Color*>(esp_lcd_i80_alloc_draw_buffer(s_io, STRIP_PX * sizeof(Color), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA))))
            return false;
    return true;
}
bool panel_confirm() {
    static bool guessed;
    if (s_te_seen || guessed) return true;
    if (te_count() != s_te_before || te_within(20)) return s_te_seen = true;
    if (wake(PANEL[1], 5) && te_within(140)) s_te_seen = true;
    else guessed = true, wake(PANEL[0], 5);                 // no answer from either: still show a picture
    return false;
}
const char* panel_name() { return s_te_seen ? s_panel->name : "ST7365 (guess, no TE)"; }
int64_t panel_awake_us() { return s_awake_us; }
void panel_show() { cmd(DISPON); }                          // tx_param first waits until the queue is empty

Color* panel_buffer() {
    xSemaphoreTake(s_free, portMAX_DELAY);                  // one strip at most; the task watchdog covers a dead bus
    return s_buf[s_next];
}
void panel_send(const Rect& strip, bool new_window, const Rect& w) {
    if (new_window) {
        const auto area = [](int c, int a, int b) {
            const uint8_t d[] = {uint8_t(a >> 8), uint8_t(a), uint8_t(b >> 8), uint8_t(b)};
            cmd(c, d, 4);
        };
        area(CASET, w.y0, w.y1 - 1);
        area(PASET, SCREEN_W - w.x1, SCREEN_W - 1 - w.x0);
    }
    esp_lcd_panel_io_tx_color(s_io, new_window ? RAMWR : RAMWRC, s_buf[s_next], size_t(strip.area()) * sizeof(Color));
    s_bus_free_us = std::max(now_us(), s_bus_free_us) + strip.area() * px_ns() / 1000;
    s_next ^= 1;
    s_sent++;
}
}  // namespace dash
