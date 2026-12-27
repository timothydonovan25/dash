// The UI task: wakes on an event, brings the scene up to date, sends one damaged rectangle, repeats.
#include <atomic>
#include "dash/latency.h"
#include "dash/parts.h"
#include "dash/tasks.h"
#include "dash/time.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "panel.h"
#include "scan.h"
#include "ui.h"

namespace dash {
static std::atomic<TaskHandle_t> s_task{nullptr};
static Ring<ButtonEvent, 16> s_buttons;                 // pod task -> UI task
static std::atomic<bool> s_button_waiting{false};
static Ui s_ui;                                         // ~22 kB: two scenes and the rpm history

// Values without a wake-up (lean, clock, health) are looked at this often. A look costs one layout.
static constexpr int IDLE_MS = 10;

static void draw(const Dirty& d) {
    const bool full = d.r == SCREEN;
    Color* buffer = panel_buffer();                     // may wait for the bus, so look at the scan after it
    StripPlan plan(d.r, panel_start_row(d.r));
    Rect strip, window, rest[2];
    uint8_t tags = d.tags;
    // In a large area the first strip need not hold the value, so it says nothing about its latency.
    if (d.r.area() > SCREEN.area() / 2) tags &= TAG_BUTTON;
    bool first = true;
    for (bool open; plan.next(strip, open, window);) {
        if (!first) buffer = panel_buffer();
        Canvas c(buffer, strip);
        s_ui.render(c);
        const bool last = plan.rest(rest) == 0;
        if (full && first) panel_time_frame(true);
        if (full && last) panel_time_frame(false);
        panel_send(strip, open, window);
        first = false;
        const int64_t now = now_us();
        if (tags & TAG_BUTTON) probe(Probe::ButtonPixel, now - s_ui.button_us);
        if (tags & TAG_RPM) probe(Probe::RpmPixel, now - s_ui.rpm_us);
        if (tags & TAG_SPEED) probe(Probe::SpeedPixel, now - s_ui.speed_us);
        tags = 0;
        if (!last && s_button_waiting.load(std::memory_order_acquire)) {   // the button may change the screen
            for (int i = 0, n = plan.rest(rest); i < n; i++) s_ui.damage.add(rest[i]);
            return;
        }
    }
}

static void ui_task(void*) {
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_task_wdt_add(nullptr));
    while (!panel_start()) {                            // everything else runs on without a screen
        ESP_LOGE("ui", "panel start failed, trying again");
        esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    s_ui.model.map.init();
    bool shown = false, lit = false;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, s_ui.damage.empty() ? pdMS_TO_TICKS(IDLE_MS) : 0);
        esp_task_wdt_reset();
        s_button_waiting.store(false, std::memory_order_release);   // before the pops: a later push sets it again
        for (ButtonEvent e; s_buttons.pop(e);) s_ui.button(e);
        s_ui.update(now_us());
        Dirty d;
        if (s_ui.damage.pop(d)) draw(d);
        // The first picture is complete, or as good as complete while values keep changing.
        if (!shown && (s_ui.damage.empty() || now_us() >= panel_awake_us())) {
            panel_show();
            shown = true;
        }
        if (shown && !lit && now_us() >= panel_awake_us()) {
            const bool right = panel_confirm();
            s_ui.model.panel = panel_name();
            if (!right) {                               // another panel: it has no picture yet
                s_ui.damage.add(SCREEN);
                shown = false;
                continue;
            }
            rt_backlight_on();
            probe(Probe::BootFrame, now_us());
            lit = true;
            ESP_LOGW("ui", "panel: %s", panel_name());
        }
    }
}

void ui_start() {
    TaskHandle_t t = nullptr;
    xTaskCreatePinnedToCore(ui_task, task::UI.name, task::UI.stack, nullptr, task::UI.priority, &t, task::UI.core);
    s_task.store(t, std::memory_order_release);
}
void ui_wake() {
    if (TaskHandle_t t = s_task.load(std::memory_order_acquire)) xTaskNotifyGive(t);
}
IRAM_ATTR void ui_wake_from_isr() {
    TaskHandle_t t = s_task.load(std::memory_order_acquire);
    if (!t) return;
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(t, &woken);
    portYIELD_FROM_ISR(woken);
}
void ui_button(const ButtonEvent& e) {
    s_buttons.push(e);                                  // 16 events behind: the UI is stuck and the watchdog acts
    s_button_waiting.store(true, std::memory_order_release);
    ui_wake();
}
}  // namespace dash
