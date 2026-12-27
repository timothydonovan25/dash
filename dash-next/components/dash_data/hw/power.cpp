// Supply sampler. ADC1 channel 4 at 16 kHz with DMA; the interrupt averages 1 ms and decides on key-off.
#include <algorithm>
#include <atomic>
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_continuous.h"
#include "esp_attr.h"
#include "dash/health.h"
#include "dash/latency.h"
#include "dash/settings.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "internal.h"
#include "power.h"

namespace dash {
namespace {
// The driver invalidates the cache per frame: a frame must be whole 64-byte lines. 16 samples x 4 bytes = 1 ms.
constexpr uint32_t SAMPLE_HZ = 16'000, FRAME_BYTES = SAMPLE_HZ / 1000 * SOC_ADC_DIGI_RESULT_BYTES;
static_assert(FRAME_BYTES % CONFIG_CACHE_L1_CACHE_LINE_SIZE == 0 && FRAME_BYTES % CONFIG_CACHE_L2_CACHE_LINE_SIZE == 0);
constexpr adc_channel_t CHANNEL = ADC_CHANNEL_4;          // GPIO20
constexpr int CAL_STEP = 256;
int32_t s_cal_mv[4096 / CAL_STEP + 1];                    // pin mV at raw = i * CAL_STEP
TaskHandle_t s_task;
KeyOff s_keyoff;                                          // interrupt only
std::atomic<int32_t> s_diode_mv{350};
std::atomic<int64_t> s_failed_us{0};                      // when the flag rose
struct Window { uint32_t frames; int32_t avg_mv, min_mv; };
Topic<Window> s_window;                                   // 100 ms results, interrupt -> task
int64_t s_sum;                                            // interrupt only
int32_t s_min = INT32_MAX;
uint32_t s_frames;

bool on_frame(adc_continuous_handle_t, const adc_continuous_evt_data_t* e, void*) {
    const auto* d = reinterpret_cast<const adc_digi_output_data_t*>(e->conv_frame_buffer);
    const uint32_t n = e->size / SOC_ADC_DIGI_RESULT_BYTES;
    if (!n) return false;
    uint32_t sum = 0;
    for (uint32_t i = 0; i < n; i++) sum += d[i].type2.data & 0xfff;
    const int32_t raw = int32_t(sum / n), i = raw / CAL_STEP;
    const int32_t pin = s_cal_mv[i] + (s_cal_mv[i + 1] - s_cal_mv[i]) * (raw % CAL_STEP) / CAL_STEP;
    const int32_t mv = battery_mv(pin, s_diode_mv.load(std::memory_order_relaxed));

    s_sum += mv;
    s_min = std::min(s_min, mv);
    if (++s_frames % 100 == 0) {
        s_window.publish({s_frames, int32_t(s_sum / 100), s_min});
        s_sum = 0;
        s_min = INT32_MAX;
    }
    const bool was = g_supply_failing.load(std::memory_order_relaxed), failing = s_keyoff.step(mv);
    if (failing == was) return false;
    if (failing) s_failed_us.store(now_us());
    g_supply_failing.store(failing);
    BaseType_t woken = pdFALSE;
    if (failing) vTaskNotifyGiveFromISR(s_task, &woken);
    return woken == pdTRUE;
}
void calibrate() {
    adc_cali_handle_t cal = nullptr;
    adc_cali_curve_fitting_config_t c{};
    c.unit_id = ADC_UNIT_1;
    c.chan = CHANNEL;
    c.atten = ADC_ATTEN_DB_12;
    c.bitwidth = ADC_BITWIDTH_12;
    const bool ok = adc_cali_create_scheme_curve_fitting(&c, &cal) == ESP_OK;
    for (int i = 0; i <= 4096 / CAL_STEP; i++) {
        int mv;
        const int raw = std::min(i * CAL_STEP, 4095);
        s_cal_mv[i] = ok && adc_cali_raw_to_voltage(cal, raw, &mv) == ESP_OK ? mv : raw * 3300 / 4095;
    }
    if (ok) adc_cali_delete_scheme_curve_fitting(cal);
}
// Installs its interrupt on this core (0).
adc_continuous_handle_t start_adc() {
    adc_continuous_handle_t h = nullptr;
    adc_continuous_handle_cfg_t hc{};
    hc.max_store_buf_size = FRAME_BYTES * 4;              // never read: the callback has the data
    hc.conv_frame_size = FRAME_BYTES;
    if (adc_continuous_new_handle(&hc, &h) != ESP_OK) return nullptr;
    adc_digi_pattern_config_t p{};
    p.atten = ADC_ATTEN_DB_12;
    p.channel = CHANNEL;
    p.unit = ADC_UNIT_1;
    p.bit_width = ADC_BITWIDTH_12;
    adc_continuous_config_t c{};
    c.pattern_num = 1;
    c.adc_pattern = &p;
    c.sample_freq_hz = SAMPLE_HZ;
    c.conv_mode = ADC_CONV_SINGLE_UNIT_1;
    adc_continuous_evt_cbs_t cb{};
    cb.on_conv_done = on_frame;
    if (adc_continuous_config(h, &c) == ESP_OK && adc_continuous_register_event_callbacks(h, &cb, nullptr) == ESP_OK &&
        adc_continuous_start(h) == ESP_OK)
        return h;
    adc_continuous_deinit(h);
    return nullptr;
}
void power_task(void*) {
    s_task = xTaskGetCurrentTaskHandle();
    calibrate();
    adc_continuous_handle_t adc = start_adc();
    PowerMonitor monitor;
    uint32_t seen = 0;
    int silent = 0;
    for (;;) {
        if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100))) {
            // Key-off. The lamp tick and the SD driver watch the flag themselves.
            if (storage_save_key_off()) probe(Probe::KeyOffSave, now_us() - s_failed_us.load());
            continue;
        }
        s_diode_mv.store(g_settings.get().diode_mv, std::memory_order_relaxed);
        Window w;
        const uint32_t seq = s_window.read(w);
        if (seq != seen) {
            seen = seq;
            silent = 0;
            const PowerState p = monitor.step(now_us(), w.avg_mv, w.min_mv, g_tach.get().rpm, g_settings.get().batt_high_mv);
            g_power.publish(p);
            g_usb_power.store(p.kind != SupplyKind::Bike);
            health_set(Dev::Supply, DevState::Ok);
        } else if (++silent >= 10) {                      // 1 s without data: start the ADC again
            silent = 0;
            health_set(Dev::Supply, DevState::Fault, Reason::Quiet);
            g_power.publish({});
            g_usb_power.store(true);
            if (adc) {
                adc_continuous_stop(adc);
                adc_continuous_deinit(adc);
            }
            g_supply_failing.store(false);                // nobody else could clear it
            adc = start_adc();
        }
    }
}
}  // namespace

void power_start() { start_task(task::POWER, power_task); }
}  // namespace dash
