#!/usr/bin/env python3
"""Unit tests for tools/indirect_args_scan.py (BOOT_LOG 129 / 228): reaching argument-register
writes across the control-flow graph and the per-offset pairing of ARM and Ghidra call sites.
The fixtures are small llvm-objdump-style listings modeled on the two blind spots of the first
scanner: EU 00310390 (003103B4, `mov r2, #0` before the `beq` that splits two animation calls;
Ghidra prints the `beq` target first) and EU 006257DC (00625804, the call at the merge point of
two predecessors that each write r2 = -1). No ROM, no build, no disassembler.

  python3 tools/tests/test_indirect_args_scan.py
"""
import contextlib
import io
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import indirect_args_scan as ias  # noqa: E402  (import must not run the CLI)


def dis(text):
    """llvm-objdump lines from `addr: [word] mnemonic operands` (word 00000000 when omitted)"""
    lines = []
    for line in text.strip().splitlines():
        addr, rest = line.split(":", 1)
        rest = rest.strip()
        word = "00000000"
        if rest[:8].strip() and all(c in "0123456789abcdef" for c in rest[:8]) and rest[8:9] == " ":
            word, rest = rest[:8], rest[9:].strip()
        op, _, args = rest.partition(" ")
        lines.append("  %s: %s     \t%s\t%s" % (addr.strip(), word, op, args.strip()))
    return ias.Dis(lines)


def scan(listing, start, end, text):
    d = dis(listing)
    arm = ias.arm_sites(d, start, end)
    cands, _ = ias.match_sites(arm, ias.ghidra_sites(text))
    return arm, [(a[0], a[1], g[0]) for a, g in cands]


# EU 00310390 shape: r2 = 0 written once before `beq`, shared by the anim-4 / anim-6 calls
SHOP_ARM = """
1000: push {r4, r7, lr}
1004: mov r7, r0
1008: ldrb r0, [r0, #0xae8]
100c: cmp r0, #0
1010: beq 0x1034
1014: ldr r0, [r7]
1018: mov r2, #0
101c: mov r1, #5
1020: ldr r3, [r0, #0xac]
1024: mov r0, r7
1028: blx r3
102c: pop {r4, r7, pc}
1030: 00706e20 rsbseq r2, r0, r0, lsr #28
1034: ldr r0, [r7, #0xad8]
1038: mov r2, #0
103c: cmp r0, #2
1040: ldr r0, [r7]
1044: ldr r3, [r0, #0xac]
1048: beq 0x105c
104c: mov r1, #4
1050: mov r0, r7
1054: blx r3
1058: pop {r4, r7, pc}
105c: mov r1, #6
1060: mov r0, r7
1064: blx r3
1068: pop {r4, r7, pc}
"""
SHOP_GHIDRA = """
void func_x(int *param_1)
{
  if ((char)param_1[0x2ba] != '\\0') {
    (**(code **)(*param_1 + 0xac))(param_1,5,0);
    return;
  }
  if (param_1[0x2b6] == 2) {
    (**(code **)(*param_1 + 0xac))(param_1,6,0);
  }
  else {
    (**(code **)(*param_1 + 0xac))(param_1,4);
  }
}
"""

# EU 006257DC shape: blx at the merge of `mvnge r2, #0; bge` and the default `mvn r2, #0` path
WALK_ARM = """
2000: push {r4, r5, r6, lr}
2004: mov r4, r0
2008: ldrb r1, [r0, #0x857]
200c: ldr r0, [r0]
2010: cmp r1, #2
2014: add r5, r4, #2048
2018: ldr r3, [r0, #0xac]
201c: bne 0x2034
2020: ldrsb r1, [r5, #92]
2024: cmp r1, #4
2028: mvnge r2, #0
202c: movge r0, r4
2030: bge 0x2040
2034: mov r0, r4
2038: mvn r2, #0
203c: mov r1, #3
2040: blx r3
2044: ldr r0, [r4]
2048: ldr r1, [r0, #0x98]
204c: mov r0, r4
2050: pop {r4, r5, r6, lr}
2054: bx r1
"""
WALK_GHIDRA = """
undefined4 func_y(int *param_1)
{
  int iVar2;
  if ((*(char *)((int)param_1 + 0x857) != '\\x02') || (iVar2 = (int)(char)param_1[0x217], iVar2 < 4))
  {
    iVar2 = 3;
  }
  (**(code **)(*param_1 + 0xac))(param_1,iVar2);
  return (**(code **)(*param_1 + 0x98))(param_1);
}
"""


