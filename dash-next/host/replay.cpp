// Synthetic rides through the real lap code: each lap, its error against the truth, the delta at its end.
//   replay [--hz 1|10] [--noise ft] [--lost %] [--laps n] [--jitter ms] [--seed n] [--bend] [--eight]
// Exit code 1 = a lap is missing, or without noise an error passes the goal of DESIGN2.md section 6.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "dash/parts.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "synth/ride.h"
using namespace dash;
using namespace synth;
bool dash::card_job(CardJob&) { return false; }            // no card here

int main(int argc, char** argv) {
    Options o;
    o.laps = 6;
    o.pace = {1, 1.05, 0.97, 1.1, 1.08, 1.12};
    bool bend = false, fig8 = false;
    for (int i = 1; i < argc; i++) {
        const auto is = [&](const char* n) { return !strcmp(argv[i], n); };
        if (is("--bend")) { bend = true; continue; }
        if (is("--eight")) { fig8 = true; continue; }
        const char* name = argv[i];
        char* end = nullptr;
        const double v = i + 1 < argc ? strtod(argv[i + 1], &end) : 0;
        const bool number = end && end != argv[i + 1] && !*end;
        if (number && is("--hz") && (v == 1 || v == 10)) o.hz = int(v);
        else if (number && is("--noise") && v >= 0 && v < 1000) o.noise_m = v * M_PER_FT;
        else if (number && is("--lost") && v >= 0 && v < 100) o.lost = v / 100;
        else if (number && is("--laps") && v >= 1 && v <= 1000) o.laps = int(v);
        else if (number && is("--jitter") && v >= 0 && v <= 900) o.jitter_us = int64_t(v * 1000);
        else if (number && is("--seed") && v >= 0 && v < 4e9) o.seed = uint32_t(v);
        else {
            fprintf(stderr, "bad option: %s\nreplay [--hz 1|10] [--noise ft] [--lost %%] [--laps n] [--jitter ms] [--seed n] [--bend] [--eight]\n", name);
            return 2;
        }
        i++;
    }
    const Track track = fig8 ? eight() : oval();
    if (bend) o.line_s = fig8 ? 0 : 150 + M_PI * 20;      // a quarter circle into the first bend, 40 m radius
    const Ride ride = make(track, o);

    lap_init();
    Driver d;
    GpsState first = ride.gps.front();                    // the line, set at 6 mph on its place
    first.lat_deg = ride.line_lat, first.lon_deg = ride.line_lon, first.course_deg = ride.line_heading, first.speed_mph = 6;
    d.in.now_us = first.fix_us = first.rx_us = 1'000'000;
    d.in.gps = first, d.in.gps_new = true;
    d.command(RideCommand::SetLine);
    d.step();

    printf("%.0f m, %d Hz, noise %.1f ft, %.0f %% lost\n%4s %10s %10s %8s %8s\n", track.length, o.hz, o.noise_m / M_PER_FT, o.lost * 100,
           "lap", "true s", "timed s", "error ms", "delta s");
    double worst = 0, delta = 0;
    size_t laps = 0;
    d.after = [&] {
        LapEvent e;
        Popup p;
        while (g_popups.pop(p)) {}
        while (g_lap_events.pop(e)) {
            if (e.kind == LapEvent::Stop) printf("     timing stopped at %.3f s\n", double(e.t_us) / 1e6);
            if (e.kind != LapEvent::Finish) continue;
            // The true lap that ended closest to this event
            size_t k = 1;
            while (k + 1 < ride.cross_us.size() && ride.cross_us[k] + 1'000'000 < e.t_us) k++;
            const double t = double(ride.cross_us[k] - ride.cross_us[k - 1]) / 1000, err = e.ms - t;
            worst = std::max(worst, std::fabs(err));
            printf("%4u %10.3f %10.3f %+8.1f %+8.2f\n", e.lap, t / 1000, e.ms / 1000.0, err, delta);
            laps++;
        }
        const LapState l = g_lap.get();
        delta = l.delta_valid ? l.delta_ms / 1000.0 : 0;
    };
    d.ride(ride);
    const double goal = o.hz == 10 ? 5 : 20;
    const bool ok = laps == size_t(o.laps) && (o.noise_m > 0 || worst < goal);
    printf("%zu of %d laps, worst error %.1f ms, goal %.0f ms%s: %s\n", laps, o.laps, worst, goal, o.noise_m > 0 ? " (without noise only)" : "",
           ok ? "ok" : "FAILED");
    return !ok;
}
