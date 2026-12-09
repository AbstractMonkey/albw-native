#!/usr/bin/env python3
"""Unit tests (no ROM, no build, no compiler): tools/pmf_call_fix.py, its wiring into
tools/build_decomp.py, the snapshot hygiene gate (tools/tests/snapshot_hygiene.py) and the
`lv[0]` stack-argument hazard scanner (tools/tests/stack_arg_hazard.py).

    python3 tools/tests/pmf_snapshot_test.py"""
import contextlib
import io
import json
import os
import subprocess
import sys
import tempfile
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True

import build_decomp  # noqa: E402
import pmf_call_fix as pmf  # noqa: E402
import snapshot_hygiene  # noqa: E402
import stack_arg_hazard  # noqa: E402


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as fh:
        fh.write(text)


def read(path):
    with open(path, encoding="utf-8") as fh:
        return fh.read()


class PmfRewrite(unittest.TestCase):
    def fix(self, text):
        return pmf.fix_text(text)

    def test_arrow_call(self):
        new, n = self.fix("void f(O *o, Fn fn) { (o->*fn)(1, 2); }\n")
        self.assertEqual(n, 1)
        self.assertIn("ALBW_PMF_CALL(o, fn, 1, 2);", new)
        self.assertTrue(new.startswith(pmf.INCLUDE))

    def test_dot_call_takes_address(self):
        new, n = self.fix("void f(O &o, Fn fn) { (o.*fn)(); }\n")
        self.assertEqual(n, 1)
        self.assertIn("ALBW_PMF_CALL(&(o), fn);", new)

    def test_state_manager_shapes(self):
        src = ("inline void StateMgr::execute() {\n    (mOwner->*mExec[mCur])();\n}\n"
               "void g(S *p, s32 a) { if (p->exit[p->current]) (p->owner->*p->exit[p->current])(a); }\n"
               "void h(O *o, Fn *tbl, int i) { (o ->* tbl[i])\n        (i,\n         i + 1); }\n")
        new, n = self.fix(src)
        self.assertEqual(n, 3)
        self.assertIn("ALBW_PMF_CALL(mOwner, mExec[mCur]);", new)
        self.assertIn("ALBW_PMF_CALL(p->owner, p->exit[p->current], a);", new)
        self.assertIn("ALBW_PMF_CALL(o, tbl[i], i,\n         i + 1);", new)
        self.assertEqual(pmf.raw_ops(new), [])

    def test_nested_calls(self):
        new, n = self.fix("void f(O *o, O &r, Fn fn, Fn *t) { (o->*fn)((r.*t[0])(2), 3); }\n")
        self.assertEqual(n, 2)
        self.assertIn("ALBW_PMF_CALL(o, fn, ALBW_PMF_CALL(&(r), t[0], 2), 3);", new)

    def test_idempotent_and_single_include(self):
        once, n1 = self.fix("void f(O *o, Fn fn) { (o->*fn)(); }\n")
        twice, n2 = self.fix(once)
        self.assertEqual((n1, n2), (1, 0))
        self.assertEqual(once, twice)
        self.assertEqual(once.count("albw_pmf.hpp"), 1)
        pre = '#include "albw_pmf.hpp"\nvoid f(O *o, Fn fn) { (o->*fn)(); }\n'
        new, _ = self.fix(pre)
        self.assertEqual(new.count("albw_pmf.hpp"), 1)

    def test_comments_strings_and_lookalikes_ignored(self):
        src = ("// (a->*b)() in a line comment\n"
               "/* (x.*y)(z) in a block\n   comment (p->*q)() */\n"
               'const char *s = "(x.*y)(z) and a->*b";\n'
               "const char *r = R\"d((o->*f)())d\";\n"
               "char c = '.'; char d = '*'; char e = '\\'';\n"
               "struct S { int operator->*(int); int operator.*(int); };\n"
               "float f(float x) { return 2.*x + 1.f*x + 0x1p3*x; }\n"
               "int n = 1'000*2;\n"
               "template <class... A> int k(A... a) { return sizeof...(A)*2; }\n")
        self.assertEqual(pmf.find_ops(src), [])
        new, n = self.fix(src)
        self.assertEqual((new, n), (src, 0))

    def test_unrewritable_raises(self):
        for src in ("int v(O *o, int O::*dm) { return o->*dm; }\n",           # data member
                    "int w(O &o, int O::*dm) { return o.*dm + 1; }\n",        # data member through .*
                    "void x(O *o, Fn a, Fn b, int c) { (c ? o->*a : o->*b)(); }\n"):
            with self.assertRaises(pmf.PmfError) as cm:
                self.fix(src)
            self.assertTrue(cm.exception.sites)
            self.assertIn("unrewritable", str(cm.exception))

    def test_mixed_file_reports_and_keeps_going(self):
        src = "int v(O *o, int O::*dm) { return o->*dm; }\nvoid g(O *o, Fn fn) { (o->*fn)(); }\n"
        new, n, left = pmf.rewrite(src)
        self.assertEqual(n, 1)                   # the call after the bad site is still rewritten
        self.assertEqual(len(left), 1)
        self.assertEqual(left[0][:3], (1, 35, "->*"))

    def test_fix_file_untouched_on_error(self):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "bad.cpp")
            src = "void g(O *o, Fn fn) { (o->*fn)(); }\nint v(O *o, int O::*dm) { return o->*dm; }\n"
            write(p, src)
            with self.assertRaises(pmf.PmfError):
                pmf.fix_file(p)
            self.assertEqual(read(p), src)

    def test_cli(self):
        with tempfile.TemporaryDirectory() as d:
            good, bad = os.path.join(d, "good.cpp"), os.path.join(d, "bad.cpp")
            write(good, "void g(O *o, Fn fn) { (o->*fn)(); }\n")
            write(bad, "int v(O *o, int O::*dm) { return o->*dm; }\n")
            tool = os.path.join(ROOT, "tools", "pmf_call_fix.py")

            def run(*a):
                return subprocess.run([sys.executable, tool, *a], capture_output=True, text=True)
            r = run("--check", good)
            self.assertEqual(r.returncode, 1, r.stdout + r.stderr)        # rewrite pending
            self.assertIn("(o->*fn)", read(good))                          # --check writes nothing
            r = run(good)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertIn("ALBW_PMF_CALL(o, fn)", read(good))
            self.assertEqual(run("--check", good).returncode, 0)
            r = run(bad)
            self.assertEqual(r.returncode, 1)
            self.assertIn("unrewritable", r.stderr)

    def test_applies(self):
        self.assertTrue(pmf.applies("src/work5/agent1/func_001D02E0.cpp"))
        self.assertFalse(pmf.applies("src/work8/lead/matched_1020/003AB344.c"))
        self.assertFalse(pmf.applies("ghidra_fallback/ghidra_analyzed5_v4/001/func_00100000.cpp"))
        self.assertTrue(pmf.applies_header("src/work7/gpt22/range.h"))
        self.assertFalse(pmf.applies_header("ghidra_fallback/x/y.h"))