class ReachingWrites(unittest.TestCase):
    def test_pre_branch_write_and_reordered_ghidra(self):
        arm, cands = scan(SHOP_ARM, 0x1000, 0x106C, SHOP_GHIDRA)
        self.assertEqual([(a, n, o, c) for a, n, o, c in arm],
                         [(0x1028, 3, 0xAC, 5), (0x1054, 3, 0xAC, 4), (0x1064, 3, 0xAC, 6)])
        # paired by r1 constant: the anim-4 call (EU 3104E0), not the anim-6 one Ghidra printed second
        self.assertEqual(cands, [(0x1054, 3, 2)])

    def test_merge_point(self):
        arm, cands = scan(WALK_ARM, 0x2000, 0x2058, WALK_GHIDRA)
        self.assertEqual([(a, n, o) for a, n, o, _ in arm], [(0x2040, 3, 0xAC), (0x2054, 1, 0x98)])
        self.assertEqual(cands, [(0x2040, 3, 2)])

    def test_fixed_texts_are_clean(self):
        _, cands = scan(SHOP_ARM, 0x1000, 0x106C, SHOP_GHIDRA.replace("(param_1,4)", "(param_1,4,0)"))
        self.assertEqual(cands, [])
        _, cands = scan(WALK_ARM, 0x2000, 0x2058, WALK_GHIDRA.replace("(param_1,iVar2)", "(param_1,iVar2,-1)"))
        self.assertEqual(cands, [])

    def test_order_pairing_alone_would_misplace(self):
        # without the r1 constants the in-order pairing would flag the anim-6 site instead
        d = dis(SHOP_ARM)
        arm = [(a, n, o, None) for a, n, o, _ in ias.arm_sites(d, 0x1000, 0x106C)]
        g = [(n, s, o, None) for n, s, o, _ in ias.ghidra_sites(SHOP_GHIDRA)]
        cands, _ = ias.match_sites(arm, g)
        self.assertEqual([a[0] for a, _ in cands], [0x1064])


ONE_ARG = "void f(int *param_1) { (**(code **)(*param_1 + 0x10))(param_1,1); }"


class Negatives(unittest.TestCase):
    def test_call_clobbers(self):
        _, cands = scan("""
3000: push {r4, lr}
3004: mov r4, r0
3008: mov r2, #0
300c: bl 0x9000
3010: ldr r0, [r4]
3014: ldr r3, [r0, #0x10]
3018: mov r1, #1
301c: mov r0, r4
3020: blx r3
3024: pop {r4, pc}
""", 0x3000, 0x3028, ONE_ARG)
        self.assertEqual(cands, [])

    def test_clobbered_on_one_path(self):
        arm, cands = scan("""
3100: push {r4, lr}
3104: mov r4, r0
3108: mov r2, #0
310c: cmp r1, #0
3110: beq 0x3118
3114: bl 0x9000
3118: ldr r0, [r4]
311c: ldr r3, [r0, #0x10]
3120: mov r1, #1
3124: mov r0, r4
3128: blx r3
312c: pop {r4, pc}
""", 0x3100, 0x3130, ONE_ARG)
        self.assertEqual(arm[0][1], 2)
        self.assertEqual(cands, [])

    def test_scratch_compare(self):
        _, cands = scan("""
3200: push {r4, lr}
3204: mov r4, r0
3208: ldr r2, [r4, #0x8]
320c: cmp r2, #0
3210: popeq {r4, pc}
3214: ldr r0, [r4]
3218: ldr r3, [r0, #0x10]
321c: mov r1, #1
3220: mov r0, r4
3224: blx r3
3228: pop {r4, pc}
""", 0x3200, 0x322C, ONE_ARG)
        self.assertEqual(cands, [])

    SCRATCH_COPY_AND_FLAGS = """
3300: push {r4, r5, r6, lr}
3304: mov r4, r0
3308: orrs r3, r5, r6
330c: beq 0x331c
3310: mov r3, #0
3314: movlt r0, r3
3318: str r0, [r4, #0x2dc]
331c: ldr r0, [r4]
3320: ldr r12, [r0, #0x10]
3324: mov r1, #1
3328: mov r0, r4
332c: blx r12
3330: pop {r4, r5, r6, pc}
"""

    def test_scratch_copy_and_flags(self):
        # `mov r3, #0; movlt r0, r3; str r0, ..` is a data use through the copy; `orrs` sets flags.
        # The target is r12, so r3 is not already excluded by the target-register arity bound:
        # each of the two filters is needed (test_scratch_filters_are_both_needed)
        _, cands = scan(self.SCRATCH_COPY_AND_FLAGS, 0x3300, 0x3334, ONE_ARG)
        self.assertEqual(cands, [])

    def test_scratch_filters_are_both_needed(self):
        # the fixture is not vacuous: without the two filters r3 would be a fourth argument; and
        # each filter alone is needed by a fixture that has only its own pattern
        flag_only, other = ias.flag_only, ias.Cfg.other_consumer
        only_flags = self.SCRATCH_COPY_AND_FLAGS.replace("3310: mov r3, #0\n3314: movlt r0, r3\n", "")
        only_copy = self.SCRATCH_COPY_AND_FLAGS.replace("3308: orrs r3, r5, r6\n330c: beq 0x331c\n", "")
        for listing in (only_flags, only_copy):
            self.assertEqual(scan(listing, 0x3300, 0x3334, ONE_ARG)[1], [])
        try:
            ias.flag_only = lambda op, args: False
            self.assertEqual(scan(only_flags, 0x3300, 0x3334, ONE_ARG)[1], [(0x332C, 4, 2)])
            ias.Cfg.other_consumer = lambda self, d, reg, target, within=None, depth=0: False
            self.assertEqual(scan(self.SCRATCH_COPY_AND_FLAGS, 0x3300, 0x3334, ONE_ARG)[1], [(0x332C, 4, 2)])
            ias.flag_only = flag_only
            self.assertEqual(scan(only_copy, 0x3300, 0x3334, ONE_ARG)[1], [(0x332C, 4, 2)])
        finally:
            ias.flag_only, ias.Cfg.other_consumer = flag_only, other

    def test_copy_into_argument_register_counts(self):
        _, cands = scan("""
3400: push {r4, lr}
3404: mov r4, r0
3408: ldr r0, [r4]
340c: ldr r3, [r0, #0x10]
3410: mov r2, #1
3414: mov r1, r2
3418: mov r0, r4
341c: blx r3
3420: pop {r4, pc}
""", 0x3400, 0x3424, ONE_ARG)
        self.assertEqual(cands, [(0x341C, 3, 2)])

    def test_unreachable_pool_word_is_no_predecessor(self):
        # the pool word at 3508 decodes as a write of r3 and falls through to the call block
        _, cands = scan("""
3500: push {r4, lr}
3504: b 0x350c
3508: 019830b8 ldrheq r3, [r8], -r8
350c: ldr r0, [r4]
3510: ldr r2, [r0, #0x10]
3514: mov r1, #1
3518: mov r0, r4
351c: blx r2
3520: pop {r4, pc}
""", 0x3500, 0x3524, ONE_ARG)
        self.assertEqual(cands, [])

    def test_target_register_bounds_arity(self):
        # EU 3BD164 shape: a dead `ldr r3` before `blx r1` is no fourth argument
        arm, cands = scan("""
3800: push {r4, lr}
3804: ldr r3, [r0, #0xc]
3808: ldr r1, [r0]
380c: ldr r1, [r1, #0x14]
3810: blx r1
3814: pop {r4, pc}
""", 0x3800, 0x3818, "void f(int *p) { (**(code **)(*p + 0x14))(p); }")
        self.assertEqual(arm[0][1], 0)
        self.assertEqual(cands, [])

    def test_vtable_target_in_r12(self):
        arm, _ = scan("""
3600: push {r4, lr}
3604: ldr r0, [r4, #0x144]
3608: ldr r12, [r0]
360c: ldr r12, [r12, #0x60]
3610: mov r1, #2
3614: blx r12
3618: pop {r4, pc}
""", 0x3600, 0x361C, ONE_ARG)
        self.assertEqual([(n, o) for _, n, o, _ in arm], [(2, 0x60)])


