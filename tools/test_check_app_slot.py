#!/usr/bin/env python3
"""Tests of tools/check_app_slot.py.   python3 tools/test_check_app_slot.py"""
import contextlib
import io
import os
import struct
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import check_app_slot as cas  # noqa: E402

SLOT = 0x140000


def entry(kind, sub, offset, size, name):
    return b"\xaa\x50" + struct.pack("<BBII", kind, sub, offset, size) + name.ljust(16, b"\0") + bytes(4)


def merged(app_bytes, app1=SLOT, table=True):
    rows = [entry(1, 2, 0x9000, 0x5000, b"nvs"), entry(1, 0, 0xE000, 0x2000, b"otadata"),
            entry(0, 16, 0x10000, SLOT, b"app0"), entry(0, 17, 0x150000, app1, b"app1"),
            entry(1, 130, 0x290000, 0x1000, b"spiffs")]
    head = b"\xff" * cas.TABLE_AT + (b"".join(rows) if table else b"")
    return head.ljust(0x10000, b"\xff") + b"\xe9" * app_bytes


class Slot(unittest.TestCase):
    def run_on(self, *images):
        with tempfile.TemporaryDirectory() as d:
            paths = []
            for i, image in enumerate(images):
                paths.append(os.path.join(d, f"board{i}-merged.bin"))
                with open(paths[-1], "wb") as f:
                    f.write(image)
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                rc = cas.main(paths)
        return rc, out.getvalue()

    def test_an_app_that_fills_its_slot_fits(self):
        rc, out = self.run_on(merged(SLOT))
        self.assertEqual(rc, 0)
        self.assertIn("0 free", out)

    def test_one_byte_more_does_not(self):
        rc, out = self.run_on(merged(SLOT + 1))
        self.assertEqual(rc, 1)
        self.assertIn("1 over its 1310720-byte slot", out)

    def test_the_smallest_app_slot_counts(self):
        self.assertEqual(self.run_on(merged(SLOT, app1=SLOT - 0x10000))[0], 1)

    def test_one_bad_image_among_good_ones_fails_and_is_named(self):
        rc, out = self.run_on(merged(100), merged(SLOT + 1), merged(100))
        self.assertEqual(rc, 1)
        self.assertIn("board1-merged.bin", out)
        self.assertNotIn("board0", out)

    def test_an_image_without_a_table_is_refused(self):
        self.assertEqual(self.run_on(merged(100, table=False))[0], 1)

    def test_an_image_without_an_app_is_refused(self):
        self.assertEqual(self.run_on(merged(0))[0], 1)


if __name__ == "__main__":
    unittest.main()
