#!/usr/bin/env python3
"""Checks both link paths run on what they generate, kept here once (tools/link.sh and
tools/arm64/link.py; tools/tests/link_checks_test.py fails when either grows its own copy).

    tools/link_checks.py stubs <stubs.c>         exit 1 (and the names) when a port helper became a stub
    tools/link_checks.py thunks <llvm-nm> <elf>  exit 1 (and the pairs) on a stale thunk alias; exit 2 when
                                                 the listing has no symbols (the check did not run)

stubs: tools/gen_stubs.py turns every undefined game function into a fatal tripwire stub. A port helper
macro (ALBW_*), a native port hook (albw_*), a frame-interpolation entry (interp_*), the rumble, Arabic
text and right-to-left layers (rumble_*, arabic_*, rtl_*) and the bounds of the albw_* hook sections
(__start_albw_*, __stop_albw_*) are always defined by the port: one that is undefined is a link error
(a missing source, a misspelt name), never a stub that kills the game when reached.

thunks: an ARM function that is one `b func_B` instruction is func_B under another name. The snapshot built
some of them (func_A) from a second copy of func_B's Ghidra body, and tools/build_decomp.py exported func_A
as a weak alias of that local copy. A native definition of func_B (a compilefix, an SDK, hot or game
rewrite, a link.sh returns-this thunk) then replaces only func_B: callers of func_A (vtable words, mostly)
still ran the stale body (GitHub #175: 004CE004 -> 004CD4D4, BOOT_LOG 235). In the linked program that is
a weak func_A at the address of a local func_B while a global strong func_B is defined elsewhere. The fix
is a strong func_A that forwards to func_B (native/compilefix/func_004CE004.c, stale_thunks.c, BOOT_LOG
236); STALE_THUNK_ALLOW lists the aliases audited as needing none.
"""
import re
import subprocess
import sys

# a prefix match: whatever follows the prefix (a ThinLTO ".llvm.N", a "$") is still a port name
FORBIDDEN_STUB = re.compile(r'__asm__\("((?:ALBW|albw|interp|rumble|arabic|rtl)_[^"]*'
                            r'|__(?:start|stop)_albw_[^"]*)"')


def forbidden_stubs(text):
    """the port helper names stubbed in a generated stubs.c (sorted, once each)"""
    return sorted(set(FORBIDDEN_STUB.findall(text)))


# func_A -> why it may keep its stale copy (an audited exception). Empty: BOOT_LOG 236 forwarded all 41 aliases
# the check found then (native/compilefix/func_<A>.c, stale_thunks.c, native/sdk/memory.c, os.c, gfx.c).
STALE_THUNK_ALLOW = {}

FUNC = re.compile(r"func_[0-9A-F]{8}$")


def stale_thunk_aliases(nm_text, allow=None):
    """[(func_A, its address, func_B, func_B's global address)] from an llvm-nm (BSD format) listing of a
    linked program: func_A a weak function (W) at the address of a local function (t) func_B, and a global
    strong func_B (T) at another address; func_A not in allow (default STALE_THUNK_ALLOW). Sorted."""
    allow = STALE_THUNK_ALLOW if allow is None else allow
    local, strong, weak = {}, {}, []
    for line in nm_text.splitlines():
        f = line.split()
        if len(f) != 3 or not FUNC.match(f[2]):
            continue
        try:
            addr = int(f[0], 16)
        except ValueError:
            continue
        if f[1] == "t":
            local.setdefault(addr, set()).add(f[2])
        elif f[1] == "T":
            strong[f[2]] = addr
        elif f[1] == "W":
            weak.append((f[2], addr))
    hits = []
    for a, addr in weak:
        if a in allow:
            continue
        for b in sorted(local.get(addr, ())):
            if b != a and b in strong and strong[b] != addr:
                hits.append((a, addr, b, strong[b]))
    return sorted(hits)


def stale_thunk_report(hits):
    """the error text for stale_thunk_aliases() hits (both link paths print it)"""
    out = ["link: ERROR: stale thunk alias(es): func_A is a weak alias of a local copy of func_B, but func_B is "
           "defined elsewhere, so callers of func_A run the stale copy (GitHub #175, BOOT_LOG 235 / 236).",
           "  Forward func_A to func_B (native/compilefix/func_004CE004.c, native/compilefix/stale_thunks.c) or,",
           "  after an audit, list it in tools/link_checks.py STALE_THUNK_ALLOW:"]
    out += ["    %s (stale copy at %#x) -> %s (defined at %#x)" % h for h in hits]
    return "\n".join(out)


def main(argv):
    if len(argv) == 3 and argv[1] == "stubs":
        with open(argv[2], encoding="utf-8", errors="replace") as fh:
            bad = forbidden_stubs(fh.read())
        if bad:
            print("link: undefined port helper(s) stubbed:")
            for n in bad:
                print(n)
            return 1
        return 0
    if len(argv) == 4 and argv[1] == "thunks":
        listing = subprocess.run([argv[2], argv[3]], capture_output=True, text=True)
        if listing.returncode or not listing.stdout.strip():
            print("link: ERROR: stale thunk alias check not run (%s %s: exit %d, %d bytes)"
                  % (argv[2], argv[3], listing.returncode, len(listing.stdout)))
            sys.stdout.write(listing.stderr)
            return 2
        hits = stale_thunk_aliases(listing.stdout)
        if hits:
            print(stale_thunk_report(hits))
            return 1
        return 0
    sys.stderr.write(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