class Predicates(unittest.TestCase):
    """condition codes (Sol round 1, finding 3)"""

    def test_conditional_write_before_unconditional_call(self):
        arm, cands = scan("""
4000: push {r4, lr}
4004: mov r4, r0
4008: cmp r1, #0
400c: moveq r2, #7
4010: ldr r0, [r4]
4014: ldr r3, [r0, #0x10]
4018: mov r1, #1
401c: mov r0, r4
4020: blx r3
4024: pop {r4, pc}
""", 0x4000, 0x4028, ONE_ARG)
        self.assertEqual(arm[0][1], 2)                       # r2 set only when EQ
        self.assertEqual(cands, [])

    def test_complementary_predicates_at_a_merge(self):
        # EU 625808 `mvnge r2, #0; movge r0, r4; bge` + the default path's `mvn r2, #0`
        arm, _ = scan(WALK_ARM, 0x2000, 0x2058, WALK_GHIDRA)
        self.assertEqual(arm[0][:2], (0x2040, 3))
        # without the GE fact of the taken `bge` edge the mvnge would be only a possible write
        d = dis(WALK_ARM)
        cfg = ias.Cfg(d, 0x2000, 0x2058)
        self.assertEqual(sorted(cfg.reaching(cfg.pos[0x2040], "r2")), [cfg.pos[0x2028], cfg.pos[0x2038]])

    def test_conditional_call_skipped_on_the_entering_edge(self):
        # the block is entered on the EQ fall-through of `bne`: `blne` never runs there
        _, cands = scan("""
4100: push {r4, lr}
4104: mov r4, r0
4108: cmp r1, #0
410c: bne 0x4130
4110: mov r2, #0
4114: blne 0x9000
4118: ldr r0, [r4]
411c: ldr r3, [r0, #0x10]
4120: mov r1, #1
4124: mov r0, r4
4128: blx r3
412c: pop {r4, pc}
4130: pop {r4, pc}
""", 0x4100, 0x4134, ONE_ARG)
        self.assertEqual(cands, [(0x4128, 3, 2)])

    def test_flags_after_a_conditional_call_decide_nothing(self):
        # `blne; bne`: when blne ran, bne tests the callee's flags (AAPCS: NZCV not preserved), so
        # the fall-through can follow an executed blne with r2 clobbered: r2 is not proven
        arm, cands = scan("""
4200: push {r4, lr}
4204: mov r4, r0
4208: mov r2, #0
420c: cmp r1, #0
4210: blne 0x9000
4214: bne 0x4234
4218: ldr r0, [r4]
421c: ldr r3, [r0, #0x10]
4220: mov r1, #1
4224: mov r0, r4
4228: blx r3
422c: pop {r4, pc}
4230: pop {r4, pc}
4234: pop {r4, pc}
""", 0x4200, 0x4238, ONE_ARG)
        self.assertEqual(arm[0][1], 2)
        self.assertEqual(cands, [])

    def test_conditional_r1_write_is_no_constant(self):
        arm, _ = scan("""
4300: push {r4, lr}
4304: mov r4, r0
4308: ldr r0, [r4]
430c: ldr r3, [r0, #0xac]
4310: mov r1, #4
4314: ldr r2, [r4, #0xad8]
4318: cmp r2, #2
431c: moveq r1, #6
4320: mov r2, #0
4324: mov r0, r4
4328: blx r3
432c: pop {r4, pc}
""", 0x4300, 0x4330, ONE_ARG)
        self.assertEqual(arm, [(0x4328, 3, 0xAC, None)])     # 4 or 6

    def test_condition_codes_of_mnemonics(self):
        self.assertEqual([ias.split_op(o) for o in ("mvnge", "teq", "bls", "bl", "blls", "vcmpels.f32",
                                                    "ldrsheq", "stmdbvs", "mls", "smlal", "movhs", "usub16mi")],
                         [("mvn", "ge"), ("teq", None), ("b", "ls"), ("bl", None), ("bl", "ls"),
                          ("vcmpe", "ls"), ("ldrsh", "eq"), ("stmdb", "vs"), ("mls", None), ("smlal", None),
                          ("mov", "cs"), ("usub16", "mi")])
        self.assertIs(ias.executes("ge", ias.MASK["gt"]), True)
        self.assertIs(ias.executes("lt", ias.MASK["gt"]), False)
        self.assertIsNone(ias.executes("ge", ias.MASK["eq"]))


