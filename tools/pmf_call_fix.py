#!/usr/bin/env python3
"""Rewrite C++ pointer-to-member calls in matched sources to ARM-ABI calls.

    tools/pmf_call_fix.py [--dry-run] [--check] [FILE ...]

Every `(A->*B)(args)` / `(A.*B)(args)` in the compiled matched C++ sources (decomp/jobs.json,
not the Ghidra texts) becomes `ALBW_PMF_CALL(A, B, args)` (decomp/include/albw_pmf.hpp), and the
file includes albw_pmf.hpp. The game's state tables hold ARM-ABI PMFs; the x86 compiler read a
virtual entry {0x10, 1} as the address 0x10 (crash at a warp hole, state machine 00231E58).
Both the snapshot (decomp/src/<rel>) and the dev tree's copy (build/decomp/<rel>) are rewritten
when present, and so are the headers next to them (inline methods such as StateMgr::execute());
with FILE arguments only those files. Prints the files changed. A `->*` / `.*`
left after the rewrite (a pointer-to-data-member access, a call shape the rewrite does not know)
is an error: exit 1 with every site listed (it would compile with the x86 ABI's PMF layout).
--check rewrites nothing and fails when any operator is left to rewrite.

tools/build_decomp.py (compiling matched C++) and tools/export_snapshot.py (writing decomp/src)
apply it through fix_text() / fix_file(); comments, string and character literals, `operator->*`
declarations, `...` and float literals such as `2.*x` are not operators."""
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INCLUDE = '#include "albw_pmf.hpp"\n'
RE_HAS_INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]albw_pmf\.hpp[>"]', re.M)
CPP_EXT = (".cpp", ".cc", ".cxx")
HEADER_EXT = (".h", ".hpp", ".inc")


class PmfError(Exception):
    """A pointer-to-member operator the rewrite cannot turn into ALBW_PMF_CALL."""

    def __init__(self, path, sites):
        self.path = path
        self.sites = sites   # [(line, col, op, snippet)]
        where = path or "<text>"
        super().__init__("%s: %d unrewritable pointer-to-member operator(s): %s" % (
            where, len(sites), "; ".join("line %d col %d `%s` in `%s`" % s for s in sites[:8])))


def applies(rel):
    """True for a compiled matched C++ source path (decomp/jobs.json path, not a Ghidra text)."""
    rel = rel.replace(os.sep, "/")
    return rel.endswith(CPP_EXT) and not rel.startswith("ghidra_fallback/") and "/ghidra_fallback/" not in rel


def applies_header(rel):
    """True for a header next to the matched sources (its inline methods are compiled into every
    C++ source that includes it); a C header has no `->*` / `.*` and is left as it is."""
    rel = rel.replace(os.sep, "/")
    return rel.endswith(HEADER_EXT) and not rel.startswith("ghidra_fallback/") and "/ghidra_fallback/" not in rel


def mask(text):
    """text with comments, string and character literals blanked to spaces (same length, newlines
    kept): offsets in the result are offsets in text."""
    out = list(text)
    i, n = 0, len(text)

    def blank(a, b):
        for k in range(a, b):
            if out[k] != "\n":
                out[k] = " "
    while i < n:
        c = text[i]
        if c == "/" and text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            blank(i, j)
            i = j
        elif c == "/" and text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            blank(i, j)
            i = j
        elif c == "R" and text.startswith('R"', i) and (i == 0 or not (text[i - 1].isalnum() or text[i - 1] == "_")):
            m = re.match(r'R"([^()\\\s]{0,16})\(', text[i:])
            if not m:
                i += 1
                continue
            end = text.find(")" + m.group(1) + '"', i + m.end())
            j = n if end < 0 else end + len(m.group(1)) + 2
            blank(i + 2, j - 1)
            i = j
        elif c in "\"'":
            # a digit separator (1'000) is not a character literal
            if c == "'" and i > 0 and text[i - 1].isalnum() and re.match(r"[0-9A-Fa-f]", text[i + 1:i + 2] or " ") \
                    and re.search(r"\b\d[\w']*$", text[max(0, i - 32):i]):
                i += 1
                continue
            j = i + 1
            while j < n and text[j] != c and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            j = min(j + 1, n)
            blank(i + 1, j - 1)
            i = j
        else:
            i += 1
    return "".join(out)


RE_OP = re.compile(r"->\*|\.\*")


def _is_operator(m_text, start, op):
    """False for `.*` / `->*` that are not the pointer-to-member operator."""
    before = m_text[:start].rstrip()
    if re.search(r"\boperator$", before):      # operator->* / operator.* (a declaration)
        return False
    if op == ".*":
        if start > 0 and m_text[start - 1] == ".":   # ... *
            return False
        # a float literal before '*': 2.*x, 1e3.*?, 0x1.p3 is not written that way
        tok = re.search(r"[\w']+$", m_text[:start])
        if tok and tok.group(0)[0].isdigit():
            return False
    return True


def find_ops(text, masked=None):
    """[(start, end, op)] of the pointer-to-member operators in text (comments / literals ignored)."""
    t = mask(text) if masked is None else masked
    return [(m.start(), m.end(), m.group(0)) for m in RE_OP.finditer(t) if _is_operator(t, m.start(), m.group(0))]


def _line_col(text, i):
    line = text.count("\n", 0, i) + 1
    return line, i - (text.rfind("\n", 0, i) + 1) + 1


def raw_ops(text):
    """[(line, col, op, snippet)] of every pointer-to-member operator in text."""
    out = []
    for s, e, op in find_ops(text):
        line, col = _line_col(text, s)
        ls = text.rfind("\n", 0, s) + 1
        le = text.find("\n", e)
        out.append((line, col, op, text[ls:le if le >= 0 else len(text)].strip()[:120]))
    return out


def match_left(s, i):
    """index of the '(' that opens the group containing position i (depth -1 to the left)"""
    d = 0
    while i >= 0:
        c = s[i]
        if c in ')]}':
            d += 1
        elif c in '([{':
            if d == 0:
                return i if c == '(' else -1
            d -= 1
        elif c == ';' and d == 0:
            return -1
        i -= 1
    return -1


def match_right(s, i):
    """index of the ')' closing the group open at the left of position i"""
    d = 0
    while i < len(s):
        c = s[i]
        if c in '([{':
            d += 1
        elif c in ')]}':
            if d == 0:
                return i if c == ')' else -1
            d -= 1
        elif c == ';' and d == 0:
            return -1
        i += 1
    return -1


def _top_level(s, chars):
    """True when s has one of chars outside brackets (an operand the rewrite cannot split safely)."""
    d = 0
    for i, c in enumerate(s):
        if c in "([{":
            d += 1
        elif c in ")]}":
            d -= 1
        elif d == 0 and c in chars:
            # '?:' and ',' bind looser than ->* / .*; '=' too (not ==, <=, >=, !=)
            if c == "=" and (s[i + 1:i + 2] == "=" or (i and s[i - 1] in "=<>!")):
                continue
            return True
    return False


def _try_rewrite(text, masked, start, end, op):
    """(new_text, lo) rewriting the call whose operator is at [start, end), or None."""
    lo = match_left(masked, start - 1)
    hi = match_right(masked, end)
    if lo < 0 or hi < 0:
        return None
    j = hi + 1
    while j < len(masked) and masked[j] in " \t\r\n":
        j += 1
    if j >= len(masked) or masked[j] != "(":
        return None   # not a call: (a->*pm) as a value (pointer to data member)
    ae = match_right(masked, j + 1)
    if ae < 0:
        return None
    obj = text[lo + 1:start].strip()
    pm = text[end:hi].strip()
    args = text[j + 1:ae].strip()
    mobj, mpm = masked[lo + 1:start], masked[end:hi]
    if not obj or not pm or _top_level(mobj, ",?=") or _top_level(mpm, ",?="):
        return None
    if op == ".*":
        obj = "&(%s)" % obj
    call = "ALBW_PMF_CALL(%s, %s%s)" % (obj, pm, ", " + args if args else "")
    return text[:lo] + call + text[ae + 1:], lo


def rewrite(text):
    """(new_text, calls rewritten, [(line, col, op, snippet)] left unrewritten)."""
    n = 0
    pos = 0
    while True:
        masked = mask(text)
        ops = [o for o in find_ops(text, masked) if o[0] >= pos]
        if not ops:
            break
        start, end, op = ops[0]
        r = _try_rewrite(text, masked, start, end, op)
        if r is None:
            pos = end           # leave it; reported below
            continue
        text, lo = r
        pos = lo                # nested calls in the arguments come next
        n += 1
    return text, n, raw_ops(text)


def fix_text(text, path=None):
    """(new_text, calls rewritten); the include is added when a call was rewritten. Raises
    PmfError when a pointer-to-member operator is left."""
    new, n, left = rewrite(text)
    if left:
        raise PmfError(path, left)
    if n and not RE_HAS_INCLUDE.search(new):
        new = INCLUDE + new
    return new, n


def fix_file(path, dry=False):
    """Rewrite one file in place (only when it changes); the number of calls rewritten. Raises
    PmfError (file untouched) when an operator cannot be rewritten."""
    with open(path, encoding="utf-8", errors="replace") as fh:
        text = fh.read()
    if not RE_OP.search(text):
        return 0
    new, n = fix_text(text, path)
    if new != text and not dry:
        with open(path, "w", encoding="utf-8") as fh:
            fh.write(new)
    return n


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    dry = "--dry-run" in argv or "--check" in argv
    check = "--check" in argv
    files = [a for a in argv if not a.startswith("--")]
    if not files:
        os.chdir(ROOT)
        for rel, _ in json.load(open("decomp/jobs.json")):
            if applies(rel):
                files += [p for p in ("decomp/src/" + rel, "build/decomp/" + rel) if os.path.exists(p)]
        for top in ("decomp/src/src", "build/decomp/src"):
            for dp, dirs, names in os.walk(top):
                dirs[:] = [d for d in dirs if d != "ghidra_fallback"]
                files += [os.path.join(dp, f) for f in sorted(names) if f.endswith(HEADER_EXT)]
    total, errors, pending = 0, [], []
    for path in files:
        try:
            n = fix_file(path, dry)
        except PmfError as e:
            errors.append(e)
            continue
        if n:
            total += n
            pending.append(path)
            print("%s: %d call(s)" % (path, n))
    for e in errors:
        print("ERROR: %s" % e, file=sys.stderr)
    print("%d calls %s" % (total, "to rewrite" if dry else "rewritten"))
    if errors:
        return 1
    if check and pending:
        print("ERROR: %d file(s) still hold pointer-to-member calls (run tools/pmf_call_fix.py)" % len(pending),
              file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
