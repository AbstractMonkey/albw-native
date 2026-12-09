#!/usr/bin/env python3
"""Unit test for tools/ctor_sweep.py's literal-pool load parser (pc_literal).

Capstone 5 prints a zero-displacement pc-relative load as `ldr r0, [pc]` (no `, #0`), older
releases as `ldr r0, [pc, #0]`; both must yield displacement 0, so a constructor that reads the
pool word right after the next instruction still tracks its register. Runs without capstone or
the ROM: importing ctor_sweep loads neither.

  python3 tools/tests/test_ctor_sweep.py
"""
import json
import os
import struct
import sys
import tempfile
import types
import unittest
from unittest import mock

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import ctor_sweep  # noqa: E402
import gen_data as gd  # noqa: E402


class LazyLoadTest(unittest.TestCase):
    """rd() and sweep() load the ROM image and the map on first use (no explicit _load() call),
    here from a synthetic albw-decomp-ai tree in a temporary directory."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        os.makedirs(os.path.join(self.tmp.name, "rom"))
        os.makedirs(os.path.join(self.tmp.name, "shared"))
        with open(os.path.join(self.tmp.name, "rom", "eu_code.bin"), "wb") as f:
            f.write(struct.pack("<4I", 0x11111111, 0x22222222, 0xDEADBEEF, 0x44444444))
        with open(os.path.join(self.tmp.name, "shared", "eu_usa_map.json"), "w") as f:
            json.dump({"00100000": {"eu": "00100000"}, "00100008": {"eu": "00100008"}}, f)
        names = ("code", "emap", "fn_of", "eu_of", "starts")
        self.saved = {n: getattr(ctor_sweep, n) for n in names}
        for n in names:
            setattr(ctor_sweep, n, None)
        self.dec = mock.patch.object(ctor_sweep, "DEC", self.tmp.name)
        self.dec.start()

    def tearDown(self):
        self.dec.stop()
        for n, v in self.saved.items():
            setattr(ctor_sweep, n, v)
        self.tmp.cleanup()

    def test_rd_loads_on_first_use(self):
        self.assertEqual(ctor_sweep.rd(gd.TEXT + 8), 0xDEADBEEF)
        self.assertEqual(ctor_sweep.fn_of, {gd.TEXT: "func_00100000", gd.TEXT + 8: "func_00100008"})

    def test_sweep_loads_on_first_use(self):
        seen = []

        class Cs:
            def __init__(self, arch, mode):
                pass

            def disasm(self, data, addr):
                seen.append((addr, len(data)))
                return iter(())

        fake = types.SimpleNamespace(Cs=Cs, CS_ARCH_ARM=0, CS_MODE_ARM=0)
        with mock.patch.dict(sys.modules, {"capstone": fake}):
            self.assertEqual(ctor_sweep.sweep(gd.TEXT), ([], [], 0))
        self.assertEqual(seen, [(gd.TEXT, 8)])   # up to the next function start


class PcLiteralTest(unittest.TestCase):
    def test_zero_displacement_capstone5(self):
        self.assertEqual(ctor_sweep.pc_literal("r0, [pc]"), ("r0", 0))

    def test_zero_displacement_explicit(self):
        self.assertEqual(ctor_sweep.pc_literal("r0, [pc, #0]"), ("r0", 0))

    def test_positive_hex(self):
        self.assertEqual(ctor_sweep.pc_literal("r1, [pc, #0x10]"), ("r1", 0x10))

    def test_positive_decimal(self):
        self.assertEqual(ctor_sweep.pc_literal("r12, [pc, #200]"), ("r12", 200))

    def test_negative_decimal(self):
        self.assertEqual(ctor_sweep.pc_literal("r2, [pc, #-4]"), ("r2", -4))

    def test_negative_hex(self):
        self.assertEqual(ctor_sweep.pc_literal("lr, [pc, #-0x8]"), ("lr", -8))

    def test_non_matching(self):
        for op in ("r0, [r1]", "r0, [r1, #4]", "r0, [sp, #0x10]", "r0, [pc, r1]",
                   "r0, [pc, #4]!", "r0, [pc], #4", "r0, =0x1234", "r0, [pc, #0x10", "r0, pc",
                   "[pc]", "r0, [pcx]"):
            with self.subTest(op=op):
                self.assertIsNone(ctor_sweep.pc_literal(op))


if __name__ == "__main__":
    unittest.main(verbosity=2)