class FlagStates(unittest.TestCase):
    """the possible NZCV states as an exact mask (Sol round 2, finding 1)"""

    def test_condition_masks(self):
        m = ias.MASK
        self.assertEqual(m["ge"] & m["ne"], m["gt"])
        self.assertEqual(m["lt"] | m["eq"], m["le"])
        self.assertEqual(m["cs"] & m["ne"], m["hi"])
        for a, b in (("eq", "ne"), ("cs", "cc"), ("mi", "pl"), ("vs", "vc"), ("hi", "ls"), ("ge", "lt"), ("gt", "le")):
            self.assertEqual(m[a] ^ m[b], ias.ALL, a)

    def test_skipped_flag_setter_keeps_the_states(self):
        # on the EQ fall-through of `bne` the `cmnne` never runs: the flags are still EQ, so moveq
        # always writes r2
        _, cands = scan("""
5000: push {r4, lr}
5004: mov r4, r0
5008: cmp r1, #0
500c: bne 0x5030
5010: cmnne r1, #1
5014: moveq r2, #7
5018: ldr r0, [r4]
501c: ldr r3, [r0, #0x10]
5020: mov r1, #1
5024: mov r0, r4
5028: blx r3
502c: pop {r4, pc}
5030: pop {r4, pc}
""", 0x5000, 0x5034, ONE_ARG)
        self.assertEqual(cands, [(0x5028, 3, 2)])

    def test_constant_survives_a_skipped_flag_setter(self):
        # EQ path: `cmpne` is skipped, so `movne r1, #6` never runs and r1 is 4
        arm, _ = scan("""
5100: push {r4, lr}
5104: mov r4, r0
5108: ldr r0, [r4]
510c: ldr r3, [r0, #0xac]
5110: cmp r2, #0
5114: bne 0x5134
5118: mov r1, #4
511c: cmpne r2, #3
5120: movne r1, #6
5124: mov r2, #0
5128: mov r0, r4
512c: blx r3
5130: pop {r4, pc}
5134: pop {r4, pc}
""", 0x5100, 0x5138, ONE_ARG)
        self.assertEqual(arm, [(0x512C, 3, 0xAC, 4)])

    def test_ge_and_ne_give_gt(self):
        # after `blt exit; beq exit` the flags are GE and NE, i.e. GT: movgt always writes r2
        _, cands = scan("""
5200: push {r4, lr}
5204: mov r4, r0
5208: cmp r1, #0
520c: blt 0x5234
5210: beq 0x5234
5214: movgt r2, #0
5218: ldr r0, [r4]
521c: ldr r3, [r0, #0x10]
5220: mov r1, #1
5224: mov r0, r4
5228: blx r3
522c: pop {r4, pc}
5230: pop {r4, pc}
5234: pop {r4, pc}
""", 0x5200, 0x5238, ONE_ARG)
        self.assertEqual(cands, [(0x5228, 3, 2)])

    def test_predicated_return_ends_the_path(self):
        # finding 4: on the EQ path `bxeq lr` always returns, so the call after it never runs
        arm, cands = scan("""
5300: push {r4, lr}
5304: mov r4, r0
5308: cmp r1, #0
530c: bne 0x5330
5310: bxeq lr
5314: ldr r0, [r4]
5318: ldr r3, [r0, #0x10]
531c: mov r2, #0
5320: mov r1, #1
5324: mov r0, r4
5328: blx r3
532c: pop {r4, pc}
5330: pop {r4, pc}
""", 0x5300, 0x5334, ONE_ARG)
        self.assertEqual(arm, [])
        self.assertEqual(cands, [])


