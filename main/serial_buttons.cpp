// The five buttons over the USB serial port, as on the demo
// (demo_p4/main/serial_buttons.cpp): one line per press, `btn A`..`btn E`
// short, `long A`..`long E` long; or, from a terminal that reports key
// releases, `hold <mask>`, the buttons held, which `input` debounces and
// decodes like the pod's and which can play Doom. For the bench while the pod is not fitted;
// tools/pod_keys.py turns laptop keys into these lines. Presses go into the
// queue the pod feeds, after debounce, so nothing downstream can tell them
// apart. With no laptop on USB the task just waits.
#include "serial_buttons.hpp"
#include "services/services.hpp"

#include "bsp/pins.hpp"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "driver/usb_serial_jtag.h"
#include "sdkconfig.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "esp_attr.h"

namespace {

constexpr const char* kTag = "serial_btn";

// `c6 hold` / `c6 release`: the C6 held in reset, for testing what the dash
// does when the radio dies under it (bringup §9). ESP-Hosted owns the pin;
// this only overrides its level until the next boot or release.
bool c6_line(const char* line) {
    if (std::strncmp(line, "c6 ", 3) != 0) return false;
    // ESP-Hosted's "active" is the enable level (its reset pulse ends on
    // it): high on this module, whose GPIO54 is the C6's EN. Held is the
    // other one.
#if CONFIG_ESP_HOSTED_SDIO_RESET_ACTIVE_HIGH
    constexpr int kHeld = 0;
#else
    constexpr int kHeld = 1;
#endif
    const auto pin = static_cast<gpio_num_t>(bsp::kC6Reset);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    const bool hold = std::strcmp(line + 3, "hold") == 0;
    if (!hold && std::strcmp(line + 3, "release") != 0) return true;
    gpio_set_level(pin, hold ? kHeld : !kHeld);
    ESP_LOGW(kTag, "C6 %s (GPIO%d = %d)", hold ? "held in reset" : "released",
             bsp::kC6Reset, hold ? kHeld : !kHeld);
    return true;
}

// `screen`: the glass, one text line a row, so a log line from another
// task can land between two rows but never inside one (each is one write).
//
//   SCREEN BEGIN <w> <h> <seq>
//   SCR <y> <base64 of (u16 count, u16 rgb565) runs, little-endian>
//   SCREEN END <seq>
//
// tools/dash_screen.py turns them into a PNG. Mostly flat colour, so the
// runs make a frame a few kB to a few tens of kB.
EXT_RAM_BSS_ATTR uint8_t g_rle[ui::kScreenW * 4];
EXT_RAM_BSS_ATTR char    g_line[ui::kScreenW * 4 * 4 / 3 + 32];

size_t base64(const uint8_t* in, size_t n, char* out) {
    static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t k = 0;
    for (size_t i = 0; i < n; i += 3) {
        const uint32_t v = (uint32_t(in[i]) << 16) | (i + 1 < n ? uint32_t(in[i + 1]) << 8 : 0) |
                           (i + 2 < n ? in[i + 2] : 0);
        out[k++] = kB64[(v >> 18) & 63];
        out[k++] = kB64[(v >> 12) & 63];
        out[k++] = i + 1 < n ? kB64[(v >> 6) & 63] : '=';
        out[k++] = i + 2 < n ? kB64[v & 63] : '=';
    }
    return k;
}

void send_screen(const services::Deps& d) {
    static uint32_t seq = 0;
    const ui::Color* glass = d.glass.load(std::memory_order_acquire);
    if (!glass) {
        std::printf("SCREEN NONE\n");
        return;
    }
    ++seq;
    std::printf("SCREEN BEGIN %d %d %u\n", ui::kScreenW, ui::kScreenH, static_cast<unsigned>(seq));
    std::fflush(stdout);
    for (int y = 0; y < ui::kScreenH; ++y) {
        const ui::Color* row = glass + static_cast<size_t>(y) * ui::kScreenW;
        size_t n = 0;
        for (int x = 0; x < ui::kScreenW;) {
            const ui::Color c = row[x];
            int run = 1;
            while (x + run < ui::kScreenW && row[x + run] == c) ++run;
            g_rle[n++] = static_cast<uint8_t>(run);
            g_rle[n++] = static_cast<uint8_t>(run >> 8);
            g_rle[n++] = static_cast<uint8_t>(c);
            g_rle[n++] = static_cast<uint8_t>(c >> 8);
            x += run;
        }
        const int head = std::snprintf(g_line, sizeof g_line, "SCR %d ", y);
        size_t k = static_cast<size_t>(head) + base64(g_rle, n, g_line + head);
        g_line[k++] = '\n';
        std::fwrite(g_line, 1, k, stdout);       // one write: one line
        std::fflush(stdout);
    }
    std::printf("SCREEN END %u\n", static_cast<unsigned>(seq));
    std::fflush(stdout);
}

struct ConsoleArg {
    ui::ICommandSink* commands;
    services::Deps*   deps;
};
ConsoleArg g_console_arg;

// `ui put <name>.dui <bytes>`, then `ui <hex>` lines until that many bytes
// have come: a layout onto the card over USB (tools/dash_ui_put.py), checked
// by decode() like the Wi-Fi page's PUT, written through a .tmp, and shown
// at once if it is the active one. The console's task only; no drive mode.
EXT_RAM_BSS_ATTR uint8_t g_ui_put[core::layout::kMaxEncoded];
EXT_RAM_BSS_ATTR core::layout::Deck g_ui_put_check;
char   g_ui_put_name[24];
size_t g_ui_put_n = 0, g_ui_put_got = 0;

int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool ui_put_line(const char* line, const services::Deps& d) {
    if (std::strncmp(line, "ui ", 3) != 0) return false;
    unsigned want = 0;
    char name[24];
    if (std::sscanf(line, "ui put %23s %u", name, &want) == 2) {
        if (!services::valid_ui_name(name) || want == 0 || want > sizeof g_ui_put) {
            std::printf("ui put: refused (name or size)\n");
            g_ui_put_n = 0;
            return true;
        }
        std::strcpy(g_ui_put_name, name);
        g_ui_put_n = want;
        g_ui_put_got = 0;
        std::printf("ui put: ready for %u bytes\n", want);
        return true;
    }
    if (!g_ui_put_n) { std::printf("ui put: not started\n"); return true; }
    for (const char* p = line + 3; p[0] && p[1] && g_ui_put_got < g_ui_put_n; p += 2) {
        const int hi = hex_nibble(p[0]), lo = hex_nibble(p[1]);
        if (hi < 0 || lo < 0) { std::printf("ui put: bad hex\n"); g_ui_put_n = 0; return true; }
        g_ui_put[g_ui_put_got++] = static_cast<uint8_t>(hi << 4 | lo);
    }
    if (g_ui_put_got < g_ui_put_n) return true;
    const size_t n = g_ui_put_n;
    g_ui_put_n = 0;
    core::layout::Error why;
    if (!core::layout::decode(g_ui_put, n, g_ui_put_check, &why)) {
        std::printf("ui put: refused: %s %d\n", why.what, why.index);
    } else if (!d.card || !d.card->present()) {
        std::printf("ui put: no card\n");
    } else if (!hal::ok(services::write_ui_file(*d.card, g_ui_put_name, g_ui_put, n))) {
        std::printf("ui put: the card refused it\n");
    } else {
        if (d.layout && std::strcmp(d.layout->active, g_ui_put_name) == 0) d.layout->reload.store(true);
        std::printf("ui put: ok, ui/%s %u bytes\n", g_ui_put_name, static_cast<unsigned>(n));
    }
    std::fflush(stdout);
    return true;
}

// `ota put <bytes>`: a dash-*.bin into the dev slot over USB (the Backpack
// app). The image follows raw, kOtaChunk bytes at a time, each sent only
// after the line that asks for it: the USB driver drops what its ring buffer
// cannot hold, and flash writes stall this side. `ota` checks and writes it,
// like a Wi-Fi upload. Answers:
//
//   ota put: at <n>          <n> bytes taken, send the next piece (0 first)
//   ota put: ok <version>    in the dev slot
//   ota put: failed: <why>   over; send nothing more
constexpr size_t kOtaChunk = 1024;
EXT_RAM_BSS_ATTR uint8_t g_ota_chunk[kOtaChunk];

const char* ota_put(services::Deps& d, uint32_t size, uint32_t gen, char* text, size_t cap) {
    using core::ota::Install;
    for (uint32_t done = 0; done < size;) {
        std::printf("ota put: at %u\n", static_cast<unsigned>(done));
        std::fflush(stdout);
        const size_t want = size - done < kOtaChunk ? size - done : kOtaChunk;
        for (size_t got = 0; got < want;) {
            const int n = usb_serial_jtag_read_bytes(g_ota_chunk + got, want - got, pdMS_TO_TICKS(3000));
            if (n <= 0) return "the phone stopped sending";
            got += static_cast<size_t>(n);
        }
        if (!services::ota_feed(d, g_ota_chunk, want)) return "the dash stopped taking it";
        done += want;
        if (services::ota_feed_verdict(d, gen, text, cap) == Install::Failed) return text;
    }
    for (int i = 0; i < 300; ++i) {     // the last writes and the image's hash: up to 60 s
        const Install v = services::ota_feed_verdict(d, gen, text, cap);
        if (v == Install::Failed) return text;
        if (v == Install::Done) return nullptr;
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    return "no answer from the installer";
}

bool ota_put_line(const char* line, services::Deps& d) {
    if (std::strncmp(line, "ota put ", 8) != 0) return false;
    const uint32_t size = static_cast<uint32_t>(std::strtoul(line + 8, nullptr, 10));
    uint32_t gen = 0;
    char text[96];
    const char* why = services::ota_feed_begin(d, size, gen);
    if (!why) {
        why = ota_put(d, size, gen, text, sizeof text);
        services::ota_feed_end(d);
    }
    if (why) std::printf("ota put: failed: %s\n", why);
    else std::printf("ota put: ok %s\n", text);
    std::fflush(stdout);
    return true;
}

void handle(const char* line, ui::ICommandSink& commands, services::Deps& deps) {
    if (c6_line(line)) return;
    if (ota_put_line(line, deps)) return;
    if (ui_put_line(line, deps)) return;
    // `gps tx toggle [s]`: GPIO3 (GPS TX, said to be U16-6) taken from UART1
    // and switched high/low once a second for s seconds (default 30), so a
    // meter on U16-6 and U4-10 shows whether the pin really comes out there
    // (bringup §7). The console is busy meanwhile; UART1 gets it back after.
    if (std::strncmp(line, "gps tx toggle", 13) == 0) {
        int secs = std::atoi(line + 13);
        if (secs <= 0 || secs > 600) secs = 30;
        const gpio_num_t tx = static_cast<gpio_num_t>(bsp::kGpsTx);
        gpio_reset_pin(tx);   // routes it back to plain GPIO, away from UART1
        gpio_set_direction(tx, GPIO_MODE_OUTPUT);
        for (int i = 0; i < secs; ++i) {
            const int level = (i & 1) ? 0 : 1;
            gpio_set_level(tx, level);
            std::printf("gps tx: GPIO%d %s (%d/%d s)\n", bsp::kGpsTx, level ? "HIGH 3.3 V" : "LOW 0 V",
                        i + 1, secs);
            std::fflush(stdout);
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
        uart_set_pin(UART_NUM_1, bsp::kGpsTx, bsp::kGpsRx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        std::printf("gps tx: GPIO%d back on UART1\n", bsp::kGpsTx);
        std::fflush(stdout);
        return;
    }
    // `gps say`: UART1 sends $PMTK605 (firmware query) at the rate the GPS
    // is on, counting edges on GPIO3's own pad as it goes out (proves the
    // UART drives the pin), then listens 1.5 s for $PMTK705. The reply is
    // read by UART3 put on GPIO2 beside UART1, so `gnss` keeps its port.
    if (std::strcmp(line, "gps say") == 0) {
        static char rx[1024];
        constexpr uart_port_t kSpy = UART_NUM_3;
        const gpio_num_t tx = static_cast<gpio_num_t>(bsp::kGpsTx);
        uint32_t baud = 0;
        uart_get_baudrate(UART_NUM_1, &baud);
        uart_config_t c = {};
        c.baud_rate = static_cast<int>(baud);
        c.data_bits = UART_DATA_8_BITS;
        c.parity = UART_PARITY_DISABLE;
        c.stop_bits = UART_STOP_BITS_1;
        c.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
        c.source_clk = UART_SCLK_DEFAULT;
        if (uart_driver_install(kSpy, sizeof rx * 2, 0, 0, nullptr, 0) != ESP_OK ||
            uart_param_config(kSpy, &c) != ESP_OK ||
            uart_set_pin(kSpy, UART_PIN_NO_CHANGE, bsp::kGpsRx, UART_PIN_NO_CHANGE,
                         UART_PIN_NO_CHANGE) != ESP_OK) {
            std::printf("gps say: UART3 would not start\n");
            uart_driver_delete(kSpy);
            return;
        }
        gpio_input_enable(tx);   // read the pad back while UART1 drives it
        uart_flush_input(kSpy);
        static const char kQuery[] = "$PMTK605*31\r\n";
        uart_write_bytes(UART_NUM_1, kQuery, sizeof kQuery - 1);
        int edges = 0, prev = gpio_get_level(tx);
        const int64_t t0 = esp_timer_get_time();
        while (esp_timer_get_time() - t0 < 40000) {   // 13 bytes at 9600 is 14 ms
            const int v = gpio_get_level(tx);
            edges += v != prev;
            prev = v;
        }
        int n = 0;
        const TickType_t until = xTaskGetTickCount() + pdMS_TO_TICKS(1500);
        while (n < static_cast<int>(sizeof rx) - 1 && xTaskGetTickCount() < until) {
            const int got = uart_read_bytes(kSpy, rx + n, sizeof rx - 1 - n, pdMS_TO_TICKS(20));
            if (got > 0) n += got;
        }
        rx[n] = '\0';
        uart_driver_delete(kSpy);
        std::printf("gps say: sent $PMTK605 at %u baud; GPIO%d edges while sending %d; heard %d bytes\n",
                    static_cast<unsigned>(baud), bsp::kGpsTx, edges, n);
        for (const char* p = std::strstr(rx, "$PMTK"); p; p = std::strstr(p + 1, "$PMTK")) {
            const char* e = std::strpbrk(p, "\r\n");
            std::printf("gps say: reply %.*s\n", e ? static_cast<int>(e - p) : 80, p);
        }
        if (!std::strstr(rx, "$PMTK")) std::printf("gps say: no PMTK reply\n");
        std::fflush(stdout);
        return;
    }
    if (std::strcmp(line, "screen") == 0) {
        send_screen(deps);
        return;
    }
    // `usb drive`: the card to the laptop as a USB drive (CONFIG's
    // own command). The console goes quiet until it comes back: unplug, or
    // CONFIG -> SD card -> USB drive again (drivers::UsbDrive).
    if (std::strcmp(line, "usb drive") == 0) {
        ESP_LOGI(kTag, "usb drive: asking");
        commands.post(core::state::Command(core::state::CommandId::StorageToHost));
        return;
    }
    // `crash test`: the crash countdown, then the SOS to the phone (core::crash).
    if (std::strcmp(line, "crash test") == 0) {
        ESP_LOGW(kTag, "crash test: countdown started");
        commands.post(core::state::Command(core::state::CommandId::CrashTest));
        return;
    }
    // `panic`: crash on purpose, for bring-up: the core dump, the reboot,
    // and a dev image falling back to stable (bringup §2, §9.1 step 4).
    if (std::strcmp(line, "panic") == 0) {
        ESP_LOGE(kTag, "panic requested over USB");
        abort();
    }
    // `route bench`: time a statewide route through the card (navigation §9).
    if (std::strcmp(line, "route bench") == 0) {
        ESP_LOGI(kTag, "route bench: on storage's next pass");
        services::bench_route();
        return;
    }
    // `odo <miles>`, `hours <h>`: set the odometer or the engine hours, after
    // an NVS erase or a board swap. Here and nowhere on the dash: it is not
    // a thing to reach with a thumb.
    if (std::strncmp(line, "odo ", 4) == 0 || std::strncmp(line, "hours ", 6) == 0) {
        const bool odo = line[0] == 'o';
        const char* arg = line + (odo ? 4 : 6);
        char* end = nullptr;
        const float v = std::strtof(arg, &end);
        if (end == arg || !(v >= 0.0f)) {
            ESP_LOGW(kTag, "usage: odo <miles> | hours <h>");
        } else {
            ESP_LOGW(kTag, "%s set to %.2f", odo ? "odometer" : "engine hours",
                     static_cast<double>(v));
            commands.post(core::state::Command(odo ? core::state::CommandId::OdoSet
                                                   : core::state::CommandId::EngHoursSet, v));
        }
        return;
    }
    // `tpms sniff [dBm]`: -70 by default; -100 for everything, or a C6
    // without its antenna, which hears everything weak.
    if (std::strncmp(line, "tpms sniff", 10) == 0 && (line[10] == '\0' || line[10] == ' ')) {
        const long dbm = line[10] ? std::strtol(line + 11, nullptr, 10) : -70;
        const int8_t floor_dbm = static_cast<int8_t>(dbm < -127 ? -127 : dbm > 0 ? 0 : dbm);
        ESP_LOGI(kTag, "sniffing BLE adverts at %d dBm or nearer for 60 s", floor_dbm);
        services::sniff_tpms(60000, floor_dbm);
        return;
    }
    if (std::strncmp(line, "ble trace", 9) == 0 && (line[9] == '\0' || line[9] == ' ')) {
        const long s = line[9] ? std::strtol(line + 10, nullptr, 10) : 120;
        const uint32_t secs = static_cast<uint32_t>(s < 1 ? 1 : s > 3600 ? 3600 : s);
        ESP_LOGI(kTag, "tracing the phone link for %u s", static_cast<unsigned>(secs));
        services::trace_ble(secs * 1000);
        return;
    }
    if (std::strcmp(line, "pod trace") == 0) {
        ESP_LOGI(kTag, "tracing the pod for 30 s");
        services::trace_pod(30000);
        return;
    }
    // `hold <0-31>`: the buttons held on the laptop, bit 0 = A, sent on
    // every change and repeated while any is down (pod_keys.py on a
    // terminal that reports key releases). Decoded as the pod's are.
    if (std::strncmp(line, "hold ", 5) == 0) {
        const long m = std::strtol(line + 5, nullptr, 10);
        if (m >= 0 && m < 32) services::set_console_buttons(static_cast<uint8_t>(m));
        return;
    }
    core::nav::Press press;
    if (std::strncmp(line, "btn ", 4) == 0)       press = core::nav::Press::Short;
    else if (std::strncmp(line, "long ", 5) == 0) press = core::nav::Press::Long;
    else return;
    const char c = line[press == core::nav::Press::Short ? 4 : 5];
    if (c < 'A' || c > 'E') return;
    services::post_input_event(
        core::nav::InputEvent{static_cast<core::nav::Button>(c - 'A'), press});
    ESP_LOGI(kTag, "%s %c", press == core::nav::Press::Short ? "short" : "long", c);
}

void serial_task(void* arg) {
    const ConsoleArg& a = *static_cast<ConsoleArg*>(arg);
    ui::ICommandSink& commands = *a.commands;
    char line[136];   // `ui <hex>` lines: 64 bytes each
    size_t n = 0;
    for (;;) {
        uint8_t ch;
        // A line is typed or sent whole; half of one, left by a sender that
        // stopped mid-write, would otherwise be glued onto the next
        // session's first command and spoil it. So silence drops it.
        if (usb_serial_jtag_read_bytes(&ch, 1, n ? pdMS_TO_TICKS(500) : portMAX_DELAY) != 1) {
            n = 0;
            continue;
        }
        if (ch == '\r') continue;
        if (ch == '\n') {
            line[n] = '\0';
            handle(line, commands, *a.deps);
            n = 0;
        } else if (n + 1 < sizeof line) {
            line[n++] = static_cast<char>(ch);
        }
    }
}

}  // namespace

void start_serial_buttons(ui::ICommandSink& commands, services::Deps& deps) {
    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    cfg.rx_buffer_size = 2 * kOtaChunk;   // a whole `ota put` piece, or bytes are dropped
    if (usb_serial_jtag_driver_install(&cfg) != ESP_OK) {
        ESP_LOGW(kTag, "no USB serial driver; serial buttons off");
        return;
    }
    // The console is this port too: send it through the driver now, not
    // straight at the FIFO under the driver's feet.
    usb_serial_jtag_vfs_use_driver();
    g_console_arg = {&commands, &deps};
    xTaskCreatePinnedToCore(serial_task, "serial_btn", 3072, &g_console_arg, 3, nullptr, 1);
}
