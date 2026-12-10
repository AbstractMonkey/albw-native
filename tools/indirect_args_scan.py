#!/usr/bin/env python3
"""Dropped arguments of indirect (virtual / function-pointer) calls in the linked Ghidra texts
(BOOT_LOG 129: 0030D6D0 called the look-at virtual with two arguments, the ARM passes r2 too;
BOOT_LOG 228: 003103B4 and the 51 NPC walk-enter functions dropped r2 of vtable +0xAC).

usage: tools/indirect_args_scan.py <EU disassembly (llvm-objdump of eu_code.bin @0x100000)> [out]
  IAS_ALL=1  also scan functions a native/ file overrides (to prove a fix is detected without it)

For every linked stage-2 Ghidra text (not overridden by a native file): the indirect calls
`(**(code **)(...))(a, b, ...)` / `(*(code *)...)(...)` and calls through `code *pcVarN`
variables, with their argument counts (comments stripped). In the EU function (range from the
EU/USA map) every `blx rN` / tail `bx rN` (N != lr) that executes on some feasible path, with
the argument registers r0..r3 the ARM sets up for it, found on the function's instruction graph:

- the graph: every instruction has an executed outcome (branch / switch targets, and the
  fall-through unless it jumps away: b, bx, a pop / ldm / mov / ldr / add of pc) and, when
  predicated, a skipped outcome (the fall-through). So `bxeq lr` or `popeq {.., pc}` continues
  only on NE, and switch tables (`addls pc, pc, rX, lsl #2` + `b` slots, `ldrls pc, [pc, rX,
  lsl #2]` + address words) are followed as far as a `cmp rX, #K` that every path to the table
  passes allows (lo / lt: K cases, ls / le: K + 1; an address word outside the function is skipped);
- condition flags: a set of possible NZCV states is a 16-bit mask over the 16 (N, Z, C, V) tuples,
  each condition code a fixed mask (so GE & NE == GT). A forward pass gives the states possible
  before every instruction (an executed flag setter - cmp / cmn / tst / teq, an S-suffixed ALU op,
  vmrs / mrc to APSR_nzcv, any call (AAPCS does not preserve NZCV) - makes them all possible; a
  skipped one keeps them); a call no feasible state executes is no site;
- reaching definitions: walking backwards from the call over the executed / skipped outcomes with
  the states the path needs, a register counts only when every feasible path reaches a write of
  it before a call (bl / blx clobber r1..r3) or the function entry. So a write before a
  conditional branch (EU 3104C4 `mov r2, #0`, shared by the two calls after `beq`), writes in
  both predecessors of a call at a merge point (EU 625808 `mvnge r2, #0; movge r0, r4; bge` on
  GE, 625818 `mvn r2, #0`) and a `moveq` after `bne exit` are definite, while `moveq r2, #7`
  before an unconditional call is not, and a `blne` that only NE paths reach, or `blne; bne`
  (the flags after an executed call are the callee's), is a possible clobber;
- register effects: every core destination and source (both registers of `vmov rA, rB, dN`,
  `ldrd`, `umull`, `mrrc`; written-back bases of `ldm rN!`, `[rN, #k]!`, `[rN], #k`; `strex Rd`
  is written, `mrc` Rt written, not read);
- a write is not an argument when it belongs to the call target's load chain (`ldr r0, [r4]`;
  `ldr r3, [r0, #0xac]`) or when its value is read by something other than a call on a feasible
  path from the write to this call (scratch: `ldrsb r1, [..]; cmp r1, #4`; a store on a branch
  that never reaches the call, or a `streq` no path to the call executes, does not count);
  `mov rA, rX` into another argument register is a copy whose own reads on those paths are
  followed (`mov r2, #1; mov r1, r2`: both arguments; `mov r3, #0; movlt r0, r3; str r0, [..]`:
  a data use); the result of a flag-setting logical op whose flags are read (`orrs r3, r3, r6;
  beq` / `ands` / `eors` / `bics`) is a test, not an argument (`ands r2, r4, #7` right before
  the call, or an arithmetic `adds` / `subs`, is a value);
- a call through r1..r3 takes fewer register arguments than the target register's index.

Sites are grouped by the call target's table offset (last `ldr rT, [rX, #o]`; Ghidra:
`*OBJ + o`). Within a group, sites whose r1 is the same constant on the ARM side (every reaching
write `mov`/`mvn r1, #imm`, as a signed 32-bit value) and as Ghidra's second argument are paired
first, whatever their order (Ghidra prints the `beq` target of EU 3104D4 before its
fall-through); the rest are paired in order when the counts are equal, otherwise (a group whose
ARM and Ghidra site counts differ; one-sided groups count too) every remaining ARM site setting
more registers than the group's widest Ghidra call is reported. A pair where the ARM sets r(k)
with k >= the Ghidra argument count is a candidate (the callee may still ignore it: check the
callee). Float arguments (s0..) are not checked."""
import bisect
import json
import os
import re
import sys

