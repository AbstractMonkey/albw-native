#!/usr/bin/env python3
"""ABI checks of the matched (armcc byte-matched) sources against the ARM code they reproduce.

A matched source compiles to the original ARM bytes, but natively (i386 cdecl, C/C++ rules) it
can lose information the ARM calling convention carried implicitly:

  args     a call passes fewer register arguments than the callee reads at entry
           (native/robust/tools/livein2.json "final"): armcc emitted the same code because the
           value was already in r0-r3 / s0-s15 (`FUN_0010c0b8();` with r0 still holding the
           object, the ds_srv / templater / sol families of BOOT_LOG #12/#13/#22). Natively the
           callee reads garbage.
  layout   the source's prototype maps ARM argument locations to different i386 stack slots
           than the prototype the Ghidra-decompiled callers/callees use, e.g. a `long long`
           after one 32-bit argument (ARM: r2:r3, r1 is padding; i386: the next two words,
           BOOT_LOG #30 003C7A80), a `long long` / `double` split between r3 and the stack, or a
           float parameter declared before integer ones (ARM: s0 and r0 independently, i386:
           declaration order). Checked for the definition (vs the Ghidra signature that the
           Ghidra callers use) and for calls into a Ghidra-defined callee.
  sret     the definition returns a struct by value: ARM passes the result pointer in r0,
           i386 passes it as a hidden stack argument the callee pops (`ret $4`), so a Ghidra
           caller (which passes it as an ordinary first argument) loses 4 bytes of stack; and the
           other way round, a call that expects a struct by value from a Ghidra / native callee
           (the caller's stack is off by 4 after the call).

  args     (definition) the definition declares fewer register parameters than its own ARM code
           reads at entry (livein2 "final"): `void func_00521060() { func_00521064(); }` for a
           NOP that falls through into 00521064 with r0 = this (the PR #90 crash), or
           `void *heap;` standing in for the live-in r1 (00496FEC). Audited exceptions:
           ALLOW_DEF_LIVEIN.
  layout   (dropped) a register parameter of the Ghidra prototype that the EU code reads at entry
           (livein2 "final") is missing from the definition; Ghidra prototypes over-approximate,
           so a parameter the code never reads is not one.

Every check works on clang's LLVM IR of the source (exact argument types after C/C++ rules,
`this` explicit), produced with the build's own flags. Call checks (`args`, `layout`, `sret`)
inspect direct IR calls (`@symbol(...)`) only; indirect calls through function pointers are not
statically resolved here.

  python3 tools/matched_abi.py [--report build/matched_abi.json]   (report only; ~3-5 min)
  python3 tools/matched_abi.py --snapshot decomp [--fail]          (the snapshot's matched objects
      against its own Ghidra prototypes, as the refresh gate checks them; ROM-free: no build needed,
      a build_decomp --snapshot tree and build/native_overrides.txt are cross-checked when present)

build_decomp.py imports check() when ALBW_MATCHED_ARGCHECK=1 (args) and/or
ALBW_MATCHED_ABICHECK=1 (layout + sret) and builds the flagged addresses from their Ghidra
decompilation instead (iterated: a definition that falls back changes what its matched callers
must agree with).
"""
import collections
import concurrent.futures as cf
import json
import os
import re
import subprocess
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # noqa: E402
from albw_jobs import albw_jobs  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEC = os.path.join(os.path.dirname(ROOT), "albw-decomp-ai")
COMPAT = os.path.join(ROOT, "native", "albw_native.h")
LIVEIN2 = os.path.join(ROOT, "native", "robust", "tools", "livein2.json")
INT_ARGS = ("r0", "r1", "r2", "r3")
# Audited waivers for other flags: address -> [(reason prefix, why)]. A waiver must hold on every
# target the snapshot builds (i386 and x86-64): equal i386 slot bits are not enough, since x86-64
# passes an int and a float in different registers (0020CE20 / 00229FE0 were fixed, not waived).
ALLOW_FLAGS = {}
# Audited exceptions to the own-live-in definition check (address -> why the EU code's entry
# read is not a parameter the i386 definition needs). Each entry cites the ARM that proves it.
ALLOW_DEF_LIVEIN = {
    # predication: livein.py treats a conditional write as no kill, so a read under the same
    # condition (or behind a branch on the same flags) still counts as an entry read
    "00166488": "EU 0016648C: r2 is read only by `cmpne r3, r2` / `ldr r2, [r3, r2, lsl #2]` after "
                "`subne r2, r3, #1` under the same ne (r3 == 0 takes `bls` to bx lr)",
    "0048C0EC": "EU 0048C0C4: r3 is read only after `ldrne r3, [r0, #0x78]` (`cmpne r3, #3`; `cmp r3, "
                "#4` is reached only on ne); r1 == 0 takes `beq` to `mov r0, #0; bx lr`",
    "005FEF2C": "EU 005FEF04: r2 = `subne r2, r0, #0x400` / `subsne r2, r2, #1`; the `cmp r2, #0xf` "
                "is reached only when r0 != 0x400 (eq takes `beq` before it)",
    # RVCT runtime: the callee's live-in is its exception path, not a parameter of this function
    "004E25B8": "EU 004E2590: r1 is live only into `bl 00114608` (RVCT float -> s64), whose "
                "out-of-range path reaches the RVCT FP exception dispatcher 00114D80; the body "
                "reads r0 only and passes the float in r0 (`vmov r0, s0`)",
    # r2 / r3 passed through untouched into an indirect call whose target is in r1: the callee
    # takes no r1 parameter, so it cannot take r2 / r3 either (AAPCS fills r1 first; the one
    # exception, (this, s64 in r2:r3), needs both, which neither caller nor sibling evidence shows)
    "00325004": "EU 00324FE0: `blx r1` (vtable + 8, r0 = this) with the entry r2; r2 is then "
                "reloaded (`ldr r2, [r5, #4]`) for the \"%s.byaml\" format (one conversion); r2 "
                "evidence is 1 caller site, none for r3",
    "004C18C4": "EU 004C189C: `bx r1` tail call to vtable + 0x90 (r0 = this, r1 = the target); the "
                "r3 evidence is a virtual sibling (004D5FD4), not this code",
    "0054E370": "EU 0054E348: two `blx r1` calls of vtable + 0x78 (r0 = this); the second runs "
                "after the first clobbered r2 / r3, so the getter takes none; r2 / r3 evidence is "
                "the virtual sibling 005430B0",
    "00555CFC": "EU 00555CD4: repeated `blx r1` calls of vtable + 0x78 (r0 = this), the later "
                "ones after r2 / r3 are clobbered; r2 / r3 evidence is the virtual sibling 005430B0",
    "0056F89C": "EU 0056F874: `blx r1` (param_2's vtable + 0x50, r0 = param_2); r2 evidence is "
                "2 caller sites setting r2 only (no r3), so no (this, s64) pair",
}

# ------------------------------------------------------------------ IR
def v4_enabled():
    """build_decomp.v4_enabled(): ALBW_CONVERT_V4=1 builds compile with -DALBW_V4 (ghidra_types.h's
    round-3 helpers), and build_decomp --snapshot always sets it, so the IR must too."""
    return os.environ.get("ALBW_CONVERT_V4") == "1"