class Switches(unittest.TestCase):
    """switch bounds from a dominating compare (Sol round 2, finding 2)"""

    def test_lo_bound_of_zero_has_no_cases(self):
        # `cmp r1, #0; addlo`: r1 < 0 unsigned never holds, so no case runs and the call is dead
        arm, _ = scan("""
6000: push {r4, lr}
6004: mov r4, r0
6008: mov r2, #7
600c: cmp r1, #0
6010: addlo pc, pc, r1, lsl #2
6014: b 0x6040
6018: b 0x6024
601c: b 0x6040
6020: 00000000 andeq r0, r0, r0
6024: ldr r0, [r4]
6028: ldr r3, [r0, #0x10]
602c: mov r1, #1
6030: mov r0, r4
6034: blx r3
6038: pop {r4, pc}
603c: 00000000 andeq r0, r0, r0
6040: pop {r4, pc}
""", 0x6000, 0x6044, ONE_ARG)
        self.assertEqual(arm, [])

    def test_bypassed_compare_does_not_bound(self):
        # `beq` enters the table without the `cmp r1, #0`: r1 is unbounded there, case 1 runs
        _, cands = scan("""
6100: push {r4, lr}
6104: mov r4, r0
6108: mov r2, #7
610c: cmp r0, #5
6110: beq 0x6118
6114: cmp r1, #0
6118: addls pc, pc, r1, lsl #2
611c: b 0x6144
6120: b 0x6144
6124: b 0x612c
6128: 00000000 andeq r0, r0, r0
612c: ldr r0, [r4]
6130: ldr r3, [r0, #0x10]
6134: mov r1, #1
6138: mov r0, r4
613c: blx r3
6140: pop {r4, pc}
6144: pop {r4, pc}
""", 0x6100, 0x6148, ONE_ARG)
        self.assertEqual(cands, [(0x613C, 3, 2)])

    LDR_TABLE = """
6200: push {r4, lr}
6204: mov r4, r0
6208: mov r2, #7
620c: cmp r1, #2
6210: ldr r0, [r4]
6214: ldr r3, [r0, #0x10]
6218: mov r12, #1
621c: str r12, [r4, #4]
6220: ldrlo pc, [pc, r1, lsl #2]
6224: b 0x6250
6228: 00006234 andeq r6, r0, r4, lsr r2
622c: 00006234 andeq r6, r0, r4, lsr r2
6230: 00006240 andeq r6, r0, r0, asr #4
6234: mov r1, #1
6238: mov r0, r4
623c: pop {r4, pc}
6240: mov r1, #1
6244: mov r0, r4
6248: blx r3
624c: pop {r4, pc}
6250: pop {r4, pc}
"""

    def test_compare_five_instructions_before_the_table(self):
        # EU 112D88 shape: `cmp r3, #16` five instructions before `ldrlo pc, [..]`; with K = 2 the
        # address-like word at 6230 (code after the table) is no third case, so 6240 is dead
        cfg = ias.Cfg(dis(self.LDR_TABLE), 0x6200, 0x6254)
        self.assertEqual(cfg.tables[cfg.pos[0x6220]], [cfg.pos[0x6234], cfg.pos[0x6234]])
        self.assertEqual(scan(self.LDR_TABLE, 0x6200, 0x6254, ONE_ARG)[0], [])

    def test_bounded_table_skips_an_external_word(self):
        # case 0 jumps out of the function (a word outside it), case 1 into it
        listing = self.LDR_TABLE.replace("6228: 00006234", "6228: 00009000").replace("622c: 00006234", "622c: 00006240")
        cfg = ias.Cfg(dis(listing), 0x6200, 0x6254)
        self.assertEqual(cfg.tables[cfg.pos[0x6220]], [cfg.pos[0x6240]])
        self.assertEqual(scan(listing, 0x6200, 0x6254, ONE_ARG)[1], [(0x6248, 3, 2)])

    def test_switch_target_bypasses_second_switch_compare(self):
        # Sol round 3, finding 1: `ldrlo` lands directly on `addlo`, bypassing `cmp r3, #1`, so
        # `addlo` is unbounded and takes case 1 into the three-argument call
        _, cands = scan("""
6300: push {r4, lr}
6304: mov r4, r0
6308: mov r2, #7
630c: cmp r5, #1
6310: ldrlo pc, [pc, r5, lsl #2]
6314: b 0x6348
6318: 00006320 andeq r6, r0, r0
631c: cmp r3, #1
6320: addlo pc, pc, r3, lsl #2
6324: b 0x6348
6328: b 0x6348
632c: b 0x6334
6330: pop {r4, pc}
6334: ldr r0, [r4]
6338: ldr r12, [r0, #0x10]
633c: mov r1, #1
6340: mov r0, r4
6344: blx r12
6348: pop {r4, pc}
""", 0x6300, 0x634C, ONE_ARG)
        self.assertEqual(cands, [(0x6344, 3, 2)])

    def test_bypassed_ldr_table_keeps_slots_past_external_word(self):
        # Sol round 4: `ldrlo` lands directly on a second `ldrlo` whose slots start with an
        # external word before an internal call (plus an extra internal case beyond the local cmp)
        _, cands = scan("""
6400: push {r4, lr}
6404: mov r4, r0
6408: mov r2, #7
640c: cmp r5, #1
6410: ldrlo pc, [pc, r5, lsl #2]
6414: b 0x6420
6418: 00006424 andeq r6, r0, r0
641c: 00000000 andeq r0, r0, r0
6420: cmp r3, #2
6424: ldrlo pc, [pc, r3, lsl #2]
6428: b 0x646c
642c: 00009000 andeq r9, r0, r0
6430: 0000643c andeq r6, r0, r4
6434: 00006454 andeq r6, r0, r4
6438: 00000000 andeq r0, r0, r0
643c: ldr r0, [r4]
6440: ldr r12, [r0, #0x10]
6444: mov r1, #1
6448: mov r0, r4
644c: blx r12
6450: pop {r4, pc}
6454: ldr r0, [r4]
6458: ldr r12, [r0, #0x10]
645c: mov r1, #1
6460: mov r0, r4
6464: blx r12
6468: pop {r4, pc}
646c: pop {r4, pc}
""", 0x6400, 0x6470, ONE_ARG)
        self.assertEqual(cands, [(0x644C, 3, 2), (0x6464, 3, 2)])