ARGS = ("r0", "r1", "r2", "r3")
CLOBBER = ARGS + ("r12", "lr")
LINE = re.compile(r"^\s*([0-9a-f]+):\s+([0-9a-f]{8})\s+(\S+)\s*(.*)$")
REG = r"(?:r\d+|sp|lr|pc)"
REGS = re.compile(r"\b(r\d+|sp|lr|pc)\b")

# --- condition flags: a set of NZCV states is a 16-bit mask over the tuples t = N<<3 | Z<<2 | C<<1 | V
ALL = 0xFFFF
_N, _Z, _C, _V = (lambda t: t >> 3 & 1), (lambda t: t >> 2 & 1), (lambda t: t >> 1 & 1), (lambda t: t & 1)
_HOLDS = {"eq": lambda t: _Z(t), "ne": lambda t: not _Z(t), "cs": lambda t: _C(t), "cc": lambda t: not _C(t),
          "mi": lambda t: _N(t), "pl": lambda t: not _N(t), "vs": lambda t: _V(t), "vc": lambda t: not _V(t),
          "hi": lambda t: _C(t) and not _Z(t), "ls": lambda t: not _C(t) or _Z(t),
          "ge": lambda t: _N(t) == _V(t), "lt": lambda t: _N(t) != _V(t),
          "gt": lambda t: not _Z(t) and _N(t) == _V(t), "le": lambda t: _Z(t) or _N(t) != _V(t)}
MASK = {c: sum(1 << t for t in range(16) if f(t)) for c, f in _HOLDS.items()}


def cmask(c):
    """the NZCV states in which condition c (None: always) holds"""
    return ALL if c is None else MASK[c]


def executes(c, states):
    """True / False when every / no state of the (non-empty) mask satisfies condition c, else None"""
    m = cmask(c)
    if states & ~m == 0:
        return True
    if states & m == 0:
        return False
    return None


# --- mnemonics
# data-processing / multiply bases that take an S suffix (flag setting)
DP = r"mov|mvn|add|adc|sub|sbc|rsb|rsc|and|orr|eor|bic|mul|mla|lsl|lsr|asr|ror|rrx|umull|smull|umlal|smlal"
OP = re.compile(
    r"((?:%s)s?|mls|cmp|cmn|tst|teq|bl|blx|bx|b|(?:ldr|str)(?:ex)?(?:b|h|sb|sh|d)?t?|"
    r"(?:ldm|stm)(?:ia|ib|da|db|fd|ed|fa|ea)?|push|pop|clz|movw|movt|umaal|[su]xta?[bh]|[su]bfx|bf[ic]|"
    r"svc|mrs|msr|mrrc|mcrr|mrc|mcr|ldcl?|stcl?|cdp|pld|"
    r"v(?:ldr|str|ldm(?:ia|db)?|stm(?:ia|db)?|push|pop|mov|mrs|msr|cmpe?|add|sub|mul|div|neg|abs|sqrt|"
    r"n?mla|n?mls|nmul|fn?m[as]|cvtr?|sel))"
    r"(eq|ne|cs|hs|cc|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|al)?(\.[\w.]+)?" % DP)
# a mnemonic outside the table above (coprocessor / media / saturating ops, mostly data words
# decoded as code): a trailing condition code; UNCOND lists the ones whose name only ends like one
GENERIC = re.compile(r"([a-z][a-z0-9]*?)(eq|ne|cs|hs|cc|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|al)(\.[\w.]+)?")
UNCOND = {"smmls", "smmlsr", "vcge", "vcgt", "vcle", "vclt", "vceq", "vtst", "vbsl", "vmlsl"}
FLAG_READERS = ("adc", "sbc", "rsc", "rrx", "mrs")   # read C / the APSR without a condition


def split_op(op):
    """(base mnemonic, condition or None): `mvnge` -> (mvn, ge), `vcmpels.f32` -> (vcmpe, ls),
    `ldrsheq` -> (ldrsh, eq), `teq` -> (teq, None), `bls` -> (b, ls); hs / lo -> cs / cc"""
    m = OP.fullmatch(op) or (op.split(".")[0] not in UNCOND and GENERIC.fullmatch(op))
    if not m:
        return op.split(".")[0], None
    c = m.group(2)
    c = {"hs": "cs", "lo": "cc", "al": None}.get(c, c)
    return m.group(1), c