def ir_cmd(src, inc_dir, cpp):
    cmd = ["clang", "--target=i686-linux-gnu", "-S", "-emit-llvm", "-O0", "-g0", "-w", "-fno-common",
           "-fno-exceptions", "-ferror-limit=3", "-include", COMPAT,
           "-I", inc_dir, "-I", os.path.dirname(src),
           "-Xclang", "-disable-O0-optnone"]
    if v4_enabled():
        cmd += ["-DALBW_V4"]   # build_decomp.compile_cmd's flag
    if cpp:
        cmd += ["-x", "c++", "-std=gnu++11", "-fno-threadsafe-statics"]
    else:
        cmd += ["-std=gnu11", "-Wno-error=implicit-function-declaration", "-Wno-error=int-conversion",
                "-Wno-error=incompatible-pointer-types", "-Wno-error=incompatible-function-pointer-types",
                "-Wno-error=return-type"]
    return cmd


def make_ir(path, out_dir, ir_dir, inc_dir=None):
    """IR of <out_dir>/<path> (headers: inc_dir, default <out_dir>/shared/include as
    tools/build_decomp.py stages them; a snapshot's own <snap>/src + <snap>/include work too)."""
    src = os.path.join(out_dir, path)
    ll = os.path.join(ir_dir, path + (".v4.ll" if v4_enabled() else ".ll"))   # never reuse the other mode's IR
    if os.path.exists(ll) and os.path.getmtime(ll) >= os.path.getmtime(src):
        return ll
    os.makedirs(os.path.dirname(ll), exist_ok=True)
    r = subprocess.run(ir_cmd(src, inc_dir or os.path.join(out_dir, "shared", "include"),
                              path.endswith((".cpp", ".cc"))) + ["-o", ll, src],
                       capture_output=True, text=True)
    return ll if r.returncode == 0 else None


RE_DEFINE = re.compile(r"^define\s+(?P<head>[^@]+?)\s+@(?P<name>\"[^\"]+\"|[\w.$]+)\((?P<params>.*?)\)\s*(?:#\d+\s*)?.*\{$", re.M)


def define_params(line, open_at):
    """The parameter list of an IR `define` whose `(` is at open_at, up to its BALANCED `)`:
    parameter attributes carry parentheses (`ptr noundef nonnull align 4 dereferenceable(64) %0,
    i32 noundef %1`), so RE_DEFINE's lazy `(.*?)\\)` stops inside the first one and drops every
    later parameter (1,988 C++ definitions of the snapshot)."""
    d = 0
    for k in range(open_at, len(line)):
        if line[k] == "(":
            d += 1
        elif line[k] == ")":
            d -= 1
            if d == 0:
                return line[open_at + 1:k]
    return line[open_at + 1:]
RE_CALL = re.compile(r"\b(?:call|invoke)\s+(?:\w+\s+)*?(?P<ret>[^@]*?)\s*@(?P<name>\"[^\"]+\"|[\w.$]+)\((?P<args>.*)\)")


def split_top(s):
    out, d, cur = [], 0, []
    for ch in s:
        if ch in "([{<":
            d += 1
        elif ch in ")]}>":
            d -= 1
        if ch == "," and d == 0:
            out.append("".join(cur).strip())
            cur = []
        else:
            cur.append(ch)
    if "".join(cur).strip():
        out.append("".join(cur).strip())
    return out


def arg_kind(a):
    """'i' (32-bit or smaller integer / pointer), 'l' (i64), 'f' (float), 'd' (double),
    'b:<bytes>' (byval aggregate), 's' (sret), '?' other."""
    if " sret" in a or a.startswith("ptr sret"):
        return "s"
    m = re.match(r"ptr\s+(?:noundef\s+)?byval\((.*?)\)\s+align\s+(\d+)", a)
    if m or " byval(" in a:
        return "b"
    t = a.split()[0] if a.split() else ""
    if t in ("i1", "i8", "i16", "i32", "ptr") or t.endswith("*"):
        return "i"
    if t == "i64":
        return "l"
    if t == "float":
        return "f"
    if t == "double":
        return "d"
    if t == "x86_fp80":
        return "d"
    return "?"


def parse_ir(ll):
    """({name: [kinds] of defined functions}, [(caller, callee, [kinds])])"""
    text = open(ll, errors="replace").read()
    defs, calls = {}, []
    cur = None
    for line in text.splitlines():
        if line.startswith("define "):
            m = RE_DEFINE.match(line)
            if not m:
                cur = None
                continue
            name = m.group("name").strip('"')
            params = split_top(define_params(line, m.end("name")))
            kinds = [arg_kind(p) for p in params if p and p != "..."]
            sret = any(k == "s" for k in kinds)
            head_toks = m.group("head").split()
            internal = bool(head_toks and head_toks[0] in ("internal", "private"))
            # an inline (linkonce_odr) definition is emitted at -O0 but inlined away and dropped in
            # the -O1 build object, so it never binds the address (build_decomp.pick_primary)
            inline = any(t in ("linkonce_odr", "linkonce", "available_externally") for t in head_toks)
            defs[name] = {"kinds": [k for k in kinds if k != "s"], "sret": sret, "internal": internal,
                          "inline": inline}
            cur = name
            continue
        if line.startswith("}"):
            cur = None
            continue
        if cur and ("call " in line or "invoke " in line):
            m = RE_CALL.search(line)
            if not m:
                continue
            name = m.group("name").strip('"')
            if name.startswith("llvm."):
                continue
            args = split_top(m.group("args").rsplit(")", 1)[0] if m.group("args").count(")") > m.group("args").count("(") else m.group("args"))
            kinds = [arg_kind(x) for x in args]
            calls.append((cur, name, [k for k in kinds if k != "s"], any(k == "s" for k in kinds)))
    return defs, calls


# ------------------------------------------------------------------ ARM / i386 layouts
def arm_locs(kinds):
    """ARM location words per parameter (AAPCS, hard-float VFP with back-filling):
    ['r0'], ['r2','r3'], ['s0'], ['s2','s3'] (d1), ['stk0'] ... ; None for an unknown kind."""
    nr, sp, sfree = 0, 0, set(range(16))
    out = []
    vfp_done = False
    for k in kinds:
        if k in ("i", "b"):
            if k == "b":  # by-value aggregate: words unknown here
                return None
            if nr < 4:
                out.append(["r%d" % nr])
                nr += 1
            else:
                out.append(["stk%d" % sp])
                sp += 4
        elif k == "l":
            if nr % 2:
                nr += 1
            if nr <= 2:
                out.append(["r%d" % nr, "r%d" % (nr + 1)])
                nr += 2
            else:
                nr = 4
                sp = (sp + 7) & ~7
                out.append(["stk%d" % sp, "stk%d" % (sp + 4)])
                sp += 8
        elif k == "f":
            s = min(sfree) if sfree and not vfp_done else None
            if s is not None:
                sfree.discard(s)
                out.append(["s%d" % s])
            else:
                vfp_done = True
                out.append(["stk%d" % sp])
                sp += 4
        elif k == "d":
            pair = next((d for d in range(8) if 2 * d in sfree and 2 * d + 1 in sfree), None) if not vfp_done else None
            if pair is not None:
                sfree -= {2 * pair, 2 * pair + 1}
                out.append(["s%d" % (2 * pair), "s%d" % (2 * pair + 1)])
            else:
                vfp_done = True
                sp = (sp + 7) & ~7
                out.append(["stk%d" % sp, "stk%d" % (sp + 4)])
                sp += 8
        else:
            return None
    return out


