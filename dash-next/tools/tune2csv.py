#!/usr/bin/env python3
"""Tuning log (logs/*.tun) -> one CSV per record type, next to the input: NAME_imu.csv, NAME_tach.csv, ...
Usage: tune2csv.py FILE.tun
Records are 20 bytes: u32 low half of the time in us, u8 type, u8 reserved, 7 x i16 (dash_core types.h).
A mark (type 0xFF, src/csv.h) starts the file and returns every minute with the full 64-bit time."""
import csv, os, struct, sys

SIZE, VERSION = 20, 1
IMU = ["ax", "ay", "az", "gx", "gy", "gz", "temp"]  # raw counts, chip axes
EDGE = ["interval_us", "accepted"]


def edge(v):
    return [(v[0] & 0xFFFF) | (v[1] & 0xFFFF) << 16, v[2]]


TYPES = {
    0: ("imu", IMU, list),
    1: ("tach", EDGE, edge),
    2: ("wheel_front", EDGE, edge),
    3: ("wheel_rear", EDGE, edge),
    4: ("speed", ["front_mph", "rear_mph", "fused_mph", "gps_mph"], lambda v: [x / 100 for x in v[:4]]),
    5: ("event", ["id", "argument"], lambda v: list(v[:2])),
}


def records(data):
    """Yields (time in us since boot, type, values). Skips what comes before the first mark."""
    full = None
    for at in range(0, len(data) - SIZE + 1, SIZE):
        t, kind = struct.unpack_from("<IB", data, at)
        if kind == 0xFF:
            version, magic, size, us = struct.unpack_from("<B4sHq", data, at + 5)
            if magic != b"DTUN" or size != SIZE or version != VERSION:
                raise ValueError(f"byte {at}: not a version {VERSION} tuning log")
            full = us
        elif full is not None:
            # Records of the two sources are up to 20 ms out of order, so the difference is signed
            full += (t - full + 2**31) % 2**32 - 2**31
            yield full, kind, struct.unpack_from("<7h", data, at + 6)


def convert(path):
    with open(path, "rb") as f:
        data = f.read()
    rows = {}
    for t, kind, v in records(data):
        if kind not in TYPES:
            raise ValueError(f"unknown record type {kind}")
        rows.setdefault(kind, []).append((t, v))
    if data and not rows:
        print("no records")
    for kind, r in sorted(rows.items()):
        name, columns, decode = TYPES[kind]
        r.sort(key=lambda x: x[0])
        out = f"{os.path.splitext(path)[0]}_{name}.csv"
        with open(out, "w", newline="") as f:
            w = csv.writer(f)
            w.writerow(["t_s", *columns])
            w.writerows([f"{t / 1e6:.6f}", *decode(v)] for t, v in r)
        print(f"{out}: {len(r)} rows")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    try:
        convert(sys.argv[1])
    except (OSError, ValueError) as e:
        sys.exit(f"{sys.argv[1]}: {e}")
