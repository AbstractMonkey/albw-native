#!/usr/bin/env python3
"""Rewrite C++ pointer-to-member calls in matched sources to ARM-ABI calls.

    tools/pmf_call_fix.py [--dry-run] [--check] [FILE ...]

Every `(A->*B)(args)` / `(A.*B)(args)` in the compiled matched C++ sources (decomp/jobs.json,
not the Ghidra texts) becomes `ALBW_PMF_CALL(A, B, args)` (decomp/include/albw_pmf.hpp), and the
file includes albw_pmf.hpp. The game's state tables hold ARM-ABI PMFs; the x86 compiler read a
virtual entry {0x10, 1} as the address 0x10 (crash at a warp hole, state machine 00231E58).
Both the snapshot (decomp/src/<rel>) and the dev tree's copy (build/decomp/<rel>) are rewritten
when present; with FILE arguments only those files. Prints the files changed. A `->*` / `.*`
left after the rewrite (a pointer-to-data-member access, a call shape the rewrite does not know)
is an error: exit 1 with every site listed (it would compile with the x86 ABI's PMF layout).
--check rewrites nothing and fails when any operator is left to rewrite.

Only the translation units are rewritten, not the headers next to them: albw_pmf_call reads a
non-virtual {ptr, adj} as ARM (this += adj >> 1), which would misdispatch an x86 PMF the host
code built itself with a non-zero this adjustment.

tools/build_decomp.py (compiling matched C++) and tools/export_snapshot.py (writing decomp/src)
apply it through fix_text() / fix_file(). Not operators: comments, string / character / raw
string literals (u8R"d(...)d" too), `operator->*` declarations, `...` and float literals such as
`2.*x`. Operators split by a backslash-newline are found (as the compiler sees them) and reported."""
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INCLUDE = '#include "albw_pmf.hpp"\n'
RE_HAS_INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*[<"]albw_pmf\.hpp[>"]', re.M)
CPP_EXT = (".cpp", ".cc", ".cxx")
# keywords that can stand right before a parenthesised expression (not a call's argument list)
EXPR_KEYWORDS = {"return", "co_return", "co_yield", "co_await", "throw", "case", "else", "do", "and", "or",
                 "not", "xor", "bitand", "bitor", "compl", "not_eq", "and_eq", "or_eq", "xor_eq"}
# keywords whose parenthesised condition ends right before a statement (`if (c) (o->*f)();`)
CONDITION_KEYWORDS = {"if", "while", "for", "switch"}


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


RE_RAW_PREFIX = re.compile(r'(?:u8|u|U|L)?R"([^()\\\s]{0,16})\(')


def mask(text, strings=True):
    """text with comments (and, with strings, string and character literal contents) blanked to
    spaces: same length, newlines kept, so offsets in the result are offsets in text."""
    out = list(text)
    i, n = 0, len(text)

    def blank(a, b):
        for k in range(a, b):
            if out[k] != "\n":
                out[k] = " "
    while i < n:
        c = text[i]
        if c == "/" and text.startswith("//", i):
            j = i
            while True:   # a line comment ends at a newline not spliced by a backslash
                j = text.find("\n", j)
                if j < 0:
                    j = n
                    break
                if j > 0 and text[j - 1] == "\\" or (j > 1 and text[j - 1] == "\r" and text[j - 2] == "\\"):
                    j += 1
                    continue
                break
            blank(i, j)
            i = j
        elif c == "/" and text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            blank(i, j)
            i = j
        elif c in "uULR" and (i == 0 or not (text[i - 1].isalnum() or text[i - 1] == "_")) and RE_RAW_PREFIX.match(text, i):
            m = RE_RAW_PREFIX.match(text, i)
            end = text.find(")" + m.group(1) + '"', m.end())
            j = n if end < 0 else end + len(m.group(1)) + 2
            if strings:
                blank(m.end(), j - 1)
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
            if strings:
                blank(i + 1, j - 1)
            i = j
        else:
            i += 1
    return "".join(out)


def strip_comments(s):
    """s without its comments (string literals kept); leading / trailing space removed"""
    return mask(s, strings=False).strip()


RE_OP = re.compile(r"->\*|\.\*")
RE_SPLICE = re.compile(r"\\\r?\n")


def _spliced(text):
    """(text with backslash-newlines removed, index map to text or None): translation phase 2"""
    if not RE_SPLICE.search(text):
        return text, None
    out, idx, last = [], [], 0
    for m in RE_SPLICE.finditer(text):
        out.append(text[last:m.start()])
        idx.extend(range(last, m.start()))
        last = m.end()
    out.append(text[last:])
    idx.extend(range(last, len(text)))
    return "".join(out), idx