def i386_slots(kinds):
    """i386 cdecl word offset of every word of every parameter."""
    off, out = 0, []
    for k in kinds:
        if k in ("l", "d"):
            out.append([off, off + 4])
            off += 8
        else:
            out.append([off])
            off += 4
    return out


def loc_map(kinds):
    """{ARM location word: i386 offset} or None."""
    a = arm_locs(kinds)
    if a is None:
        return None
    m = {}
    for locs, slots in zip(a, i386_slots(kinds)):
        for l, s in zip(locs, slots):
            m[l] = s
    return m


def regs_passed(kinds):
    a = arm_locs(kinds)
    if a is None:
        return None
    return {l for locs in a for l in locs if not l.startswith("stk")}


def uncomment(p):
    """One Ghidra parameter without /* */ comments, whitespace collapsed."""
    return " ".join(re.sub(r"/\*.*?\*/", " ", p, flags=re.S).split())


def ghidra_regs(sig):
    """ARM argument registers a Ghidra prototype names: param_N is the core register r(N-1)
    (N <= 4; Ghidra keeps the name when it types an integer register as float), fparam_K is sK;
    None when a parameter has another name."""
    m = re.search(r"\((.*)\)\s*$", sig, re.S)
    if not m:
        return None
    out = set()
    for p in split_top(m.group(1)):
        p = uncomment(p)
        if p in ("", "void", "..."):
            continue
        n = re.search(r"\b(f?)param_(\d+)$", p)
        if not n:
            return None
        k = int(n.group(2))
        if n.group(1):
            out.add("s%d" % k)
        elif k <= 4:
            out.add("r%d" % (k - 1))
    return out


# Ghidra prototypes (build_decomp's sigs: 'ret func_X(type name, ...)') -> kinds
def ghidra_kinds(sig):
    m = re.search(r"\((.*)\)\s*$", sig, re.S)
    if not m:
        return None
    ps = [uncomment(p) for p in split_top(m.group(1))]
    if ps in ([], ["void"]):
        return []
    out = []
    for p in ps:
        if p == "...":
            continue
        t = re.sub(r"\s*\b\w+$", "", p).strip() if not p.endswith("*") else p
        if "*" in p:
            out.append("i")
        elif re.match(r"^(float)$", t):
            out.append("f")
        elif re.match(r"^(double)$", t):
            out.append("d")
        elif re.match(r"^(longlong|ulonglong|undefined8|qword|int8|uint8|long long|unsigned long long|ulong long)$", t):
            out.append("l")
        else:
            out.append("i")
    return out


# ------------------------------------------------------------------ check
def default_resolver():
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import build_decomp as BD
    aliases = {}
    for f in ("symbol_aliases.txt", "symbol_aliases_manual.txt"):
        p = os.path.join(ROOT, "native", f)
        if os.path.exists(p):
            for l in open(p):
                if l.strip() and not l.startswith("#"):
                    a, b = l.split()[:2]
                    aliases[a] = b

    def resolve(name):
        if name in aliases:
            return aliases[name][5:]
        c = BD.canon_ref(name)
        if c and c.startswith("func_"):
            return c[5:]
        return None
    return resolve, BD.pick_primary


def canon_ref(name):
    """build_decomp.canon_ref (its pick_primary's "direct" names), imported on first use."""
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import build_decomp
    return build_decomp.canon_ref(name)


def same_function(defs, x, y):
    """x and y name one function: the same name, or the complete (C1) and base-object (C2)
    constructors of one class when both are defined with the same parameters and result (a
    virtual base's C2 takes an extra VTT pointer: different functions). A C1 that is an IR alias
    of its C2 is resolved through ir_aliases() before this is asked."""
    if x == y:
        return True
    cx, cy = (re.sub(r"C[12](E[^E]*)$", r"C\1", n) for n in (x, y))
    if cx != cy or cx == x or x not in defs or y not in defs:
        return False
    return defs[x]["kinds"] == defs[y]["kinds"] and defs[x]["sret"] == defs[y]["sret"]


RE_IR_ALIAS = re.compile(r'^@("[^"]+"|[\w.$]+) = [^\n]*?\balias\b[^\n]*@("[^"]+"|[\w.$]+)\s*$', re.M)


def ir_aliases(ll):
    """{alias: target} of an IR file's `@name = ... alias <type>, ptr @target` (clang's
    -mconstructor-aliases C1 = C2, __attribute__((alias)))."""
    if not ll or not os.path.exists(ll):
        return {}
    with open(ll, errors="replace") as fh:
        return {m.group(1).strip('"'): m.group(2).strip('"') for m in RE_IR_ALIAS.finditer(fh.read())}


def ir_candidates(a, defs, calls, resolve):
    """(candidates, external definitions, exact) for address a in one source's IR, by
    build_decomp.pick_primary's rules as far as the -O0 IR shows them."""
    ext = {n: d for n, d in defs.items() if not d["internal"]}
    exact = ["func_" + a] if ("func_" + a) in ext else []
    cand = exact or [n for n in ext if resolve(n) == a] or [n for n in ext if a.upper() in n.upper()]
    if not cand and len(ext) == 1:
        cand = list(ext)
    if not cand:
        # pick_primary's last rule: the one out-of-line definition no other one calls
        # (0010BEC4 = StateMgrBase_0010A794::setStateName among its helpers)
        outl = [x for x in ext if not ext[x].get("inline")]
        called = {ce for cr, ce, _, _ in calls if cr in outl and ce != cr}
        roots = [x for x in outl if x not in called]
        if len(roots) == 1:
            cand = roots
    if not cand:
        # a static constructor (build_decomp: CTORS, from the ROM's init table): func_<A>
        # is the source's _GLOBAL__sub_I_* (0059B17C = _GLOBAL__sub_I_func_0059B17C.cpp)
        sinit = [n for n in defs if n.startswith("_GLOBAL__sub_I_")]
        if len(sinit) == 1:
            cand = sinit
            ext = dict(ext, **{sinit[0]: defs[sinit[0]]})
    return cand, ext, exact


def ir_primary(a, defs, calls, resolve):
    """The definition the IR rules bind a to, or None (check()'s heuristic choice)."""
    cand, ext, _ = ir_candidates(a, defs, calls, resolve)
    if not cand:
        return None
    called = {ce for cr, ce, _, _ in calls if cr in cand and ce != cr}
    return sorted(cand, key=lambda n: (ext[n].get("inline", False), n in called, len(n), n))[0]


