// One word per device. Any task or interrupt may set its own device; anyone may read.
#pragma once
#include <cstdint>

namespace dash {
// In order of importance: the SPEED screen names the first faulty one.
enum class Dev : uint8_t { Lamps, Imu, WheelFront, WheelRear, Pod, Gps, Card, Supply, Totals, Tach, Count };
enum class DevState : uint8_t { Starting, Ok, Absent, Fault };
enum class Reason : uint8_t {
    None, NoReply, WrongId, BusError, Timeout, Quiet, Stuck, Reset, BadData, Full, ReadFailed, WriteFailed, Count
};
struct Health {
    DevState state;
    Reason reason;
    uint16_t faults;          // transitions into Fault since boot
};
void health_set(Dev d, DevState s, Reason r = Reason::None);  // cheap, call every cycle
Health health_get(Dev d);
const char* dev_name(Dev d);
const char* reason_text(Reason r);
}  // namespace dash
