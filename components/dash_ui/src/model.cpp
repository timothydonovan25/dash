#include "model.h"
#include <algorithm>
#include <cmath>

namespace dash {
int ShownNumber::show(bool known, float v) {
    if (!known || !std::isfinite(v)) return shown_ = UNKNOWN;
    if (shown_ == UNKNOWN || std::fabs(v - float(shown_) * step_) > limit_)
        shown_ = int(std::lround(std::clamp(v / step_, -1e6f, 1e6f)));
    return shown_;
}

static constexpr float COURSE_MIN_MPH = 3;     // slower, GPS noise turns the course

void Model::read(int64_t now_us) {
    now = now_us;
    g_settings.read(set);
    const bool tach_known = g_tach.read(tach) != 0 && health_get(Dev::Tach).reason != Reason::BusError;   // else no spark can arrive
    g_lamps.read(lamps);
    speed_known = g_speed.read(speed) != 0 && speed.shown_source != SpeedSource::None && now - speed.t_us < 500'000;
    if (!g_gear.read(gear)) gear.gear = -1;
    att_known = g_attitude.read(att) != 0 && att.valid && now - att.sample_us < 200'000;
    g_gps.read(gps);
    gps_known = gps_fresh(gps, now);
    g_clock.read(clock);
    g_power.read(power);
    g_totals.read(totals);
    log_seen = g_log.read(log) != 0;

    rpm_scale = (set.flash_rpm + 1200 + 999) / 1000 * 1000;
    const float rpm_now = float(tach.rpm);
    mph = mph_.show(speed_known, speed.shown_mph);
    rpm = rpm_.show(tach_known, rpm_now);
    if (rpm != UNKNOWN) rpm *= 50;
    rpm_px = std::clamp(bar_.show(true, rpm_now * BAR_W / float(rpm_scale)), 0, BAR_W);
    lean = lean_.show(att_known, att.lean_deg);
    lean_px = lean_bar_.show(att_known, std::clamp(att.lean_deg * 2.5f, -float(LEAN_PX_MAX), float(LEAN_PX_MAX)));
    pitch = pitch_.show(att_known, att.pitch_deg);
    auto cg = [this](ShownNumber& s, float g) { const int v = s.show(att_known, g); return v == UNKNOWN ? v : v * 5; };
    fwd_cg = cg(fwd_, att.fwd_g), lat_cg = cg(lat_, att.lat_g), vert_cg = cg(vert_, att.vert_g);

    const bool look = now >= next_ride_us_;        // the ride task is no faster, and a spark must not pay for its topics
    if (look) {
        next_ride_us_ = now + 10'000;
        g_lap.read(lap);
        g_gear_cal.read(cal);
        g_slip.read(slip);
        g_service.read(service);
        g_stunt.read(stunt);
    }
    delta = delta_.show(lap.phase == LapPhase::Timing && lap.delta_valid, float(lap.delta_ms));
    lap_ms = lap.phase == LapPhase::Timing ? std::max<int64_t>((now - lap.start_us) / 1000, 1) : 0;
    course = course_.show(gps_known && gps.speed_mph >= COURSE_MIN_MPH, gps.course_deg);
    if (course != UNKNOWN) course = course * 5 % 360;

    stunt_deg = stunt_.show(true, stunt.live.kind == StuntKind::None ? 0 : stunt.angle_deg);

    hour = minute = UNKNOWN;
    if (clock.valid) {
        constexpr int64_t DAY = 24 * 60;
        const int64_t m = (now + clock.utc_offset_us) / 60'000'000 + set.utc_offset_min;
        const int t = int((m % DAY + DAY) % DAY);
        hour = t / 60, minute = t % 60;
    }
    if (now >= next_history_us_) {
        next_history_us_ = std::max(next_history_us_ + 40'000, now);    // 456 samples = 18 s
        rpm_history.push(std::clamp(int(tach.rpm) * HISTORY_H / rpm_scale, 0, int(HISTORY_H)));
    }
}
}  // namespace dash