def cond_of(op):
    return split_op(op)[1]


def s32(v):
    """an ARM word as a signed 32-bit value"""
    return ((v & 0xFFFFFFFF) ^ 0x80000000) - 0x80000000


# --- register effects
def operands(args):
    """top-level comma-separated operands (a {reglist} / [address] stays one operand)"""
    out, cur, depth = [], "", 0
    for ch in args:
        if ch in "[{":
            depth += 1
        elif ch in "]}":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


def is_reg(s):
    return re.fullmatch(REG, s) is not None


def regs(ops):
    return {r for o in ops for r in REGS.findall(o)}


def writeback(args):
    """the base register a load / store writes back: `rN!, {..}`, `[rN, #k]!`, `[rN], #k`"""
    m = re.match(r"(%s)!" % REG, args) or re.search(r"\[(%s)[^\]]*\]!" % REG, args) \
        or re.search(r"\[(%s)\],\s*\S" % REG, args)
    return {m.group(1)} if m else set()


def effects(op, args):
    """(core registers written, core registers read) by one instruction"""
    b, _ = split_op(op)
    ops = operands(args)
    lead = lambda n: {o for o in ops[:n] if is_reg(o)}   # noqa: E731
    if b.startswith(("ldm", "pop")):
        lst = re.search(r"\{([^}]*)\}", args)
        return (regs([lst.group(1)]) if lst else set()) | writeback(args), regs(ops[:1]) if b != "pop" else set()
    if b.startswith(("stm", "push")):
        return writeback(args), regs(ops)
    if b.startswith("strex"):                       # strex Rd, Rt, [Rn]: Rd is the status result
        return lead(1), regs(ops[1:])
    if b.startswith("ldr"):
        n = 2 if b.startswith(("ldrd", "ldrexd")) else 1
        return lead(n) | writeback(args), regs(ops[n:])
    if b.startswith(("str", "vldr", "vldm", "vpop", "vstr", "vstm", "vpush", "pld")):
        return (writeback(args) if b not in ("vpop", "vpush") else set()), regs(ops)
    if b == "vmov":                                 # vmov rA, rB, dN / vmov rA, sN: leading core registers
        d = set()
        for o in ops:
            if not is_reg(o):
                break
            d.add(o)
        d = d if len(d) < len(ops) else set()
        return d, regs(ops[len(d):])
    if b in ("vmrs", "mrc"):                        # vmrs Rt, fpscr / mrc p15, #0, Rt, c13, c0, #3
        k = 0 if b == "vmrs" else 2
        return ({ops[k]} if len(ops) > k and is_reg(ops[k]) else set()), set()
    if b == "mrrc":                                 # mrrc p15, #0, Rt, Rt2, c2
        return {o for o in ops[2:4] if is_reg(o)}, set()
    if b in ("mcr", "mcrr", "msr", "cmp", "cmn", "tst", "teq", "bx", "blx") or b.startswith("v"):
        return set(), regs(ops)
    if b in ("b", "bl", "svc", "cdp") or b.startswith(("ldc", "stc")):
        return set(), set()
    if b.rstrip("s") in ("umull", "smull"):
        return lead(2), regs(ops[2:])
    if b.rstrip("s") in ("umlal", "smlal") or b == "umaal":
        return lead(2), regs(ops)
    if b in ("movt", "bfi", "bfc"):                 # keep the destination's other bits: read it too
        return lead(1), regs(ops)
    return lead(1), regs(ops[1:])


def dests(op, args):
    """every core register the instruction writes (r0..r12, sp, lr, pc)"""
    return effects(op, args)[0]


def written(op, args):
    """argument registers ("0".."3") an instruction writes"""
    return {r[1] for r in dests(op, args) if r in ARGS}


def writes(op, args, reg):
    """does the instruction write `reg` (any core register: the call target may be r12 / lr)"""
    return reg in dests(op, args)


def reads(op, args, reg):
    """does the instruction read `reg` (e.g. "r2")"""
    return reg in effects(op, args)[1]


def sets_flags(op, args):
    """the instruction (when it executes) changes the condition flags: compares, S-suffixed ALU
    ops, vmrs / mrc to APSR_nzcv, msr, and calls (AAPCS: NZCV not preserved)"""
    b, _ = split_op(op)
    if b in ("cmp", "cmn", "tst", "teq", "bl", "blx", "msr"):
        return True
    if re.fullmatch(r"(?:%s)s" % DP, b):
        return True
    if b == "vmrs":
        return args.lower().startswith("apsr")
    return b == "mrc" and "apsr" in args.lower()


