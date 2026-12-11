#!/usr/bin/env python3
"""The handlebar pod from the laptop keyboard, over the board's USB serial.

    . ~/.espressif/v6.0.2/esp-idf/export.sh     # for pyserial
    python3 tools/pod_keys.py [-p /dev/ttyACMn]   # default: the first Espressif USB port

On a terminal that reports key releases (kitty, and others with the kitty
keyboard protocol), keys 1-5 ARE buttons A..E: held while held, several at
once, sent as `hold <mask>` lines. The firmware debounces and decodes them
like the pod's (a long press is holding the key), and Doom plays from them:
1 forward, 2 back, 3 left, 4 right, 5 fire/yes, 1+2 menu, 3+4 use.

Anywhere else the terminal sends presses but no releases, so a key counts
as held while its autorepeat keeps coming and for REPEAT_GAP_S after, still
sent as `hold <mask>` (shift+1..5 work the same). Doom plays, but a tap
holds for REPEAT_GAP_S, and only the last key pressed repeats, so 1+2 and
3+4 drop the first key after REPEAT_GAP_S.

--screen SECS also asks for the screen every SECS seconds and keeps it in
--shot (screen.png): the buttons and what they did, on one port
(tools/dash_screen.py, console `screen`).

Paused for flashing without quitting: SIGUSR1 lets go of the port, SIGUSR2
takes it back (the board's new port, unless -p), keys and log resume:
    kill -USR1 $(cat $XDG_RUNTIME_DIR/pod_keys.pid); python3 tools/flash_dev.py
    kill -USR2 $(cat $XDG_RUNTIME_DIR/pod_keys.pid)
(not pkill -f, which also signals, and kills, any shell whose command line names it)

A board that resets or is unplugged prints "board lost", then "board
connected" when it is back (on whatever ttyACM it comes back as, unless -p).

q / Ctrl-C quits. Prints the board's log alongside. Opens the port without
resetting the board (RTS is lowered before DTR). `hold` is the bike's
(main/serial_buttons.cpp); the demo has its touch zones.
"""
import argparse
import os
import re
import select
import signal
import sys
import time
import termios
import threading
import tty

import serial
from serial.tools import list_ports

SHORT = "12345"
LONG = "!@#$%"      # shift+1..5 on a US layout

# The kitty keyboard protocol: 1 disambiguate + 2 report press/repeat/release
# + 8 every key as an escape code. Focus reports (1004) let a key held when
# the window loses focus go, since its release goes to another window.
KITTY_ON = "\x1b[>11u\x1b[?1004h"
KITTY_OFF = "\x1b[<u\x1b[?1004l"
# CSI key[:alts] [; mods[:event]] [; text] u, and focus in/out.
KEY = re.compile(rb"\x1b\[(\d+)(?::[\d:]*)?(?:;(\d*)(?::(\d+))?)?(?:;[\d:]*)?u|\x1b\[([IO])")
RESEND_S = 0.25     # while held; the firmware lets go after 1 s of silence
# shortcut: KDE's default autorepeat delay is 600 ms; a longer one in the
# system settings needs this raised, or a held key flickers off once.
REPEAT_GAP_S = 0.65


def kitty_supported(fd):
    """Ask for the protocol's flags, then for the device attributes every
    terminal answers: a reply to the first before the second is support."""
    os.write(sys.stdout.fileno(), b"\x1b[?u\x1b[c")
    got = b""
    end = time.monotonic() + 0.5
    while time.monotonic() < end and not re.search(rb"\x1b\[\?[\d;]*c", got):
        if select.select([fd], [], [], 0.05)[0]:
            got += os.read(fd, 256)
    return re.search(rb"\x1b\[\?\d+u", got) is not None