def row_exports(addrs, prim):
    """The addresses a build_decomp object exports, given {addr: primary symbol}: func_<A> for
    each bound address, except one whose own func_<A> is another address's primary under a
    different name (build_one localizes that symbol after aliasing it: v_004D74C4_from_00138DC0
    binds 004D74C4 to func_00138DC0, so the object keeps func_00138DC0 local)."""
    localized = {p for b, p in prim.items() if p != "func_" + b}
    return [x for x in addrs if x in prim and not (prim[x] == "func_" + x and prim[x] in localized)]


def check(matched, out_dir, ir_dir, sigs, args=True, abi=True, jobs=None, livein=None, log=print,
          bound=None, detail=None, inc_dir=None, ghidra_owned=None):
    """matched: {addr: path} of the matched sources the build would use; sigs: {func_X: Ghidra
    prototype}; livein: {USA: entry live-in registers} (default livein2.json "final"); bound:
    {addr: symbol} the built objects bind func_<addr> to (bound_symbols(); default: IR
    heuristics); detail: a dict that receives "unbound" (matched addresses with no definition
    found), "ir_failed" (paths) and "waived" ({addr: [reasons]} covered by ALLOW_FLAGS);
    ghidra_owned: {addr: 'ret func_<A>(params)'} of the callees a Ghidra text owns in the link,
    the prototype of the definition its winning row exports (snapshot mode). Returns
    ({addr: [reasons]} to build from Ghidra instead, stats)."""
    resolve, _ = default_resolver()
    if livein is None:
        livein = {u: v["final"] for u, v in json.load(open(LIVEIN2)).items()}
    lv = livein
    paths = sorted(set(matched.values()))
    with cf.ThreadPoolExecutor(jobs or albw_jobs()) as ex:
        lls = dict(zip(paths, ex.map(lambda p: make_ir(p, out_dir, ir_dir, inc_dir), paths)))
    by_path = collections.defaultdict(list)
    for a, p in matched.items():
        by_path[p].append(a)
    info = {}  # path -> (defs, calls)
    for p, ll in lls.items():
        if ll:
            try:
                info[p] = parse_ir(ll)
            except Exception as e:  # noqa: BLE001
                log("matched_abi: %s: %s" % (p, e))
    stats = collections.Counter(ir_failed=sum(1 for v in lls.values() if not v))
    # the definition of each matched address
    mdef = {}
    mdef_cands = {}
    bindings = {}
    ambiguous = {}   # addr -> the definitions that tie
    mismatch = {}    # addr -> (IR choice, built object's choice)
    for p, (defs, calls) in info.items():
        for a in by_path[p]:
            cand, ext, exact = ir_candidates(a, defs, calls, resolve)
            named = [n for n in cand if a.upper() in n.upper() and not ext[n].get("inline")]
            if not exact and len(named) > 1:
                # several out-of-line definitions carry the address: pick_primary takes the one
                # canonical name if there is one, else the single -O1 call root, else the shortest
                # name among the roots. -O1 inlining only adds roots, so the choice is fixed only
                # when the unique shortest candidate is already a root in the -O0 IR; otherwise it
                # depends on the optimiser (0057EA74: Node::set inlined into the recursive
                # Node::setAll, both roots, the build took set; the ARM function is setAll)
                direct = [n for n in named if canon_ref(n) == "func_" + a]
                pool = direct if direct else named
                if len(pool) > 1:
                    called_in = {ce for cr, ce, _, _ in calls if cr in pool and ce != cr}
                    short = min(len(n) for n in pool)
                    shortest = [n for n in pool if len(n) == short]
                    if len(shortest) != 1 or shortest[0] in called_in:
                        ambiguous[a] = sorted(pool)
            heur = None
            if cand:
                # like build_decomp.pick_primary: an out-of-line definition over an inline one,
                # then a root (not called by another candidate: Container_00270B6C::create calls
                # its own inline add(), both named after the address) before the shortest name
                called = {ce for cr, ce, _, _ in calls if cr in cand and ce != cr}
                heur = sorted(cand, key=lambda n: (ext[n].get("inline", False), n in called, len(n), n))[0]
            if bound is not None:
                # the built object's choice; every disagreement fails closed: no binding for the
                # address, a symbol the source's IR does not define (after its IR aliases: a C1
                # that is an alias of its C2), or a different function than the IR rules pick
                b = bound.get(a)
                if b is not None and b not in defs:
                    b = ir_aliases(lls.get(p)).get(b, b)
                if b is None or b not in defs:
                    mismatch[a] = (heur, bound.get(a))
                else:
                    if heur is None or not same_function(defs, heur, b):
                        mismatch[a] = (heur, b)
                    cand = [b]
                    ext = dict(ext, **{b: defs[b]})
            if cand:
                called = {ce for cr, ce, _, _ in calls if cr in cand and ce != cr}
                possible = sorted(cand, key=lambda n: (ext[n].get("inline", False), n in called, len(n), n))
                mdef[a] = ext[possible[0]]
                mdef_cands[a] = [ext[n] for n in possible]
                bindings[a] = possible[0]
    flagged = collections.defaultdict(list)
    for a, names in ambiguous.items():
        stats["binding_ambiguous"] += 1
        flagged[a].append("binding: %d out-of-line definitions carry the address (%s); the build's "
                          "choice depends on -O1 inlining (call roots, then the shortest name)" % (len(names), ", ".join(names)))
    # 1. definitions vs the Ghidra prototype (what Ghidra callers pass) + sret
    if abi:
        for a, cands in mdef_cands.items():
            if any(d["sret"] for d in cands):
                flagged[a].append("sret: struct returned by value (i386 hidden pointer popped by the callee)")
                stats["def_sret"] += 1
            g = sigs.get("func_" + a)
            gk = ghidra_kinds(g) if g else None
            if gk is None:
                continue
            gm = loc_map(gk)
            # a register parameter of the Ghidra prototype (what the Ghidra callers pass) that the
            # definition does not declare is lost on i386 (`void func_00521060()` vs Ghidra
            # `bool func_00521060(int)`): the location check below only compares the locations
            # both sides have. Only a register the EU code reads at entry (live-in) counts: Ghidra
            # prototypes over-approximate (r2/r3 that a function never reads).
            gr, dr = regs_passed(gk), regs_passed(mdef[a]["kinds"])
            if gr is not None and dr is not None and a not in ALLOW_DEF_LIVEIN:
                dropped = set(gr - dr) & set(INT_ARGS)
                if a in lv:
                    dropped &= set(lv[a])
                if dropped:
                    stats["def_dropped"] += 1
                    flagged[a].append("layout: definition drops Ghidra register parameter(s) %s (definition %s, Ghidra %s)" % (
                        ",".join(sorted(dropped)), "".join(mdef[a]["kinds"]) or "nothing", "".join(gk)))
            for d in cands:
                mm = loc_map(d["kinds"])
                if mm is None or gm is None:
                    if "b" in d["kinds"]:
                        if not any(r.startswith("layout: by-value") for r in flagged[a]):
                            stats["def_byval"] += 1
                        flagged[a].append("layout: by-value aggregate parameter")
                    continue
                bad = sorted(l for l in set(mm) & set(gm) if mm[l] != gm[l])
                if bad:
                    why = "l" if "l" in d["kinds"] else ("d" if "d" in d["kinds"] else "f")
                    if not any(r.startswith("layout: definition") and not r.startswith("layout: definition drops")
                               for r in flagged[a]):
                        stats["def_layout_" + {"l": "i64", "d": "double", "f": "float_order"}[why]] += 1
                    flagged[a].append("layout: definition %s vs Ghidra %s differ at %s" % (
                        "".join(d["kinds"]), "".join(gk), ",".join(bad)))
    # 2. calls: too few register arguments (args), layout vs the callee's definition (abi);
    # iterated because a fallback changes which definition a callee has
    def call_pass():
        for it in range(8):
            before = len(flagged)
            for p, (defs, calls) in info.items():
                owners = [a for a in by_path[p]]
                if all(a in flagged for a in owners):
                    continue
                weak_exports = {"func_" + a.upper() for a in owners}
                for caller, callee, kinds, sret in calls:
                    local = defs.get(callee)
                    if local is not None and (local["internal"] or callee not in weak_exports):
                        # direct call binds to a locally-bound definition (static/internal, or
                        # localized by build_decomp.py because its name is not an exact weak
                        # func_<ADDR> export); interposable weak func_<ADDR> exports stay checked below
                        if abi and sret != local["sret"]:
                            for a in owners:
                                if not any(r.startswith("sret: call") for r in flagged[a]):
                                    stats["call_sret"] += 1
                                flagged[a].append("sret: call %s -> local %s %s, local definition %s" % (
                                    callee, callee,
                                    "returns a struct by value (hidden pointer)" if sret else "passes no hidden pointer",
                                    "with one" if local["sret"] else "without one"))
                        continue
                    x = resolve(callee)
                    if not x:
                        continue
                    if args and x in lv:
                        passed = regs_passed(kinds)
                        # only for a callee a Ghidra text owns in the link (not matched, not native/),
                        # typed like the definition that row exports: ghidra_owned, else never
                        g = ghidra_owned.get(x) if ghidra_owned and x not in mdef else None
                        if g and ghidra_kinds(g) == list(kinds):
                            # the call matches the linked Ghidra definition's own prototype, so it is
                            # right natively whatever the C types say: that text reads its param_N
                            # from r(N-1) on ARM even where Ghidra typed it float (001E8500's
                            # `float param_3` is r2), so the registers come from the names
                            passed = ghidra_regs(g) or passed
                        if passed is not None:
                            need = set(lv[x])
                            miss = sorted(need - passed, key=lambda r: (r[0], int(r[1:])))
                            if miss:
                                for a in owners:
                                    if a not in flagged or not any(r.startswith("args") for r in flagged[a]):
                                        stats["call_args"] += 1
                                    flagged[a].append("args: %s -> func_%s passes %s, callee reads %s" % (
                                        callee, x, "".join(kinds) or "nothing", ",".join(miss)))
                    if abi:
                        cdef = mdef.get(x) if x in mdef and x not in flagged else None
                        # Direct call sret check (`calls` omits indirect calls via function pointers):
                        # a struct-returning call (hidden result pointer, popped by an i386 sret callee)
                        # must reach a definition that returns it the same way: a Ghidra or native
                        # definition takes the pointer as an ordinary argument (00339B54's Handle)
                        if sret != bool(cdef and cdef["sret"]):
                            for a in owners:
                                if not any(r.startswith("sret: call") for r in flagged[a]):
                                    stats["call_sret"] += 1
                                flagged[a].append("sret: call %s -> func_%s %s, %s definition %s" % (
                                    callee, x, "returns a struct by value (hidden pointer)" if sret else "passes no hidden pointer",
                                    "matched" if cdef else "Ghidra/native", "with one" if cdef and cdef["sret"] else "without one"))
                        ck = cdef["kinds"] if cdef else (ghidra_kinds(sigs["func_" + x]) if "func_" + x in sigs else None)
                        if ck is None:
                            continue
                        mm, cm = loc_map(kinds), loc_map(ck)
                        if mm is None or cm is None:
                            continue
                        bad = sorted(l for l in set(mm) & set(cm) if mm[l] != cm[l])
                        if bad:
                            for a in owners:
                                if not any(r.startswith("layout: call") for r in flagged[a]):
                                    stats["call_layout"] += 1
                                flagged[a].append("layout: call %s -> func_%s %s vs %s definition %s" % (
                                    callee, x, "".join(kinds), "matched" if cdef else "Ghidra", "".join(ck)))
            if len(flagged) == before:
                break
    call_pass()
    # 3. definitions vs their own EU live-in registers (args): a definition that declares fewer
    # register parameters than its ARM code reads at entry loses them on i386 (`void
    # func_00521060() { func_00521064(); }` for a NOP that falls through with r0 = this;
    # `void *heap;` standing in for the live-in r1 in 00496FEC). The call checks above only see
    # what a definition passes on, and only when the callee's live-in set is right.
    if args:
        added = False
        for a, d in sorted(mdef.items()):
            if a in flagged or a in ALLOW_DEF_LIVEIN or a not in lv:
                continue
            passed = regs_passed(d["kinds"])
            if passed is None:
                continue
            miss = sorted(set(r for r in lv[a] if r in INT_ARGS) - passed, key=lambda r: int(r[1:]))
            if miss:
                stats["def_args"] += 1
                flagged[a].append("args: definition takes %s, EU code reads %s at entry (own live-in)" % (
                    "".join(d["kinds"]) or "nothing", ",".join(miss)))
                added = True
        if added:
            call_pass()  # the fallbacks change which definitions the matched callers bind to
    # audited waivers (ALLOW_FLAGS): a waived definition stays the one the build links, so its
    # matched callers are checked against it once more
    waived = {}

    def waive():
        for a in list(flagged):
            keep = []
            for r in flagged[a]:
                if any(r.startswith(pat) for pat, _ in ALLOW_FLAGS.get(a, ())):
                    waived.setdefault(a, []).append(r)
                else:
                    keep.append(r)
            if keep:
                flagged[a] = keep
            else:
                del flagged[a]
    waive()
    if waived:
        call_pass()
        waive()
    for a in flagged:  # dedupe
        flagged[a] = sorted(set(flagged[a]))
    unbound = sorted(a for a, p in matched.items() if p in info and a not in mdef)
    stats["unbound"] = len(unbound)
    stats["waived"] = len(waived)
    if detail is not None:
        detail["unbound"] = unbound
        detail["ir_failed"] = sorted(p for p, ll in lls.items() if not ll or p not in info)
        detail["waived"] = {a: sorted(set(v)) for a, v in waived.items()}
        detail["bindings"] = bindings
        detail["binding_mismatch"] = mismatch
    stats["flagged"] = len(flagged)
    stats["flagged_args"] = sum(1 for v in flagged.values() if any(r.startswith("args") for r in v))
    stats["flagged_layout_or_sret"] = sum(1 for v in flagged.values() if any(not r.startswith("args") for r in v))
    stats["matched_checked"] = len(mdef)
    return dict(flagged), stats


