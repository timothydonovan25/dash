// Track memory: lap_step() with a card in memory. The storage task answers every 20 ms, the mount shows up to 500 ms late.
#include "bench.h"
#include "lap_limits.h"
#include "tracks.h"

CardJob* g_waiting;
Card* g_card;
bool dash::card_job(CardJob& j) {
    if (g_waiting) return false;
    j.state = CardJob::Busy;
    g_waiting = &j;
    return true;
}
void storage_poll() {
    if (!g_waiting) return;
    CardJob* j = g_waiting;
    g_waiting = nullptr;
    j->state = g_card ? run_card_job(*j, *g_card) : CardJob::Failed;
}

namespace {
struct CardBench : Bench {
    int n = 0;
    CardBench(Card* c) {
        g_card = c;
        after = [this] { tick(); };
    }
    void tick() {
        collect();
        if (++n % 2 == 0) storage_poll();
        if (n % 50 == 0) in.log.mounted = g_card != nullptr;
    }
    void fix_at(double lat, double lon, float mph = 20, float course = 90) {
        GpsState g{};
        g.fix = true, g.hdop = 1, g.sats = 9;
        g.fix_us = g.rx_us = in.now_us;
        g.lat_deg = lat, g.lon_deg = lon, g.speed_mph = mph, g.course_deg = course;
        in.gps = g, in.gps_new = true;
    }
    void set_line(double lat, double lon) {
        fix_at(lat, lon);
        command(RideCommand::SetLine);
        step();
    }
};
constexpr double FT = 0.3048 / M_PER_DEG;                 // one foot of latitude
std::string name(int i) {
    char b[24];
    snprintf(b, sizeof b, "dn/track%02d.bin", i);
    return b;
}
}  // namespace