class Consumers(unittest.TestCase):
    """other readers of a write, on feasible paths only (Sol round 2, finding 3)"""

    def test_store_after_a_skipped_conditional_call_is_a_consumer(self):
        # EQ path: `blne` never runs, so the `str r2` after it reads the value on the way to the call
        _, cands = scan("""
7000: push {r4, lr}
7004: mov r4, r0
7008: ldr r0, [r4]
700c: ldr r3, [r0, #0x10]
7010: cmp r1, #0
7014: mov r2, #0
7018: bne 0x7034
701c: blne 0x9000
7020: str r2, [r4, #0x20]
7024: mov r1, #1
7028: mov r0, r4
702c: blx r3
7030: pop {r4, pc}
7034: pop {r4, pc}
""", 0x7000, 0x7038, ONE_ARG)
        self.assertEqual(cands, [])

    def test_never_executed_store_is_no_consumer(self):
        # NE path: `streq` never runs, so r2 = 0 reaches the call unread
        _, cands = scan("""
7100: push {r4, lr}
7104: mov r4, r0
7108: ldr r0, [r4]
710c: ldr r3, [r0, #0x10]
7110: cmp r1, #0
7114: mov r2, #0
7118: beq 0x7134
711c: streq r2, [r4, #0x20]
7120: mov r1, #1
7124: mov r0, r4
7128: blx r3
712c: pop {r4, pc}
7130: pop {r4, pc}
7134: pop {r4, pc}
""", 0x7100, 0x7138, ONE_ARG)
        self.assertEqual(cands, [(0x7128, 3, 2)])

    def test_copy_tracking_respects_call_reaching_predicate(self):
        # Sol round 3, finding 2: `mov r0, r3; strne r0, [r7]; bne exit; blx r12`: only EQ reaches
        # the call, so the NE store through copy r0 does not consume r3
        base = """
7200: push {r4, lr}
7204: mov r4, r0
7208: cmp r1, #0
720c: mov r3, #4
7210: mov r0, r3
7214: strne r0, [r7]
7218: bne 0x7234
721c: ldr r0, [r4]
7220: ldr r12, [r0, #0x10]
7224: mov r1, #1
7228: mov r0, r4
722c: blx r12
7230: pop {r4, pc}
7234: pop {r4, pc}
"""
        self.assertEqual(scan(base, 0x7200, 0x7238, ONE_ARG)[1], [(0x722C, 4, 2)])
        # intervening flag setter keeps the exact call-reaching EQ constraint on `bne`
        with_cmp = base.replace("7210: mov r0, r3", "7210: mov r0, r3\n7212: cmp r5, #0")
        self.assertEqual(scan(with_cmp, 0x7200, 0x7238, ONE_ARG)[1], [(0x722C, 4, 2)])
        # positive control: `streq` executes on the EQ path to the call
        eq_store = base.replace("strne r0, [r7]", "streq r0, [r7]")
        self.assertEqual(scan(eq_store, 0x7200, 0x7238, ONE_ARG)[1], [])
        # positive control: copy read-and-overwrite (`ldr r0, [r0, #4]`) on the reaching path
        read_over = base.replace("7214: strne r0, [r7]\n", "7214: ldr r0, [r0, #4]\n").replace("7218: bne 0x7234\n", "")
        self.assertEqual(scan(read_over, 0x7200, 0x7238, ONE_ARG)[1], [])


