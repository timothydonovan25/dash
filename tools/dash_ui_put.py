#!/usr/bin/env python3
"""Put a layout (.dui) onto the dash's card over the USB console, no drive mode.

    tools/dash_ui_put.py my-layout.dui [--name my-layout.dui] [--port /dev/ttyACM0]

The dash checks it with decode() and writes ui/<name> through a .tmp; if it
is the active layout it shows at once (main/serial_buttons.cpp `ui put`).
"""
import argparse, os, sys, time
import serial

ap = argparse.ArgumentParser()
ap.add_argument("file")
ap.add_argument("--name")
ap.add_argument("--port", default="/dev/ttyACM0")
a = ap.parse_args()
data = open(a.file, "rb").read()
name = a.name or os.path.basename(a.file)
s = serial.Serial(a.port, 115200, timeout=0.2)
time.sleep(0.3)
s.read(1 << 16)

def send(line):
    s.write(line.encode() + b"\n")
    s.flush()
    time.sleep(0.02)

send(f"ui put {name} {len(data)}")
for i in range(0, len(data), 64):
    send("ui " + data[i:i + 64].hex())
end = time.time() + 5
buf = b""
while time.time() < end:
    buf += s.read(4096)
    for ln in buf.decode(errors="replace").splitlines():
        if ln.startswith("ui put:") and "ready" not in ln:
            print(ln)
            sys.exit(0 if ": ok" in ln else 1)
print("no answer from the dash")
sys.exit(1)