def held_keys(fd, tx):
    """Keys 1-5 as held state, `hold <mask>` on every change and every
    RESEND_S while any is down."""
    mask, sent, last = 0, None, 0.0
    buf = b""

    def send():
        nonlocal sent, last
        tx(f"hold {mask}\n")
        sent, last = mask, time.monotonic()

    while True:
        if select.select([fd], [], [], RESEND_S)[0]:
            buf += os.read(fd, 256)
        for m in KEY.finditer(buf):
            if m.group(4):                      # focus: out drops everything
                if m.group(4) == b"O":
                    mask = 0
            else:
                key = int(m.group(1))
                mods = int(m.group(2) or 1) - 1
                event = int(m.group(3) or 1)    # 1 press, 2 repeat, 3 release
                if event != 3 and (key == ord("q") or (key == ord("c") and mods & 4)):
                    return
                if ord("1") <= key <= ord("5"):
                    bit = 1 << (key - ord("1"))
                    mask = mask & ~bit if event == 3 else mask | bit
            # every change, so a tap read whole in one go is still a press
            if mask != sent:
                send()
        # keep only an unfinished sequence at the end
        cut = buf.rfind(b"\x1b")
        buf = buf[cut:] if cut >= 0 and not KEY.match(buf[cut:]) else b""
        if mask and time.monotonic() - last >= RESEND_S:
            send()


def repeat_mask(down, now):
    """The buttons held: each key's last press or repeat at most REPEAT_GAP_S ago."""
    return sum(1 << i for i, t in enumerate(down) if now - t < REPEAT_GAP_S)


def repeat_keys(fd, tx):
    """Keys 1-5 (or shift+1-5) without releases: held while they autorepeat."""
    down = [-1e9] * 5
    sent = None
    while True:
        wait = RESEND_S if sent else None       # idle with nothing held: just wait
        if select.select([fd], [], [], wait)[0]:
            for k in os.read(fd, 256).decode("latin-1"):
                if k in ("q", "\x03", "\x04"):
                    return
                i = SHORT.find(k) if k in SHORT else LONG.find(k)
                if i >= 0:
                    down[i] = time.monotonic()
        mask = repeat_mask(down, time.monotonic())
        if mask != sent or mask:                # every change, and refreshed while held
            tx(f"hold {mask}\n")
            sent = mask


assert repeat_mask([0, 0.5, -1e9, 0, 0], 1.0) == 0b10   # only B within the gap


# USB serials of Espressif boards that are not a dash; the same list as
# NOT_DASH in build.sh. shortcut: a fixed list, add a new board's serial here.
NOT_DASH = ("D4:05:92:B6:50:B0",)   # K-line adapter (kline-adapter/test_fw)