def reads_flags(op, args):
    """the instruction reads the flags: a condition, or a carry / APSR reader (adc, mrs, ..)"""
    b, c = split_op(op)
    return c is not None or b in FLAG_READERS or (b.endswith("s") and b[:-1] in FLAG_READERS)


def flag_only(op, args):
    """a flag-setting logical op (`orrs r3, r3, r6` / `ands` / `eors` / `bics`): computed as a test
    when its flags are read (Cfg.flags_read); arithmetic S ops (`adds`, `subs`, `muls`, shifts)
    keep their value, and so do `movs` / `mvns` copies"""
    return re.fullmatch(r"(?:and|orr|eor|bic)s", split_op(op)[0]) is not None


def is_call(op, args):
    """bl / blx (immediate or register): consumes r0..r3, clobbers r1..r3, defines r0"""
    return split_op(op)[0] in ("bl", "blx")


def is_indirect(op, args):
    """indirect call site: blx rN, or a tail bx rN (N != lr)"""
    return split_op(op)[0] in ("blx", "bx") and re.fullmatch(r"r\d+", args) is not None and args != "lr"


def branch_target(op, args):
    if split_op(op)[0] == "b":
        m = re.match(r"0x([0-9a-f]+)", args)
        if m:
            return int(m.group(1), 16)
    return None


def jumps_away(op, args):
    """control leaves without falling through when the instruction executes: b, bx, a pop / ldm of
    pc, a write of pc (mov / ldr / add / sub pc, ..)"""
    b, _ = split_op(op)
    if b in ("b", "bx"):
        return True
    if b.startswith(("pop", "ldm")) and re.search(r"\{[^}]*\bpc\b", args):
        return True
    return b in ("mov", "ldr", "add", "sub") and args.startswith("pc,")


def ends_flow(op, args):
    """no fall-through after this instruction (unconditional branch / return / tail jump)"""
    return jumps_away(op, args) and cond_of(op) is None


# --- switch tables
TABLE = re.compile(r"pc,\s*pc,\s*(r\d+),\s*lsl #2$|pc,\s*\[pc,\s*(r\d+),\s*lsl #2\]$")
CASES = {"cc": 0, "lt": 0, "ls": 1, "le": 1}   # cases for `cmp rX, #K` + condition: K + this


def table_bound(ops, i, idx, targets):
    """the number of cases of the switch at instruction i (index register idx) when a
    `cmp idx, #K` that every path to it passes bounds it: walking back over instructions that
    neither write idx nor set flags, none of them (nor the table) a branch target; else None"""
    c = cond_of(ops[i][0])
    if c not in CASES:
        return None
    for j in range(i - 1, max(-1, i - 17), -1):
        if j + 1 in targets:
            return None                          # entered from elsewhere: the cmp may be bypassed
        op, args = ops[j]
        m = re.fullmatch(r"(r\d+),\s*#(0x[0-9a-f]+|\d+)", args) if split_op(op) == ("cmp", None) else None
        if m and m.group(1) == idx:
            return int(m.group(2), 0) + CASES[c]
        if ends_flow(op, args) or writes(op, args, idx) or sets_flags(op, args):
            return None
    return None


def jump_table(ops, addrs, pos, i, word, targets=frozenset()):
    """indices of the case targets of a switch at instruction i (pc + 8 is case 0; the default
    is the fall-through): `addCC pc, pc, rX, lsl #2` + `b` slots, `ldrCC pc, [pc, rX, lsl #2]` +
    address words. With a bound every slot is checked (an address outside the function is
    skipped); without one the locally compared range (if any) is still scanned slot-by-slot so
    external words inside it never hide later slots, then the run continues past it."""
    op, args = ops[i]
    b = split_op(op)[0]
    m = TABLE.match(args) if b in ("add", "ldr") else None
    if not m or (b == "add") != (m.group(1) is not None):
        return []
    idx = m.group(1) or m.group(2)
    n = table_bound(ops, i, idx, targets)
    if n is not None:
        slots = range(i + 2, min(len(ops), i + 2 + n))
        if b == "add":
            return list(slots)
        return [pos[word(addrs[j])] for j in slots if word(addrs[j]) in pos]
    n_min = table_bound(ops, i, idx, frozenset()) or 0
    end_min = min(len(ops), i + 2 + n_min)
    if b == "add":
        out = list(range(i + 2, end_min))
        j = end_min
        while j < len(ops) and ops[j][0] == "b":
            out.append(j)
            j += 1
        return out
    out = [pos[word(addrs[j])] for j in range(i + 2, end_min) if word(addrs[j]) in pos]
    j = end_min
    while j < len(ops) and word(addrs[j]) in pos:
        out.append(pos[word(addrs[j])])
        j += 1
    return out


