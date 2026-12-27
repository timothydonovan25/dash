"""Run: python3 host/tests/data/test_tune2csv.py"""
import os, struct, sys, tempfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../tools"))
import tune2csv


def rec(t, kind, *v):
    return struct.pack("<IBB7h", t % 2**32, kind, 0, *(list(v) + [0] * (7 - len(v))))


def mark(t):
    return struct.pack("<IBB4sHq", t % 2**32, 0xFF, 1, b"DTUN", 20, t)


T = 3 * 2**32 - 500  # the low half wraps during the test
data = (rec(1, 0) + mark(T) + rec(T + 10, 0, 1, -2, 3, 4, 5, 6, 7) + rec(T + 900, 1, 6666 - 65536 * 0, 0, 1)
        + rec(T + 700, 0, 9) + rec(T + 1000, 2, -1, 1, 0) + rec(T + 2000, 4, 3012, -1, 2990, 0)
        + mark(T + 60_000_000) + rec(T + 60_000_001, 5, 3, 4) + b"\1\2\3")  # power cut inside a record
with tempfile.TemporaryDirectory() as d:
    p = os.path.join(d, "s001.tun")
    open(p, "wb").write(data)
    tune2csv.convert(p)
    read = lambda n: open(os.path.join(d, f"s001_{n}.csv")).read().split()
    s = lambda us: f"{us / 1e6:.6f}"
    assert read("imu") == ["t_s,ax,ay,az,gx,gy,gz,temp", s(T + 10) + ",1,-2,3,4,5,6,7", s(T + 700) + ",9,0,0,0,0,0,0"]
    assert read("tach")[1] == s(T + 900) + ",6666,1"
    assert read("wheel_front")[1] == s(T + 1000) + ",131071,0"
    assert read("speed")[1] == s(T + 2000) + ",30.12,-0.01,29.9,0.0"
    assert read("event")[1] == s(T + 60_000_001) + ",3,4"
    open(p, "wb").write(b"x" * 4 + b"\xff" + b"y" * 15)
    try:
        tune2csv.convert(p)
        raise SystemExit("a foreign file was accepted")
    except ValueError:
        pass
print("ok")