def matched_sources():
    """{addr: mirrored path} exactly as build_decomp selects matched sources."""
    m = json.load(open(os.path.join(DEC, "functions.json")))
    users = collections.Counter(e["path"] for e in m.values() if e["status"] in ("honest", "hack"))
    return {a: e["path"] for a, e in m.items() if e["status"] in ("honest", "hack") and users[e["path"]] == 1}


RE_SNAP_DEF = re.compile(r"^(?!extern\b)(?!static\b)([A-Za-z_][\w \t*]*?[\s*])(func_[0-9A-F]{8})\s*\(([^;{}()]*)\)\s*\{?\s*$", re.M)
RE_SNAP_EXT = re.compile(r"^extern\s+([^;()]*?[\s*])(func_[0-9A-F]{8})\s*\(([^;{}()]*)\)\s*;", re.M)


def object_funcs(obj):
    """({(section, value): [function names]}, {exported function names}) of an object's defined
    FUNC symbols (llvm-readelf -s); exported = GLOBAL or WEAK."""
    out = subprocess.run(["llvm-readelf", "-s", "--wide", obj], capture_output=True, text=True).stdout
    at = collections.defaultdict(list)
    exported = set()
    for l in out.splitlines():
        f = l.split()
        if len(f) >= 8 and f[3] == "FUNC" and f[6] not in ("UND", "ABS"):
            at[(f[6], f[1])].append(f[7])
            if f[4] in ("GLOBAL", "WEAK"):
                exported.add(f[7])
    return at, exported


