#!/usr/bin/env python3
"""ARM stack-argument hazard in matched C sources: the `lv[0]` + float-dummy-argument class (003AB344).

    python3 tools/tests/stack_arg_hazard.py [--list] [FILE ...]

armcc places a function's lowest local array at sp, which is also the outgoing argument area: a
matched source that writes `lv[0]` and then calls a function with four core-register arguments
passes `lv[0]` as that callee's first STACK argument (sp+0) without naming it in the call. To make
armcc lay the call out the same way, the source declares the callee with dummy float parameters
(VFP registers on the 3DS, no stack). On x86 every argument is on the stack: the callee's fifth
argument is the first dummy float, never `lv[0]` (003AB344 -> 0018EDF8: the flag `t25 == 0` was
read from x3, a float). Such a function needs a hand-written override (native/compilefix/...).

A hit = a matched (not ghidra_fallback) C source compiled from decomp/jobs.json that
  1. declares a local array `lv[N]`,
  2. writes `lv[0]` (`lv[0] = `, `*(T *)((char *)&lv[0]) = `, `*(T *)lv = `),
  3. then calls a prototyped function with >= 4 integer-class arguments and >= 1 float / double
     argument, none of the arguments naming `lv[0]` / `&lv[0]` / `lv`.
A hit is live unless an override defines func_<ADDR> in a native directory tools/link.sh links,
or it is on ALLOW below (documented, pending a fix on another branch). Exit 1 on a live hit."""
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
# native directories whose func_<ADDR> definitions replace the decomp's (tools/link.sh)
OVERRIDE_DIRS = ("render", "sdk", "game", "robust", "gameplay", "compilefix", "framework", "core", "route", "hot")
# known live hits: address -> why it may stay. Entries whose override has landed are reported as
# stale (remove them) but do not fail, so this gate passes before and after the fix merges.
ALLOW = {
    "003AB344": "native/compilefix/func_003AB344.c (upstream albw-decomp-ai preparedness Phase 1, separate branch)",
}

RE_COMMENT = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)
RE_LV_DECL = re.compile(r"\blv\s*\[\s*\d+\s*\]\s*;")
# a store to lv[0]: lv[0] = ..., *(T *)((char *)&lv[0]) = ..., *(T *)lv = ... (not ==)
RE_LV0_WRITE = re.compile(r"(?:\blv\s*\[\s*0\s*\]|\*\s*\([^()]*\*\s*\)\s*(?:\(\s*\(?\s*char\s*\*\s*\)\s*&\s*lv\s*\[\s*0\s*\]\s*\)"
                          r"|\(?\s*lv\s*\)?))\s*=(?!=)")
RE_PROTO = re.compile(r"(?:^|[;}\n])\s*(?:extern\s+)?(?:(?:unsigned|signed|const|static|struct|int|char|short|long|"
                      r"float|double|void|u8|u16|u32|u64|s8|s16|s32|s64|f32|f64|\w+_t)\s+|\*\s*)+\**\s*"
                      r"(\w+)\s*\(([^;{}()]*)\)\s*;")
RE_CALL = re.compile(r"\b(\w+)\s*\(")
RE_LV0_ARG = re.compile(r"\blv\s*\[\s*0\s*\]|(?<![\w\]])\blv\b(?!\s*\[)")
FLOAT_T = re.compile(r"\b(?:float|double|f32|f64)\b")


def _params(plist):
    p = [x.strip() for x in plist.split(",")]
    return [] if p == ["void"] or p == [""] else p


def _args_at(text, i):
    """(args, end) of the call whose '(' is at text[i]: top-level comma split."""
    d, cur, out = 0, [], []
    j = i + 1
    while j < len(text):
        c = text[j]
        if c in "([{":
            d += 1
        elif c in ")]}":
            if d == 0:
                out.append("".join(cur).strip())
                return [a for a in out if a] if out != [""] else [], j
            d -= 1
        elif c == "," and d == 0:
            out.append("".join(cur).strip())
            cur = []
            j += 1
            continue
        cur.append(c)
        j += 1
    return None, len(text)