class BuildDecompWiring(unittest.TestCase):
    """build_one rewrites a matched C++ source before compiling it, rebuilds an object whose text
    (or a header) still held a raw call, refuses an unrewritable one, and leaves a clean,
    up-to-date object alone."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.out = self.tmp.name
        self.saved = (build_decomp.OUT, build_decomp.subprocess.run, dict(build_decomp._include_cache))
        build_decomp.OUT = self.out
        build_decomp._include_cache.clear()
        self.calls = []

        def fake_run(cmd, *a, **k):
            self.calls.append(cmd)
            if cmd[0] == "clang":
                return subprocess.CompletedProcess(cmd, 1, "", "x.cpp:1:1: error: stop here (test)\n")
            return subprocess.CompletedProcess(cmd, 0, "", "")
        build_decomp.subprocess.run = fake_run

    def tearDown(self):
        build_decomp.OUT, build_decomp.subprocess.run, cache = self.saved
        build_decomp._include_cache.clear()
        build_decomp._include_cache.update(cache)
        self.tmp.cleanup()

    def paths(self, rel):
        return os.path.join(self.out, rel), os.path.join(self.out, "obj", rel + ".final.o")

    def compiled(self):
        return [c for c in self.calls if c[0] == "clang"]

    def test_rewrites_before_compiling(self):
        rel = "src/w/func_00111111.cpp"
        src, _ = self.paths(rel)
        write(src, "void func_00111111(O *o, Fn fn) { (o->*fn)(); }\n")
        r = build_decomp.build_one((rel, ["00111111"], None))
        self.assertIn("ALBW_PMF_CALL(o, fn)", read(src))
        self.assertTrue(read(src).startswith(pmf.INCLUDE))
        self.assertEqual(len(self.compiled()), 1)
        self.assertFalse(r["ok"])                     # the fake compiler's error, after the rewrite
        self.assertEqual(r["error"], "stop here (test)")

    def test_unrewritable_never_compiled(self):
        rel = "src/w/func_00222222.cpp"
        src, _ = self.paths(rel)
        text = "int func_00222222(O *o, int O::*dm) { return o->*dm; }\n"
        write(src, text)
        r = build_decomp.build_one((rel, ["00222222"], None))
        self.assertFalse(r["ok"])
        self.assertTrue(r["error"].startswith("pmf: "), r["error"])
        self.assertEqual(self.compiled(), [])
        self.assertEqual(read(src), text)

    def test_clean_up_to_date_object_left_alone(self):
        rel = "src/w/func_00333333.cpp"
        src, fin = self.paths(rel)
        write(src, '#include "h.hpp"\nvoid func_00333333() {}\n')
        write(os.path.join(os.path.dirname(src), "h.hpp"), "struct H {};\n")
        write(fin, "")
        t = time.time()
        os.utime(src, (t - 100, t - 100))
        os.utime(os.path.join(os.path.dirname(src), "h.hpp"), (t - 100, t - 100))
        before = os.path.getmtime(src)
        build_decomp.build_one((rel, ["00333333"], None))
        self.assertEqual(self.compiled(), [])
        self.assertEqual(os.path.getmtime(src), before)

    def test_stale_raw_object_rebuilt(self):
        rel = "src/w/func_00444444.cpp"
        src, fin = self.paths(rel)
        write(src, "void func_00444444(O *o, Fn fn) { (o->*fn)(); }\n")
        write(fin, "")
        t = time.time()
        os.utime(src, (t - 100, t - 100))             # the object looks up to date
        build_decomp.build_one((rel, ["00444444"], None))
        self.assertEqual(len(self.compiled()), 1)

    def test_header_rewrite_rebuilds_dependents_once(self):
        rel = "src/w/func_00555555.cpp"
        src, fin = self.paths(rel)
        hdr = os.path.join(os.path.dirname(src), "statemgr.h")
        write(hdr, "struct M { void execute() { (mOwner->*mExec[mCur])(); } };\n")
        write(src, '#include "statemgr.h"\nvoid func_00555555(M *m) { m->execute(); }\n')
        write(fin, "")
        t = time.time()
        for p in (hdr, src):
            os.utime(p, (t - 100, t - 100))
        n, errors = build_decomp.pmf_fix_headers(os.path.join(self.out, "src"))
        self.assertEqual((n, errors), (1, []))
        os.utime(fin, (t - 50, t - 50))                # built before the rewrite
        self.assertIn("ALBW_PMF_CALL(mOwner, mExec[mCur]);", read(hdr))
        self.assertEqual(build_decomp.pmf_fix_headers(os.path.join(self.out, "src")), (0, []))   # idempotent
        build_decomp.build_one((rel, ["00555555"], None))
        self.assertEqual(len(self.compiled()), 1)      # the header is newer than the object
        self.calls.clear()
        write(fin, "")                                 # rebuilt: newer than the header now
        build_decomp._include_cache.clear()
        build_decomp.build_one((rel, ["00555555"], None))
        self.assertEqual(self.compiled(), [])

    def test_header_errors_reported(self):
        write(os.path.join(self.out, "src", "w", "bad.h"), "int v(O *o, int O::*dm) { return o->*dm; }\n")
        write(os.path.join(self.out, "ghidra_fallback", "d", "skip.h"), "int v(O *o, int O::*dm) { return o->*dm; }\n")
        n, errors = build_decomp.pmf_fix_headers(self.out)
        self.assertEqual(n, 0)
        self.assertEqual(len(errors), 1)
        self.assertTrue(errors[0].startswith("pmf: ") and "bad.h" in errors[0])


LV0_HAZARD = """typedef unsigned int u32;
extern unsigned func_0018EDF8(unsigned, unsigned, unsigned, unsigned, float, float);
void func_003AB344(unsigned a0)
{
  unsigned lv[4];
  unsigned t25, t27, t31;
  float x2, x3;
  *(unsigned *)((char *)&lv[1]) = a0;   /* lv[0] = in a comment does not count */
  t27 = t25 == 0 ? 1 : 0;
  *(unsigned *)((char *)&lv[0]) = t27;
  t31 = func_0018EDF8(a0, (unsigned)&lv[1], a0, t25, x3, x2);
  *(unsigned *)((char *)a0 + 0x3C) = t31;
}
"""


class StackArgHazard(unittest.TestCase):
    def test_positive_forms(self):
        self.assertEqual(stack_arg_hazard.scan_text(LV0_HAZARD), [("func_0018EDF8", 11)])
        plain = LV0_HAZARD.replace("*(unsigned *)((char *)&lv[0]) = t27;", "lv[0] = t27;")
        self.assertEqual(len(stack_arg_hazard.scan_text(plain)), 1)
        bare = LV0_HAZARD.replace("*(unsigned *)((char *)&lv[0]) = t27;", "*(unsigned *)lv = t27;")
        self.assertEqual(len(stack_arg_hazard.scan_text(bare)), 1)
        dbl = LV0_HAZARD.replace("float, float);", "double, float);")
        self.assertEqual(len(stack_arg_hazard.scan_text(dbl)), 1)

    def test_negatives(self):
        cases = {
            "lv[0] passed explicitly": LV0_HAZARD.replace("x3, x2);", "lv[0], x2);").replace(
                "unsigned, float, float);", "unsigned, unsigned, float);"),
            "&lv[0] passed": LV0_HAZARD.replace("(unsigned)&lv[1]", "(unsigned)&lv[0]"),
            "no float arguments": LV0_HAZARD.replace("float, float);", "unsigned, unsigned);"),
            "three core arguments": LV0_HAZARD.replace("unsigned, unsigned, unsigned, unsigned, float, float",
                                                       "unsigned, unsigned, unsigned, float, float").replace(
                "a0, t25, x3, x2", "a0, x3, x2"),
            "no lv[0] store": LV0_HAZARD.replace("*(unsigned *)((char *)&lv[0]) = t27;", "t27 = 1;"),
            "lv[0] only compared": LV0_HAZARD.replace("*(unsigned *)((char *)&lv[0]) = t27;", "if (lv[0] == t27) t27 = 2;"),
            "store after the call": LV0_HAZARD.replace("  *(unsigned *)((char *)&lv[0]) = t27;\n", "").replace(
                "  *(unsigned *)((char *)a0 + 0x3C) = t31;", "  lv[0] = t31;"),
            "no lv array": LV0_HAZARD.replace("unsigned lv[4];", "unsigned *lv;"),
        }
        for why, text in cases.items():
            self.assertEqual(stack_arg_hazard.scan_text(text), [], why)

    def make_snapshot(self, d, addr="003AB344"):
        rel = "src/work8/lead/matched_1020/%s.c" % addr
        write(os.path.join(d, "decomp", "src", rel), LV0_HAZARD)
        write(os.path.join(d, "decomp", "jobs.json"), json.dumps([[rel, [addr]]]))

    def run_main(self, d, allow):
        saved = (stack_arg_hazard.ROOT, stack_arg_hazard.ALLOW)
        stack_arg_hazard.ROOT, stack_arg_hazard.ALLOW = d, allow
        out, err = io.StringIO(), io.StringIO()
        try:
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                rc = stack_arg_hazard.main([])
        finally:
            stack_arg_hazard.ROOT, stack_arg_hazard.ALLOW = saved
        return rc, out.getvalue(), err.getvalue()

    def test_live_allowed_overridden(self):
        with tempfile.TemporaryDirectory() as d:
            self.make_snapshot(d)
            rc, _, err = self.run_main(d, {})
            self.assertEqual(rc, 1)                                  # live: no override, not allowed
            self.assertIn("LIVE", err)
            rc, out, _ = self.run_main(d, {"003AB344": "pending"})
            self.assertEqual(rc, 0)                                  # allowed (Phase 2 alone)
            self.assertIn("allowed", out)
            write(os.path.join(d, "native", "compilefix", "func_003AB344.c"), "void func_003AB344(unsigned a0) {}\n")
            rc, out, _ = self.run_main(d, {"003AB344": "pending"})
            self.assertEqual(rc, 0)                                  # overridden (after the fix merges)
            self.assertIn("stale ALLOW entry 003AB344", out)
            rc, _, _ = self.run_main(d, {})
            self.assertEqual(rc, 0)

    def test_override_found_in_other_files(self):
        with tempfile.TemporaryDirectory() as d:
            self.make_snapshot(d, "00123450")
            write(os.path.join(d, "native", "gameplay", "fixes.c"), "int func_00123450(unsigned a0)\n{\n  return 0;\n}\n")
            write(os.path.join(d, "native", "route", "alt", "func_00123450.c"), "void func_00123450(void) {}\n")
            saved = stack_arg_hazard.ROOT
            stack_arg_hazard.ROOT = d
            try:
                self.assertEqual(stack_arg_hazard.overridden("00123450"), os.path.join("native", "gameplay", "fixes.c"))
                self.assertIsNone(stack_arg_hazard.overridden("00999990"))
            finally:
                stack_arg_hazard.ROOT = saved


class SnapshotHygiene(unittest.TestCase):
    def snapshot(self, d, jobs, files):
        for rel, text in files.items():
            write(os.path.join(d, "src", rel), text)
        write(os.path.join(d, "jobs.json"), json.dumps(jobs))
        return snapshot_hygiene.run(d, not_functions={"003E5518", "0056B010"})[0]

    def test_clean(self):
        with tempfile.TemporaryDirectory() as d:
            res = self.snapshot(d, [["src/a/func_00100000.cpp", ["00100000"]],
                                    ["ghidra_fallback/g/001/func_00100010.c", ["00100010"]]],
                                {"src/a/func_00100000.cpp": '#include "albw_pmf.hpp"\n// (o->*f)()\n'
                                                            'void f(O *o, Fn fn) { ALBW_PMF_CALL(o, fn); }\n',
                                 "ghidra_fallback/g/001/func_00100010.c": "void f(void) {}\n"})
            self.assertEqual(res, {"pmf": [], "v4_not_functions": [], "stack_arg": []})

    def test_raw_pmf_in_source(self):
        with tempfile.TemporaryDirectory() as d:
            res = self.snapshot(d, [["src/a/func_00100000.cpp", ["00100000"]]],
                                {"src/a/func_00100000.cpp": "void f(O *o, Fn fn) { (o->*fn)(); }\n"})
            self.assertEqual(len(res["pmf"]), 1)
            self.assertIn("src/a/func_00100000.cpp:1:", res["pmf"][0])

    def test_headers(self):
        with tempfile.TemporaryDirectory() as d:
            info = []
            for rel, text in {"src/a/func_00100000.cpp": '#include "s.h"\n',
                              "src/a/s.h": "struct M { void e() { (mOwner->*mExec[mCur])(); } };\n",
                              "ghidra_fallback/g/x.h": "int v(O *o, int O::*dm) { return o->*dm; }\n"}.items():
                write(os.path.join(d, "src", rel), text)
            write(os.path.join(d, "jobs.json"), json.dumps([["src/a/func_00100000.cpp", ["00100000"]]]))
            res, _ = snapshot_hygiene.run(d, not_functions=set(), info=info)
            self.assertEqual(res["pmf"], [])              # rewritable header: rewritten at build time
            self.assertEqual(info, ["src/a/s.h (1 call(s))"])
            write(os.path.join(d, "src", "src/a/bad.hpp"), "int v(O *o, int O::*dm) { return o->*dm; }\n")
            res, _ = snapshot_hygiene.run(d, not_functions=set())
            self.assertEqual(len(res["pmf"]), 1)
            self.assertIn("bad.hpp", res["pmf"][0])

    def test_v4_not_functions(self):
        with tempfile.TemporaryDirectory() as d:
            res = self.snapshot(d, [["src/a/x.c", ["003E5518"]], ["ghidra_fallback/g/056/func_0056B010.c", []],
                                    ["src/a/y.c", ["00100000"]]],
                                {"src/a/x.c": "", "ghidra_fallback/g/056/func_0056B010.c": "", "src/a/y.c": ""})
            self.assertEqual(len(res["v4_not_functions"]), 2)

    def test_v4_set_is_build_decomps(self):
        self.assertEqual(snapshot_hygiene.v4_not_functions(), build_decomp.V4_NOT_FUNCTIONS)

    def test_stack_arg(self):
        with tempfile.TemporaryDirectory() as d:
            res = self.snapshot(d, [["src/m/00999994.c", ["00999994"]]], {"src/m/00999994.c": LV0_HAZARD})
            self.assertEqual(len(res["stack_arg"]), 1)


if __name__ == "__main__":
    unittest.main(verbosity=1)