class Cfg:
    """the instruction graph of one function. outcomes(j): [(executed?, successors)]; fin[j]: the
    NZCV states possible before instruction j on some path from the entry (0: unreachable)."""

    def __init__(self, dis, start, end):
        self.addrs = dis.range(start, end)
        self.ops = [dis.ins[a] for a in self.addrs]
        self.pos = {a: i for i, a in enumerate(self.addrs)}
        n = len(self.ops)
        targets = {self.pos[t] for t in (branch_target(*o) for o in self.ops) if t in self.pos}
        while True:
            prev = len(targets)
            tables = {}
            for i in range(n):
                jt = jump_table(self.ops, self.addrs, self.pos, i, lambda a: dis.word.get(a), targets)
                if jt:
                    tables[i] = jt
                    targets.update(jt)
            if len(targets) == prev:
                self.tables = tables
                break
        self.out = [self._outcomes(j) for j in range(n)]
        self.preds = [[] for _ in range(n)]
        for j, outs in enumerate(self.out):
            for ex, succ in outs:
                for k in succ:
                    self.preds[k].append((j, ex))
        self.fin = [0] * n
        if n:
            self.fin[0] = ALL
            work = [0]
            while work:
                j = work.pop()
                for ex, succ in self.out[j]:
                    m = self.after(j, self.fin[j], ex)
                    for k in succ if m else ():
                        if m & ~self.fin[k]:
                            self.fin[k] |= m
                            work.append(k)

    def _outcomes(self, j):
        op, args = self.ops[j]
        t = branch_target(op, args)
        jump = ([self.pos[t]] if t in self.pos else []) + self.tables.get(j, [])
        fall = [j + 1] if j + 1 < len(self.ops) else []
        out = [(True, jump + ([] if jumps_away(op, args) else fall))]
        if cond_of(op) is not None:
            out.append((False, fall))
        return out

    def after(self, j, states, executed):
        """the states after instruction j from `states` before it, on one outcome"""
        op, args = self.ops[j]
        m = cmask(cond_of(op))
        if not executed:
            return states & ~m
        return ALL if states & m and sets_flags(op, args) else states & m

    def before(self, j, need, executed):
        """the states before instruction j that lead to the states `need` after it on one outcome"""
        op, args = self.ops[j]
        m = cmask(cond_of(op))
        if not executed:
            return self.fin[j] & ~m & need
        return self.fin[j] & m & (ALL if sets_flags(op, args) else need)

    def feasible(self, i):
        """instruction i executes on some path from the entry"""
        return self.fin[i] & cmask(cond_of(self.ops[i][0])) != 0

    def reaching(self, i, reg):
        """the writes of `reg` reaching instruction i (executed): a set of instruction indices, plus
        None when a feasible path reaches a call (r1..r3 clobbered) or the function entry without
        a write"""
        out = set()
        start = (i, self.fin[i] & cmask(cond_of(self.ops[i][0])))
        if not start[1]:
            return out
        seen, stack = {start}, [start]
        while stack:
            k, need = stack.pop()
            if k == 0:
                out.add(None)                    # the function entry: incoming registers
            for j, ex in self.preds[k]:
                st = self.before(j, need, ex)
                if not st:
                    continue
                op, args = self.ops[j]
                if ex:
                    call = is_call(op, args)
                    if (call and reg in CLOBBER) or writes(op, args, reg):
                        out.add(None if call and reg != "r0" else j)
                        continue
                if (j, st) not in seen:
                    seen.add((j, st))
                    stack.append((j, st))
        return out

    def flags_read(self, d):
        """are the flags the (executed) instruction d sets read before being set again?"""
        seen, stack = set(), [k for ex, succ in self.out[d] if ex for k in succ]
        while stack:
            k = stack.pop()
            if k in seen:
                continue
            seen.add(k)
            op, args = self.ops[k]
            if reads_flags(op, args):
                return True
            if not sets_flags(op, args):
                stack += [s for _, succ in self.out[k] for s in succ]
        return False

    def other_consumer(self, d, reg, target, within=None, depth=0, starts=None):
        """is the value the write at index d puts in `reg` read by something other than a call on a
        feasible path from d to the call at `target` (within=None), or on paths reaching `target`
        whose NZCV states are in `within` (a copy's reads)? A `mov rA, reg` copy into another
        argument register is followed through rA instead (`mov r2, #1; mov r1, r2`: both arguments;
        `mov r3, #0; movlt r0, r3; str r0, [..]`: a data use)."""
        if depth > 4:
            return True
        # the states (instruction, NZCV states before it) the value lives through; per state the
        # successors of its executed and skipped outcomes, and whether the executed one reads reg
        live = self.after(d, self.fin[d], True)
        start = list(starts) if starts is not None else [(k, live) for ex, succ in self.out[d] if ex for k in succ]
        succ_of, reading, hit = {}, set(), set()
        stack = list(start)
        while stack:
            s = stack.pop()
            if s in succ_of:
                continue
            k, st = s
            succ_of[s] = []
            op, args = self.ops[k]
            if k == target:
                if self.after(k, st, True):
                    hit.add(s)                   # the call executes with the value
                if cond_of(op) is None:
                    continue
            for ex, succ in self.out[k]:
                nst = self.after(k, st, ex)
                if not nst or (ex and k == target):
                    continue
                if ex:
                    if is_call(op, args) or is_indirect(op, args):
                        continue                 # an argument consumer; r1..r3 dead after it
                    wrote = writes(op, args, reg)
                    if reads(op, args, reg) and (within is not None or not wrote):
                        reading.add((k, nst, tuple(succ)))
                    if wrote:
                        continue                 # overwritten
                    succ_of[s] += [(x, nst, True) for x in succ]
                else:
                    succ_of[s] += [(x, nst, False) for x in succ]
                stack += [(x, nst) for x in succ]
        if within is None:
            reach = {}
            for _, st in hit:
                reach[target] = reach.get(target, 0) | (st & cmask(cond_of(self.ops[target][0])))
            grew = True
            while grew:
                grew = False
                for (k, st), ss in succ_of.items():
                    op, args = self.ops[k]
                    m = cmask(cond_of(op))
                    for x, _, ex in ss:
                        need = reach.get(x, 0)
                        if not need:
                            continue
                        prev = (st & ~m & need) if not ex else (st & m & (ALL if sets_flags(op, args) else need))
                        if prev & ~reach.get(k, 0):
                            reach[k] = reach.get(k, 0) | prev
                            grew = True
        else:
            reach = within
        consumers = [(k, nst, succ) for k, nst, succ in reading if any(nst & reach.get(x, 0) for x in succ)]
        for k, nst, succ in sorted(consumers):
            op, args = self.ops[k]
            m = re.fullmatch(r"r([0-3]),\s*(r\d+)", args)
            if split_op(op)[0] == "mov" and m and m.group(2) == reg and m.group(1) != reg[1:]:
                cstarts = [(x, nst & reach[x]) for x in succ if nst & reach.get(x, 0)]
                if not self.other_consumer(k, "r" + m.group(1), target, reach, depth + 1, cstarts):
                    continue
            return True
        return False

    def chain(self, i, target):
        """instruction indices of the call target's load chain (ldr rT, [rX, #o] <- ldr rX, [..])"""
        out, want = set(), [(i, target)]
        while want:
            at, r = want.pop()
            for d in self.reaching(at, r):
                if d is None or d in out:
                    continue
                op, args = self.ops[d]
                out.add(d)
                m = re.search(r"\[(r\d+)", args) if op.startswith("ldr") else None
                if m and m.group(1) != "pc":
                    want.append((d, m.group(1)))
        return out

    def const(self, i, reg):
        """the signed 32-bit constant every reaching write (`mov` / `mvn reg, #imm`) gives reg"""
        vals = set()
        for d in self.reaching(i, reg):
            if d is None:
                return None
            op, args = self.ops[d]
            b = split_op(op)[0]
            m = b in ("mov", "mvn") and re.fullmatch(r"r\d+,\s*#(-?(?:0x[0-9a-f]+|\d+))", args)
            if not m:
                return None
            v = int(m.group(1), 0)
            vals.add(s32(~v if b == "mvn" else v))
        return vals.pop() if len(vals) == 1 else None


