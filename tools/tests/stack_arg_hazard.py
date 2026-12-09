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

A hit = a function body of a matched (not ghidra_fallback) C source compiled from decomp/jobs.json that
  1. declares a local array `lv[N]` (also in a declarator list: `int n, lv[2];`, `int lv[1], n;`),
  2. writes `lv[0]` (`lv[0] = `, `*(T *)((char *)&lv[0]) = `, `*(T *)lv = `),
  3. then, in the same body, calls a prototyped function with >= 4 integer-class parameters and
     >= 1 float / double scalar parameter (`float *` is a pointer: integer class), none of the
     arguments naming `lv[0]` / `&lv[0]` / `lv`.
Comments, string / character literals, preprocessor directive lines (with their continuation
lines) and inactive `#if 0` groups are ignored. A hit is live unless a file in a native directory
tools/link.sh links defines func_<ADDR> with external linkage (not static, not in `#if 0`), or it
is on ALLOW below (documented, pending a fix on another branch). Exit 1 on a live hit."""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import pmf_call_fix  # noqa: E402  (mask_source: comments and literals)

# native directories whose func_<ADDR> definitions replace the decomp's (tools/link.sh)
OVERRIDE_DIRS = ("render", "sdk", "game", "robust", "gameplay", "compilefix", "framework", "core", "route", "hot")
# known live hits: address -> why it may stay. Entries whose override has landed are reported as
# stale (remove them) but do not fail.
ALLOW = {}

# a store to lv[0]: lv[0] = ..., *(T *)((char *)&lv[0]) = ..., *(T *)lv = ... (not ==)
RE_LV0_WRITE = re.compile(r"(?:\blv\s*\[\s*0\s*\]|\*\s*\([^()]*\*\s*\)\s*(?:\(\s*\(?\s*char\s*\*\s*\)\s*&\s*lv\s*\[\s*0\s*\]\s*\)"
                          r"|\(?\s*lv\s*\)?))\s*=(?!=)")
# a prototype at the start of the text or after `;` / a brace / a newline (two on one line too)
RE_PROTO = re.compile(r"(?:\A|(?<=[;}{\n]))\s*(?:extern\s+)?(?:(?:unsigned|signed|const|static|struct|int|char|short|long|"
                      r"float|double|void|u8|u16|u32|u64|s8|s16|s32|s64|f32|f64|\w+_t)\s+|\*\s*)+\**\s*"
                      r"(\w+)\s*\(([^;{}()]*)\)\s*;")
RE_CALL = re.compile(r"\b(\w+)\s*\(")
RE_LV0_ARG = re.compile(r"\blv\s*\[\s*0\s*\]|(?<![\w\]])\blv\b(?!\s*\[)")
FLOAT_T = re.compile(r"\b(?:float|double|f32|f64)\b")
# a declaration statement: type words, then a declarator; not a statement keyword
RE_DECL_HEAD = re.compile(r"\s*(?!(?:return|goto|case|else|do|sizeof|if|while|for|switch)\b)"
                          r"(?:[A-Za-z_]\w*\s+|[A-Za-z_]\w*\s*(?=\*))+\**\s*")
RE_LV_DECLARATOR = re.compile(r"\s*\**\s*lv\s*\[\s*\d+\s*\]\s*(?:=|$)")
RE_DECLARATOR = re.compile(r"\s*\**\s*[A-Za-z_]\w*\s*(?:\[[^\]]*\]\s*)*(?:=|$)")
RE_STMT_SPLIT = re.compile(r"[;{}]")


RE_DIRECTIVE = re.compile(r"[ \t]*#[ \t]*(\w*)(.*)")


def strip_preprocessor(masked, text):
    """masked (mask_source(text)) with every preprocessor directive line (and its backslash
    continuation lines) and every line of an inactive `#if 0` group blanked: a `#define OPEN {`
    does not open a block, a definition in `#if 0` defines nothing. Offsets and lines are kept."""
    out, stack, cont = [], [], False   # stack: [off, an `#if 0` level, parent off]
    for lm, lt in zip(masked.split("\n"), text.split("\n")):
        off = any(level[0] for level in stack)
        directive = cont or bool(RE_DIRECTIVE.match(lm) and lm.lstrip().startswith("#"))
        if directive and not cont:
            kw, rest = RE_DIRECTIVE.match(lm).groups()
            if kw == "if" and re.match(r"\s*0\b", rest):
                stack.append([True, True, off])
            elif kw in ("if", "ifdef", "ifndef"):
                stack.append([off, False, off])
            elif kw in ("else", "elif") and stack and stack[-1][1] and not stack[-1][2]:
                stack[-1][0] = False   # the other branch of an `#if 0`: compiled (as far as known)
            elif kw == "endif" and stack:
                stack.pop()
        out.append(" " * len(lm) if directive or off else lm)
        cont = directive and lt.rstrip("\r").endswith("\\")
    return "\n".join(out)


def scan_view(text):
    """what the scans read: text masked (pmf_call_fix.mask_source) and its preprocessor lines blanked"""
    return strip_preprocessor(pmf_call_fix.mask_source(text), text)


def _params(plist):
    p = [x.strip() for x in plist.split(",")]
    return [] if p == ["void"] or p == [""] else p


def _is_float_scalar(param):
    """a float / double parameter passed in a VFP register: not a pointer or array to one"""
    return bool(FLOAT_T.search(param)) and "*" not in param and "[" not in param


def _top_commas(s):
    d, cur, out = 0, [], []
    for c in s:
        if c in "([":
            d += 1
        elif c in ")]":
            d -= 1
        elif c == "," and d == 0:
            out.append("".join(cur))
            cur = []
            continue
        cur.append(c)
    out.append("".join(cur))
    return out


def declares_lv(body):
    """True when a declaration statement of body declares a local array lv[N]"""
    for stmt in RE_STMT_SPLIT.split(body):
        if "lv" not in stmt:
            continue
        m = RE_DECL_HEAD.match(stmt)
        if not m:
            continue
        decls = _top_commas(stmt[m.end():])
        head = stmt[:m.end()]
        # `T lv [2]`: the head took the name as a type word
        if re.search(r"(?:^|[\s*])lv\s*$", head) and re.match(r"\s*\[\s*\d+\s*\]\s*(?:=|$)", decls[0]):
            return True
        # the first declarator must look like one (`x = y, lv[1] = 2;` is an expression)
        if not RE_DECLARATOR.match(decls[0]):
            continue
        if any(RE_LV_DECLARATOR.match(d) for d in decls):
            return True
    return False


def function_bodies(t):
    """[(start, end)] of the top-level `{ ... }` blocks after a `)` (function definitions) of masked text t"""
    out, depth, start = [], 0, None
    for i, c in enumerate(t):
        if c == "{":
            if depth == 0:
                j = i - 1
                while j >= 0 and t[j].isspace():
                    j -= 1
                start = i if j >= 0 and t[j] == ")" else None
            depth += 1
        elif c == "}" and depth:
            depth -= 1
            if depth == 0 and start is not None:
                out.append((start, i + 1))
                start = None
    return out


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
    t = scan_view(text)
    if "lv" not in t:
        return []
    protos = {}
    for m in RE_PROTO.finditer(t):
        protos[m.group(1)] = _params(m.group(2))
    hits = []
    for lo, hi in function_bodies(t):
        body = t[lo:hi]
        if not declares_lv(body):
            continue
        w = RE_LV0_WRITE.search(t, lo, hi)
        if not w:
            continue
        for m in RE_CALL.finditer(t, w.end(), hi):
            name = m.group(1)
            if name not in protos:
                continue
            params = protos[name]
            args, _ = _args_at(t, m.end() - 1)
            if args is None or len(args) != len(params):
                continue
            nfloat = sum(1 for p in params if _is_float_scalar(p))
            nint = len(params) - nfloat
            if nint >= 4 and nfloat >= 1 and not any(RE_LV0_ARG.search(a) for a in args):
                hits.append((name, t.count("\n", 0, m.start()) + 1))
    return hits


def defines(path, addr):
    """True when the C file at path defines func_<addr> with external linkage: not `static`,
    not in an `#if 0` group (comments, literals and preprocessor lines ignored)"""
    with open(path, encoding="utf-8", errors="replace") as fh:
        t = scan_view(fh.read())
    for m in re.finditer(r"\bfunc_%s\s*\([^;{}]*\)\s*\{" % addr, t):
        head = t[max(t.rfind(";", 0, m.start()), t.rfind("}", 0, m.start()), t.rfind("{", 0, m.start())) + 1:m.start()]
        if not re.search(r"\bstatic\b", head):
            return True
    return False


def overridden(addr):
    """the native file that defines func_<addr> (tools/link.sh links it over the decomp's), or None"""
    dirs = [os.path.join(ROOT, "native", d) for d in OVERRIDE_DIRS]
    dirs = [d for d in dirs if os.path.isdir(d)]
    for nd in dirs:   # the usual place first
        cand = os.path.join(nd, "func_%s.c" % addr)
        if os.path.isfile(cand) and defines(cand, addr):
            return os.path.relpath(cand, ROOT)
    for nd in dirs:
        for f in sorted(os.listdir(nd)):
            p = os.path.join(nd, f)
            if f.endswith(".c") and f != "func_%s.c" % addr and defines(p, addr):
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
