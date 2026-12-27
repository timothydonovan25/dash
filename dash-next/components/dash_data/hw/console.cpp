// Bench console on USB-Serial/JTAG. Lowest priority; output is dropped when no PC takes it.
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "driver/usb_serial_jtag.h"
#include "esp_app_desc.h"
#include "command.h"
#include "dash/health.h"
#include "dash/latency.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "internal.h"

namespace dash {
namespace {
bool s_mute;                                              // the PC stopped reading; the next command clears it

__attribute__((format(printf, 1, 2))) void out(const char* fmt, ...) {
    if (s_mute || !usb_serial_jtag_is_connected()) return;
    static char b[256];
    va_list a;
    va_start(a, fmt);
    int n = vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    if (n > int(sizeof b) - 1) n = sizeof b - 1;
    if (n > 0 && usb_serial_jtag_write_bytes(b, size_t(n), pdMS_TO_TICKS(50)) != n) s_mute = true;
}
void cmd_hist(const Words& w) {
    if (w.n == 2 && !strcmp(w.v[1], "reset")) {
        for (auto& h : g_latency) h.reset();
        return out("ok\n");
    }
    out("%-20s %9s %8s %8s %8s %8s\n", "probe (us)", "count", "p50", "p99", "max", "target");
    for (int i = 0; i < int(Probe::Count); i++) {
        const auto s = g_latency[i].summary();
        out("%-20s %9lu %8lu %8lu %8lu %8lu%s\n", PROBE[i].name, (unsigned long)s.count, (unsigned long)s.p50_us, (unsigned long)s.p99_us,
            (unsigned long)s.max_us, (unsigned long)PROBE[i].target_us, PROBE[i].target_us && s.max_us > PROBE[i].target_us ? "  OVER" : "");
    }
}
void cmd_health() {
    static const char* const STATE[] = {"starting", "ok", "absent", "FAULT"};
    for (int i = 0; i < int(Dev::Count); i++) {
        const Health h = health_get(Dev(i));
        out("%-12s %-9s %-12s faults %u\n", dev_name(Dev(i)), STATE[int(h.state)], reason_text(h.reason), h.faults);
    }
}
void cmd_top() {
    // The kernel holds its lock while it walks the tasks: `top` itself can delay the real-time path.
    static TaskStatus_t t[40], old[40];
    static UBaseType_t old_n;
    static configRUN_TIME_COUNTER_TYPE old_total;
    configRUN_TIME_COUNTER_TYPE total;
    const UBaseType_t n = uxTaskGetSystemState(t, 40, &total);
    const uint64_t span = uint64_t(total - old_total);
    out("%-16s core prio  cpu%%  stack free\n", "task (since last top)");
    for (UBaseType_t i = 0; i < n; i++) {
        uint64_t used = t[i].ulRunTimeCounter;
        for (UBaseType_t k = 0; k < old_n; k++)
            if (old[k].xHandle == t[i].xHandle) used = uint64_t(t[i].ulRunTimeCounter - old[k].ulRunTimeCounter);
        const BaseType_t id = xTaskGetCoreID(t[i].xHandle);
        const int core = id == tskNO_AFFINITY ? -1 : int(id);
        out("%-16s %4d %4u %5.1f %8lu\n", t[i].pcTaskName, core, unsigned(t[i].uxCurrentPriority),
            span ? double(used) * 100 / double(span) : 0.0, (unsigned long)t[i].usStackHighWaterMark);
    }
    memcpy(old, t, sizeof old);
    old_n = n;
    old_total = total;
}
void cmd_stat() {
    const int64_t now = now_us();
    const auto age_ms = [now](int64_t t) { return t ? double(now - t) / 1000 : -1.0; };
    const TachState t = g_tach.get();
    const LampState l = g_lamps.get();
    const LampFaults f = g_lamp_faults.get();
    out("uptime %.1f s  test signals %s  rt ticks %lu\n", double(now) / 1e6, rt_test_used() ? "used" : "no", (unsigned long)rt_tick_count());
    out("tach   rpm %ld raw %ld sparks %lu rejected %lu missed %lu  lamps %u%s  open %03x short %03x\n", (long)t.rpm, (long)t.rpm_raw,
        (unsigned long)t.sparks, (unsigned long)t.rejected, (unsigned long)t.missed, l.lit, l.flashing ? " flash" : "", f.open_mask, f.short_mask);
    const SpeedState s = g_speed.get();
    out("speed  shown %.1f (source %d) front %.1f%s rear %.1f%s fused %.1f +-%.1f  dist %.1f m  gear %d\n", double(s.shown_mph),
        int(s.shown_source), double(s.front.mph), s.front.alive ? "" : "(dead)", double(s.rear.mph), s.rear.alive ? "" : "(dead)",
        double(s.fused_mph), double(s.fused_sigma_mph), double(s.distance_mm) / 1000, g_gear.get().gear);
    const AttitudeState a = g_attitude.get();
    out("imu    %s age %.1f ms lean %.1f pitch %.1f yaw %.1f g %.2f %.2f %.2f\n", a.valid ? "ok" : "--", age_ms(a.sample_us),
        double(a.lean_deg), double(a.pitch_deg), double(a.yaw_dps), double(a.fwd_g), double(a.lat_g), double(a.vert_g));
    const GpsState g = g_gps.get();
    out("gps    %s age %.0f ms sats %u hdop %.1f  %.6f %.6f  %.1f mph  baud %lu rate %u Hz  sentences %lu bad %lu  utc %lld\n",
        g.fix ? "fix" : "no fix", age_ms(g.rx_us), g.sats, double(g.hdop), g.lat_deg, g.lon_deg, double(g.speed_mph), (unsigned long)g.baud,
        g.rate_hz, (unsigned long)g.sentences, (unsigned long)g.bad_checksums, (long long)g.utc_ms);
    const PowerState p = g_power.get();
    out("power  kind %d %.2f V rest %.2f crank %.2f charge %.2f verdict %d\n", int(p.kind), double(p.volts), double(p.rest_v),
        double(p.crank_min_v), double(p.charge_v), int(p.verdict));
    const Totals o = g_totals.get();
    out("totals %s odo %.4f km  trip A %.4f B %.4f  engine %lu s\n", o.valid ? "valid" : "INVALID", double(o.odo_mm) / 1e6,
        double(o.trip_a_mm) / 1e6, double(o.trip_b_mm) / 1e6, (unsigned long)o.engine_s);
    const LogState c = g_log.get();
    out("log    card %d mounted %d recording %d session %lu rows %lu dropped_rows %lu tune_dropped %lu card_errors %lu free %llu MB\n", c.card_in,
        c.mounted, c.recording, (unsigned long)c.session, (unsigned long)c.rows, (unsigned long)c.dropped_rows, (unsigned long)c.tune_dropped,
        (unsigned long)c.card_errors, (unsigned long long)c.free_mb);
    const BusErrors b = g_bus_errors.get();
    out("bus    lamp_i2c %lu pod_i2c %lu pod_resets %lu imu_spi %lu imu_missed %lu\n", (unsigned long)b.lamp_i2c, (unsigned long)b.pod_i2c,
        (unsigned long)b.pod_resets, (unsigned long)b.imu_spi, (unsigned long)b.imu_missed);
    const SystemState y = g_system.get();
    out("system chip %.0f C imu %.0f C  internal free %lu min %lu  psram free %lu  load %u%% %u%%  reset reason %u\n", double(y.chip_c), double(y.imu_c),
        (unsigned long)y.free_internal, (unsigned long)y.min_free_internal, (unsigned long)y.free_psram, y.core_load_pct[0], y.core_load_pct[1],
        y.reset_reason);
}
void run(char* line) {
    const Words w = split_words(line);
    if (!w.n) return;
    const auto is = [&](const char* s) { return !strcmp(w.v[0], s); };
    TestSignal sig;
    Button b;
    uint32_t ms;
    SetId id;
    int32_t v;
    if (is("hist")) cmd_hist(w);
    else if (is("health")) cmd_health();
    else if (is("stat")) cmd_stat();
    else if (is("top")) cmd_top();
    else if (is("log")) {
        for (const char* p = store_log_excerpt(); *p; p += strnlen(p, 200)) out("%.200s", p);
    } else if (is("sim") && parse_sim(w, sig)) { rt_test_signal(sig); out("ok\n"); }
    else if (is("btn") && parse_btn(w, b, ms)) { rt_test_button(b, ms); out("ok\n"); }
    else if (is("set") && parse_set(w, id, v)) {
        settings_set(id, v);
        out("%s = %ld\n", SETTING[int(id)].key, (long)(g_settings.get().*SETTING[int(id)].field));
    } else if (is("set") && w.n == 1) {
        const Settings s = g_settings.get();
        for (const auto& i : SETTING) out("%-16s %6ld %-8s default %ld\n", i.key, (long)(s.*i.field), i.unit, (long)i.def);
    } else if (is("crash")) {
        out("crashing on purpose\n");
        usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(100));
        abort();
    } else {
        out("dash-next %s\nhist [reset] | health | stat | top | log | set [<key> <value>] | crash\n"
            "sim [sweep <rpm>] <rpm> [second] [front mph] [rear mph] | sim off | btn <A-E> [hold ms]\n", esp_app_get_description()->version);
    }
}
void console_task(void*) {
    usb_serial_jtag_driver_config_t c{};
    c.tx_buffer_size = 4096;
    c.rx_buffer_size = 256;
    if (usb_serial_jtag_driver_install(&c) != ESP_OK) vTaskDelete(nullptr);
    char line[96];
    size_t n = 0;
    bool too_long = false;
    for (;;) {
        char ch;
        if (usb_serial_jtag_read_bytes(&ch, 1, portMAX_DELAY) != 1) continue;
        if (ch != '\n' && ch != '\r') {
            if (n < sizeof line - 1) line[n++] = ch;
            else too_long = true;                         // drop it: half a command may mean something else
            continue;
        }
        line[n] = 0;
        s_mute = false;
        if (!too_long) run(line);
        n = 0;
        too_long = false;
    }
}
}  // namespace

void console_start() { start_task(task::CONSOLE, console_task); }
}  // namespace dash