def arm_sites(dis, eu, end):
    """[(addr, number of argument registers set up, target table offset or None, r1 constant or None)]
    for every feasible indirect call in EU eu..end"""
    cfg = Cfg(dis, eu, end)
    sites = []
    for i, (op, args) in enumerate(cfg.ops):
        if not is_indirect(op, args) or not cfg.feasible(i):
            continue
        chain = cfg.chain(i, args)
        live = set()
        for r in ARGS:
            if r == args:
                continue
            defs = cfg.reaching(i, r)
            if not defs or None in defs:
                continue
            if any(d in chain or (flag_only(*cfg.ops[d]) and cfg.flags_read(d)) or cfg.other_consumer(d, r, i)
                   for d in defs):
                continue
            live.add(int(r[1]))
        if args in ARGS[1:]:
            # the target register holds the callee's own address: the callee takes fewer register
            # arguments than its index (a dead `ldr r3, [..]` before `blx r1` is no third argument)
            live = {r for r in live if r < int(args[1])}
        n = max(live) + 1 if live else 0
        offs = set()
        for d in cfg.reaching(i, args):
            m = re.search(r"\[r\d+(?:, #(0x[0-9a-f]+|\d+))?\]$", cfg.ops[d][1]) if d is not None and cfg.ops[d][0].startswith("ldr") else None
            offs.add(int(m.group(1) or "0", 0) if m else None)
        off = offs.pop() if len(offs) == 1 else None
        sites.append((cfg.addrs[i], n, off, cfg.const(i, "r1") if n > 1 else None))
    return sites


