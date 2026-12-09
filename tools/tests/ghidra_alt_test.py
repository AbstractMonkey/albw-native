#!/usr/bin/env python3
"""Unit tests (no ROM, no build, no compiler) for GitHub #64: tools/export_snapshot.py --ghidra-alt
bundles <snapshot>/ghidra_alt/<ADDR>.c, and tools/build_decomp.py --snapshot (x86_64) builds those
instead of layout-critical matched sources (each fallback object before the matched object it
replaces: tools/link.sh keeps the first weak definition; the next Ghidra source when one does not
compile); without the option / the directory nothing changes. Also export_snapshot's
pointer-to-member rewrite (matched C++ sources only) and its hard failures.

    python3 tools/tests/ghidra_alt_test.py"""
import contextlib
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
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


def read_bytes(path):
    with open(path, "rb") as fh:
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
        # the matched C++ source is written with ALBW_PMF_CALL; its header is a byte copy (a header
        # PMF may be a host PMF: never rewritten)
        cpp = read(os.path.join(self.out, "src", "src/m/func_%s.cpp" % M1))
        self.assertIn("ALBW_PMF_CALL(o, fn, 1)", cpp)
        self.assertIn('#include "albw_pmf.hpp"', cpp)
        self.assertEqual(read(os.path.join(self.out, "src", "src/m/sm.h")),
                         "struct M { void e() { (mOwner->*mExec[mCur])(); } };\n")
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

    def test_header_pmf_copied_as_is(self):
        bad = "int v(O *o, int O::*dm) { return o->*dm; }\n"
        write(os.path.join(self.repo, "build", "decomp", "src", "m", "bad.hpp"), bad)
        rc, log = self.export()
        self.assertEqual(rc, 0, log)
        self.assertEqual(read(os.path.join(self.out, "src", "src/m/bad.hpp")), bad)

    def old_snapshot(self):
        """a previous export at --out: what a failed export must leave alone"""
        old = {"src/old.c": "kept\n", "include/old.h": "kept\n", "jobs.json": "[]\n"}
        for rel, text in old.items():
            write(os.path.join(self.out, rel), text)
        return old

    def assert_untouched(self, old):
        for rel, text in old.items():
            self.assertEqual(read(os.path.join(self.out, rel)), text, rel)
        self.assertEqual(sorted(os.listdir(os.path.join(self.out, "src"))), ["old.c"])
        self.assertEqual(sorted(os.listdir(os.path.join(self.out, "include"))), ["old.h"])

    def test_missing_albw_pmf_hpp(self):
        old = self.old_snapshot()
        os.remove(os.path.join(self.repo, "build", "decomp", "shared", "include", "albw_pmf.hpp"))
        with self.assertRaises(SystemExit) as cm:
            self.export()
        self.assertIn("albw_pmf.hpp", str(cm.exception))
        self.assert_untouched(old)

    def test_missing_albw_pmf_hpp_for_an_already_rewritten_source(self):
        old = self.old_snapshot()
        os.remove(os.path.join(self.repo, "build", "decomp", "shared", "include", "albw_pmf.hpp"))
        write(os.path.join(self.repo, "build", "decomp", "src/m/func_%s.cpp" % M1),
              '#include "albw_pmf.hpp"\nvoid func_%s(O *o, Fn fn) { ALBW_PMF_CALL(o, fn, 1); }\n' % M1)
        with self.assertRaises(SystemExit) as cm:
            self.export()
        self.assertIn("albw_pmf.hpp", str(cm.exception))
        self.assert_untouched(old)

    def test_spliced_operator_stops_before_writing(self):
        old = self.old_snapshot()
        write(os.path.join(self.repo, "build", "decomp", "src/m/func_%s.cpp" % M1),
              "int func_%s(O *o, int O::*dm) { return o-\\\n>*dm; }\n" % M1)
        with self.assertRaises(SystemExit) as cm:
            self.export()
        self.assertIn("PMF ERROR", str(cm.exception))
        self.assert_untouched(old)

    def test_spliced_helper_uses_need_albw_pmf_hpp(self):
        for text in ("void func_%s(O *o, Fn fn) { ALBW_PMF_\\\nCALL(o, fn, 1); }\n" % M1,
                     '#include "albw_pmf\\\n.hpp"\nvoid func_%s(void) {}\n' % M1):
            old = self.old_snapshot()
            os.remove(os.path.join(self.repo, "build", "decomp", "shared", "include", "albw_pmf.hpp")) \
                if os.path.exists(os.path.join(self.repo, "build", "decomp", "shared", "include", "albw_pmf.hpp")) else None
            write(os.path.join(self.repo, "build", "decomp", "src/m/func_%s.cpp" % M1), text)
            with self.assertRaises(SystemExit, msg=text) as cm:
                self.export()
            self.assertIn("albw_pmf.hpp", str(cm.exception))
            self.assert_untouched(old)

    def test_no_helper_needed_without_pmf_sources(self):
        os.remove(os.path.join(self.repo, "build", "decomp", "shared", "include", "albw_pmf.hpp"))
        write(os.path.join(self.repo, "build", "decomp", "src/m/func_%s.cpp" % M1),
              "// ALBW_PMF_CALL in a comment only\nvoid func_%s(void) {}\n" % M1)
        rc, log = self.export()
        self.assertEqual(rc, 0, log)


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

    def alt_rel(self, addr):
        return os.path.join("ghidra_fallback", "ghidra_alt", addr[:3], "func_%s.c" % addr)

    def own_rel(self, addr):
        return os.path.join("ghidra_fallback", "g_v4", addr[:3], "func_%s.c" % addr)

    def test_selection(self):
        sel = build_decomp.snapshot_ghidra_sources
        self.assertEqual(sel(self.snap, M1), [])                   # none: the matched object stays
        write(os.path.join(self.snap, "src", self.own_rel(M1)), "/* the snapshot's own Ghidra text */\n")
        self.assertEqual(sel(self.snap, M1), [self.own_rel(M1)])
        write(os.path.join(self.snap, "ghidra_alt", M1 + ".c"), "/* alt */\n")
        self.assertEqual(sel(self.snap, M1), [self.alt_rel(M1), self.own_rel(M1)])   # ghidra_alt first
        self.assertEqual(read(os.path.join(build_decomp.OUT, self.alt_rel(M1))), "/* alt */\n")
        self.assertEqual(sel(self.snap, M2), [])

    def test_staging_compares_bytes_not_mtimes(self):
        sel = build_decomp.snapshot_ghidra_sources
        alt = os.path.join(self.snap, "ghidra_alt", M1 + ".c")
        staged = os.path.join(build_decomp.OUT, self.alt_rel(M1))
        write(alt, "/* this snapshot's alt */\n")
        t = time.time()
        os.utime(alt, (t - 1000, t - 1000))
        # staged from another snapshot, NEWER than this one's alt: still replaced
        write(staged, "/* another snapshot's alt */\n")
        os.utime(staged, (t + 1000, t + 1000))
        sel(self.snap, M1)
        self.assertEqual(read(staged), "/* this snapshot's alt */\n")
        self.assertLess(os.path.getmtime(staged), t + 1000)
        # the same bytes, OLDER than the alt: left alone (no rebuild)
        os.utime(staged, (t - 2000, t - 2000))
        sel(self.snap, M1)
        self.assertEqual(os.path.getmtime(staged), t - 2000)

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

    def run_fallback(self, res, build):
        self.log = []
        return build_decomp.snapshot_layout_fallback(self.snap, res, 2, build, log=self.log.append)

    def test_fallback_with_ghidra_alt(self):
        write(os.path.join(self.snap, "ghidra_alt", M1 + ".c"), "/* alt */\n")
        write(os.path.join(self.snap, "ghidra_alt", M3 + ".c"), "/* alt, unused: not layout-critical */\n")
        self.built = []
        res, layout_n, alt_n = self.run_fallback(self.layout_results(), self.fake_build)
        self.assertEqual((layout_n, alt_n), (2, 1))
        self.assertEqual(self.built, [self.alt_rel(M1)])
        self.assertEqual([r["path"] for r in res],
                         [self.alt_rel(M1),                       # in the replaced object's place
                          "src/m/func_%s.cpp" % M2,               # kept: nothing to replace it with
                          "src/m/func_%s.c" % M3])

    def test_fallback_without_ghidra_alt(self):
        self.built = []
        before = self.layout_results()
        res, layout_n, alt_n = self.run_fallback(before, self.fake_build)
        self.assertEqual((layout_n, alt_n), (2, 0))
        self.assertEqual(self.built, [])
        self.assertEqual(res, before)

    def multi_results(self):
        """a 10-address job's shape ([00555008, 0055DB98] in decomp/jobs.json): one matched object
        holding two layout-critical addresses, between two other objects"""
        def r(path, addrs, layout):
            return {"path": path, "addrs": addrs, "ok": True, "primary": {a: "func_" + a for a in addrs},
                    "layout64": layout, "missing_primary": [], "defs": [], "und": []}
        return [r("src/m/func_%s.c" % M3, [M3], []),
                r("src/m/multi.cpp", [M1, M2], ["ptr"]),
                r("src/m/after.c", ["00300000"], [])]

    def test_partial_multi_address_fallback_goes_first(self):
        write(os.path.join(self.snap, "ghidra_alt", M1 + ".c"), "/* alt */\n")   # M2 has none
        self.built = []
        res, layout_n, alt_n = self.run_fallback(self.multi_results(), self.fake_build)
        self.assertEqual((layout_n, alt_n), (1, 1))
        # every fallback first, before every matched object (one that still defines M1, weak,
        # and M2 stays): ld.lld -r keeps the first weak func_<M1>
        self.assertEqual([r["path"] for r in res],
                         [self.alt_rel(M1), "src/m/func_%s.c" % M3, "src/m/multi.cpp", "src/m/after.c"])

    def test_full_multi_address_fallback_replaces(self):
        for a in (M1, M2):
            write(os.path.join(self.snap, "ghidra_alt", a + ".c"), "/* alt */\n")
        self.built = []
        res, _, alt_n = self.run_fallback(self.multi_results(), self.fake_build)
        self.assertEqual(alt_n, 2)
        self.assertEqual([r["path"] for r in res],
                         [self.alt_rel(M1), self.alt_rel(M2), "src/m/func_%s.c" % M3, "src/m/after.c"])

    def test_failed_alt_falls_through_to_own_ghidra(self):
        write(os.path.join(self.snap, "ghidra_alt", M1 + ".c"), "/* alt: does not compile */\n")
        write(os.path.join(self.snap, "src", self.own_rel(M1)), "/* own */\n")
        self.built = []

        def build(job):
            if job[0] == self.alt_rel(M1):
                self.built.append(job[0])
                return {"path": job[0], "addrs": job[1], "ok": False, "error": "x.c:1:1: error"}
            return self.fake_build(job)
        res, _, alt_n = self.run_fallback(self.layout_results(), build)
        self.assertEqual(self.built, [self.alt_rel(M1), self.own_rel(M1)])
        self.assertEqual(alt_n, 1)
        self.assertEqual([r["path"] for r in res],
                         [self.own_rel(M1), "src/m/func_%s.cpp" % M2, "src/m/func_%s.c" % M3])
        self.assertTrue(all(r["ok"] for r in res))
        self.assertEqual(len(self.log), 1)
        self.assertIn("WARNING", self.log[0])
        self.assertIn("trying %s" % self.own_rel(M1), self.log[0])

    def test_failed_fallbacks_keep_matched_without_failed_entries(self):
        write(os.path.join(self.snap, "ghidra_alt", M1 + ".c"), "/* alt */\n")
        write(os.path.join(self.snap, "src", self.own_rel(M1)), "/* own */\n")

        def failing(job):
            return {"path": job[0], "addrs": job[1], "ok": False, "error": "x"}
        before = self.layout_results()
        res, _, alt_n = self.run_fallback(before, failing)
        self.assertEqual(alt_n, 0)
        self.assertEqual(res, before)                   # no failed entry: the build does not fail on it
        self.assertEqual(len(self.log), 2)
        self.assertIn("matched object keeps it", self.log[1])

    @unittest.skipUnless(shutil.which("clang") and shutil.which("ld.lld"), "clang / ld.lld not on PATH")
    def test_link_order_keeps_the_fallback(self):
        """the real tools: `ld.lld -r` over the objects in report order keeps the first weak
        func_<ADDR> (tools/link.sh), so the order above decides which body runs"""
        write(os.path.join(self.snap, "ghidra_alt", M1 + ".c"), "/* alt */\n")
        self.built = []
        res, _, _ = self.run_fallback(self.multi_results(), self.fake_build)
        objs = {self.alt_rel(M1): self.cc("alt", "int func_%s(void) { return 2; }" % M1),
                "src/m/multi.cpp": self.cc("multi", "int func_%s(void) { return 1; }\nint func_%s(void) { return 1; }" % (M1, M2)),
                "src/m/func_%s.c" % M3: self.cc("m3", "int func_%s(void) { return 3; }" % M3),
                "src/m/after.c": self.cc("after", "int func_00300000(void) { return 4; }")}
        self.assertEqual(self.link([objs[r["path"]] for r in res], [M1, M2]), ["2", "1"])   # fallback M1, matched M2
        wrong = ["src/m/func_%s.c" % M3, "src/m/multi.cpp", self.alt_rel(M1), "src/m/after.c"]
        self.assertEqual(self.link([objs[r] for r in wrong], [M1, M2]), ["1", "1"])         # after: the matched body

    # -- the real tools (tools/link64.sh): weak definitions, `ld.lld -r` over the report's order,
    # returns-this thunks for every func_<A>__impl the relocatable object still exports
    def cc(self, name, body, path=None):
        """a weak-definition object compiled from body (int func_X(void) ...)"""
        d = os.path.join(self.tmp.name, "cc")
        os.makedirs(d, exist_ok=True)
        c = os.path.join(d, name + ".c")
        o = path or os.path.join(d, name + ".o")
        os.makedirs(os.path.dirname(o), exist_ok=True)
        write(c, body.replace("int func_", "__attribute__((weak)) int func_") + "\n")
        subprocess.run(["clang", "-c", "-O1", c, "-o", o], check=True)
        return o

    def link(self, objs, addrs, thunks=False):
        """`ld.lld -r` objs in order (+ link64.sh's returns-this thunks), run: func_<addr>() of each"""
        d = os.path.join(self.tmp.name, "link")
        os.makedirs(d, exist_ok=True)
        lst, game, exe = (os.path.join(d, n) for n in ("objs.txt", "game.o", "t"))
        write(lst, "\n".join(objs) + "\n")
        subprocess.run(["ld.lld", "-r", "-o", game, "@" + lst], check=True)
        extra = []
        if thunks:
            impls = subprocess.run(["llvm-nm", "--defined-only", "--format=just-symbols", game],
                                   capture_output=True, text=True, check=True).stdout.split()
            src = "".join("int %s(void);\nint %s(void) { return %s(); }\n" % (i, i[:-len("__impl")], i)
                          for i in sorted(set(i for i in impls if i.endswith("__impl"))))
            write(os.path.join(d, "thunks.c"), src or "int albw_no_thunks;\n")   # strong func_<A>
            extra = [os.path.join(d, "thunks.c")]
        main = os.path.join(d, "main.c")
        write(main, "#include <stdio.h>\n" + "".join("int func_%s(void);\n" % a for a in addrs)
              + "int main(void) {" + "".join(' printf("%%d ", func_%s());' % a for a in addrs) + " return 0; }\n")
        subprocess.run(["clang", main, game, *extra, "-o", exe], check=True)
        return subprocess.run([exe], capture_output=True, text=True, check=True).stdout.split()

    def obj_of(self, r):
        return r.get("obj") or os.path.join(build_decomp.OUT, "obj", r["path"] + ".final.o")

    def test_shared_address_owners_all_behind_the_fallback(self):
        """00138DC0 has three layout-critical matched owners: the fallback goes before all of them"""
        A, B, C = M1, M2, M3
        def r(path, addrs):
            return {"path": path, "addrs": addrs, "ok": True, "primary": {a: "func_" + a for a in addrs},
                    "layout64": ["ptr"], "missing_primary": [], "defs": [], "und": []}
        res0 = [r("src/m/o1.cpp", [A, B]), r("src/m/o2.cpp", [A]), r("src/m/o3.cpp", [A, C])]
        write(os.path.join(self.snap, "ghidra_alt", A + ".c"), "/* alt */\n")
        self.built = []
        res, layout_n, alt_n = self.run_fallback(res0, self.fake_build)
        self.assertEqual((layout_n, alt_n), (3, 1))
        self.assertEqual(self.built, [self.alt_rel(A)])                 # built once
        self.assertEqual([x["path"] for x in res], [self.alt_rel(A), "src/m/o1.cpp", "src/m/o3.cpp"])
        if not (shutil.which("clang") and shutil.which("ld.lld")):
            self.skipTest("clang / ld.lld not on PATH")
        objs = {self.alt_rel(A): self.cc("alt", "int func_%s(void) { return 2; }" % A),
                "src/m/o1.cpp": self.cc("o1", "int func_%s(void) { return 1; }\nint func_%s(void) { return 3; }" % (A, B)),
                "src/m/o2.cpp": self.cc("o2", "int func_%s(void) { return 1; }" % A),
                "src/m/o3.cpp": self.cc("o3", "int func_%s(void) { return 1; }\nint func_%s(void) { return 5; }" % (A, C))}
        self.assertEqual(self.link([objs[x["path"]] for x in res], [A, B, C]), ["2", "3", "5"])

    @unittest.skipUnless(shutil.which("clang") and shutil.which("ld.lld") and shutil.which("llvm-objcopy"),
                         "clang / ld.lld / llvm-objcopy not on PATH")
    def test_retained_returns_this_impl_made_local(self):
        """[M1, M2] stays (M2 has no fallback) and M1 returns this: its func_M1__impl would get a
        strong func_M1 thunk over the fallback; the linked object is a sidecar without it"""
        res0 = [{"path": "src/m/multi.cpp", "addrs": [M1, M2], "ok": True,
                 "primary": {M1: "func_" + M1, M2: "func_" + M2}, "layout64": ["ptr"], "missing_primary": [],
                 "defs": ["func_%s__impl" % M1, "func_" + M2], "und": []}]
        fin = os.path.join(build_decomp.OUT, "obj", "src/m/multi.cpp.final.o")
        self.cc("multi", "int func_%s__impl(void) { return 1; }\nint func_%s(void) { return 3; }" % (M1, M2), fin)
        before = read_bytes(fin)
        write(os.path.join(self.snap, "ghidra_alt", M1 + ".c"), "/* alt */\n")

        def build(job):
            r = self.fake_build(job)
            self.cc("alt", "int func_%s(void) { return 2; }" % M1, self.obj_of(r))
            return r
        self.built = []
        res, _, alt_n = self.run_fallback(res0, build)
        self.assertEqual(alt_n, 1)
        self.assertEqual([x["path"] for x in res], [self.alt_rel(M1), "src/m/multi.cpp"])
        side = self.obj_of(res[1])
        self.assertNotEqual(side, fin)
        self.assertEqual(read_bytes(fin), before)                       # the cached object untouched
        # no `__impl` of M1 at all, local ones included (link64.sh lists those too)
        syms = subprocess.run(["llvm-nm", "--defined-only", "--format=just-symbols", side],
                              capture_output=True, text=True, check=True).stdout.split()
        self.assertNotIn("func_%s__impl" % M1, syms)
        self.assertIn("func_" + M2, syms)
        gsyms = subprocess.run(["llvm-nm", "--defined-only", "-g", "--format=just-symbols", side],
                               capture_output=True, text=True, check=True).stdout.split()
        self.assertNotIn("func_%s__superseded_impl" % M1, gsyms)      # renamed and local
        self.assertEqual(self.link([self.obj_of(x) for x in res], [M1, M2], thunks=True), ["2", "3"])
        self.assertEqual(self.link([self.obj_of(res[0]), fin], [M1, M2], thunks=True), ["1", "3"])   # unfixed

    def test_own_ghidra_source_restaged_by_content(self):
        """the snapshot's own Ghidra text replaces a NEWER one another snapshot left in OUT"""
        own = os.path.join(self.snap, "src", self.own_rel(M1))
        write(own, "/* this snapshot */\n")
        write(os.path.join(self.snap, "ghidra_alt", M1 + ".c"), "/* alt: does not compile */\n")
        staged = os.path.join(build_decomp.OUT, self.own_rel(M1))
        write(staged, "/* another snapshot */\n")
        t = time.time()
        os.utime(own, (t - 1000, t - 1000))
        os.utime(staged, (t + 1000, t + 1000))
        seen = []

        def build(job):
            if job[0] == self.alt_rel(M1):
                return {"path": job[0], "addrs": job[1], "ok": False, "error": "x.c:1:1: error"}
            seen.append(read(os.path.join(build_decomp.OUT, job[0])))
            self.built = []
            return self.fake_build(job)
        self.run_fallback(self.layout_results(), build)
        self.assertEqual(seen, ["/* this snapshot */\n"])


if __name__ == "__main__":
    unittest.main(verbosity=1)