def first_exporters(rows, addrs, out_dir, jobs=None):
    """{addr: index of the first jobs.json row (link order) whose built object
    (<out_dir>/obj/<path>.final.o) exports func_<A> or func_<A>__impl, or None}: the definition
    ld -r keeps. rows: jobs.json's [path, addrs] list; addrs: the addresses to resolve."""
    where = collections.defaultdict(list)
    for i, (path, xs) in enumerate(rows):
        for a in xs:
            if a in addrs:
                where[a].append(i)
    need = sorted({i for ix in where.values() for i in ix})

    def one(i):
        obj = os.path.join(out_dir, "obj", rows[i][0] + ".final.o")
        return i, (object_funcs(obj)[1] if os.path.exists(obj) else set())
    with cf.ThreadPoolExecutor(jobs or albw_jobs()) as ex:
        exp = dict(ex.map(one, need))
    return {a: next((i for i in where.get(a, ()) if {"func_" + a, "func_%s__impl" % a} & exp[i]), None)
            for a in addrs}


def bound_symbols(matched, out_dir, jobs=None):
    """{addr: symbol} that each built object (<out_dir>/obj/<path>.final.o) binds func_<addr> to:
    the function symbol at the alias's section and value (build_decomp.pick_primary's choice,
    after it localized the rest), or func_<addr> itself when that is the definition."""
    by_path = collections.defaultdict(list)
    for a, p in matched.items():
        by_path[p].append(a)

    def one(p):
        obj = os.path.join(out_dir, "obj", p + ".final.o")
        if not os.path.exists(obj):
            return {}
        at, exported = object_funcs(obj)
        res = {}
        for a in by_path[p]:
            # func_<A>, or func_<A>__impl for a void matched source of a returns-this function
            # (build_decomp exports the impl; tools/link.sh adds the func_<A> thunk)
            for want in ("func_" + a, "func_%s__impl" % a):
                if want not in exported:   # a local copy (another object owns the address)
                    continue
                for names in at.values():
                    if want in names:
                        # the source's name for it: a non-func_ name (a C++ method), else another
                        # func_ name the source defines it under (v_0027BF18_from_00138DC0.cpp
                        # defines func_00138DC0), else func_<A> itself
                        own = {"func_" + a, "func_%s__impl" % a}
                        other = sorted(n for n in names if n not in own and not re.fullmatch(r"func_[0-9A-F]{8}(?:__impl)?", n))
                        alias = sorted(n for n in names if n not in own and n not in other)
                        res[a] = (other or alias or ["func_" + a])[0]
                if a in res:
                    break
        return res
    out = {}
    with cf.ThreadPoolExecutor(jobs or albw_jobs()) as ex:
        for r in ex.map(one, sorted(by_path)):
            out.update(r)
    return out


def native_overrides(path):
    """Addresses a native/ definition owns in the link (func_<A> or func_<A>__impl) from a symbol
    list: build/native_overrides.txt (tools/link.sh: the native/ objects only, before the
    generated boolret.o / thunks.o adapters, which wrap the matched body rather than replace it)."""
    out = set()
    if os.path.exists(path):
        with open(path) as fh:
            for l in fh:
                m = re.fullmatch(r"func_([0-9A-F]{8})(?:__impl)?", l.strip())
                if m:
                    out.add(m.group(1))
    return out


# the native/ C sources tools/link.sh compiles into the game link (its NATIVE objects; route/
# top level only, so native/route/alt/ is out; native/hot: tracked top-level files)
NATIVE_SRC_GLOBS = ("native/arabic/hooks.cpp", "native/runtime/*.c", "native/audio/mixer.c", "native/audio/fx.c", "native/audio/output.c",
                    "native/assets/romfs.c", "native/assets/yaz0.c", "native/assets/sarc.c", "native/assets/bch.c",
                    "native/assets/texture.c", "native/render/*.c", "native/sdk/*.c", "native/game/*.c",
                    "native/robust/*.c", "native/gameplay/*.c", "native/compilefix/*.c", "native/framework/*.c",
                    "native/core/*.c", "native/route/*.c", "native/hot/*.c", "native/platform/platform.c")
RE_C_COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
RE_NATIVE_DEF = re.compile(r"(?:^|[;}])\s*(?:extern\s+\"C\"\s+)?((?:[A-Za-z_][\w]*[\s*]+)+?)(func_[0-9A-F]{8}(?:__impl)?)\s*\(([^;{}()]*(?:\([^;{}()]*\)[^;{}()]*)*)\)\s*"
                            r"(?:__attribute__\s*\(\([^;{}]*?\)\)\s*)*\{", re.M)
# an alias definition (`void *func_00100118(...) __attribute__((alias("...")));`, runtime/cxxabi.c)
RE_NATIVE_ALIAS = re.compile(r"(?:^|[;}])\s*((?:[A-Za-z_][\w]*[\s*]+)+?)(func_[0-9A-F]{8}(?:__impl)?)\s*\([^;{}]*\)\s*"
                             r"__attribute__\s*\(\(\s*alias\s*\(", re.M)


