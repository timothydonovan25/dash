#!/usr/bin/env python3
"""The only way to use the board. Boots an image ONCE from ota_1, runs console commands, then restarts the
present firmware and restores its saved data. ota_0 and the first otadata copy are never written.

  . the ESP-IDF export.sh first, then:
  python3 tools/board.py <build>/dash_next.bin [--secs 20] [--cmd "hist reset" --cmd "sim 9000 second" ...]

Commands go out from 2 s after the restart, one every 1.5 s ("" = pause). One user at a time: it waits for its turn."""
import argparse, binascii, fcntl, glob, os, struct, subprocess, sys, tempfile, time
import serial

PORT = "/dev/ttyACM0"
SERIAL = "E8:F6:0A:E7:C2:03"
SAVE = os.path.expanduser("~/.local/share/dash-backups/trials")


def esptool(*a):
    for _ in range(4):
        r = subprocess.run([sys.executable, "-m", "esptool", "--chip", "esp32p4", "-p", PORT, "--after", "no-reset", *a],
                           capture_output=True, text=True, timeout=120)
        if not r.returncode:
            return
        time.sleep(1.5)
    raise RuntimeError(r.stdout[-600:] + r.stderr[-300:])


def opened():
    s = serial.Serial()
    s.port, s.baudrate, s.timeout, s.dtr, s.rts = PORT, 115200, 0.1, True, True
    end = time.time() + 8
    while True:
        try:
            s.open()
            return s
        except serial.SerialException:
            if time.time() > end:
                raise
            time.sleep(0.05)


def restart_and_read(secs, cmds=()):
    s, out = opened(), b""
    s.dtr = False; s.rts = True; time.sleep(0.1); s.rts = False
    t0, todo = time.time(), [(2 + 1.5 * i, c) for i, c in enumerate(cmds)]
    while time.time() - t0 < secs:
        try:
            out += s.read(4096)
            if todo and time.time() - t0 > todo[0][0]:
                s.write((todo.pop(0)[1] + "\n").encode())
        except (serial.SerialException, OSError):
            s.close(); s = opened(); s.rts = False; s.dtr = False
    s.close()
    return out.decode("utf8", "replace")


def stable_ok():
    f = tempfile.mktemp()
    esptool("read-flash", "0x21000", "0x2000", f)
    d = open(f, "rb").read(); os.unlink(f)
    seq, = struct.unpack_from("<I", d, 0)
    st, crc = struct.unpack_from("<II", d, 24)
    return seq == 1 and st == 2 and crc == binascii.crc32(struct.pack("<I", 1), 0xffffffff)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("image"); p.add_argument("--secs", type=float, default=20); p.add_argument("--cmd", action="append", default=[])
    a = p.parse_args()
    img = open(a.image, "rb").read()
    if img[:1] != b"\xe9" or b"dash_next" not in img[:512] or len(img) > 0x600000:
        sys.exit("not a dash_next image")
    if not any(SERIAL in x for x in glob.glob("/dev/serial/by-id/*")):
        sys.exit("the test board is not connected")
    secs = min(max(a.secs, 3.5 + 1.5 * len(a.cmd)), 300)
    with open("/tmp/dash-next-board.lock", "w") as lk:
        fcntl.flock(lk, fcntl.LOCK_EX)
        if not stable_ok():
            sys.exit("the present firmware is not the stable one: stop and report")
        os.makedirs(SAVE, exist_ok=True)
        nvs = os.path.join(SAVE, time.strftime("nvs-%F-%H%M%S.bin"))
        esptool("read-flash", "0x11000", "0x10000", nvs)
        ota = tempfile.mktemp()
        rec = struct.pack("<I", 2) + b"\xff" * 20 + struct.pack("<II", 0, binascii.crc32(struct.pack("<I", 2), 0xffffffff))
        open(ota, "wb").write(rec.ljust(0x1000, b"\xff"))
        try:
            esptool("write-flash", "0x640000", a.image, "0x22000", ota)
            print(restart_and_read(secs, a.cmd))
        finally:
            os.unlink(ota)
            restart_and_read(3)                       # any restart ends the trial: the bootloader marks it aborted
            ok = stable_ok()
            esptool("write-flash", "0x11000", nvs)
            old = restart_and_read(12)
            ran = "from ota_0, stable" in old
            crash = "Rebooting" in old or "Guru" in old
            gps = [l for l in old.splitlines() if "receiver:" in l][-1:]
            print(f"--- present firmware: record {'ok' if ok else 'BAD'}, {'running' if ran else 'NOT SEEN RUNNING'}, "
                  f"{'CRASHED' if crash else 'no crash'}, GPS {gps[0].split('receiver:')[1].strip() if gps else 'not reported'}")


if __name__ == "__main__":
    main()
