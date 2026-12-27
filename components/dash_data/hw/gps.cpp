// GPS receiver on UART1.
#include <cstring>
#include "driver/uart.h"
#include "esp_task_wdt.h"
#include "dash/health.h"
#include "dash/latency.h"
#include "dash/parts.h"
#include "dash/pins.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "internal.h"
#include "nmea.h"

namespace dash {
namespace {
constexpr uart_port_t PORT = UART_NUM_1;

bool open_port() {
    uart_config_t c{};
    c.baud_rate = 9600;
    c.data_bits = UART_DATA_8_BITS;
    c.parity = UART_PARITY_DISABLE;
    c.stop_bits = UART_STOP_BITS_1;
    c.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    c.source_clk = UART_SCLK_DEFAULT;
    return uart_driver_install(PORT, 2048, 0, 0, nullptr, 0) == ESP_OK && uart_param_config(PORT, &c) == ESP_OK &&
           uart_set_pin(PORT, pin::GPS_TX, pin::GPS_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) == ESP_OK;
}
void set_baud(uint32_t baud) {
    uart_wait_tx_done(PORT, pdMS_TO_TICKS(100));          // the command that asked for it
    uart_set_baudrate(PORT, baud);
    // Slow: every byte wakes us, because one character of waiting costs 1 ms. Fast: 8 bytes or 0.35 ms of silence.
    uart_set_rx_full_threshold(PORT, baud < GPS_FAST_BAUD ? 1 : 8);
    uart_set_rx_timeout(PORT, 2);
    uart_flush_input(PORT);
}
void gps_task(void*) {
    esp_task_wdt_add(nullptr);
    while (!open_port()) {
        health_set(Dev::Gps, DevState::Fault, Reason::BusError);
        esp_task_wdt_reset();
        uart_driver_delete(PORT);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    static Nmea nmea;
    static GpsLink link;
    int64_t link_us = 0, heard_us = 0;
    uint32_t good = 0;
    for (;;) {
        esp_task_wdt_reset();
        static uint8_t b[128];
        int n = uart_read_bytes(PORT, b, 1, pdMS_TO_TICKS(50));
        int64_t now = now_us();
        if (n == 1) {
            size_t more = 0;
            uart_get_buffered_data_len(PORT, &more);
            if (more > sizeof b - 1) more = sizeof b - 1;
            if (more && (n = uart_read_bytes(PORT, b + 1, uint32_t(more), 0)) > 0) n++;
            else n = 1;
        }
        for (int i = 0; i < n; i++) {
            if (!nmea.byte(char(b[i]), now)) continue;
            g_gps.publish(nmea.state());
            probe(Probe::GpsUse, now_us() - now);
            if (nmea.clock().valid()) g_clock.publish({nmea.clock().offset_us(), true});
            ui_wake();
        }
        if (nmea.expire(now)) {
            g_gps.publish(nmea.state());
            ui_wake();
        }
        if (nmea.good() != good) {
            good = nmea.good();
            heard_us = now;
            health_set(Dev::Gps, DevState::Ok);
        } else if (now - heard_us > 10'000'000) {
            health_set(Dev::Gps, DevState::Fault, heard_us ? Reason::Quiet : Reason::NoReply);
        }
        if (now - link_us < 50'000) continue;
        link_us = now;
        const GpsLink::Action a = link.step(now, good, nmea.state().rate_hz);
        if (a.send) uart_write_bytes(PORT, a.send, strlen(a.send));   // no TX buffer: at most 50 ms at 9600 baud
        if (a.baud) {
            set_baud(a.baud);
            nmea.link_changed(a.baud);
            g_gps.publish(nmea.state());
        }
    }
}
}  // namespace

void gps_start() { start_task(task::GPS, gps_task); }
}  // namespace dash
