// K-line adapter bench test: how fast can the ECU serve table 0x15?
// Wakes the ECU, then reads table 0x15 for 5 s at each target rate, rising
// step by step, and prints achieved rate, failures and round-trip time.
// Pins from kline-adapter/gen_sch.py; RX is IO21 on the board as built.
#include <stdio.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define PIN_TX   GPIO_NUM_20  // KL_TX  -> TLIN1029 TXD
#define PIN_RX   GPIO_NUM_21  // KL_RX  <- TLIN1029 RXD
#define PIN_EN   GPIO_NUM_1   // KL_TRX_EN -> TLIN1029 EN
#define PIN_WAKE GPIO_NUM_22  // KL_WAKE -> Q1 gate; high pulls K low
#define KL_UART  UART_NUM_1
#define BAUD     10400

static const uint8_t wake[] = {0xFE, 0x04, 0x72, 0x8C};
static const uint8_t init[] = {0x72, 0x05, 0x00, 0xF0, 0x99};
static const uint8_t t15[]  = {0x72, 0x05, 0x71, 0x15, 0x03};
#define T15_REPLY 26  // 02 1A 71 15, 21 data bytes, checksum
static uint8_t buf[64];

// Honda frames: every byte sums to 0 mod 256.
static uint8_t sum(const uint8_t* p, int n) { uint8_t s = 0; while (n--) s += *p++; return s; }

// Timing found by the sweep: K low 70 ms, high 130 ms, wake msg, init within 20 ms.
static bool ecu_init(void) {
    gpio_set_level(PIN_WAKE, 1);
    vTaskDelay(pdMS_TO_TICKS(70));
    gpio_set_level(PIN_WAKE, 0);
    vTaskDelay(pdMS_TO_TICKS(130));
    uart_flush_input(KL_UART);
    uart_write_bytes(KL_UART, wake, sizeof wake);
    uart_wait_tx_done(KL_UART, pdMS_TO_TICKS(50));
    vTaskDelay(pdMS_TO_TICKS(20));
    uart_flush_input(KL_UART);
    uart_write_bytes(KL_UART, init, sizeof init);
    int got = uart_read_bytes(KL_UART, buf, sizeof init + 4, pdMS_TO_TICKS(150));
    return got == sizeof init + 4 && buf[5] == 0x02 && sum(buf + 5, 4) == 0;
}

// One table 0x15 read. Returns the round trip in µs, or -1 on a failure.
static int64_t read_t15(void) {
    const int want = sizeof t15 + T15_REPLY;  // our echo, then the reply
    uart_flush_input(KL_UART);
    int64_t t0 = esp_timer_get_time();
    uart_write_bytes(KL_UART, t15, sizeof t15);
    int got = uart_read_bytes(KL_UART, buf, want, pdMS_TO_TICKS(100));
    int64_t dt = esp_timer_get_time() - t0;
    if (got != want || memcmp(buf, t15, sizeof t15) != 0) return -1;
    const uint8_t* r = buf + sizeof t15;
    if (r[0] != 0x02 || r[1] != T15_REPLY || r[3] != 0x15 || sum(r, T15_REPLY) != 0) return -1;
    return dt;
}

void app_main(void) {
    // TXD idle high before EN goes high (review §16).
    gpio_set_level(PIN_WAKE, 0);
    gpio_set_direction(PIN_WAKE, GPIO_MODE_OUTPUT);
    uart_config_t cfg = {.baud_rate = BAUD, .data_bits = UART_DATA_8_BITS,
                         .parity = UART_PARITY_DISABLE, .stop_bits = UART_STOP_BITS_1,
                         .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_DEFAULT};
    ESP_ERROR_CHECK(uart_driver_install(KL_UART, 512, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(KL_UART, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(KL_UART, PIN_TX, PIN_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    gpio_set_level(PIN_EN, 1);
    gpio_set_direction(PIN_EN, GPIO_MODE_OUTPUT);
    vTaskDelay(pdMS_TO_TICKS(10));

    // Target rates in Hz; 0 = back to back, no pause.
    static const int rates[] = {5, 10, 15, 20, 25, 30, 35, 40, 0};
    for (int pass = 1;; pass++) {
        printf("\n=== pass %d: table 0x15, 5 s per step ===\n", pass);
        printf("target   achieved   ok  fail   rtt avg  rtt max (ms)\n");
        for (int i = 0; i < (int)(sizeof rates / sizeof rates[0]); i++) {
            while (!ecu_init()) {
                printf("init: no answer, retrying in 3 s\n");
                vTaskDelay(pdMS_TO_TICKS(3000));
            }
            int64_t period = rates[i] ? 1000000 / rates[i] : 0;
            int64_t start = esp_timer_get_time(), next = start, sum_rtt = 0, max_rtt = 0;
            int ok = 0, fail = 0, run_fail = 0;
            while (esp_timer_get_time() - start < 5000000) {
                int64_t rtt = read_t15();
                if (rtt < 0) {
                    fail++;
                    if (++run_fail >= 5) break;  // ECU gone quiet
                } else {
                    ok++; run_fail = 0; sum_rtt += rtt;
                    if (rtt > max_rtt) max_rtt = rtt;
                }
                next += period;
                while (esp_timer_get_time() < next) vTaskDelay(1);
            }
            double secs = (esp_timer_get_time() - start) / 1e6;
            char tgt[8];
            if (rates[i]) snprintf(tgt, sizeof tgt, "%d Hz", rates[i]); else snprintf(tgt, sizeof tgt, "max");
            printf("%-7s  %5.1f Hz  %4d  %4d   %6.1f   %6.1f%s\n", tgt, ok / secs, ok, fail,
                   ok ? sum_rtt / ok / 1000.0 : 0.0, max_rtt / 1000.0,
                   run_fail >= 5 ? "   ECU STOPPED ANSWERING" : "");
            vTaskDelay(pdMS_TO_TICKS(2500));  // let the ECU sleep before the next wake
        }
    }
}