def scan_text(text):
    """[(callee, line)] of hazardous calls in one C source text."""
    t = RE_COMMENT.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), text)
    if not RE_LV_DECL.search(t):
        return []
    protos = {}
    for m in RE_PROTO.finditer(t):
        protos[m.group(1)] = _params(m.group(2))
    w = RE_LV0_WRITE.search(t)
    if not w:
        return []
    hits = []
    for m in RE_CALL.finditer(t, w.end()):
        name = m.group(1)
        if name not in protos:
            continue
        # (calls are looked for after the lv[0] store, inside the function body: the prototypes
        # at file scope come before it)
        params = protos[name]
        args, _ = _args_at(t, m.end() - 1)
        if args is None or len(args) != len(params):
            continue
        nfloat = sum(1 for p in params if FLOAT_T.search(p))
        nint = len(params) - nfloat
        if nint >= 4 and nfloat >= 1 and not any(RE_LV0_ARG.search(a) for a in args):
            hits.append((name, t.count("\n", 0, m.start()) + 1))
    return hits


def overridden(addr):
    """the native file that defines func_<addr> (tools/link.sh links it over the decomp's), or None"""
    pat = re.compile(r"\bfunc_%s\s*\([^;]*?\)\s*\{" % addr, re.S)
    for d in OVERRIDE_DIRS:
        nd = os.path.join(ROOT, "native", d)
        if not os.path.isdir(nd):
            continue
        cand = os.path.join(nd, "func_%s.c" % addr)
        if os.path.isfile(cand):
            return os.path.relpath(cand, ROOT)
    for d in OVERRIDE_DIRS:
        nd = os.path.join(ROOT, "native", d)
        if not os.path.isdir(nd):
            continue
        for f in sorted(os.listdir(nd)):
            if f.endswith(".c"):
                p = os.path.join(nd, f)
                with open(p, encoding="utf-8", errors="replace") as fh:
                    if pat.search(fh.read()):
                        return os.path.relpath(p, ROOT)
    return None


def scan_snapshot(snap):
    """[(rel, addrs, hits)] over the matched C sources of <snap>/jobs.json"""
    out = []
    with open(os.path.join(snap, "jobs.json")) as fh:
        jobs = json.load(fh)
    for rel, addrs in jobs:
        if rel.startswith("ghidra_fallback") or not rel.endswith(".c"):
            continue
        p = os.path.join(snap, "src", rel)
        if not os.path.isfile(p):
            continue
        with open(p, encoding="utf-8", errors="replace") as fh:
            hits = scan_text(fh.read())
        if hits:
            out.append((rel, addrs, hits))
    return out


def main(argv):
    show_all = "--list" in argv
    files = [a for a in argv if not a.startswith("--")]
    if files:
        bad = 0
        for f in files:
            with open(f, encoding="utf-8", errors="replace") as fh:
                text = fh.read()
            for callee, line in scan_text(text):
                print("%s:%d: lv[0] passed as the stack argument of %s (float dummy arguments)" % (f, line, callee))
                bad += 1
        return 1 if bad else 0
    live, stale, ok = [], [], 0
    for rel, addrs, hits in scan_snapshot(os.path.join(ROOT, "decomp")):
        for addr in addrs or ["?"]:
            ov = overridden(addr) if addr != "?" else None
            desc = "%s (%s): %s" % (rel, addr, ", ".join("%s line %d" % h for h in hits))
            if ov:
                ok += 1
                if addr in ALLOW:
                    stale.append("%s: overridden by %s - remove it from ALLOW" % (addr, ov))
                if show_all:
                    print("overridden by %s: %s" % (ov, desc))
            elif addr in ALLOW:
                print("allowed (%s): %s" % (ALLOW[addr], desc))
            else:
                live.append(desc)
    for s in stale:
        print("note: stale ALLOW entry %s" % s)
    for d in live:
        print("LIVE stack-argument hazard (needs a native override): %s" % d, file=sys.stderr)
    print("stack-arg hazard: %d overridden, %d allowed, %d live" % (ok, sum(1 for a in ALLOW if not any(a in s for s in stale)), len(live)))
    return 1 if live else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