def find_port():
    # A board that resets while its port is held open comes back as ttyACM1, 2...
    # None when only a board that is not a dash is plugged in: never talk to it.
    esp = [p for p in list_ports.comports() if p.vid == 0x303A]
    for p in esp:
        if (p.serial_number or "") not in NOT_DASH:
            return p.device
    return None if esp else "/dev/ttyACM0"


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("-p", "--port", default=None)
    ap.add_argument("--screen", type=float, default=0, help="seconds between screenshots; 0 for none")
    ap.add_argument("--shot", default="screen.png", help="where the screenshot goes")
    a = ap.parse_args()
    fixed = a.port
    a.port = a.port or find_port()
    if a.port is None:
        sys.exit("no dash found: only the K-line adapter is plugged in (NOT_DASH). Plug the dash in, or use -p")

    s = serial.Serial()
    s.baudrate, s.timeout = 115200, 0.2

    def open_port():
        s.port = a.port
        # The USB-Serial-JTAG resets the chip on DTR low with RTS high. Opening
        # with both False reset it every time: pyserial lowers DTR before RTS.
        # Open as the kernel does anyway (both high), then RTS down first.
        s.dtr = s.rts = True
        s.open()
        s.rts = False
        s.dtr = False

    open_port()
    paused = threading.Event()
    lost = threading.Event()        # the board reset or was unplugged; echo() reconnects

    def say(msg):
        sys.stdout.write(f"\r\n[pod_keys: {msg}]\r\n")
        sys.stdout.flush()

    def lose():
        if paused.is_set() or lost.is_set():
            return
        lost.set()
        s.close()
        say(f"board lost ({a.port})")

    def tx(line):
        if paused.is_set() or lost.is_set():
            return                  # keys pressed while paused or lost go nowhere
        try:
            s.write(line.encode())
        except (serial.SerialException, OSError, TypeError):
            lose()                  # a no-op if pause() closed it under us

    def pause(*_):
        if paused.is_set():
            return
        try:
            s.write(b"hold 0\n")       # nothing stays held while away
        except (serial.SerialException, OSError):
            pass
        paused.set()                # before close, so the threads see why it failed
        s.close()
        sys.stdout.write(f"\r\n[pod_keys: paused, {a.port} free]\r\n")
        sys.stdout.flush()

    def resume(*_):
        if not paused.is_set():
            return
        end = time.monotonic() + 30     # the board is still enumerating after a flash
        while True:
            a.port = fixed or find_port()
            try:
                open_port()
                break
            except serial.SerialException:
                if time.monotonic() > end:
                    sys.stdout.write(f"\r\n[pod_keys: {a.port} not back, still paused; SIGUSR2 again]\r\n")
                    sys.stdout.flush()
                    return
                time.sleep(0.5)
        lost.clear()
        paused.clear()
        sys.stdout.write(f"\r\n[pod_keys: back on {a.port}]\r\n")
        sys.stdout.flush()

    signal.signal(signal.SIGUSR1, pause)
    signal.signal(signal.SIGUSR2, resume)
    pidfile = os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), "pod_keys.pid")
    with open(pidfile, "w") as f:
        f.write(f"{os.getpid()}\n")

    scr = None
    if a.screen:
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        from dash_screen import Screen
        scr = Screen()

    def echo():
        buf = b""
        while True:
            if paused.is_set():
                time.sleep(0.1)
                continue
            if lost.is_set():
                # it re-enumerates, maybe as another ttyACM: look again each try
                a.port = fixed or find_port()
                try:
                    open_port()
                except (serial.SerialException, OSError):
                    s.close()
                    time.sleep(0.5)
                    continue
                if paused.is_set():     # SIGUSR1 arrived meanwhile: let it go
                    s.close()
                    continue
                lost.clear()
                buf = b""
                say(f"board connected ({a.port})")
                continue
            try:
                d = s.read(4096)
            except (serial.SerialException, OSError, TypeError):
                lose()
                continue
            if not d:
                continue
            if scr is None:
                # the terminal is raw: give each \n its \r back
                sys.stdout.write(d.decode("utf-8", "replace").replace("\r", "").replace("\n", "\r\n"))
                sys.stdout.flush()
                continue
            # Line by line, so the screen's lines go to the decoder, not the terminal.
            buf += d
            *lines, buf = buf.split(b"\n")
            for raw in lines:
                line = raw.decode("utf-8", "replace").rstrip("\r")
                before = scr.frames
                if scr.feed(line):
                    if scr.frames != before:
                        scr.save(a.shot)
                    continue
                sys.stdout.write(line + "\r\n")
            sys.stdout.flush()

    def ask():
        while True:
            tx("screen\n")         # dropped while lost; resumes on reconnect
            time.sleep(a.screen)

    threading.Thread(target=echo, daemon=True).start()
    if scr is not None:
        threading.Thread(target=ask, daemon=True).start()
    fd = sys.stdin.fileno()
    old = termios.tcgetattr(fd)
    tty.setraw(fd)
    try:
        kitty = kitty_supported(fd)
        if kitty:
            print(f"{a.port}: 1-5 are A-E, held as long as you hold them; q quits\r")
            sys.stdout.write(KITTY_ON)
            sys.stdout.flush()
        else:
            print(f"{a.port}: 1-5 are A-E, held while they autorepeat (no kitty protocol); q quits\r")
        try:
            (held_keys if kitty else repeat_keys)(fd, tx)
        finally:
            if kitty:
                # The terminal first, so it is never left typing escape codes.
                sys.stdout.write(KITTY_OFF)
                sys.stdout.flush()
            tx("hold 0\n")
    finally:
        termios.tcsetattr(fd, termios.TCSADRAIN, old)
        s.close()
        try:
            os.remove(pidfile)
        except OSError:
            pass
        print()


if __name__ == "__main__":
    main()
