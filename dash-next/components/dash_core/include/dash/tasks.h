// Every task's core and priority, in one place. The reasons are in DESIGN.md section 3.
#pragma once

namespace dash::task {
struct Spec { const char* name; int core, priority, stack; };
// Core 1: only our own code. Interrupts at level 3: tach, wheels, 1 kHz tick, lamp I2C.
inline constexpr Spec RT{"rt", 1, 24, 6144};         // IMU, wheels, speed, attitude, gear
inline constexpr Spec POD{"pod", 1, 22, 4096};       // button poll, 1 kHz
inline constexpr Spec UI{"ui", 1, 10, 12288};        // drawing; whatever core 1 has left
// Core 0: everything that may block, plus IDF (esp_timer 22, later ESP-Hosted 23).
inline constexpr Spec POWER{"power", 0, 24, 4096};   // sleeps until key-off; must beat the radio
inline constexpr Spec GPS{"gps", 0, 12, 4096};
inline constexpr Spec LOG{"log", 0, 11, 4096};       // takes row snapshots, never touches the card
inline constexpr Spec RIDE{"ride", 0, 10, 8192};     // laps and riding features, 100 Hz (DESIGN2.md)
inline constexpr Spec STORE{"store", 0, 5, 8192};    // card, NVS, totals, housekeeping
inline constexpr Spec CONSOLE{"console", 0, 2, 6144};
}  // namespace dash::task
