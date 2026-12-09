#!/usr/bin/env python3
"""Snapshot of the decompiled game sources the current build compiles (for a self-contained repo).

  tools/export_snapshot.py [--out decomp] [--ghidra-alt DIR]

Writes, from the last tools/build_decomp*.sh run (build/decomp/report.json):
  decomp/src/<path>            every compiled source, as converted (Ghidra-derived and matched C)
  decomp/include/              the shared decomp headers (build/decomp/shared/include)
  decomp/jobs.json             [[path, [USA addresses]], ...]: what tools/build_decomp.py
                               --snapshot compiles (addresses from each object's func_ exports)
  decomp/eu_usa_map.json       the EU <-> USA function address map
  decomp/returns_this.json     matched functions exported as func_X__impl (returns-this thunks)
  decomp/addr_taken.txt        address-taken game data of the last link (tools/link.sh)
  decomp/boolret.txt           bool / small-integer return adapters of the last link (tools/boolret.py)
  decomp/ghidra_alt/<ADDR>.c   with --ghidra-alt DIR only: another Ghidra conversion of every matched
                               function DIR has (DIR/func_<ADDR>.c or DIR/<aaa>/func_<ADDR>.c, e.g. the
                               64-bit build's build/decomp64/ghidra_fallback/<dump>_v4): what
                               tools/build_decomp.py --snapshot --arch x86_64 builds instead of a
                               layout-critical matched source (GitHub #64)
Matched C++ sources (.cpp / .cc / .cxx) are written with their pointer-to-member calls rewritten
(tools/pmf_call_fix.py; headers are copied as they are: see its docstring). A source the rewrite
cannot handle, or C++ sources that need include/albw_pmf.hpp while build/decomp/shared/include has
none, stop the export before anything is removed or written.
No ROM data: the game's data is generated at build time from your ROM (tools/extract_code.py).
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # noqa: E402
import pmf_call_fix  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GHIDRA_ALT = "ghidra_alt"   # tools/build_decomp.py GHIDRA_ALT


def pmf_texts(rels, src_root):
    """({rel: rewritten text}, [rels that need include/albw_pmf.hpp]) for the matched C++ sources:
    rewritten = tools/pmf_call_fix.py rewrote a pointer-to-member call; need the helper = rewritten
    or already using ALBW_PMF_CALL / albw_pmf.hpp. Detection is tools/pmf_call_fix.py's own (one
    spliced, masked view: an operator, ALBW_PMF_CALL or the include split by a backslash-newline
    counts). Raises SystemExit listing every source it cannot rewrite."""
    fixed, uses, errors = {}, [], []
    for rel in rels:
        if not pmf_call_fix.applies(rel):
            continue
        with open(os.path.join(src_root, rel), encoding="utf-8", errors="replace") as fh:
            text = fh.read()
        key = os.path.normpath(rel).replace(os.sep, "/")
        if pmf_call_fix.uses_helper(text):
            uses.append(key)
        if not pmf_call_fix.needs_scan(text):
            continue
        try:
            new, n = pmf_call_fix.fix_text(text, rel)
        except pmf_call_fix.PmfError as e:
            errors.append(str(e))
            continue
        if n:
            fixed[key] = new
            if key not in uses:
                uses.append(key)
    if errors:
        raise SystemExit("export_snapshot: PMF ERROR, nothing written:\n  " + "\n  ".join(errors))
    return fixed, uses


def export_file(src, dst, rel, fixed):
    """src -> dst: the rewritten text when pmf_texts() rewrote rel, else a copy"""
    key = os.path.normpath(rel).replace(os.sep, "/")
    if key in fixed:
        with open(dst, "w", encoding="utf-8") as fh:
            fh.write(fixed[key])
    else:
        shutil.copy2(src, dst)


def ghidra_alt_source(alt_dir, addr):
    """DIR/func_<ADDR>.c (a raw dump's layout) or DIR/<aaa>/func_<ADDR>.c (a converted
    ghidra_fallback/<dump> tree), else None"""
    for p in (os.path.join(alt_dir, "func_%s.c" % addr), os.path.join(alt_dir, addr[:3], "func_%s.c" % addr)):
        if os.path.isfile(p):
            return p
    return None


def export_ghidra_alt(jobs, alt_dir, out):
    """<out>/ghidra_alt/<ADDR>.c for every address of a matched source (not a ghidra_fallback job)
    that alt_dir has; (bundled, matched addresses without one)."""
    dst_dir = os.path.join(out, GHIDRA_ALT)
    if os.path.isdir(dst_dir):
        shutil.rmtree(dst_dir)
    os.makedirs(dst_dir)
    n = miss = 0
    for rel, addrs in jobs:
        if rel.startswith("ghidra_fallback/"):
            continue
        for addr in addrs:
            p = ghidra_alt_source(alt_dir, addr)
            if p:
                shutil.copy2(p, os.path.join(dst_dir, addr + ".c"))
                n += 1
            else:
                miss += 1
    return n, miss


def main(argv=None, root=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=None, help="snapshot directory (default: <repo>/decomp)")
    ap.add_argument("--ghidra-alt", default=None, metavar="DIR",
                    help="also bundle DIR's Ghidra version of every matched function as <out>/ghidra_alt/<ADDR>.c "
                         "(64-bit layout fallbacks, GitHub #64); omitted: no ghidra_alt/")
    a = ap.parse_args(argv)
    root = root or ROOT
    out = os.path.abspath(a.out or os.path.join(root, "decomp"))
    alt_dir = os.path.abspath(a.ghidra_alt) if a.ghidra_alt else None
    if alt_dir and not os.path.isdir(alt_dir):
        raise SystemExit("export_snapshot: --ghidra-alt %s: not a directory" % alt_dir)
    os.chdir(root)
    rep = json.load(open("build/decomp/report.json"))
    objs = rep["objects"]
    lst = os.path.join("build", "snapshot_objs.txt")
    open(lst, "w").write("\n".join(objs))
    nm = subprocess.run(["llvm-nm", "-A", "--defined-only", "@" + lst], capture_output=True, text=True).stdout
    addrs = {}
    impl = set()   # matched functions the build exported as func_X__impl (returns-this thunks)
    for line in nm.splitlines():
        f, _, rest = line.partition(": ")
        p = rest.split()
        if len(p) == 3:
            if p[2].endswith("__impl") and p[1] in "TtWw":
                impl.add(p[2][5:13])
            m = re.match(r"^func_([0-9A-F]{8})(?:__impl)?$", p[2])
            if m:
                addrs.setdefault(f, set()).add(m.group(1))
    rels = [o.split("/obj/", 1)[1][:-len(".final.o")] for o in objs]
    # matched C++ sources: checked (and rewritten texts kept) before anything is removed or written
    fixed, uses = pmf_texts(rels, "build/decomp")
    helper = os.path.join("build", "decomp", "shared", "include", "albw_pmf.hpp")
    if uses and not os.path.isfile(helper):
        raise SystemExit("export_snapshot: PMF ERROR, nothing written: %d C++ source(s) need albw_pmf.hpp "
                         "(first: %s), missing from %s" % (len(uses), uses[0], os.path.dirname(helper)))
    if os.path.isdir(os.path.join(out, "src")):
        shutil.rmtree(os.path.join(out, "src"))
    jobs, dirs = [], set()
    for o, rel in zip(objs, rels):
        src = os.path.join("build/decomp", rel)
        dst = os.path.join(out, "src", rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        export_file(src, dst, rel, fixed)
        dirs.add(os.path.dirname(rel))
        jobs.append([rel, sorted(addrs.get(o, ()))])
    # headers next to the sources (-I <source dir>)
    nh = 0
    for d in dirs:
        sd = os.path.join("build/decomp", d)
        for n in os.listdir(sd):
            if n.endswith((".h", ".hpp", ".inc")):
                shutil.copy2(os.path.join(sd, n), os.path.join(out, "src", d, n))
                nh += 1
    # headers a source reaches with #include "relative/path" (shared_include/, include/ of a sibling
    # work folder, ...): followed recursively, copied to the same place under src/. Without them 40
    # sources failed to compile in a fresh clone and their functions became tripwires (crash at boot).
    inc_re = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.M)
    todo = [rel for rel, _ in jobs]
    seen = set(todo)
    while todo:
        rel = todo.pop()
        try:
            text = open(os.path.join("build/decomp", rel), errors="replace").read()
        except OSError:
            continue
        for name in inc_re.findall(text):
            hrel = os.path.normpath(os.path.join(os.path.dirname(rel), name))
            if hrel.startswith("..") or hrel in seen or not os.path.isfile(os.path.join("build/decomp", hrel)):
                continue   # outside the decomp tree, or a -I / shared include resolved elsewhere
            seen.add(hrel)
            todo.append(hrel)
            dst = os.path.join(out, "src", hrel)
            if not os.path.exists(dst):
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                shutil.copy2(os.path.join("build/decomp", hrel), dst)
                nh += 1
    if os.path.isdir(os.path.join(out, "include")):
        shutil.rmtree(os.path.join(out, "include"))
    shutil.copytree("build/decomp/shared/include", os.path.join(out, "include"))
    shutil.copy2("../albw-decomp-ai/shared/eu_usa_map.json", os.path.join(out, "eu_usa_map.json"))
    json.dump(jobs, open(os.path.join(out, "jobs.json"), "w"), indent=0)
    # the returns-this set the objects were really built with (native/returns_this.json and
    # returns_this3.json differ, and objects from different rounds used either): a fresh build from
    # the snapshot must export the same __impl thunks, or callers lose their returned pointer
    json.dump(sorted(impl), open(os.path.join(out, "returns_this.json"), "w"), indent=0)
    # address-taken game data of the last link (tools/link.sh): it also scans the full Ghidra dump,
    # which a snapshot build does not have
    # bool / small-integer adapters of the last link (tools/boolret.py): found from the compiled
    # code, which differs between compilers; a snapshot build applies at least these
    if os.path.exists("build/boolret.s"):
        rec, cur = [], None
        for line in open("build/boolret.s"):
            m = re.match(r"^(func_[0-9A-F]{8}):$", line.strip())
            if m:
                cur = m.group(1)
            elif cur and line.strip().startswith("mov") and "%eax" in line:
                rec.append("%s %s" % (cur, line.strip()))
                cur = None
        open(os.path.join(out, "boolret.txt"), "w").write("\n".join(sorted(rec)) + "\n")
    if os.path.exists("build/addr_taken_pool.txt"):
        shutil.copy2("build/addr_taken_pool.txt", os.path.join(out, "addr_taken.txt"))
    alt_msg = ""
    if not alt_dir and os.path.isdir(os.path.join(out, GHIDRA_ALT)):
        print("note: %s left as it was (from an earlier --ghidra-alt export)" % os.path.join(out, GHIDRA_ALT))
    if alt_dir:
        n_alt, n_miss = export_ghidra_alt(jobs, alt_dir, out)
        alt_msg = ", ghidra_alt %d (%d matched addresses without one in %s)" % (n_alt, n_miss, alt_dir)
    print("snapshot: %d sources (%d C++ sources with pointer-to-member calls rewritten), %d headers, %d without addresses%s -> %s"
          % (len(jobs), len(fixed), nh, sum(1 for j in jobs if not j[1]), alt_msg, out))
    return 0


if __name__ == "__main__":
    sys.exit(main())