TEST(track_saved_and_recalled) {
    Card card;
    const Track t = oval();
    Options o;
    o.laps = 3;
    const Ride r = make(t, o);
    LapState first;
    {
        CardBench b(&card);
        b.idle(2'000'000);
        CHECK(card.reads == 0 && g_lap.get().track == -1);
        b.line_at(r);
        b.ride(r);
        b.idle(500'000);
        first = g_lap.get();
        CHECK(first.track == 0 && card.file.size() == 1 && card.file.count(name(0)));
        CHECK(b.seen.count(PopupKind::SaveFailed) == 0);
    }
    Options o2 = o;                                       // the next day: another start, the same place
    o2.laps = 2, o2.pace = {1.1};
    const Ride again = make(t, o2);
    CardBench b(&card);
    b.idle(2'000'000);
    int delta = 0;
    b.after = [&] { b.tick(); delta += g_lap.get().count == 0 && g_lap.get().delta_valid; };
    b.ride(again);
    CHECK(b.seen.count(PopupKind::TrackFound) == 1 && b.seen.popups[0].arg == 0);
    const LapState l = g_lap.get();
    CHECK_NEAR(l.line_lat, first.line_lat, 0);
    CHECK_NEAR(l.line_lon, first.line_lon, 0);
    CHECK(l.count == 2 && l.splits_known && delta > 1000);                 // a delta in the very first lap
    CHECK(l.record_ms == l.best_ms && l.record_ms < first.record_ms);
    b.idle(500'000);
    CardBench c(&card);                                   // and the new record is there
    c.idle(1'500'000);
    c.fix_at(r.line_lat, r.line_lon);
    c.idle(500'000);
    CHECK(g_lap.get().record_ms == l.record_ms && g_lap.get().count == 0 && g_lap.get().best_ms == 0);
}
TEST(track_distances) {
    Card card;
    {
        CardBench b(&card);
        b.idle(2'000'000);
        b.set_line(45, 7);
        b.idle(300'000);
        b.set_line(45 + 290 * FT, 7);                     // the same track, moved
        b.idle(300'000);
        CHECK(card.file.size() == 1);
        b.set_line(45 + 600 * FT, 7);                     // 310 ft from the moved line
        b.idle(300'000);
        CHECK(card.file.size() == 2 && g_lap.get().track == 1);
    }
    for (const double ft : {1520.0, 1480.0}) {
        CardBench b(&card);
        b.idle(2'000'000);
        b.fix_at(45 + (600 + ft) * FT, 7);
        b.idle(500'000);
        CHECK((g_lap.get().phase != LapPhase::NoLine) == (ft < 1500));
        CHECK(g_lap.get().track == (ft < 1500 ? 1 : -1));
    }
}
TEST(track_moved_line_starts_the_record_over) {
    Card card;
    const Ride r = make(oval(), {});
    CardBench b(&card);
    b.idle(2'000'000);
    b.line_at(r);
    b.ride(r);
    b.idle(500'000);
    CHECK(g_lap.get().record_ms > 0 && card.file[name(0)].size() > 1000);
    b.set_line(r.line_lat + 100 * FT, r.line_lon);
    b.idle(500'000);
    CHECK(g_lap.get().record_ms == 0 && !g_lap.get().splits_known && g_lap.get().track == 0);
    CHECK(card.file.size() == 1 && card.file[name(0)].size() == sizeof(lap::TrackHead));
}
TEST(track_sixteen_then_the_oldest_goes) {
    Card card;
    {
        CardBench b(&card);
        b.idle(2'000'000);
        for (int i = 0; i < 16; i++) {
            b.set_line(45 + i, 7);
            b.idle(300'000);
        }
        CHECK(card.file.size() == 16 && g_lap.get().track == 15);
    }
    {
        CardBench b(&card);                               // use track 0 again: now 1 is the oldest
        b.idle(2'000'000);
        b.fix_at(45, 7);
        b.idle(500'000);
        CHECK(g_lap.get().track == 0);
    }
    CardBench b(&card);
    b.idle(2'000'000);
    b.set_line(10, 7);
    b.idle(500'000);
    CHECK(card.file.size() == 16 && g_lap.get().track == 1);
}
TEST(track_forget) {
    Card card;
    CardBench b(&card);
    b.idle(2'000'000);
    b.command(RideCommand::ForgetTrack);                  // nothing to forget
    b.step();
    CHECK(b.seen.count(PopupKind::TrackForgotten) == 0);
    b.set_line(45, 7);
    b.idle(500'000);
    CHECK(card.file.size() == 1);
    b.command(RideCommand::ForgetTrack);
    b.step();
    b.fix_at(45, 7);                                      // still there: it must not come back
    b.idle(500'000);
    CHECK(card.file.empty() && g_lap.get().phase == LapPhase::NoLine && g_lap.get().track == -1);
    CHECK(b.seen.count(PopupKind::TrackForgotten) == 1 && b.seen.count(PopupKind::TrackFound) == 0);
    b.set_line(45, 7);                                    // set, and forgotten while it is being written
    b.command(RideCommand::ForgetTrack);
    b.step();
    b.idle(500'000);
    CHECK(card.file.empty());
}
TEST(track_no_card_then_a_card) {
    CardBench b(nullptr);
    b.idle(1'000'000);
    b.set_line(45, 7);
    b.idle(5'000'000);
    CHECK(g_lap.get().phase != LapPhase::NoLine && g_lap.get().track == -1 && b.seen.count(PopupKind::SaveFailed) == 0);
    b.idle(60'000'000);
    CHECK(b.seen.count(PopupKind::SaveFailed) == 1);      // told once
    Card card;
    g_card = &card;
    b.idle(2'000'000);
    CHECK(card.file.size() == 1 && g_lap.get().track == 0);
}
TEST(track_swapped_card_does_not_get_the_old_list) {
    Card a, other;
    CardBench b(&a);
    b.idle(2'000'000);
    for (int i = 0; i < 5; i++) {
        b.set_line(45 + i, 7);
        b.idle(300'000);
    }
    CHECK(a.file.size() == 5 && g_lap.get().track == 4);
    g_card = nullptr;
    b.idle(1'000'000);
    CHECK(g_lap.get().track == -1 && g_lap.get().phase != LapPhase::NoLine);     // the line stays in use
    g_card = &other;
    b.idle(2'000'000);
    CHECK(other.file.empty());
    b.fix_at(45, 7);                                      // a track of the old card only
    b.idle(1'000'000);
    CHECK(b.seen.count(PopupKind::TrackFound) == 0);
    b.set_line(20, 7);
    b.idle(500'000);
    CHECK(other.file.size() == 1 && other.file.count(name(0)) && a.file.size() == 5);
    g_card = nullptr;                                     // the first card again
    b.idle(1'000'000);
    g_card = &a;
    b.idle(2'000'000);
    b.fix_at(47, 7);
    b.idle(1'000'000);
    CHECK(g_lap.get().track == 2 && b.seen.count(PopupKind::SaveFailed) == 0);
}
TEST(track_bad_files) {
    Card card;
    const Ride r = make(oval(), {});
    {
        CardBench b(&card);
        b.idle(2'000'000);
        b.line_at(r);
        b.ride(r);
        b.idle(500'000);
    }
    const auto good = card.file[name(0)];
    const auto open = [&] {
        CardBench b(&card);
        b.idle(2'000'000);
        b.fix_at(r.line_lat, r.line_lon, 0);
        b.idle(500'000);
        return g_lap.get();
    };
    CHECK(open().record_ms > 0);
    for (const size_t at : {size_t(0), size_t(9), size_t(40), size_t(70)}) {
        card.file[name(0)] = good;
        card.file[name(0)][at] ^= 1;                      // the header
        CHECK(open().phase == LapPhase::NoLine);
    }
    for (const size_t at : {size_t(80), good.size() - 1}) {
        card.file[name(0)] = good;
        card.file[name(0)][at] ^= 0x80;                   // the points: the line stays, the record starts over
        const LapState l = open();
        CHECK(l.phase != LapPhase::NoLine && l.track == 0 && l.record_ms == 0 && l.splits_known);
    }
    for (const size_t len : {size_t(0), size_t(5), size_t(71), size_t(100), good.size() - 4}) {
        card.file[name(0)] = good;
        card.file[name(0)].resize(len);
        const LapState l = open();
        CHECK(l.record_ms == 0 && (l.phase == LapPhase::NoLine) == (len < 72));
    }
    card.file[name(0)] = good;
    card.file[name(0)][4] = 2;                            // written by a newer version: not read, not replaced
    const auto newer = card.file[name(0)];
    CardBench b(&card);
    b.idle(2'000'000);
    b.set_line(r.line_lat, r.line_lon);
    b.idle(500'000);
    CHECK(card.file[name(0)] == newer && card.file.count(name(1)) && g_lap.get().track == 1);
}
TEST(track_power_cut_in_a_write) {
    // Cut at every step of the write that saves a new record: the next start finds the old record or the new one
    const Ride r = make(oval(), {});
    Card before;
    {
        CardBench b(&before);
        b.idle(2'000'000);
        b.line_at(r);
        b.idle(500'000);
    }
    int with = 0, without = 0;
    for (int cut = 0; cut < 9; cut++) {
        Card card = before;
        {
            CardBench b(&card);
            b.idle(2'000'000);
            b.after = [&] {
                if (g_waiting && g_waiting->op == CardJob::Write && card.steps_left > 1000) card.steps_left = cut;
                b.tick();
            };
            Options o;
            o.laps = 1;
            b.ride(make(oval(), o));
            b.idle(500'000);
        }
        card.steps_left = 1 << 30;
        CardBench b(&card);
        b.idle(2'000'000);
        b.fix_at(r.line_lat, r.line_lon, 0);
        b.idle(500'000);
        const LapState l = g_lap.get();
        CHECK(l.phase != LapPhase::NoLine && l.track == 0);
        (l.record_ms ? with : without)++;
    }
    CHECK(with > 0 && without > 0);
}
TEST(track_failing_card_is_told_once_and_tried_again) {
    Card card;
    CardBench b(&card);
    b.idle(2'000'000);
    card.steps_left = 0;
    b.set_line(45, 7);
    b.idle(35'000'000);
    CHECK(b.seen.count(PopupKind::SaveFailed) == 1);
    card.steps_left = 1 << 30;
    b.idle(11'000'000);
    CHECK(card.file.size() == 1);
}
TEST(track_checksum) {
    static uint8_t buf[lap::Tracks::FILE_MAX];
    for (size_t i = 0; i < sizeof buf; i++) buf[i] = uint8_t(i * 7);
    const uint32_t sum = lap::checksum(buf, sizeof buf);
    for (const size_t at : {size_t(0), sizeof buf / 2, sizeof buf - 1}) {
        buf[at] ^= 0x80;
        CHECK(lap::checksum(buf, sizeof buf) != sum);
        buf[at] ^= 0x80;
    }
}
TEST(sim_lap_never_reaches_the_card) {
    Card card;
    CardBench b(&card);
    b.idle(2'000'000);
    b.set_line(45.0001, 7);                               // a real track, close to the oval
    b.idle(500'000);
    const auto real = card.file;
    CHECK(real.size() == 1);
    g_lap_sim_mph = 100;
    b.idle(60'000'000);
    LapState l = g_lap.get();
    CHECK(l.phase == LapPhase::Timing && l.count == 4 && l.splits_known && l.delta_valid && l.track == -1);
    CHECK(l.best_ms > 11'000 && l.best_ms < 14'000);      // 588 m at 45 to 49 m/s
    CHECK(b.seen.count(PopupKind::SaveFailed) == 0);
    g_lap_sim_mph = 0;
    b.idle(100'000);
    l = g_lap.get();
    CHECK(l.phase == LapPhase::NoLine && l.count == 0 && b.seen.events.back().kind == LapEvent::Stop);
    b.fix_at(45.0001, 7);
    b.idle(1'000'000);
    b.set_line(45.0001, 7);                               // until the restart nothing is saved
    b.idle(1'000'000);
    CHECK(card.file == real);
}
