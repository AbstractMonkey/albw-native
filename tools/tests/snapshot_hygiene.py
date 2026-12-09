#!/usr/bin/env python3
"""Snapshot hygiene gate (no ROM, no build): what decomp/jobs.json compiles must not hold

  a. a raw pointer-to-member operator (`->*` / `.*`, comments and literals ignored) in a matched
     C++ source (.cpp / .cc / .cxx in jobs.json): the x86 ABI would read the game's ARM PMFs
     (tools/pmf_call_fix.py rewrites calls into ALBW_PMF_CALL; tools/build_decomp.py and
     tools/export_snapshot.py apply it). Headers are not checked: a header PMF may be a host PMF
     (tools/pmf_call_fix.py docstring);
  b. a V4_NOT_FUNCTIONS address (tools/build_decomp.py: switch-case fragments, not functions)
     as a job address or a func_<ADDR> source;
  c. a live `lv[0]` + float-dummy-argument stack-argument hazard (tools/tests/stack_arg_hazard.py).

    python3 tools/tests/snapshot_hygiene.py [--snapshot decomp]

Exit 1 with every violation listed."""
import argparse
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
import pmf_call_fix  # noqa: E402
import stack_arg_hazard  # noqa: E402

def v4_not_functions():
    import build_decomp
    return set(build_decomp.V4_NOT_FUNCTIONS)


def check_pmf(snap, jobs):
    """[message] for raw pointer-to-member operators in the matched C++ sources (their texts are
    final: none may be left)"""
    bad = []
    src = os.path.join(snap, "src")
    for rel in sorted({rel for rel, _ in jobs if pmf_call_fix.applies(rel)}):
        p = os.path.join(src, rel)
        if not os.path.isfile(p):
            bad.append("%s: listed in jobs.json, missing" % rel)
            continue
        with open(p, encoding="utf-8", errors="replace") as fh:
            text = fh.read()
        if not pmf_call_fix.RE_OP.search(text):
            continue
        for line, col, op, snip in pmf_call_fix.raw_ops(text):
            bad.append("%s:%d:%d: raw `%s` (%s)" % (rel, line, col, op, snip))
    return bad


def check_v4(jobs, not_functions):
    bad = []
    for rel, addrs in jobs:
        for a in addrs:
            if a.upper() in not_functions:
                bad.append("%s: job address %s is in V4_NOT_FUNCTIONS" % (rel, a))
        for a in re.findall(r"func_([0-9A-Fa-f]{8})", rel):
            if a.upper() in not_functions:
                bad.append("%s: source of V4_NOT_FUNCTIONS address %s" % (rel, a))
    return bad


def check_stack_args(snap):
    bad = []
    for rel, addrs, hits in stack_arg_hazard.scan_snapshot(snap):
        for addr in addrs:
            if stack_arg_hazard.overridden(addr) or addr in stack_arg_hazard.ALLOW:
                continue
            bad.append("%s (%s): lv[0] as the stack argument of %s" % (rel, addr, ", ".join("%s line %d" % h for h in hits)))
    return bad


def run(snap, not_functions=None):
    with open(os.path.join(snap, "jobs.json")) as fh:
        jobs = json.load(fh)
    nf = v4_not_functions() if not_functions is None else not_functions
    return {"pmf": check_pmf(snap, jobs), "v4_not_functions": check_v4(jobs, nf),
            "stack_arg": check_stack_args(snap)}, len(jobs)


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--snapshot", default=os.path.join(ROOT, "decomp"))
    a = ap.parse_args(argv)
    res, n = run(os.path.abspath(a.snapshot))
    fails = 0
    for k, msgs in res.items():
        for m in msgs:
            print("HYGIENE %s: %s" % (k, m), file=sys.stderr)
        fails += len(msgs)
    print("snapshot hygiene: %d jobs; raw PMF %d, V4_NOT_FUNCTIONS %d, live stack-arg hazards %d"
          % (n, len(res["pmf"]), len(res["v4_not_functions"]), len(res["stack_arg"])))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
