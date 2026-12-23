#!/usr/bin/env python3
"""Does each ESP32 image fit the app slot of its own partition table?

  tools/check_app_slot.py <image>-merged.bin ...

PlatformIO checks an image against the size its board file names, which need not be the slot the
image's own partition table gives it: three ESP32-C3 images went out up to 46 640 bytes too large
(L24-79). A merged image holds both, the table at 0x8000 and the app from the first app slot to the end
of the file. The app must fit the smallest app slot, since an update may write it to any of them.

Prints one line per image that does not fit, or whose table cannot be read, and exits 1.
"""
import os
import struct
import sys

TABLE_AT, TABLE_BYTES, ENTRY = 0x8000, 0xC00, 32
TYPE_APP = 0


def app_slots(merged):
    """(offset, size) of every app partition in the merged image's table, in table order."""
    slots = []
    for at in range(TABLE_AT, TABLE_AT + TABLE_BYTES, ENTRY):
        entry = merged[at:at + ENTRY]
        if len(entry) < ENTRY or entry[:2] != b"\xaa\x50":
            break
        kind, _, offset, size = struct.unpack("<BBII", entry[2:12])
        if kind == TYPE_APP:
            slots.append((offset, size))
    return slots


def check(merged):
    """(app bytes, slot bytes) of a merged image; ValueError when it has no table or no app."""
    slots = app_slots(merged)
    if not slots:
        raise ValueError("no partition table with an app slot at 0x8000")
    app = len(merged) - min(offset for offset, _ in slots)
    if app <= 0:
        raise ValueError("no app in its first app slot")
    return app, min(size for _, size in slots)


def main(paths):
    if not paths:
        sys.exit(__doc__)
    bad = 0
    for path in paths:
        name = os.path.basename(path)
        with open(path, "rb") as f:
            merged = f.read()
        try:
            app, slot = check(merged)
        except ValueError as e:
            print(f"FAIL {name}: {e}")
            bad += 1
            continue
        if app > slot:
            print(f"FAIL {name}: the app is {app} bytes, {app - slot} over its {slot}-byte slot")
            bad += 1
        elif len(paths) == 1:
            print(f"OK {name}: the app is {app} bytes, {slot - app} free in its {slot}-byte slot")
    if len(paths) > 1 and not bad:
        print(f"OK: {len(paths)} images fit their app slots")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
