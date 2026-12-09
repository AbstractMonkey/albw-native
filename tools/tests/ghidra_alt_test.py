#!/usr/bin/env python3
"""Unit tests (no ROM, no build, no compiler) for GitHub #64: tools/export_snapshot.py --ghidra-alt
bundles <snapshot>/ghidra_alt/<ADDR>.c, and tools/build_decomp.py --snapshot (x86_64) builds those
instead of layout-critical matched sources; without the option / the directory nothing changes.
Also export_snapshot's pointer-to-member rewrite and its hard failure.

    python3 tools/tests/ghidra_alt_test.py"""
import contextlib
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
import warnings

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.dont_write_bytecode = True

import build_decomp  # noqa: E402
import export_snapshot  # noqa: E402

M1, M2, M3, G1 = "00200000", "00200100", "00200200", "00100000"   # three matched addresses, one Ghidra


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as fh:
        fh.write(text)


def read(path):
    with open(path, encoding="utf-8") as fh:
        return fh.read()


class Export(unittest.TestCase):
    """export_snapshot.main on a synthetic repository (build/decomp with report.json; llvm-nm faked
    from the object names)."""

    def setUp(self):
        warnings.simplefilter("ignore", ResourceWarning)   # export_snapshot's bare open() calls
        self.tmp = tempfile.TemporaryDirectory()
        self.top = self.tmp.name
        self.repo = os.path.join(self.top, "repo")
        b = os.path.join(self.repo, "build", "decomp")
        self.srcs = {
            "src/m/func_%s.cpp" % M1: '#include "sm.h"\nvoid func_%s(O *o, Fn fn) { (o->*fn)(1); }\n' % M1,
            "src/m/func_%s.c" % M2: "void func_%s(void) {}\n" % M2,
            "src/m/func_%s.c" % M3: "void func_%s(void) {}\n" % M3,
            "ghidra_fallback/g_v4/001/func_%s.c" % G1: '#include "ghidra_types.h"\nvoid func_%s(void) {}\n' % G1,
        }
        for rel, text in self.srcs.items():
            write(os.path.join(b, rel), text)
        write(os.path.join(b, "src", "m", "sm.h"), "struct M { void e() { (mOwner->*mExec[mCur])(); } };\n")
        write(os.path.join(b, "shared", "include", "albw_pmf.hpp"), "#define ALBW_PMF_CALL(o, p, ...)\n")
        write(os.path.join(b, "shared", "include", "ghidra_types.h"), "typedef int undefined4;\n")
        self.objs = [os.path.join(b, "obj", rel + ".final.o") for rel in self.srcs]
        write(os.path.join(b, "report.json"), json.dumps({"objects": self.objs}))
        write(os.path.join(self.top, "albw-decomp-ai", "shared", "eu_usa_map.json"), "{}")
        # the alternate dump: M1 flat (a raw dump's layout), M2 in <aaa>/ (a converted tree), M3 missing,
        # and the Ghidra job's own address (not bundled: the snapshot already has it from Ghidra)
        self.alt = os.path.join(self.top, "decomp64_ghidra")
        write(os.path.join(self.alt, "func_%s.c" % M1), "/* alt %s */\n" % M1)
        write(os.path.join(self.alt, M2[:3], "func_%s.c" % M2), "/* alt %s */\n" % M2)
        write(os.path.join(self.alt, "func_%s.c" % G1), "/* alt %s */\n" % G1)
        self.out = os.path.join(self.top, "snap")
        self.saved = (export_snapshot.subprocess.run, os.getcwd())

        def fake_run(cmd, *a, **k):
            assert cmd[0] == "llvm-nm", cmd
            lst = cmd[-1][1:]
            lines = []
            for o in open(lst).read().split("\n"):
                addr = os.path.basename(o).split("func_")[1][:8]
                lines.append("%s: 00000000 T func_%s" % (o, addr))
            return subprocess.CompletedProcess(cmd, 0, "\n".join(lines) + "\n", "")
        export_snapshot.subprocess.run = fake_run

    def tearDown(self):
        export_snapshot.subprocess.run, cwd = self.saved
        os.chdir(cwd)
        self.tmp.cleanup()

    def export(self, *argv):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = export_snapshot.main(["--out", self.out, *argv], root=self.repo)
        return rc, out.getvalue()

    def test_default_has_no_ghidra_alt(self):
        rc, log = self.export()
        self.assertEqual(rc, 0, log)
        self.assertFalse(os.path.exists(os.path.join(self.out, "ghidra_alt")))
        with open(os.path.join(self.out, "jobs.json")) as fh:
            jobs = dict((r, a) for r, a in json.load(fh))
        self.assertEqual(jobs["src/m/func_%s.cpp" % M1], [M1])
        self.assertEqual(jobs["ghidra_fallback/g_v4/001/func_%s.c" % G1], [G1])
        # the matched C++ source and its header are written with ALBW_PMF_CALL
        cpp = read(os.path.join(self.out, "src", "src/m/func_%s.cpp" % M1))
        self.assertIn("ALBW_PMF_CALL(o, fn, 1)", cpp)
        self.assertIn('#include "albw_pmf.hpp"', cpp)
        self.assertIn("ALBW_PMF_CALL(mOwner, mExec[mCur])", read(os.path.join(self.out, "src", "src/m/sm.h")))
        # the build tree is not modified; other sources are byte copies
        self.assertIn("(o->*fn)(1)", read(os.path.join(self.repo, "build", "decomp", "src/m/func_%s.cpp" % M1)))
        self.assertEqual(read(os.path.join(self.out, "src", "src/m/func_%s.c" % M2)), self.srcs["src/m/func_%s.c" % M2])

    def test_ghidra_alt_bundled(self):
        rc, log = self.export("--ghidra-alt", self.alt)
        self.assertEqual(rc, 0, log)
        alt = os.path.join(self.out, "ghidra_alt")
        self.assertEqual(sorted(os.listdir(alt)), [M1 + ".c", M2 + ".c"])
        self.assertEqual(read(os.path.join(alt, M1 + ".c")), "/* alt %s */\n" % M1)
        self.assertEqual(read(os.path.join(alt, M2 + ".c")), "/* alt %s */\n" % M2)
        self.assertIn("ghidra_alt 2 (1 matched addresses without one", log)
        # a later export without the option leaves it as it was
        rc, log = self.export()
        self.assertEqual(sorted(os.listdir(alt)), [M1 + ".c", M2 + ".c"])
        self.assertIn("left as it was", log)

    def test_ghidra_alt_not_a_directory(self):
        with self.assertRaises(SystemExit):
            self.export("--ghidra-alt", os.path.join(self.top, "nope"))

    def test_unrewritable_pmf_stops_before_writing(self):
        write(os.path.join(self.out, "src", "old.c"), "kept\n")
        write(os.path.join(self.repo, "build", "decomp", "src/m/func_%s.cpp" % M1),
              "int func_%s(O *o, int O::*dm) { return o->*dm; }\n" % M1)
        with self.assertRaises(SystemExit) as cm:
            self.export()
        self.assertIn("PMF ERROR", str(cm.exception))
        self.assertEqual(read(os.path.join(self.out, "src", "old.c")), "kept\n")
        self.assertFalse(os.path.exists(os.path.join(self.out, "jobs.json")))

    def test_unrewritable_pmf_in_header_stops(self):
        write(os.path.join(self.repo, "build", "decomp", "src", "m", "bad.hpp"),
              "int v(O *o, int O::*dm) { return o->*dm; }\n")
        with self.assertRaises(SystemExit) as cm:
            self.export()
        self.assertIn("bad.hpp", str(cm.exception))

    def test_missing_albw_pmf_hpp(self):
        os.remove(os.path.join(self.repo, "build", "decomp", "shared", "include", "albw_pmf.hpp"))
        with self.assertRaises(SystemExit) as cm:
            self.export()
        self.assertIn("albw_pmf.hpp", str(cm.exception))