class Decoding(unittest.TestCase):
    """register destinations and consumers (Sol round 1, finding 8)"""

    def test_destinations(self):
        cases = [("vmov", "r1, r2, d0", {"r1", "r2"}), ("vmov", "r1, s0", {"r1"}), ("vmov", "d0, r1, r2", set()),
                 ("ldm", "r2!, {r0, r1}", {"r0", "r1", "r2"}), ("ldr", "r1, [r2, #4]!", {"r1", "r2"}),
                 ("ldr", "r1, [r2], #4", {"r1", "r2"}), ("ldr", "r1, [r2, #4]", {"r1"}),
                 ("str", "r1, [r2, #-8]!", {"r2"}), ("vldmia", "r2!, {d0, d1}", {"r2"}),
                 ("ldrd", "r0, r1, [r4, #8]", {"r0", "r1"}), ("umull", "r2, r3, r0, r1", {"r2", "r3"}),
                 ("strex", "r0, r1, [r2]", {"r0"}), ("cmp", "r1, #4", set()), ("vmrs", "APSR_nzcv, fpscr", set())]
        for op, args, want in cases:
            self.assertEqual(ias.dests(op, args), want, (op, args))
        self.assertFalse(ias.reads("vmov", "r1, r2, d0", "r2"))
        self.assertTrue(ias.reads("vmov", "d0, r1, r2", "r2"))

    def test_coprocessor_and_exclusive_effects(self):
        # finding 5: mrrc writes both core registers, mrc its Rt (or the flags), strex its status
        self.assertEqual(ias.dests("mrrc", "p15, #0x0, r0, r1, c2"), {"r0", "r1"})
        self.assertEqual(ias.dests("mrc", "p15, #0x0, r2, c13, c0, #0x3"), {"r2"})
        self.assertFalse(ias.reads("mrc", "p15, #0x0, r2, c13, c0, #0x3", "r2"))
        self.assertEqual(ias.dests("mrc", "p14, #0x0, apsr_nzcv, c0, c1, #0x0"), set())
        self.assertTrue(ias.sets_flags("mrc", "p14, #0x0, apsr_nzcv, c0, c1, #0x0"))
        self.assertFalse(ias.sets_flags("mrc", "p15, #0x0, r2, c13, c0, #0x3"))
        self.assertEqual(ias.dests("strex", "r0, r1, [r2]"), {"r0"})
        self.assertEqual([ias.reads("strex", "r0, r1, [r2]", r) for r in ("r0", "r1", "r2")], [False, True, True])

    def test_logical_s_op_with_unread_flags_is_a_value(self):
        # finding 5: `ands r2, r4, #7` right before the call: nothing reads its flags (the call
        # sets them), so r2 is the value it computes
        _, cands = scan("""
3f00: push {r4, lr}
3f04: ldr r0, [r4]
3f08: ldr r12, [r0, #0x10]
3f0c: ands r2, r4, #7
3f10: mov r1, #1
3f14: mov r0, r4
3f18: blx r12
3f1c: pop {r4, pc}
""", 0x3F00, 0x3F20, ONE_ARG)
        self.assertEqual(cands, [(0x3F18, 3, 2)])

    def test_vmov_pair_sets_r2(self):
        _, cands = scan("""
3d00: push {r4, lr}
3d04: mov r4, r0
3d08: ldr r0, [r4]
3d0c: ldr r3, [r0, #0x10]
3d10: vmov r1, r2, d0
3d14: mov r0, r4
3d18: blx r3
3d1c: pop {r4, pc}
""", 0x3D00, 0x3D20, ONE_ARG)
        self.assertEqual(cands, [(0x3D18, 3, 2)])

    def test_ldm_writeback_base(self):
        # r2 = this + 16 after `ldm r2!`: the written-back base reaches the call, unread
        _, cands = scan("""
3e00: push {r4, lr}
3e04: mov r4, r0
3e08: ldr r12, [r4]
3e0c: ldr r12, [r12, #0x10]
3e10: add r2, r4, #8
3e14: ldm r2!, {r0, r1}
3e18: blx r12
3e1c: pop {r4, pc}
""", 0x3E00, 0x3E20, ONE_ARG)
        self.assertEqual(cands, [(0x3E18, 3, 2)])

    def test_store_on_a_branch_that_skips_the_call(self):
        _, cands = scan("""
3c00: push {r4, lr}
3c04: mov r4, r0
3c08: mov r2, #0
3c0c: cmp r1, #0
3c10: beq 0x3c2c
3c14: ldr r0, [r4]
3c18: ldr r3, [r0, #0x10]
3c1c: mov r1, #1
3c20: mov r0, r4
3c24: blx r3
3c28: pop {r4, pc}
3c2c: str r2, [r4, #0x20]
3c30: pop {r4, pc}
""", 0x3C00, 0x3C34, ONE_ARG)
        self.assertEqual(cands, [(0x3C24, 3, 2)])

    def test_adds_result_is_an_argument(self):
        _, cands = scan("""
3b00: push {r4, lr}
3b04: mov r4, r0
3b08: ldr r0, [r4]
3b0c: ldr r3, [r0, #0x10]
3b10: ldr r2, [r4, #8]
3b14: adds r2, r2, #1
3b18: beq 0x3b2c
3b1c: mov r1, #1
3b20: mov r0, r4
3b24: blx r3
3b28: pop {r4, pc}
3b2c: pop {r4, pc}
""", 0x3B00, 0x3B30, ONE_ARG)
        self.assertEqual(cands, [(0x3B24, 3, 2)])


class Reachability(unittest.TestCase):
    """dead blocks and switch bounds (Sol round 1, finding 5), pairing (finding 4)"""

    def test_call_in_a_dead_block_is_no_site(self):
        arm, cands = scan("""
3900: push {r4, lr}
3904: mov r4, r0
3908: ldr r0, [r4]
390c: ldr r3, [r0, #0x10]
3910: mov r1, #1
3914: mov r0, r4
3918: blx r3
391c: pop {r4, pc}
3920: ldr r0, [r4]
3924: ldr r3, [r0, #0x10]
3928: mov r2, #0
392c: mov r1, #1
3930: mov r0, r4
3934: blx r3
3938: pop {r4, pc}
""", 0x3900, 0x393C, ONE_ARG)
        self.assertEqual([a for a, _, _, _ in arm], [0x3918])
        self.assertEqual(cands, [])

    def test_jump_table_bounded_by_its_compare(self):
        # `cmp r1, #0`: default + case 0; the third `b` is no case, its target block is dead
        arm, cands = scan("""
3a00: push {r4, lr}
3a04: mov r4, r0
3a08: mov r2, #7
3a0c: cmp r1, #0
3a10: addls pc, pc, r1, lsl #2
3a14: b 0x3a40
3a18: b 0x3a40
3a1c: b 0x3a24
3a20: 00000000 andeq r0, r0, r0
3a24: ldr r0, [r4]
3a28: ldr r3, [r0, #0x10]
3a2c: mov r1, #1
3a30: mov r0, r4
3a34: blx r3
3a38: pop {r4, pc}
3a3c: 00000000 andeq r0, r0, r0
3a40: pop {r4, pc}
""", 0x3A00, 0x3A44, ONE_ARG)
        self.assertEqual(arm, [])
        self.assertEqual(cands, [])

    def test_unmatched_wider_site_after_r1_pairing(self):
        arm = [(0x10, 3, 0xAC, 5), (0x20, 4, 0xAC, None)]
        g = [(3, "(**(code **)(*p + 0xac))(p,5,0)", 0xAC, 5)]
        cands, n_len = ias.match_sites(arm, g)
        self.assertEqual([(a[0], a[1], gg[0]) for a, gg in cands], [(0x20, 4, 3)])
        self.assertEqual(n_len, 1)


