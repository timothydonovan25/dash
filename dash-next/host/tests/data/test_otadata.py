"""Run: python3 host/tests/data/test_otadata.py"""
import os, struct, sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../tools"))
from otadata import ENTRY, SECTOR, active, crc, entries, try_ota1

assert crc(1) == 0x4743989A  # the entry of any ESP-IDF board that starts ota_0


def part(*e):
    return b"".join(struct.pack(ENTRY, s, b"\xff" * 20, st, crc(s)).ljust(SECTOR, b"\xff") if s else b"\xff" * SECTOR for s, st in e)


def refused(d):
    try:
        try_ota1(d)
    except ValueError:
        return True
    return False


for old, slot in ((part((1, 2), (0, 0)), 1), (part((4, 4), (5, 2)), 0), (part((7, 0xFFFFFFFF), (6, 2)), 1)):
    new = try_ota1(old)
    e = entries(new)
    assert active(e) == slot and e[slot][0] % 2 == 0 and e[slot][1] == 0
    keep = (1 - slot) * SECTOR
    assert new[keep:keep + SECTOR] == old[keep:keep + SECTOR]
    aborted = bytearray(new)
    struct.pack_into("<I", aborted, slot * SECTOR + 24, 4)  # what the bootloader does at the second start
    assert active(entries(aborted)) == 1 - slot
assert refused(part((0, 0), (0, 0))) and refused(part((2, 2), (1, 2))) and refused(part((1, 0), (0, 0))) and refused(b"")
print("ok")
