#!/usr/bin/env python3
"""Unit test for tools/ctor_sweep.py's literal-pool load parser (pc_literal).

Capstone 5 prints a zero-displacement pc-relative load as `ldr r0, [pc]` (no `, #0`), older
releases as `ldr r0, [pc, #0]`; both must yield displacement 0, so a constructor that reads the
pool word right after the next instruction still tracks its register. Runs without capstone or
the ROM: importing ctor_sweep loads neither.

  python3 tools/tests/test_ctor_sweep.py
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import ctor_sweep  # noqa: E402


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