class SwitchAndParsing(unittest.TestCase):
    def test_jump_table_case_reaches_pre_switch_write(self):
        _, cands = scan("""
3700: push {r4, lr}
3704: mov r4, r0
3708: mov r2, #7
370c: cmp r1, #2
3710: addls pc, pc, r1, lsl #2
3714: b 0x3740
3718: b 0x3724
371c: b 0x3740
3720: b 0x3740
3724: ldr r0, [r4]
3728: ldr r3, [r0, #0x10]
372c: mov r1, #1
3730: mov r0, r4
3734: blx r3
3738: pop {r4, pc}
373c: 00000000 andeq r0, r0, r0
3740: pop {r4, pc}
""", 0x3700, 0x3744, ONE_ARG)
        self.assertEqual(cands, [(0x3734, 3, 2)])

    def test_ghidra_sites(self):
        g = ias.ghidra_sites("(**(code **)(*p + 0xac))(p,4); (**(code **)*q)(q,-1,0xffffffff); "
                             "(*(code *)r[2])();")
        self.assertEqual([(n, o, c) for n, _, o, c in g], [(2, 0xAC, 4), (3, 0, -1), (0, None, None)])

    def test_function_pointer_variable_calls(self):
        # EU 13A960 (0013A340): the member-function-pointer call `blx r2` with r0, r1 = 0 is Ghidra's
        # `(*pcVar13)(piVar3,0)`; without parsing it the site paired with the (&local_48) call
        text = ("code *pcVar13;\n(**(code **)(uVar16 + 8))(&local_48);\n(*pcVar13)(piVar3,0);\n"
                "(**(code **)(*p + 0xac))(p,4);")
        g = ias.ghidra_sites(text)
        self.assertEqual([(n, o, c) for n, _, o, c in g], [(1, None, None), (2, None, 0), (2, 0xAC, 4)])
        cands, _ = ias.match_sites([(0x13A960, 2, None, 0)], g)
        self.assertEqual(cands, [])

    def test_signed_constants(self):
        # finding 6: `mvn r1, #0x80000000` is 0x7fffffff; both sides as signed 32-bit values
        arm, cands = scan("""
8000: push {r4, lr}
8004: ldr r0, [r4]
8008: ldr r3, [r0, #0xac]
800c: mvn r1, #0x80000000
8010: mov r2, #0
8014: mov r0, r4
8018: blx r3
801c: pop {r4, pc}
""", 0x8000, 0x8020, "void f(int *p) { (**(code **)(*p + 0xac))(p,0x7fffffff,0); }")
        self.assertEqual(arm, [(0x8018, 3, 0xAC, 0x7FFFFFFF)])
        self.assertEqual(cands, [])
        self.assertEqual([ias.literal(x) for x in ("0xffffffff", "-1", "0x80000000", "2147483647U")],
                         [-1, -1, -0x80000000, 0x7FFFFFFF])

    def test_one_sided_groups_count_as_unequal(self):
        # finding 8: an ARM-only and a Ghidra-only offset group are two groups with unequal counts
        _, n_len = ias.match_sites([(0x10, 3, 0xAC, None)], [(1, "(**(code **)(*p + 0x98))(p)", 0x98, None)])
        self.assertEqual(n_len, 2)

    def test_comments_and_whitespace(self):
        # finding 8: a commented-out call is no site; tabs / newlines inside a call are whitespace
        text = ("/* (**(code **)(*p + 0xac))(p,4,0); */\n// (**(code **)(*p + 0x98))(p);\n"
                "code\t*pcVar1;\n(**(code\t**)(*p +\t0xac))\t(p,\n4);\n(*pcVar1)\t(p,0);\n"
                "s = \"/* not a comment */\"; (**(code **)*q)(q);")
        g = ias.ghidra_sites(text)
        self.assertEqual([(n, o, c) for n, _, o, c in g], [(2, 0xAC, 4), (2, None, 0), (1, 0, None)])

    def test_quoted_text_does_not_create_sites_or_split_args(self):
        # Sol round 3, finding 3: literals stay opaque for call detection and argument splitting
        self.assertEqual(ias.ghidra_sites('puts("(*(code *)0)()");'), [])
        self.assertEqual(ias.ghidra_sites('s = "code *pcVar1; (*pcVar1)(a);";'), [])
        g = ias.ghidra_sites('(**(code **)(*p + 0xac))(p,"a,b"); (**(code **)(*p + 0xac))(p,"a)b,c",\',\');')
        self.assertEqual([(n, s, o, c) for n, s, o, c in g],
                         [(2, '(**(code **)(*p + 0xac))(p,"a,b")', 0xAC, None),
                          (3, '(**(code **)(*p + 0xac))(p,"a)b,c",\',\')', 0xAC, None)])
        self.assertEqual(ias.split_args('p, "a,b", \'(\', "x\\"y,z"'),
                         ["p", ' "a,b"', " '('", ' "x\\"y,z"'])

    def test_import_has_no_side_effects(self):
        self.assertTrue(callable(ias.main))
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            self.assertEqual(ias.main(["indirect_args_scan.py"]), 2)   # usage, no file I/O
        self.assertIn("usage:", err.getvalue())


if __name__ == "__main__":
    unittest.main(verbosity=1)
