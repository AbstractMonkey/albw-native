#!/usr/bin/env python3
"""Unit tests (no ROM, no build, no compiler): tools/pmf_call_fix.py, its wiring into
tools/build_decomp.py, the snapshot hygiene gate (tools/tests/snapshot_hygiene.py) and the
`lv[0]` stack-argument hazard scanner (tools/tests/stack_arg_hazard.py).

    python3 tools/tests/pmf_snapshot_test.py"""
import contextlib
import io
import json
import os
import re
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
        self.assertTrue(pmf.applies("src/w/func_001D02E0.cc"))
        self.assertTrue(pmf.applies("src/w/func_001D02E0.cxx"))
        self.assertFalse(pmf.applies("src/work8/lead/matched_1020/003AB344.c"))
        self.assertFalse(pmf.applies("ghidra_fallback/ghidra_analyzed5_v4/001/func_00100000.cpp"))
        self.assertFalse(pmf.applies("src/work7/gpt22/range.h"))       # headers: never (host PMFs)
        self.assertFalse(hasattr(pmf, "applies_header"))

    # -- review round 1: a parenthesised `->*` after a name is an argument list, not a PMF call
    def test_argument_list_not_rewritten(self):
        for src in ("void f(O *o, int O::*pd) { consume(o->*pd)(); }\n",
                    "void f(O *o, int O::*pd) { tbl[0](o->*pd)(); }\n",
                    "void f(O *o, int O::*pd) { get()(o->*pd)(); }\n",
                    "void f(O *o, int O::*pd) { make<int>(o->*pd)(); }\n"):
            with self.assertRaises(pmf.PmfError, msg=src):
                self.fix(src)
            new, n, left = pmf.rewrite(src)
            self.assertEqual(n, 0, src)
            self.assertNotIn("ALBW_PMF_CALL", new, src)
            self.assertEqual(len(left), 1, src)

    def test_expression_keywords_and_operators_still_rewritten(self):
        new, n = self.fix("int f(O *o, Fn fn) { return (o->*fn)(1); }\n"
                          "int g(O *o, Fn fn) { return h((o->*fn)(2)) + !(o->*fn)(3); }\n")
        self.assertEqual(n, 3)
        self.assertIn("return ALBW_PMF_CALL(o, fn, 1);", new)
        self.assertIn("h(ALBW_PMF_CALL(o, fn, 2)) + !ALBW_PMF_CALL(o, fn, 3);", new)
        # after a statement's condition: a statement, not a call of the condition's value
        new, n = self.fix("void k(O *o, Fn fn, int n) { while (n--) (o->*fn)(n);\n"
                          "  for (int i = 0; i < n; i++) (o->*fn)(i);\n  if (f(n)) (o->*fn)(0); }\n")
        self.assertEqual(n, 3)
        self.assertEqual(pmf.raw_ops(new), [])
        with self.assertRaises(pmf.PmfError):           # `)` of a call, not of a condition
            self.fix("void k(O *o, int O::*pd) { if (o) g(o)(o->*pd)(); }\n")

    def test_comments_in_operands_stripped(self):
        src = ("void f(O *o, Fn fn) {\n"
               "  (o // the owner\n"
               "   ->* /* member */ fn)(1 /* one */, 2);\n"
               "}\n")
        new, n = self.fix(src)
        self.assertEqual(n, 1)
        call = new[new.index("ALBW_PMF_CALL("):]
        call = call[:call.index(";")]
        self.assertNotIn("//", call)
        self.assertNotIn("/*", call)
        self.assertEqual(re.sub(r"\s+", "", call), "ALBW_PMF_CALL(o,fn,1,2)")

    def test_commented_out_include_does_not_count(self):
        for pre in ('// #include "albw_pmf.hpp"\n', '/* #include "albw_pmf.hpp" */\n'):
            new, n = self.fix(pre + "void f(O *o, Fn fn) { (o->*fn)(); }\n")
            self.assertEqual(n, 1)
            self.assertTrue(pmf.has_include(new), pre)
            self.assertEqual(new.count("albw_pmf.hpp"), 2, pre)
            self.assertFalse(pmf.has_include(pre))

    # -- review round 1: translation-phase-2 line splices and prefixed raw strings
    def test_line_splice_inside_operator(self):
        for src in ("void f(O *o, Fn fn) { (o-\\\n>*fn)(); }\n",
                    "void f(O *o, Fn fn) { (o->\\\n*fn)(); }\n",
                    "void f(O &o, Fn fn) { (o.\\\n*fn)(); }\n"):
            ops = pmf.raw_ops(src)
            self.assertEqual(len(ops), 1, src)              # found, not missed
            with self.assertRaises(pmf.PmfError, msg=src):   # and refused, not mangled
                self.fix(src)

    def test_line_splice_in_comment_continues_it(self):
        src = "// a comment \\\n (o->*fn)() still in the comment\nint x;\n"
        self.assertEqual(pmf.find_ops(src), [])

    # -- review round 2: one spliced, masked view for detection, rewriting and the include
    def test_spliced_call_prefix_refused(self):
        src = "void f(O *o, int O::*pd) { consume\\\n(o->*pd)(); }\n"
        with self.assertRaises(pmf.PmfError):
            self.fix(src)
        new, n, left = pmf.rewrite(src)
        self.assertEqual((n, len(left)), (0, 1))
        self.assertNotIn("ALBW_PMF_CALL", new)

    def test_spliced_line_comment_delimiter(self):
        src = ("void f(O *o, Fn fn) {\n"
               "  (o /\\\n/ the owner ) (\n"
               "   ->*fn)(1);\n"
               "}\n")
        new, n = self.fix(src)
        self.assertEqual(n, 1)
        call = new[new.index("ALBW_PMF_CALL("):]
        call = call[:call.index(";")]
        self.assertEqual(re.sub(r"\s+", "", call), "ALBW_PMF_CALL(o,fn,1)")
        self.assertEqual(pmf.raw_ops(new), [])

    def test_raw_string_delimiter_masked(self):
        for pre in ("R", "u8R", "LR"):
            src = 'const char *s = %s"->*(x)->*";\nconst char *t = %s".*(y).*";\n' % (pre, pre)
            self.assertEqual(pmf.find_ops(src), [], pre)
            self.assertEqual(self.fix(src), (src, 0), pre)

    def test_include_in_raw_string_does_not_count(self):
        src = ('const char *doc = R"(\n#include "albw_pmf.hpp"\n)";\n'
               "void f(O *o, Fn fn) { (o->*fn)(); }\n")
        self.assertFalse(pmf.has_include(src))
        new, n = self.fix(src)
        self.assertEqual(n, 1)
        self.assertTrue(new.startswith(pmf.INCLUDE))

    def test_uses_helper_sees_spliced_tokens(self):
        self.assertTrue(pmf.uses_helper("void f() { ALBW_PMF_\\\nCALL(o, fn); }\n"))
        self.assertTrue(pmf.uses_helper('#include "albw_pmf\\\n.hpp"\n'))
        self.assertFalse(pmf.uses_helper("// ALBW_PMF_CALL\nconst char *s = \"ALBW_PMF_CALL\";\n"))
        self.assertTrue(pmf.needs_scan("int x = o-\\\n>*dm;\n"))

    def test_cli_skips_headers(self):
        with tempfile.TemporaryDirectory() as d:
            hdr = os.path.join(d, "host_pmf.hpp")
            text = "struct H { void e() { (this->*mFn)(); } };\n"
            write(hdr, text)
            tool = os.path.join(ROOT, "tools", "pmf_call_fix.py")
            for args in (["--check", hdr], [hdr]):
                r = subprocess.run([sys.executable, tool, *args], capture_output=True, text=True)
                self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
                self.assertIn("not a C++ translation unit", r.stdout + r.stderr)
                self.assertEqual(read(hdr), text)

    def test_prefixed_raw_strings_ignored(self):
        for pre in ("u8R", "uR", "UR", "LR", "R"):
            # a `"` inside: read as an ordinary string, `(o->*f)()` would fall outside it
            src = 'const auto *s = %s"d()" (o->*f)() and (x.*y)(z) ")d";\n' % pre
            self.assertEqual(pmf.find_ops(src), [], pre)
            self.assertEqual(self.fix(src), (src, 0), pre)