def strip_if0(text):
    """Drop the branches of #if/#elif/#else groups that a literal condition rules out: `#if 0`,
    `#elif 0`, and every later branch once a literal-true one (`#if 1`, `#elif 1`) was taken.
    A condition that is not a literal 0/1 (#ifdef, macros) keeps its branch and leaves the
    group undecided, so the scanner over- rather than under-reads (nesting-aware)."""
    def lit(cond):
        c = cond.strip()
        c = re.sub(r"/\*.*?\*/|//.*", "", c).strip()
        return {"0": False, "1": True}.get(c)
    out, stack = [], []   # frames: [active, taken (True / False / None = undecided), parent active]
    for line in text.split("\n"):
        t = line.strip()
        m = re.match(r"#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)", t)
        live = all(f[0] for f in stack)
        if not m:
            out.append(line if live else "")
            continue
        d, cond = m.group(1), m.group(2)
        if d in ("if", "ifdef", "ifndef"):
            v = lit(cond) if d == "if" else None
            stack.append([v is not False, v, live])
        elif d == "elif" and stack:
            f = stack[-1]
            v = lit(cond)
            if f[1] is True:
                f[0] = False
            elif f[1] is False:
                f[0], f[1] = v is not False, v
            else:   # undecided so far: this branch may run; a literal-true one ends the group
                f[0] = v is not False
                if v is True:
                    f[1] = True
        elif d == "else" and stack:
            f = stack[-1]
            f[0] = f[1] is not True
            f[1] = True if f[1] is False else f[1]
        elif d == "endif" and stack:
            stack.pop()
        out.append("")
    return "\n".join(out)


def native_source_overrides(root=ROOT):
    """Addresses whose func_<A> / func_<A>__impl a native/ C source of the game link defines
    (non-static, outside `#if 0`), read from the sources: no build, no ROM. tools/link.sh's
    build/native_overrides.txt is the same set from the compiled objects (the unit tests compare)."""
    import glob
    out = {}
    tracked = None
    for g in NATIVE_SRC_GLOBS:
        for f in sorted(glob.glob(os.path.join(root, g))):
            rel = os.path.relpath(f, root).replace(os.sep, "/")
            if rel.startswith("native/hot/"):
                if tracked is None:
                    r = subprocess.run(["git", "-C", root, "ls-files", "native/hot"], capture_output=True, text=True)
                    tracked = set(r.stdout.split()) if r.returncode == 0 else None
                if tracked is not None and rel not in tracked:
                    continue
            text = strip_if0(RE_C_COMMENT.sub(" ", open(f, encoding="utf-8", errors="replace").read()))
            for m in list(RE_NATIVE_DEF.finditer(text)) + list(RE_NATIVE_ALIAS.finditer(text)):
                head = m.group(1).split()
                # a body or an alias makes it a definition, `extern` included (a prototype ends in ;)
                if "static" in head or "typedef" in head or "return" in head:
                    continue
                out.setdefault(m.group(2)[5:13], rel)
    return out


def one_line(params):
    """A Ghidra parameter list on one line: Ghidra wraps long ones (004FBA18's definition breaks after
    param_5), and a line break inside the prototype made ghidra_kinds() give up, so the layout check
    skipped every call into such a callee (00263D84, the Ice Hinox death, PR #90)."""
    return " ".join(params.split())


def ghidra_row_defs(text):
    """{func_X: (return type, parameter text)} of a Ghidra text's non-static definitions."""
    return {m.group(2): (m.group(1).strip(), one_line(m.group(3))) for m in RE_SNAP_DEF.finditer(text)}


def snapshot_owners(snap, ir_dir=None, jobs=None):
    """(rows, {addr: owner row index}, {addr: prototype}) for every address of the snapshot's
    jobs.json. An address one row lists belongs to that row. One that several rows list (67;
    00138DC0 has v0.cpp and two variant files) belongs to the first row, in link (jobs.json) order,
    whose object exports func_<A> (ld -r keeps the first weak definition): row_exports() over the
    IR bindings of a matched row (ir_dir; without it, the first matched row) or the func_
    definitions of a Ghidra text. The prototypes are those of the addresses a Ghidra row owns:
    'ret func_<A>(params)' of the definition that row exports as func_<A> (its own func_<A>, or
    the text's single definition aliased to it)."""
    rows = json.load(open(os.path.join(snap, "jobs.json")))
    where = collections.defaultdict(list)
    for i, (path, addrs) in enumerate(rows):
        for a in addrs:
            where[a].append(i)
    multi = {a for a, ix in where.items() if len(ix) > 1}
    src, inc = os.path.join(snap, "src"), os.path.join(snap, "include")
    gdefs = {}

    def ghidra_prim(i):
        path, addrs = rows[i]
        if i not in gdefs:
            gdefs[i] = ghidra_row_defs(open(os.path.join(src, path), encoding="utf-8", errors="replace").read())
        fdefs = sorted(gdefs[i])
        prim = {}
        for a in addrs:
            if "func_" + a in fdefs:
                prim[a] = "func_" + a
            elif len(fdefs) == 1:
                prim[a] = fdefs[0]
        return prim

    exports = {}
    if ir_dir:
        resolve, _ = default_resolver()

        def one(i):
            path, addrs = rows[i]
            if path.startswith("ghidra_fallback/"):
                return i, row_exports(addrs, ghidra_prim(i))
            ll = make_ir(path, src, ir_dir, inc)
            if not ll:
                return i, []
            defs, calls = parse_ir(ll)
            prim = {a: p for a in addrs for p in [ir_primary(a, defs, calls, resolve)] if p}
            return i, row_exports(addrs, prim)
        with cf.ThreadPoolExecutor(jobs or albw_jobs()) as ex:
            exports = dict(ex.map(one, sorted({i for a in multi for i in where[a]})))
    owner, protos = {}, {}
    for a, ix in where.items():
        if a in multi:
            if ir_dir:
                owner[a] = next((i for i in ix if a in exports.get(i, ())), ix[0])
            else:
                owner[a] = next((i for i in ix if not rows[i][0].startswith("ghidra_fallback/")), ix[0])
        else:
            owner[a] = ix[0]
        i = owner[a]
        if rows[i][0].startswith("ghidra_fallback/"):
            prim = ghidra_prim(i)
            if a in row_exports(rows[i][1], prim):
                ret, params = gdefs[i][prim[a]]
                protos[a] = "%s func_%s(%s)" % (ret, a, params)
    return rows, owner, protos


def snapshot_sources(snap, ir_dir=None, jobs=None):
    """{addr: path} of the snapshot's matched objects that own their address in the link
    (snapshot_owners()); an address a Ghidra row owns is not a matched one."""
    rows, owner, _ = snapshot_owners(snap, ir_dir, jobs)
    return {a: rows[i][0] for a, i in owner.items() if not rows[i][0].startswith("ghidra_fallback/")}


def snapshot_sigs(snap):
    """{func_X: 'ret func_X(params)'} from the snapshot's Ghidra texts (what the Ghidra-built callers
    really use): the definition in the function's own file, else its most common extern declaration
    across every Ghidra text; then build_decomp.SIG_OVERRIDES (the refresh gate's prototypes)."""
    import glob
    defs, exts = {}, collections.defaultdict(collections.Counter)
    for f in glob.glob(os.path.join(snap, "src", "ghidra_fallback", "*", "*", "func_*.c")):
        own = os.path.basename(f)[:-2]
        t = open(f, encoding="utf-8", errors="replace").read()
        for m in RE_SNAP_DEF.finditer(t):
            if m.group(2) == own:
                defs[own] = "%s %s(%s)" % (m.group(1).strip(), own, one_line(m.group(3)))
        for m in RE_SNAP_EXT.finditer(t):
            exts[m.group(2)]["%s %s(%s)" % (m.group(1).strip(), m.group(2), one_line(m.group(3)))] += 1
    sigs = {k: c.most_common(1)[0][0] for k, c in exts.items()}
    sigs.update(defs)
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import build_decomp as BD
    sigs.update(BD.SIG_OVERRIDES)
    return sigs


