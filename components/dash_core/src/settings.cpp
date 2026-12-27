#include "dash/settings.h"
#include <mutex>

namespace dash {
const SettingInfo SETTING[int(SetId::Count)] = {
#define X(f, g, l, u, d, lo, hi, st) {#f, l, u, SetGroup::g, d, lo, hi, st, &Settings::f},
    DASH_SETTINGS(X)
#undef X
};
#define X(f, g, l, u, d, lo, hi, st) static_assert(sizeof(#f) <= 16 && lo <= d && d <= hi, #f);
DASH_SETTINGS(X)
#undef X

Topic<Settings> g_settings;
static std::mutex s_lock;   // makes the UI and storage tasks one writer

static constexpr int32_t LOG_HZ[] = {0, 1, 5, 10, 25, 50};
static constexpr int LOG_HZ_N = sizeof LOG_HZ / sizeof *LOG_HZ;
static int log_hz_index(int32_t hz) {
    int i = LOG_HZ_N - 1;
    while (i > 0 && LOG_HZ[i] > hz) i--;
    return i;
}
int32_t setting_valid(SetId id, int32_t v) {
    if (id == SetId::log_hz) return LOG_HZ[log_hz_index(v)];
    const SettingInfo& i = SETTING[int(id)];
    return v < i.min ? i.min : v > i.max ? i.max : v;
}
int32_t setting_step(SetId id, int32_t v, int steps) {
    if (id == SetId::log_hz) {
        const int i = log_hz_index(v) + steps;
        return LOG_HZ[i < 0 ? 0 : i >= LOG_HZ_N ? LOG_HZ_N - 1 : i];
    }
    return setting_valid(id, v + steps * SETTING[int(id)].step);
}
void settings_set(SetId id, int32_t v) {
    std::lock_guard<std::mutex> g(s_lock);
    Settings s = g_settings.get();
    s.*SETTING[int(id)].field = setting_valid(id, v);
    g_settings.publish(s);
}
void settings_load(const Settings& in) {
    std::lock_guard<std::mutex> g(s_lock);
    Settings s;
    for (int i = 0; i < int(SetId::Count); i++)
        s.*SETTING[i].field = setting_valid(SetId(i), in.*SETTING[i].field);
    g_settings.publish(s);
}
}  // namespace dash