# --- the Ghidra side
def split_args(s):
    depth, quote, esc, cur, outl = 0, "", False, "", []
    for ch in s:
        if quote:
            cur += ch
            if esc:
                esc = False
            elif ch == "\\":
                esc = True
            elif ch == quote:
                quote = ""
            continue
        if ch in "\"'":
            quote = ch
        elif ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            outl.append(cur)
            cur = ""
        else:
            cur += ch
    if cur.strip():
        outl.append(cur)
    return outl


def literal(s):
    s = s.strip()
    m = re.fullmatch(r"(-?)(0x[0-9a-fA-F]+|\d+)[uUlL]*", s)
    if not m:
        return None
    return s32(int(m.group(2), 0) * (-1 if m.group(1) else 1))


def strip_comments(text):
    """C comments replaced by a space; string and character literals kept"""
    return re.sub(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|/\*.*?\*/|//[^\n]*',
                  lambda m: m.group(0) if m.group(0)[0] in "\"'" else " ", text, flags=re.S)


def mask_literals(text):
    """string and character literals replaced by same-length quoted spaces"""
    return re.sub(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
                  lambda m: m.group(0)[0] + " " * (len(m.group(0)) - 2) + m.group(0)[-1], text, flags=re.S)


CALL = re.compile(r"\(\*+\(code\s*\*+\)\s*")


def ghidra_sites(text):
    """[(argument count, call text, table offset or None, second-argument literal or None)]: the
    `(**(code **)(..))(..)` / `(*(code *)..)(..)` calls, and calls through a variable declared
    `code *pcVarN` (`(*pcVar13)(piVar3,0)`: the member-function-pointer calls, EU 13A960; their
    table offset is unknown). Comments are not code, and literals are opaque."""
    text = strip_comments(text)
    masked = mask_literals(text)
    res = []
    fnvars = set(re.findall(r"\bcode\s*\*\s*(\w+)\s*;", masked))
    calls = list(CALL.finditer(masked))
    if fnvars:
        calls += list(re.finditer(r"\(\*(?:%s)\)(?=\s*\()" % "|".join(map(re.escape, sorted(fnvars))), masked))
        calls.sort(key=lambda m: m.start())
    for mm in calls:
        # skip to the end of the callee expression: the matching ')' of the opening '('
        i = mm.start()
        depth = 0
        while i < len(masked):
            if masked[i] == "(":
                depth += 1
            elif masked[i] == ")":
                depth -= 1
                if depth == 0:
                    break
            i += 1
        j = i + 1
        while j < len(masked) and masked[j].isspace():
            j += 1
        if j >= len(masked) or masked[j] != "(":
            continue
        k = j
        depth = 0
        while k < len(masked):
            if masked[k] == "(":
                depth += 1
            elif masked[k] == ")":
                depth -= 1
                if depth == 0:
                    break
            k += 1
        callee = masked[mm.end():i]
        mo = re.match(r"\(\*.*\+\s*(0x[0-9a-f]+|\d+)\)$", callee.strip(), re.S) or None
        off = int(mo.group(1), 0) if mo else (0 if re.match(r"\*\w+$", callee.strip()) else None)
        if mm.re is not CALL:
            off = None                           # (*pcVarN)(..): a function pointer variable
        args = split_args(masked[j + 1:k])
        res.append((len(args), re.sub(r"\s+", " ", text[mm.start():k + 1])[:110], off,
                    literal(args[1]) if len(args) > 1 else None))
    return res


