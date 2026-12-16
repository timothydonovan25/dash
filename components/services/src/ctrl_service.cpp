// `ctrl` — core 0, priority 18, 500 Hz.
//
// The only latency-critical task on the bike. Tach edge to shift lamp has to
// stay under about 3 ms. The tach ISR wakes this task at the edge, so the
// lamps are decided then rather than at the next 500 Hz tick (which was up
// to 2 ms of the budget on its own); one I2C write to the LED driver is
// about 0.1 ms at 1 MHz. Everything else here is bookkeeping on the tick.
//
// Nothing in this file is allowed to block, allocate, touch the filesystem
// or log. If a line here can wait, it belongs in `logic`.
#include "services/services.hpp"
#include "core/shift/shift.hpp"
#include "core/gear/gear.hpp"
#include "core/ecu/ecu.hpp"
#include "core/stack.hpp"
#include "core/tach/tach.hpp"
#include "core/fusion/speed.hpp"
#include "core/power/power.hpp"
#include "core/sweep/sweep.hpp"
#include "bsp/pins.hpp"
#include "drivers/engine_sense.hpp"
#include "drivers/pca9955b.hpp"

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace services {
namespace {

constexpr uint32_t kHz = 500;
constexpr TickType_t kPeriod = pdMS_TO_TICKS(2);

// The LED driver comes out of a brown-out with every duty at zero and
// acknowledges as if nothing happened. The mask is only written when it
// changes, so without this a steady bar would stay dark until the rpm moved.
// Once a second is 0.1 ms of I2C per 500 ticks.
constexpr uint32_t kResendTicks = kHz;

// After a failed lamp write, wait this long before the next attempt rather
// than retrying every tick: a wedged bus would otherwise spend each tick in
// an I2C timeout (rule 5).
constexpr uint32_t kRetryTicks = kHz / 20;   // 50 ms

// A detail-log row every this many ticks: 50 Hz (core/log/detail.hpp).
constexpr uint32_t kDetailTicks = kHz / 50;

// What the detail log's tach row collects between two of its rows. Plain
// counters and maxima, a few adds a tick; nothing here touches a bus.
struct TachWindow {
    core::log::PulseWindow tach, front, rear;
    uint32_t tach_rej0 = 0, front_rej0 = 0, rear_rej0 = 0;   // totals at the last row
    uint32_t ring_us = 0;
    uint16_t edge_wakes = 0;
    uint32_t wake_lat_max_us = 0;
    uint32_t lamp_lat_max_us = 0;
    uint32_t work_max_us = 0;
    uint16_t lamp_writes = 0;
    uint16_t lamp_errors = 0;

    void read(const hal::IEngineSense::Counts& c) {
        if (c.tach_ring_us > ring_us) ring_us = c.tach_ring_us;
    }
    static void max_into(uint32_t& m, int64_t v) {
        if (v > 0 && static_cast<uint64_t>(v) > m) m = static_cast<uint32_t>(v);
    }
};

// Its own frame, not ctrl_task's: the loop sits near the 1 kB stack-frame limit.
__attribute__((noinline)) void read_ecu(hal::IEngine& engine, core::state::Engine& e) {
    e.ecu_adapter = engine.link().adapter;
    hal::EngineData ed;
    if (!engine.read(ed)) return;
    e.ecu_online = true;
    e.tps_pct = ed.tps_pct;
    e.engine_c = ed.engine_c;
    e.intake_c = ed.intake_c;
    e.map_kpa = ed.map_kpa;
    e.inj_raw = ed.inj_raw;
    e.ecu_rpm = ed.rpm;
    e.idle_sd_rpm = ed.idle_sd_rpm;
    e.ecu_batt_v = ed.batt_v;
}

// Just over the 1 kB frame limit since the rpm fallback (core::ecu::RpmPick)
// joined the loop's state; the 4 kB stack has room, and watch_stacks reports
// its high-water mark at 10 s of uptime.
DASH_BIG_FRAME_BEGIN
void ctrl_task(void* arg) {
    Deps& d = *static_cast<Deps*>(arg);

    core::tach::Meter      tach;
    core::tach::WheelMeter front;
    core::tach::WheelMeter rear;
    // `prev_mask` is what the pattern's hysteresis compares against, and
    // moves every tick; `lit_mask` is what the LED driver has acknowledged.
    // They differ only after a failed write, which is retried, not forgotten.
    uint8_t prev_mask = 0;
    uint8_t lit_mask = 0;
    // The one lamp fading in (core::shift::fade), decided with the mask;
    // `lit_fade` is what the driver has acknowledged. The tick writes a
    // change in it, quantised to 32 steps; an edge wake writes it only
    // along with a mask change.
    core::shift::Fade fade;
    core::shift::Fade lit_fade;
    uint8_t last_master = 0xFF;      // nothing valid yet, so the first pass writes
    uint8_t backlight_sent = 0xFF;   // likewise
    // The LED driver's own fault flags, as of the last once-a-second read.
    core::shift::LedFaults led_faults;
    // The backlight and the configuration registers are not hal::IShiftLamps
    // business; they are this driver's. Every write to I2C1 is made from this
    // task, so the bus has one user and the lamps never queue behind another.
    auto* leds = static_cast<drivers::Pca9955b*>(d.lamps);
    uint32_t ticks = 0;
    uint32_t retry_tick = 0;
    // The start-up sweep (core/sweep): the lamps follow the screen's tach up
    // and back, from render's first frame. If no frame has gone out by
    // kSweepWaitMs -- a dead panel -- there is no tach to follow, so skip it.
    bool sweep_done = false;
    constexpr uint32_t kSweepWaitMs = 3000;
    // CONFIG -> Shift -> Test lamps reruns the sweep from `test_start`.
    uint32_t lamp_test_seen = d.lamp_test_req.load(std::memory_order_relaxed);
    uint32_t test_start = 0;

    TickType_t next = xTaskGetTickCount();
    uint32_t late = 0;

    // The wheel rows of the health table, as of its generation `health_gen`.
    // One past the slot's own, so the first tick reads it.
    uint32_t health_gen = d.slots->health.generation() - 1;
    bool front_live = true;
    bool rear_live = true;

    // The detail log's tach row (core/log/detail.hpp). Static, so ctrl's
    // frame stays small; one ctrl task.
    static TachWindow tw;

    // Woken by the tach ISR on every edge past its refractory window.
    drivers::EngineSense::notify_on_tach(xTaskGetCurrentTaskHandle());

    auto tach_config = [&] {
        core::tach::Config tc;
        tc.pulses_per_rev = 1;
        tc.revs_per_pulse = d.settings->tach_revs_per_pulse;
        tc.tau_ms = d.settings->tach_smooth_ms;
        return tc;
    };

    // What the lamps should show now, from the tach as last updated. The
    // tick and an edge wake both come through here, so they cannot disagree.
    //
    // The raw rpm drives the lamps, not the smoothed one: smoothing is
    // for a needle a human reads, and putting it in this path would add
    // lag to the one number that must not have any.
    core::shift::Config sc;
    uint16_t lamp_rpm = 0;
    // The rpm in use (core::ecu::RpmPick), decided at each publish: the
    // tach's, or the ECU's while the pickup reads 0. The lamps and the peak
    // hold take the last one decided, a tick old at most.
    core::ecu::RpmPick rpm_pick;
    float rpm_used = 0.0f;
    bool  rpm_ecu = false;
    // The rpm before the last shift (core::shift::PeakHold), from the same
    // displayed rpm the screens draw, and its one lamp. Decided once a tick;
    // an edge wake between ticks keeps it.
    core::shift::PeakHold peak_hold;
    float   rpm_peak = 0.0f;
    uint8_t hold_bits = 0;
    // Over the limit the lamps blink (core::shift::Flasher). The phase is
    // time, so a steady over-rev with no mask change still toggles them:
    // the tick compares against lit_mask and writes each half.
    core::shift::Flasher flasher;
    auto decide_mask = [&]() -> uint8_t {
        const uint32_t now = d.clock->now_ms();
        const core::config::ShiftView sv = core::config::shift_view(*d.settings);
        sc.base_rpm = sv.base_rpm;
        sc.span_rpm = sv.span_rpm;
        sc.hysteresis_rpm = sv.hysteresis_rpm;
        sc.flash_rpm = sv.flash_rpm;
        sc.lead_ms = sv.lead_ms;

        // With a lead time set, the lamps go by where the rpm is heading
        // (core::shift::lamp_rpm); the rate is the tach's own, from the
        // edge timestamps, so it costs nothing here but a multiply.
        const uint16_t rpm = rpm_ecu ? static_cast<uint16_t>(rpm_used)
                                     : core::shift::lamp_rpm(tach.raw_rpm(), tach.rpm_rate(), sc);
        lamp_rpm = rpm;
        const uint32_t req = d.lamp_test_req.load(std::memory_order_relaxed);
        if (req != lamp_test_seen) {
            lamp_test_seen = req;
            test_start = now ? now : 1;
            sweep_done = false;
        }
        if (!sweep_done) {
            const uint32_t first = test_start ? test_start
                                              : (d.system ? d.system->first_frame_ms : 0);
            if (first != 0) {
                core::sweep::Config wc;
                wc.enabled = test_start != 0 || d.settings->gauge_sweep;
                // A lamp test takes its own time (CONFIG -> Shift -> Test time).
                wc.duration_ms = test_start != 0 ? d.settings->lamp_test_s * 1000u
                                                 : d.settings->sweep_ms;
                wc.peak_rpm = d.settings->shift_flash_rpm;
                // The test starts where lamp 1 starts to fade in
                // (core::shift::fade), so no part of it is dark.
                if (test_start != 0) {
                    wc.floor_rpm = 2.0f * core::shift::threshold(sc, 0) -
                                   core::shift::threshold(sc, 1);
                }
                const float road = front.mph() > rear.mph() ? front.mph() : rear.mph();
                const float sw = core::sweep::lamp_rpm(now - first, road, wc);
                if (sw < 0.0f) { sweep_done = true; test_start = 0; }
                else if (sw > rpm) lamp_rpm = static_cast<uint16_t>(sw);
            } else if (now > kSweepWaitMs || !d.settings->gauge_sweep) {
                sweep_done = true;
            }
        }
        const uint8_t m = core::shift::pattern(lamp_rpm, sc, prev_mask);
        prev_mask = m;   // the hysteresis is the pattern's alone
        // Not while they blink over the limit: all on or all off then.
        fade = core::shift::over_limit(lamp_rpm, sc) ? core::shift::Fade{}
                                                     : core::shift::fade(lamp_rpm, sc, m);
        fade.level = static_cast<uint8_t>(fade.level & 0xF8);
        if (fade.level == 0) fade.bit = 0;
        // Dark while the supply is failing. `power` blanked the lamps
        // directly, but the duty this task holds is still the bright one
        // until its tick sends master 0, so an edge wake in between (a dip
        // with the engine running) relit them on the rail holding the board
        // up. The mask going to 0 here covers both paths.
        if (d.power_fail.load(std::memory_order_relaxed)) {
            fade = {};
            return 0;
        }
        return flasher.apply(static_cast<uint8_t>(m | hold_bits),
                             core::shift::over_limit(lamp_rpm, sc), now, sc);
    };

    // After a failed lamp write, the next attempt waits kRetryTicks.
    auto may_try = [&] {
        return d.lamps && static_cast<int32_t>(ticks - retry_tick) >= 0;
    };

    watchdog_join();
    for (;;) {
        watchdog_feed();
        hal::IEngineSense::Counts c;
        const hal::Status s = d.sense ? d.sense->read(c) : hal::Status::NotPresent;
        const int64_t work_start_us = esp_timer_get_time();

        core::tach::WheelConfig fc;
        fc.circumference_mm = d.settings->front_circumference_mm;
        fc.pulses_per_rev   = d.settings->front_pulses_per_rev;
        fc.tau_ms           = d.settings->wheel_smooth_ms;
        core::tach::WheelConfig rc;
        rc.circumference_mm = d.settings->rear_circumference_mm;
        rc.pulses_per_rev   = d.settings->rear_pulses_per_rev;
        rc.tau_ms           = d.settings->wheel_smooth_ms;

        tach.update(c.tach_pulses, c.tach_edge_us, c.t_us, tach_config());
        front.update(c.front_pulses, c.front_edge_us, c.t_us, fc);
        rear.update(c.rear_pulses, c.rear_edge_us, c.t_us, rc);
        if (hal::ok(s)) {
            tw.tach.update(c.tach_pulses, c.tach_edge_us);
            tw.front.update(c.front_pulses, c.front_edge_us);
            tw.rear.update(c.rear_pulses, c.rear_edge_us);
            tw.read(c);
        }

        // The held peak first, so this tick's lamps carry it. Not during the
        // start-up sweep, which owns the lamps.
        rpm_peak = sweep_done ? peak_hold.update(rpm_ecu ? rpm_used : tach.rpm(), d.clock->now_ms(),
                                                 d.settings->shift_peak_hold_ms)
                              : 0.0f;
        hold_bits = rpm_peak > 0.0f
            ? core::shift::hold_lamp(static_cast<uint16_t>(rpm_peak), sc) : 0;

        // Lamps first, before publishing anything. The rider's shift point
        // does not wait on a struct copy.
        const uint8_t mask = decide_mask();
        ++ticks;
        // The once-a-second jobs are spread over different ticks, so no tick
        // carries more than one of them on top of the lamps.
        const uint32_t phase = ticks % kResendTicks;
        const bool resend = phase == 0;
        hal::Status lamp_status = hal::Status::Ok;
        bool wrote = false;
        // One failed write ends this tick's I2C: each one can cost a 2 ms
        // timeout and a bus reset, and a second in the same tick doubled
        // that. The once-a-second resend obeys the hold too.
        auto failed = [&](hal::Status st) {
            retry_tick = ticks + kRetryTicks;
            if (hal::ok(lamp_status)) lamp_status = st;
        };

        // A re-init `keeper` asked for after the LED driver faulted. Done
        // here because this is the task that writes the part: from keeper,
        // on core 1, it raced the lamp writes and zeroed the master duty
        // behind this loop's back, which left the lamps dark for good.
        if (take_retry(d, core::state::Dev::LedDriver) && d.lamps) {
            const hal::Status is = d.lamps->init();
            wrote = true;
            if (hal::ok(is)) {
                // init() leaves every output at zero: send everything again.
                lit_mask = static_cast<uint8_t>(~mask);
                lit_fade = {};
                last_master = 0xFF;
                backlight_sent = 0xFF;
                retry_tick = ticks;
            } else {
                failed(is);
            }
        }

        if (may_try() && (mask != lit_mask || fade != lit_fade || resend)) {
            const hal::Status ms = d.lamps->set_mask(mask, fade.bit, fade.level);
            if (hal::ok(ms)) {
                lit_mask = mask;
                lit_fade = fade;
            } else {
                failed(ms);
            }
            wrote = true;
        }

        // The master duty is the brightness control. On USB the whole board
        // shares a 500 mA port, so it is capped there. The VIN sense says
        // which supply it is; until it has a reading, a turning engine is
        // the fallback evidence that this is the bike, as it was on the S3
        // board, which had no VIN sense at all.
        const core::power::Source src =
            core::power::classify(d.slots->elec.get().vbat);
        const bool full = src == core::power::Source::Bike ||
                          (src == core::power::Source::Unknown && tach.running());
        // Dark while the supply is failing: the lamps are the biggest load
        // on the rail that is still holding the board up (see `power`).
        const uint8_t master = d.power_fail.load(std::memory_order_relaxed)
            ? 0
            : core::power::lamp_master_pct(
                  full, d.settings->shift_brightness_pct,
                  static_cast<uint8_t>(bsp::kShiftDutyUsbMax * 100 / 255));
        if (may_try() && master != last_master) {
            const hal::Status ms = d.lamps->set_master(master);
            if (hal::ok(ms)) last_master = master;
            else failed(ms);
            wrote = true;
        }

        // The backlight, which `keeper` decides and this task sends: on
        // change, and once a second regardless, which is what restores it
        // after an LED-driver brown-out. Dark at once while the supply is
        // failing, without waiting for keeper's next pass.
        const uint8_t backlight = d.power_fail.load(std::memory_order_relaxed)
            ? 0
            : d.backlight_pct.load(std::memory_order_relaxed);
        if (leds && may_try() &&
            (backlight != backlight_sent || phase == kResendTicks / 3)) {
            const hal::Status bs = leds->set_backlight(backlight);
            if (hal::ok(bs)) backlight_sent = backlight;
            else failed(bs);
            wrote = true;
        }

        // A browned-out LED driver acknowledges with every IREF at zero and
        // looks alive. Its configuration goes again once a second, whether
        // or not it has complained (about 0.3 ms of I2C). Its fault flags are
        // read first (about 0.1 ms more): they hold what it found over the
        // last second, and the refresh clears them.
        if (leds && may_try() && phase == 2 * kResendTicks / 3) {
            uint8_t mode2 = 0;
            uint8_t eflag[4] = {};
            const hal::Status fs = leds->read_faults(mode2, eflag);
            if (hal::ok(fs)) {
                led_faults = core::shift::decode_led_faults(
                    mode2, eflag, bsp::kLedLamp0, bsp::kLedLampCount,
                    bsp::kLedBacklight0, bsp::kLedBacklightCount);
            } else {
                failed(fs);
            }
            const hal::Status cs = leds->refresh_config();
            if (!hal::ok(cs)) failed(cs);
            wrote = true;
        }

        const uint32_t now_ms_early = d.clock->now_ms();

        // A wheel sensor `logic` has found dead (read 0 at speed) is skipped,
        // so the speedo falls through to the other wheel, then GPS, instead
        // of showing 0 mph for the rest of the ride. The table is re-read
        // only when `keeper` has published a new one (it publishes on
        // change), not copied whole every 2 ms for two of its rows.
        if (const uint32_t gen = d.slots->health.generation(); gen != health_gen) {
            health_gen = gen;
            const core::state::Health hl = d.slots->health.get();
            front_live = hl[core::state::Dev::FrontWheel].state != core::state::DevState::Fault;
            rear_live = hl[core::state::Dev::RearWheel].state != core::state::DevState::Fault;
        }
        const core::state::Gnss g = d.slots->gnss.get();

        // The speed every screen, the odometer and the gear go by: the front
        // wheel unless the fused filter (`logic`, its last pass) has thrown
        // it out -- a wheelie, a locked front, a sensor that has just died --
        // and then the fused speed (core::fusion::shown_speed_mph).
        const core::state::Fused fu = d.slots->fused.get();
        core::state::Motion m;
        m.front_mph = front.mph();
        m.rear_mph = rear.mph();
        m.gps_mph = g.speed_mph;
        m.best_mph = core::fusion::shown_speed_mph(
            m.front_mph, hal::ok(s) && front_live,
            m.rear_mph, hal::ok(s) && rear_live,
            m.gps_mph, g.fix,
            fu.speed_mph, fu.speed_valid, fu.rejected);
        m.gear_mph = core::gear::road_mph(m.rear_mph, hal::ok(s) && rear_live, m.best_mph);

        core::state::Engine e;
        e.shift_mask = prev_mask;   // what the rpm lights; the held lamp apart
        e.shift_hold = static_cast<uint8_t>(hold_bits & ~prev_mask);
        e.rpm_peak = rpm_peak;
        e.led_faults = led_faults;
        e.shift_flash = core::shift::over_limit(lamp_rpm, sc);
        if (d.engine && d.settings->ecu_on) read_ecu(*d.engine, e);
        // The pickup's rpm is first-hand and does not wait on a radio; the
        // ECU's stands in only while the pickup has read 0 for 2 s.
        rpm_used = rpm_pick.pick(tach.rpm(), e.ecu_online, e.ecu_rpm, now_ms_early);
        rpm_ecu = rpm_pick.from_ecu();
        e.rpm = rpm_used;
        e.rpm_from_ecu = rpm_ecu;
        e.neutral = c.neutral;
        // Needs both rpm and road speed, and this is the one task that has
        // them first-hand. Before the publish: it was once set after it, on
        // a copy nobody read again, and the gear read 0 on every screen.
        e.gear = core::gear::estimate(rpm_used, m.gear_mph, c.neutral,
                                      core::config::gear_view(*d.settings));
        d.slots->engine.publish(e);
        d.slots->motion.publish(m);

        // Only a write says anything about the LED driver. A quiet tick is
        // not evidence either way, and the resend makes sure there is at
        // least one write a second for the tracker to see.
        const uint32_t now_ms = now_ms_early;
        if (wrote) {
            ++tw.lamp_writes;
            if (!hal::ok(lamp_status)) ++tw.lamp_errors;
            if (hal::ok(lamp_status)) {
                d.health->report_ok(core::state::Dev::LedDriver, now_ms);
            } else {
                d.health->report_error(core::state::Dev::LedDriver,
                                       static_cast<int32_t>(lamp_status), now_ms);
            }
        }

        TachWindow::max_into(tw.work_max_us, esp_timer_get_time() - work_start_us);

        // The detail log's row, at 50 Hz. Built from what this tick already
        // has; pushing it is a copy into PSRAM that never waits.
        if (ticks % kDetailTicks == 0) {
            core::log::TachRow row;
            row.t_ms = now_ms;
            row.tach = tw.tach.take();
            row.front = tw.front.take();
            row.rear = tw.rear.take();
            row.tach_rejected = c.tach_rejected - tw.tach_rej0;
            row.front_rejected = static_cast<uint16_t>(c.front_rejected - tw.front_rej0);
            row.rear_rejected = static_cast<uint16_t>(c.rear_rejected - tw.rear_rej0);
            row.tach_ring_us = tw.ring_us;
            row.raw_rpm = tach.raw_rpm();
            row.rpm = tach.rpm();
            row.rpm_rate = tach.rpm_rate();
            row.lamp_rpm = lamp_rpm;
            row.mask = lit_mask;
            row.neutral = c.neutral;
            row.sense_ok = hal::ok(s);
            row.front_mph = m.front_mph;
            row.rear_mph = m.rear_mph;
            row.edge_wakes = tw.edge_wakes;
            row.wake_lat_max_us = tw.wake_lat_max_us;
            row.lamp_lat_max_us = tw.lamp_lat_max_us;
            row.work_max_us = tw.work_max_us;
            row.lamp_writes = tw.lamp_writes;
            row.lamp_errors = tw.lamp_errors;
            row.late = static_cast<uint16_t>(late);
            if (d.tach_log && d.settings->detail_log) d.tach_log->push(row);
            if (hal::ok(s)) {
                tw.tach_rej0 = c.tach_rejected;
                tw.front_rej0 = c.front_rejected;
                tw.rear_rej0 = c.rear_rejected;
            }
            tw.ring_us = 0;
            tw.edge_wakes = 0;
            tw.wake_lat_max_us = 0;
            tw.lamp_lat_max_us = 0;
            tw.work_max_us = 0;
            tw.lamp_writes = 0;
            tw.lamp_errors = 0;
        }

        // Until the next tick, every tach edge wakes this loop to decide the
        // lamps again from the new interval: the edge is when the rpm
        // changes, so it is when the lamps should. Only the lamps: the rest
        // is the tick's, and an edge wake costs a counter read, the pattern
        // and (only when it changed) one 10-byte write.
        const TickType_t due = next + kPeriod;
        for (;;) {
            const int32_t left = static_cast<int32_t>(due - xTaskGetTickCount());
            if (left <= 0) break;
            if (ulTaskNotifyTake(pdTRUE, static_cast<TickType_t>(left)) == 0) break;

            hal::IEngineSense::Counts ec;
            if (!d.sense || !hal::ok(d.sense->read(ec))) continue;
            ++tw.edge_wakes;
            tw.tach.update(ec.tach_pulses, ec.tach_edge_us);
            tw.read(ec);
            // The edge to this task acting on it: the core-0 budget, measured.
            TachWindow::max_into(tw.wake_lat_max_us,
                                 static_cast<int64_t>(ec.t_us - ec.tach_edge_us));
            tach.update(ec.tach_pulses, ec.tach_edge_us, ec.t_us, tach_config());
            const uint8_t em = decide_mask();
            if (em != lit_mask && may_try()) {
                const hal::Status es = d.lamps->set_mask(em, fade.bit, fade.level);
                const uint32_t t = d.clock->now_ms();
                ++tw.lamp_writes;
                if (!hal::ok(es)) ++tw.lamp_errors;
                if (hal::ok(es)) {
                    // The whole path, edge to lamp written: the 3 ms budget.
                    TachWindow::max_into(tw.lamp_lat_max_us,
                                         esp_timer_get_time() -
                                             static_cast<int64_t>(ec.tach_edge_us));
                    lit_mask = em;
                    lit_fade = fade;
                    d.health->report_ok(core::state::Dev::LedDriver, t);
                } else {
                    retry_tick = ticks + kRetryTicks;
                    d.health->report_error(core::state::Dev::LedDriver,
                                           static_cast<int32_t>(es), t);
                }
            }
        }

        // Missing a deadline here is the one timing failure on this bike that
        // a rider would feel, so it is counted and shown on DIAG → System
        // rather than logged where nobody looks.
        //
        // Lateness against the schedule, not the length of the sleep: a tick
        // that overran (a stuck I2C write, a flash write freezing the core)
        // finds its deadline already past and does not wait. After an
        // overrun the schedule restarts from now instead of running the
        // missed ticks back to back.
        next = due;
        const TickType_t woke = xTaskGetTickCount();
        if (woke - next > 1) {
            if (d.system) d.system->ctrl_late = static_cast<uint16_t>(++late);
            next = woke;
        }
    }
}

DASH_BIG_FRAME_END
}  // namespace

void start_ctrl(Deps& d) {
    // Core 0, above everything else on it. The BLE controller runs at 23 and
    // would outrank this, which is why §11.4 pins the radio to core 1.
    xTaskCreatePinnedToCore(ctrl_task, "ctrl", 4096, &d, 18, nullptr, 0);
    (void)kHz;
}

}  // namespace services