def _is_operator(m_text, start, op):
    """False for `.*` / `->*` that are not the pointer-to-member operator."""
    before = m_text[:start].rstrip()
    if re.search(r"\boperator$", before):      # operator->* / operator.* (a declaration)
        return False
    if op == ".*":
        if start > 0 and m_text[start - 1] == ".":   # ... *
            return False
        # a float literal before '*': 2.*x
        tok = re.search(r"[\w']+$", m_text[:start])
        if tok and tok.group(0)[0].isdigit():
            return False
    return True


def find_ops(text, masked=None):
    """[(start, end, op)] of the pointer-to-member operators in text as the compiler sees it
    (comments / literals ignored, backslash-newlines spliced); offsets are in text. (masked is
    accepted for compatibility and not used.)"""
    sp, idx = _spliced(text)
    t = mask(sp)
    out = []
    for m in RE_OP.finditer(t):
        if not _is_operator(t, m.start(), m.group(0)):
            continue
        s, e = m.start(), m.end()
        if idx is not None:
            s, e = idx[s], idx[e - 1] + 1
        out.append((s, e, m.group(0)))
    return out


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


def _paren_is_expression(masked, lo):
    """True when the '(' at lo opens a parenthesised expression, not the argument list of a call
    (`consume(o->*pd)()`), a cast or a template's: what precedes it is not an identifier (other
    than an expression keyword such as `return`), `)` (other than the end of an `if` / `while` /
    `for` / `switch` condition), `]` or `>`."""
    k = lo - 1
    while k >= 0 and masked[k] in " \t\r\n":
        k -= 1
    if k < 0:
        return True
    c = masked[k]
    if c.isalnum() or c == "_":
        m = re.search(r"[A-Za-z_]\w*$", masked[:k + 1])
        return bool(m) and m.group(0) in EXPR_KEYWORDS
    if c == ")":
        # `if (x) (o->*f)()`: the ')' closes a statement's condition, a statement starts after it
        d, j = 0, k
        while j >= 0:
            if masked[j] == ")":
                d += 1
            elif masked[j] == "(":
                d -= 1
                if d == 0:
                    break
            j -= 1
        m = re.search(r"([A-Za-z_]\w*)\s*$", masked[:max(j, 0)])
        return j >= 0 and bool(m) and m.group(1) in CONDITION_KEYWORDS
    return c not in "]>"


def _try_rewrite(text, masked, start, end, op):
    """(new_text, lo) rewriting the call whose operator is at [start, end), or None."""
    if text[start:end] != op:
        return None   # split by a backslash-newline: left for a hand fix
    lo = match_left(masked, start - 1)
    hi = match_right(masked, end)
    if lo < 0 or hi < 0 or not _paren_is_expression(masked, lo):
        return None
    j = hi + 1
    while j < len(masked) and masked[j] in " \t\r\n":
        j += 1
    if j >= len(masked) or masked[j] != "(":
        return None   # not a call: (a->*pm) as a value (pointer to data member)
    ae = match_right(masked, j + 1)
    if ae < 0:
        return None
    # comments go: a `//` left inside the macro's arguments would comment out the rest of the call
    obj = strip_comments(text[lo + 1:start])
    pm = strip_comments(text[end:hi])
    args = strip_comments(text[j + 1:ae])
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
        ops = [o for o in find_ops(text) if o[0] >= pos]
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


def has_include(text):
    """True when text includes albw_pmf.hpp outside comments"""
    return bool(RE_HAS_INCLUDE.search(mask(text, strings=False)))


def fix_text(text, path=None):
    """(new_text, calls rewritten); the include is added when a call was rewritten. Raises
    PmfError when a pointer-to-member operator is left."""
    new, n, left = rewrite(text)
    if left:
        raise PmfError(path, left)
    if n and not has_include(new):
        new = INCLUDE + new
    return new, n


def fix_file(path, dry=False):
    """Rewrite one file in place (only when it changes); the number of calls rewritten. Raises
    PmfError (file untouched) when an operator cannot be rewritten."""
    with open(path, encoding="utf-8", errors="replace") as fh:
        text = fh.read()
    if not RE_OP.search(_spliced(text)[0]):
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
        with open("decomp/jobs.json") as fh:
            jobs = json.load(fh)
        for rel, _ in jobs:
            if applies(rel):
                files += [p for p in ("decomp/src/" + rel, "build/decomp/" + rel) if os.path.exists(p)]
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