def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("--report", default=os.path.join(ROOT, "build", "matched_abi.json"))
    ap.add_argument("--ir-dir", default=os.path.join(ROOT, "build", "matched_ir"))
    ap.add_argument("--decomp-out", default=os.path.join(ROOT, "build", "decomp"))
    ap.add_argument("--ghidra-dir", default=os.environ.get("ALBW_GHIDRA_DIR", os.path.join(ROOT, "build", "ghidra_analyzed3")))
    ap.add_argument("--snapshot", help="check the snapshot's matched objects (e.g. decomp) against its own Ghidra "
                    "prototypes, ROM-free: IR from the snapshot's sources; when --decomp-out holds a build "
                    "(tools/build_decomp.py --snapshot) its objects' bindings must agree")
    ap.add_argument("--fail", action="store_true", help="exit 1 when a matched address is flagged, has no "
                    "definition (unbound) or no IR (ir_failed); native-overridden and ALLOW_FLAGS-waived "
                    "ones are listed, not failed")
    a = ap.parse_args()
    src_root, inc_dir, native_note, owner_mm = a.decomp_out, None, None, {}
    if a.snapshot:
        # ROM-free: IR straight from the snapshot's own texts (<snap>/src, headers <snap>/include)
        # and native overrides from the native/ sources; a built tree (build_decomp --snapshot
        # objects, tools/link.sh's native_overrides.txt) is only cross-checked when present
        # build_decomp --snapshot (snapshot_main) always compiles with ALBW_CONVERT_V4=1 (-DALBW_V4)
        os.environ["ALBW_CONVERT_V4"] = "1"
        rows, owner, protos = snapshot_owners(a.snapshot, a.ir_dir)
        m = {x: rows[i][0] for x, i in owner.items() if not rows[i][0].startswith("ghidra_fallback/")}
        sigs = snapshot_sigs(a.snapshot)
        src_root, inc_dir = os.path.join(a.snapshot, "src"), os.path.join(a.snapshot, "include")
        have_objs = os.path.isdir(os.path.join(a.decomp_out, "obj"))
        bound = bound_symbols(m, a.decomp_out) if have_objs else None
        if have_objs:   # the row each address's linked definition really comes from
            multi = {x for x, n in collections.Counter(x for _, xs in rows for x in xs).items() if n > 1}
            for x, i in sorted(first_exporters(rows, multi, a.decomp_out).items()):
                if i != owner[x]:
                    owner_mm[x] = (rows[owner[x]][0], rows[i][0] if i is not None else None)
        native = set(native_source_overrides())
        # callees the Ghidra text owns in the link: the winning row is a ghidra_fallback/ text whose
        # exported definition has exactly the prototype the callers are typed against (sigs), and
        # native/ does not override the address
        ghidra_owned = {x: p for x, p in protos.items() if x not in native and sigs.get("func_" + x) == p}
        built = os.path.join(ROOT, "build", "native_overrides.txt")
        if os.path.exists(built):
            nb = native_overrides(built)
            native_note = (sorted(nb - native), sorted(native - nb))
        print("snapshot %s: IR from its sources; built objects %s; native overrides from native/ sources%s"
              % (a.snapshot, "cross-checked (%s)" % a.decomp_out if have_objs else "absent (IR bindings only)",
                 ", cross-checked with build/native_overrides.txt" if native_note else ""))
    else:
        sys.path.insert(0, os.path.join(DEC, "tools"))
        import import_ghidra
        sigs = import_ghidra.signatures(a.ghidra_dir)
        m = matched_sources()
        bound, native, ghidra_owned = None, set(), None
    detail = {}
    flagged, stats = check(m, src_root, a.ir_dir, sigs, bound=bound, detail=detail, inc_dir=inc_dir,
                           ghidra_owned=ghidra_owned)
    # every matched address gets exactly one disposition
    failed_paths = set(detail["ir_failed"])
    disp = {}
    for x, p in m.items():
        if p in failed_paths:
            disp[x] = "ir_failed"
        elif x in native:
            disp[x] = "native_override"   # a strong native/ definition replaces the matched object
        elif x in flagged:
            disp[x] = "flagged"
        elif x in detail["unbound"]:
            disp[x] = "unbound"
        elif x in detail["waived"]:
            disp[x] = "waived"
        else:
            disp[x] = "checked"
    counts = collections.Counter(disp.values())
    fam = collections.Counter()
    for x, rs in flagged.items():
        fam["/".join(m[x].split("/")[1:3])] += 1
    os.makedirs(os.path.dirname(os.path.abspath(a.report)), exist_ok=True)
    json.dump({"stats": stats, "families": fam.most_common(), "flagged": flagged, "dispositions": counts,
               "waived": detail["waived"], "unbound": detail["unbound"], "ir_failed": detail["ir_failed"],
               "binding_mismatch": detail["binding_mismatch"], "owner_mismatch": owner_mm,
               "matched": m,
               "native_override_flags": {x: flagged[x] for x in flagged if disp[x] == "native_override"}},
              open(a.report, "w"), indent=1, sort_keys=True)
    print(json.dumps(stats, indent=1, sort_keys=True))
    print("families:", fam.most_common(15))
    print("dispositions of %d matched addresses: %s" % (len(m), dict(sorted(counts.items()))))
    print("allowlisted: ALLOW_DEF_LIVEIN %d, ALLOW_FLAGS waived %d" % (len(ALLOW_DEF_LIVEIN), len(detail["waived"])))
    for x in sorted(detail["waived"]):
        print("WAIVED %s: %s" % (x, "; ".join(detail["waived"][x])))
    for x in sorted(x for x in flagged if disp[x] == "native_override"):
        print("NATIVE %s (flags moot, native/ owns it): %s" % (x, "; ".join(flagged[x])))
    mm = detail["binding_mismatch"]
    for x in sorted(mm):
        print("BINDING_MISMATCH %s %s: IR binds %s, the built object %s" % (x, m[x], mm[x][0], mm[x][1]))
    for x in sorted(owner_mm):
        print("OWNER_MISMATCH %s: the snapshot's owner row %s, the built objects export it first from %s"
              % (x, owner_mm[x][0], owner_mm[x][1]))
    if native_note and (native_note[0] or native_note[1]):
        print("NATIVE_OVERRIDES_MISMATCH: only in build/native_overrides.txt %s; only in the sources %s"
              % (native_note[0][:20], native_note[1][:20]))
    bad = sorted(x for x, d in disp.items() if d in ("ir_failed", "flagged", "unbound"))
    if a.fail and (bad or mm or owner_mm or (native_note and (native_note[0] or native_note[1]))):
        for x in bad:
            print("%s %s %s: %s" % (disp[x].upper(), x, m[x], "; ".join(flagged.get(x, []))))
        sys.exit(1)

if __name__ == "__main__":
    main()
