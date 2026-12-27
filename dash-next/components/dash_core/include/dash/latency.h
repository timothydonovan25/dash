// Latency histograms: 8 buckets per octave (12.5 % resolution), 1 us to 2 s, ~700 bytes each.
// One writer context per probe. record() is ~20 instructions and safe in interrupts.
// Percentiles report the upper edge of the bucket: never better than the truth. Max is exact.
#pragma once
#include <atomic>
#include <cstdint>

namespace dash {
class LatencyHist {
public:
    static constexpr int BUCKETS = 160;
    static constexpr inline __attribute__((always_inline)) int bucket(uint32_t us) {
        if (us < 8) return int(us);
        const int e = 31 - __builtin_clz(us);            // us in [2^e, 2^(e+1))
        const int b = (e - 2) * 8 + int((us >> (e - 3)) & 7);
        return b < BUCKETS ? b : BUCKETS - 1;
    }
    static constexpr uint32_t upper_us(int b) {
        if (b < 8) return uint32_t(b);
        const int e = b / 8 + 2;
        return ((8u + uint32_t(b % 8) + 1) << (e - 3)) - 1;
    }
    inline __attribute__((always_inline)) void record(int64_t dt_us) {
        const uint32_t v = dt_us < 0 ? 0 : dt_us > 0x7fffffff ? 0x7fffffffu : uint32_t(dt_us);
        auto& n = n_[bucket(v)];
        n.store(n.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        if (v > max_.load(std::memory_order_relaxed)) max_.store(v, std::memory_order_relaxed);
    }
    struct Summary { uint32_t count, p50_us, p99_us, max_us; };
    Summary summary() const;
    void reset();   // any task; a sample recorded at the same instant may be lost
private:
    std::atomic<uint32_t> n_[BUCKETS]{};
    std::atomic<uint32_t> max_{0};
};

// X(id, name printed, target worst case in us (0 = none), what starts it -> what ends it)
#define DASH_PROBES(X) \
    X(TachIsr, "tach edge>isr", 0)          /* hardware capture -> interrupt body */ \
    X(TachLatch, "tach edge>latch", 1000)   /* hardware capture -> I2C STOP of the lamp write */ \
    X(LampBusWait, "lamp bus wait", 0)      /* lamp data ready -> its I2C start */ \
    X(PodPeriod, "pod poll period", 0)      /* sample -> next sample: bounds contact -> sample */ \
    X(ButtonAccept, "button>accept", 3000)  /* first sample that saw it -> event queued */ \
    X(ButtonPixel, "button>pixel", 20000)   /* ButtonEvent.t_us -> first changed strip queued */ \
    X(RpmPixel, "rpm>pixel", 5000)          /* TachState.t_us -> strip with the new value queued */ \
    X(SpeedPixel, "speed>pixel", 5000)      /* SpeedState.t_us of the change -> same */ \
    X(SpeedEdge, "wheel edge>speed", 0)     /* wheel edge -> SpeedState published */ \
    X(FullScreen, "full screen", 14000)     /* first strip queued -> last strip sent */ \
    X(ImuAge, "imu sample>attitude", 2000)  /* data-ready edge -> AttitudeState published */ \
    X(SpiHold, "sd holds spi", 300)         /* longest time the SD driver keeps the bus */ \
    X(SdBusy, "sd card busy", 0)            /* card busy time, bus free meanwhile */ \
    X(GpsUse, "gps end>published", 2000)    /* last byte -> GpsState published */ \
    X(LogRow, "log row lateness", 0)        /* planned row time -> snapshot taken */ \
    X(KeyOffSave, "key-off>saved", 0)       /* threshold crossed -> totals safe */ \
    X(BootFrame, "boot>first frame", 500000) /* app start -> backlight on; one sample */ \
    X(RideStep, "ride step", 5000)          /* one pass of the ride task, waits included */

enum class Probe : uint8_t {
#define X(id, name, target) id,
    DASH_PROBES(X)
#undef X
    Count
};
struct ProbeInfo { const char* name; uint32_t target_us; };
extern const ProbeInfo PROBE[int(Probe::Count)];
extern LatencyHist g_latency[int(Probe::Count)];
inline __attribute__((always_inline)) void probe(Probe p, int64_t dt_us) { g_latency[int(p)].record(dt_us); }
}  // namespace dash
