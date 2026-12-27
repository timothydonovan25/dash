#!/usr/bin/env python3
"""Works on a saved copy of the 8 kB otadata partition. Never touches a board.
  otadata.py show FILE               which slot starts, and why
  otadata.py try-ota1 FILE OUT       copy that starts ota_1 ONCE; the present ota_0 entry stays as it is
The bootloader turns NEW into PENDING_VERIFY at the first start and into ABORTED at the next one. So write NEW:
an entry written as PENDING_VERIFY would be aborted before its first start."""
import struct, sys, zlib

SECTOR, ENTRY = 0x1000, "<I20sII"  # esp_ota_select_entry_t: seq, label, state, crc
STATES = {0: "NEW", 1: "PENDING_VERIFY", 2: "VALID", 3: "INVALID", 4: "ABORTED", 0xFFFFFFFF: "UNDEFINED"}


def crc(seq):
    return zlib.crc32(struct.pack("<I", seq), 0xFFFFFFFF)


def entries(data):
    """[(seq, state, usable)] of both sectors."""
    if len(data) != 2 * SECTOR:
        raise ValueError(f"otadata has 8192 bytes, this file {len(data)}")
    out = []
    for i in range(2):
        seq, _, state, c = struct.unpack_from(ENTRY, data, i * SECTOR)
        out.append((seq, state, seq not in (0, 0xFFFFFFFF) and c == crc(seq) and state not in (3, 4)))
    return out


def active(e):
    good = [i for i in range(2) if e[i][2]]
    return max(good, key=lambda i: e[i][0]) if good else None


def try_ota1(data):
    e = entries(data)
    now = active(e)
    if now is None or e[now][0] % 2 != 1 or e[now][1] not in (2, 0xFFFFFFFF):
        raise ValueError("ota_0 is not the confirmed active slot: there would be nothing to fall back to")
    seq = e[now][0] + 1  # even = ota_1
    out = bytearray(data)
    at = (1 - now) * SECTOR
    out[at:at + SECTOR] = struct.pack(ENTRY, seq, b"\xff" * 20, 0, crc(seq)).ljust(SECTOR, b"\xff")
    return bytes(out)


def show(data):
    e = entries(data)
    for i, (seq, state, good) in enumerate(e):
        print(f"entry {i}: seq {seq:#x} -> ota_{(seq - 1) % 2}  {STATES.get(state, hex(state))}  {'usable' if good else 'not usable'}")
    now = active(e)
    print("starts:", "ota_0 (no usable entry)" if now is None else f"ota_{(e[now][0] - 1) % 2}")


if __name__ == "__main__":
    try:
        if len(sys.argv) == 3 and sys.argv[1] == "show":
            show(open(sys.argv[2], "rb").read())
        elif len(sys.argv) == 4 and sys.argv[1] == "try-ota1":
            new = try_ota1(open(sys.argv[2], "rb").read())
            open(sys.argv[3], "xb").write(new)
            show(new)
        else:
            sys.exit(__doc__)
    except (OSError, ValueError) as err:
        sys.exit(str(err))
