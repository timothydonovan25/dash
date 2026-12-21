#!/usr/bin/env python3
"""The phone link on one timeline: the dash's serial log and the phone's.

Starts the dash's `ble trace` (console, docs/console.md) and reads the
phone's DashLink log over adb, writes both, merged by arrival time, to a
file, and at the end (Ctrl-C or --secs) prints what the link did:

  - each Feed line: when the phone wrote it and when the dash's host task
    got it, matched by text, so the lag between them;
  - each Cover read: how long the phone waited for the answer, and how
    many Feed lines were stuck behind it;
  - the deepest ble queue on the dash, and any events it lost.

    python3 tools/blelink.py [--port /dev/ttyACM0] [--secs 120] [--out FILE]

Needs pyserial (the ESP-IDF python env has it) and adb with the phone on
USB, USB debugging on. Nothing else may hold the serial port.
"""
import argparse
import re
import subprocess
import sys
import threading
import time

import serial

PHONE_LINE = re.compile(r'-> (.*?) \((\d+) waiting\)$')
DASH_LINE = re.compile(r'trace feed (.*) \(queue (\d+)\)$')
READ_ASKED = re.compile(r'cover read asked, (\d+) lines waiting')
READ_DONE = re.compile(r'cover read answered in (\d+) ms, (-?\d+) bytes, held=(\w+), (\d+) lines waiting')
LOST = re.compile(r'(\d+) events lost to a full queue')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--port', default='/dev/ttyACM0')
    ap.add_argument('--secs', type=int, default=120)
    ap.add_argument('--out', default='blelink.log')
    a = ap.parse_args()

    events = []   # (host time, 'dash'|'phone', text)
    lock = threading.Lock()
    stop = threading.Event()

    def add(src, text):
        with lock:
            events.append((time.time(), src, text))
        print(f'{time.strftime("%H:%M:%S")} {src:5} {text}', flush=True)

    port = serial.Serial(a.port, 115200, timeout=0.2)
    port.write(f'ble trace {a.secs}\n'.encode())

    def read_dash():
        while not stop.is_set():
            line = port.readline().decode(errors='replace').rstrip()
            # The status block every 5 s is noise here; keep ble's own lines.
            if line and ('ble' in line or 'trace' in line or 'lost' in line):
                add('dash', line)

    subprocess.run(['adb', 'logcat', '-c'], check=False)
    adb = subprocess.Popen(['adb', 'logcat', '-v', 'brief', '-s', 'DashLink:V'],
                           stdout=subprocess.PIPE, text=True, errors='replace')

    def read_phone():
        for line in adb.stdout:
            if stop.is_set():
                break
            line = line.rstrip()
            if line and not line.startswith('-----'):
                add('phone', re.sub(r'^\w/DashLink\(\s*\d+\):\s*', '', line))

    threads = [threading.Thread(target=read_dash, daemon=True),
               threading.Thread(target=read_phone, daemon=True)]
    for t in threads:
        t.start()
    try:
        time.sleep(a.secs)
    except KeyboardInterrupt:
        pass
    stop.set()
    adb.terminate()

    with lock, open(a.out, 'w') as f:
        for t, src, text in events:
            f.write(f'{t:.3f} {src:5} {text}\n')
        summary(events)
    print(f'\nwrote {a.out}')


def summary(events):
    sent = {}          # Feed line text -> phone times not yet matched
    lags, waits, reads, lost = [], [], [], 0
    deepest = 0
    for t, src, text in events:
        if src == 'phone':
            m = PHONE_LINE.search(text)
            if m:
                sent.setdefault(m.group(1), []).append(t)
                waits.append(int(m.group(2)))
            m = READ_DONE.search(text)
            if m:
                reads.append((int(m.group(1)), int(m.group(2)), m.group(3), int(m.group(4))))
        else:
            m = DASH_LINE.search(text)
            if m:
                deepest = max(deepest, int(m.group(2)))
                q = sent.get(m.group(1))
                if q:
                    lags.append((t - q.pop(0), m.group(1)))
            m = LOST.search(text)
            if m:
                lost += int(m.group(1))

    print('\n---- summary ----')
    if lags:
        lags.sort()
        ms = [x * 1000 for x, _ in lags]
        print(f'Feed lines matched: {len(lags)}, phone write to dash: '
              f'median {ms[len(ms) // 2]:.0f} ms, worst {ms[-1]:.0f} ms ({lags[-1][1]!r})')
    else:
        print('Feed lines matched: none (is the dash tracing? is the phone app the logging build?)')
    unmatched = sum(len(v) for v in sent.values())
    if unmatched:
        print(f'Feed lines the phone wrote that the dash never logged: {unmatched}')
    if waits:
        print(f'Lines queued on the phone behind a write: most {max(waits)}')
    if reads:
        r = [x[0] for x in reads]
        print(f'Cover reads: {len(reads)}, answered in median {sorted(r)[len(r) // 2]} ms, '
              f'worst {max(r)} ms; lines stuck behind one: most {max(x[3] for x in reads)}; '
              f'failed: {sum(1 for x in reads if x[1] < 0)}')
    print(f'Deepest ble queue on the dash: {deepest} of 16; events lost: {lost}')


if __name__ == '__main__':
    sys.exit(main())