class BuildDecompWiring(unittest.TestCase):
    """build_one rewrites a matched C++ source (.cpp / .cc / .cxx) before compiling it, rebuilds an
    object whose text still held a raw call, refuses an unrewritable one, leaves a clean, up-to-date
    object alone, and never rewrites a header."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.out = self.tmp.name
        self.saved = (build_decomp.OUT, build_decomp.subprocess.run)
        build_decomp.OUT = self.out
        self.calls = []

        def fake_run(cmd, *a, **k):
            self.calls.append(cmd)
            if cmd[0] == "clang":
                return subprocess.CompletedProcess(cmd, 1, "", "x.cpp:1:1: error: stop here (test)\n")
            return subprocess.CompletedProcess(cmd, 0, "", "")
        build_decomp.subprocess.run = fake_run

    def tearDown(self):
        build_decomp.OUT, build_decomp.subprocess.run = self.saved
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

    def test_cxx_is_cpp(self):
        rel = "src/w/func_00666666.cxx"
        src, _ = self.paths(rel)
        write(src, "void func_00666666(O *o, Fn fn) { (o->*fn)(); }\n")
        build_decomp.build_one((rel, ["00666666"], None))
        self.assertIn("ALBW_PMF_CALL(o, fn)", read(src))
        cmd = self.compiled()[0]
        self.assertIn("c++", cmd[cmd.index("-x") + 1:cmd.index("-x") + 2])

    def test_headers_never_rewritten(self):
        rel = "src/w/func_00555555.cpp"
        src, fin = self.paths(rel)
        hdr = os.path.join(os.path.dirname(src), "statemgr.h")
        htext = "struct M { void execute() { (mOwner->*mExec[mCur])(); } };\n"
        write(hdr, htext)
        write(src, '#include "statemgr.h"\nvoid func_00555555(M *m) { m->execute(); }\n')
        write(fin, "")
        t = time.time()
        for p in (hdr, src):
            os.utime(p, (t - 100, t - 100))
        build_decomp.build_one((rel, ["00555555"], None))
        self.assertEqual(read(hdr), htext)              # a header PMF may be a host PMF
        self.assertEqual(self.compiled(), [])           # and touching nothing rebuilds nothing
        for name in ("pmf_fix_headers", "newest_local_include", "_include_cache", "RE_LOCAL_INCLUDE"):
            self.assertFalse(hasattr(build_decomp, name), name)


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
            "float * parameters (pointers: core registers)": LV0_HAZARD.replace(
                "unsigned, float, float);", "unsigned, float *, double *);"),
            "the lv[0] store in a string": LV0_HAZARD.replace(
                "*(unsigned *)((char *)&lv[0]) = t27;", 'puts("lv[0] = t27;");'),
            "the lv[0] store in a character-literal-delimited comment": LV0_HAZARD.replace(
                "*(unsigned *)((char *)&lv[0]) = t27;", "t27 = '/'; /* lv[0] = t27; */"),
        }
        for why, text in cases.items():
            self.assertEqual(stack_arg_hazard.scan_text(text), [], why)

    def test_scope_is_one_function(self):
        other = ("void other(unsigned a0)\n{\n  unsigned t25 = 0;\n  float x2, x3;\n"
                 "  func_0018EDF8(a0, a0, a0, t25, x3, x2);\n}\n")
        # the store and the array in one function, the call in the next
        split = LV0_HAZARD.replace(
            "  t31 = func_0018EDF8(a0, (unsigned)&lv[1], a0, t25, x3, x2);\n", "") + other
        self.assertEqual(stack_arg_hazard.scan_text(split), [])
        # the array in one function, the store and the call in another without one
        decl_only = ("void a(void)\n{\n  unsigned lv[4];\n  lv[1] = 0;\n}\n"
                     + LV0_HAZARD.replace("  unsigned lv[4];\n", "  unsigned *lv = 0;\n"))
        self.assertEqual(stack_arg_hazard.scan_text(decl_only), [])
        # both functions hazardous: both reported, each at its own line
        two = LV0_HAZARD + LV0_HAZARD.replace("func_003AB344", "func_003AB348")
        self.assertEqual(stack_arg_hazard.scan_text(two), [("func_0018EDF8", 11), ("func_0018EDF8", 24)])

    def test_literals_do_not_break_function_bodies(self):
        text = LV0_HAZARD.replace("  float x2, x3;\n", "  float x2, x3;\n  char c = '}'; const char *s = \"}{\";\n")
        self.assertEqual(stack_arg_hazard.scan_text(text), [("func_0018EDF8", 12)])

    def test_multi_declarators(self):
        for decl in ("unsigned lv[4], n;", "unsigned n, lv[4];", "unsigned *p, lv[2] = {0}, n;",
                     "unsigned lv [4];", "unsigned int lv[4];"):
            text = LV0_HAZARD.replace("unsigned lv[4];", decl)
            self.assertEqual(len(stack_arg_hazard.scan_text(text)), 1, decl)
        for stmt in ("x2 = 0, lv[1] = 2;", "lv[1] = 2, x2 = 0;"):
            # an expression, not a declaration (lv is then the parameter of an outer scope)
            text = LV0_HAZARD.replace("unsigned lv[4];", stmt).replace(
                "void func_003AB344(unsigned a0)", "void func_003AB344(unsigned a0, unsigned *lv)")
            self.assertEqual(stack_arg_hazard.scan_text(text), [], stmt)

    def test_two_prototypes_on_one_line(self):
        text = LV0_HAZARD.replace("extern unsigned func_0018EDF8(",
                                  "extern void other(void); extern unsigned func_0018EDF8(")
        self.assertEqual(stack_arg_hazard.scan_text(text), [("func_0018EDF8", 11)])

    def test_preprocessor_lines_ignored(self):
        text = LV0_HAZARD.replace("typedef unsigned int u32;\n",
                                  "typedef unsigned int u32;\n#define OPEN {\n#define TWO \\\n  {\n")
        self.assertEqual(stack_arg_hazard.scan_text(text), [("func_0018EDF8", 14)])
        inactive = LV0_HAZARD.replace("typedef unsigned int u32;\n",
                                      "typedef unsigned int u32;\n#if 0\nvoid broken( {\n#endif\n")
        self.assertEqual(stack_arg_hazard.scan_text(inactive), [("func_0018EDF8", 14)])

    def test_allow_is_empty(self):
        self.assertEqual(stack_arg_hazard.ALLOW, {})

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

    def test_override_file_must_define_the_function(self):
        with tempfile.TemporaryDirectory() as d:
            self.make_snapshot(d)
            p = os.path.join(d, "native", "compilefix", "func_003AB344.c")
            for text in ("/* void func_003AB344(unsigned a0) { } */\n",          # commented out
                         "void func_003AB344(unsigned a0);\n",                     # declared only
                         "void func_003AB3440(unsigned a0) {}\n",                  # another function
                         'const char *s = "void func_003AB344(unsigned a0) {";\n'):
                write(p, text)
                rc, _, err = self.run_main(d, {})
                self.assertEqual(rc, 1, text)
                self.assertIn("LIVE", err)
            for text in ("static void func_003AB344(unsigned a0) {}\n",                # not exported
                         "static inline void\nfunc_003AB344(unsigned a0)\n{\n}\n",
                         "#if 0\nvoid func_003AB344(unsigned a0) {}\n#endif\n"):        # not compiled
                write(p, text)
                rc, _, err = self.run_main(d, {})
                self.assertEqual(rc, 1, text)
            write(p, "/* override */\nvoid\nfunc_003AB344(unsigned a0)\n{\n}\n")
            rc, _, _ = self.run_main(d, {})
            self.assertEqual(rc, 0)
            write(p, "#if 0\nstatic int x;\n#else\nvoid func_003AB344(unsigned a0) {}\n#endif\n")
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

    def test_headers_not_checked(self):
        # a header PMF may be a host (Itanium) PMF: only the matched C++ sources are gated
        with tempfile.TemporaryDirectory() as d:
            res = self.snapshot(d, [["src/a/func_00100000.cxx", ["00100000"]]],
                                {"src/a/func_00100000.cxx": '#include "s.h"\n',
                                 "src/a/s.h": "struct M { void e() { (mOwner->*mExec[mCur])(); } };\n",
                                 "src/a/bad.hpp": "int v(O *o, int O::*dm) { return o->*dm; }\n"})
            self.assertEqual(res["pmf"], [])

    def test_raw_pmf_in_cxx_source(self):
        with tempfile.TemporaryDirectory() as d:
            res = self.snapshot(d, [["src/a/func_00100000.cxx", ["00100000"]]],
                                {"src/a/func_00100000.cxx": "void f(O *o, Fn fn) { (o->*fn)(); }\n"})
            self.assertEqual(len(res["pmf"]), 1)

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