class SnapshotFallback(unittest.TestCase):
    """build_decomp: which Ghidra source a layout-critical matched address of a snapshot build uses."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.snap = os.path.join(self.tmp.name, "decomp")
        self.saved_out = build_decomp.OUT
        build_decomp.OUT = os.path.join(self.tmp.name, "out")

    def tearDown(self):
        build_decomp.OUT = self.saved_out
        self.tmp.cleanup()

    def test_selection(self):
        sel = build_decomp.snapshot_ghidra_source
        self.assertIsNone(sel(self.snap, M1))                      # omitted: the matched object stays
        own = os.path.join(self.snap, "src", "ghidra_fallback", "g_v4", M1[:3], "func_%s.c" % M1)
        write(own, "/* the snapshot's own Ghidra text */\n")
        self.assertEqual(sel(self.snap, M1), "ghidra_fallback/g_v4/%s/func_%s.c" % (M1[:3], M1))
        write(os.path.join(self.snap, "ghidra_alt", M1 + ".c"), "/* alt */\n")
        rel = sel(self.snap, M1)                                   # ghidra_alt wins
        self.assertEqual(rel, os.path.join("ghidra_fallback", "ghidra_alt", M1[:3], "func_%s.c" % M1))
        self.assertEqual(read(os.path.join(build_decomp.OUT, rel)), "/* alt */\n")
        mt = os.path.getmtime(os.path.join(build_decomp.OUT, rel))
        self.assertEqual(sel(self.snap, M1), rel)                  # up to date: not copied again
        self.assertEqual(os.path.getmtime(os.path.join(build_decomp.OUT, rel)), mt)
        self.assertIsNone(sel(self.snap, M2))

    def layout_results(self):
        def r(path, addrs, layout):
            return {"path": path, "addrs": addrs, "ok": True, "primary": {a: "func_" + a for a in addrs},
                    "layout64": layout, "missing_primary": [], "defs": [], "und": []}
        return [r("src/m/func_%s.cpp" % M1, [M1], ["ptr"]),       # layout-critical, alt present
                r("src/m/func_%s.cpp" % M2, [M2], ["ptr"]),       # layout-critical, no alt
                r("src/m/func_%s.c" % M3, [M3], [])]              # not layout-critical

    def fake_build(self, job):
        path, addrs, _ = job
        self.built.append(path)
        return {"path": path, "addrs": addrs, "ok": True, "primary": {a: "func_" + a for a in addrs},
                "layout64": [], "missing_primary": [], "defs": [], "und": []}

    def test_fallback_with_ghidra_alt(self):
        write(os.path.join(self.snap, "ghidra_alt", M1 + ".c"), "/* alt */\n")
        write(os.path.join(self.snap, "ghidra_alt", M3 + ".c"), "/* alt, unused: not layout-critical */\n")
        self.built = []
        res, layout_n, alt_n = build_decomp.snapshot_layout_fallback(self.snap, self.layout_results(), 2, self.fake_build)
        self.assertEqual((layout_n, alt_n), (2, 1))
        alt_rel = os.path.join("ghidra_fallback", "ghidra_alt", M1[:3], "func_%s.c" % M1)
        self.assertEqual(self.built, [alt_rel])
        paths = [r["path"] for r in res]
        self.assertNotIn("src/m/func_%s.cpp" % M1, paths)         # replaced
        self.assertIn(alt_rel, paths)
        self.assertIn("src/m/func_%s.cpp" % M2, paths)            # kept: nothing to replace it with
        self.assertIn("src/m/func_%s.c" % M3, paths)

    def test_fallback_without_ghidra_alt(self):
        self.built = []
        before = self.layout_results()
        res, layout_n, alt_n = build_decomp.snapshot_layout_fallback(self.snap, before, 2, self.fake_build)
        self.assertEqual((layout_n, alt_n), (2, 0))
        self.assertEqual(self.built, [])
        self.assertEqual(res, before)

    def test_failed_alt_keeps_matched(self):
        write(os.path.join(self.snap, "ghidra_alt", M1 + ".c"), "/* alt */\n")

        def failing(job):
            return {"path": job[0], "addrs": job[1], "ok": False, "error": "x"}
        res, _, alt_n = build_decomp.snapshot_layout_fallback(self.snap, self.layout_results(), 2, failing)
        self.assertEqual(alt_n, 1)
        self.assertIn("src/m/func_%s.cpp" % M1, [r["path"] for r in res if r["ok"]])


if __name__ == "__main__":
    unittest.main(verbosity=1)