def match_sites(arm, ghidra):
    """[(arm site, ghidra site)] candidate pairs: the ARM sets more argument registers than the
    Ghidra call passes. Returns (candidates, number of offset groups with unequal site counts,
    one-sided groups included)."""
    cands, n_len = [], 0
    for o in sorted({x[2] for x in arm} | {x[2] for x in ghidra}, key=lambda v: (v is None, v or 0)):
        ao = [x for x in arm if x[2] == o]
        go = [x for x in ghidra if x[2] == o]
        unequal = len(ao) != len(go)
        n_len += unequal
        if not ao or not go:
            continue
        widest = max(go, key=lambda y: y[0])    # the group's widest Ghidra call, before any pairing
        pairs = []
        # 1. the same r1 constant on both sides, unique within the group on both sides
        for a in list(ao):
            if a[3] is None or sum(1 for x in ao if x[3] == a[3]) != 1:
                continue
            gs = [g for g in go if g[3] == a[3]]
            if len(gs) == 1:
                pairs.append((a, gs[0]))
                ao.remove(a)
                go.remove(gs[0])
        # 2. the rest in order (equal counts), else every remaining ARM site wider than the group
        if not unequal:
            pairs += list(zip(ao, go))
        else:
            pairs += [(x, widest) for x in ao if x[1] > widest[0]]
        cands += [(a, g) for a, g in pairs if a[1] > g[0]]
    cands.sort(key=lambda p: p[0][0])
    return cands, n_len


def native_overrides(root="native"):
    out = set()
    for d in os.listdir(root):
        p = os.path.join(root, d)
        if os.path.isdir(p):
            for f in os.listdir(p):
                mm = re.match(r"func_([0-9A-Fa-f]{8})\.c$", f)
                if mm:
                    out.add(mm.group(1).upper())
    return out


class Dis:
    """The EU disassembly: ins[addr] = (mnemonic, operands), word[addr] = the raw word,
    addresses in order."""

    def __init__(self, lines):
        self.ins, self.word, self.order = {}, {}, []
        for line in lines:
            m = LINE.match(line)
            if m:
                a = int(m.group(1), 16)
                self.ins[a] = (m.group(3), re.sub(r"<[^>]*>", "", m.group(4).split("@")[0]).strip())
                self.word[a] = int(m.group(2), 16)
                self.order.append(a)
        self.idx = {a: i for i, a in enumerate(self.order)}

    def range(self, start, end):
        i = self.idx.get(start)
        out = []
        while i is not None and i < len(self.order) and self.order[i] < end:
            out.append(self.order[i])
            i += 1
        return out


def main(argv):
    if len(argv) < 2:
        sys.stderr.write(__doc__)
        return 2
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from build_decomp import virtual_this

    with open(argv[1]) as f:
        dis = Dis(f)
    with open("../albw-decomp-ai/shared/eu_usa_map.json") as f:
        u2e = {k: int(v["eu"], 16) for k, v in json.load(f).items()}
    starts = sorted(u2e.values())
    native = native_overrides()
    with open("build/decomp/report.json") as f:
        objs = json.load(f)["objects"]
    out = open(argv[2], "w") if len(argv) > 2 else sys.stdout
    n_fn = n_cand = n_len = 0
    for o in objs:
        rel = o.split("/build/decomp/obj/", 1)[-1][: -len(".final.o")]
        if not rel.startswith("ghidra_fallback/"):
            continue
        usa = os.path.basename(rel)[5:13].upper()
        if (usa in native and not os.environ.get("IAS_ALL")) or usa not in u2e:
            continue
        try:
            with open("build/decomp/" + rel, errors="replace") as f:
                text = f.read()
        except OSError:
            continue
        text = virtual_this(text)   # the build passes OBJ as `this` for `(**(code **)(*OBJ + K))()`
        g = ghidra_sites(text)
        if not g:
            continue
        eu = u2e[usa]
        if eu not in dis.idx:
            continue
        k = bisect.bisect_right(starts, eu)
        end = starts[k] if k < len(starts) else eu + 0x4000
        n_fn += 1
        cands, nl = match_sites(arm_sites(dis, eu, end), g)
        n_len += nl
        for (addr, na, _, _), (ng, s, _, _) in cands:
            n_cand += 1
            out.write("%s EU %06x: ARM sets r0..r%d, Ghidra passes %d: %s\n" % (usa, addr, na - 1, ng, s))
    if out is not sys.stdout:
        out.close()
    sys.stderr.write("%d functions with indirect calls, %d candidates, %d offset groups with unequal site counts\n" % (n_fn, n_cand, n_len))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
