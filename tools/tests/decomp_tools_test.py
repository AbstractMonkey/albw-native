#!/usr/bin/env python3
"""Unit tests (no ROM, no decomp build) for three snapshot-build safety nets:

  - tools/build_decomp.py op_new_size / snapshot_op_new_size: the x86-64 snapshot build's
    `operator new(u32 ...)` -> `operator new(__SIZE_TYPE__ ...)` rewrite (declarations only; no
    comment, literal or call expression; line endings kept; includers of a rewritten header rebuilt);
  - tools/gen_data.py load_fn_of: switch-case fragments (tools/not_functions.py) are never
    relocated as function pointers;
  - tools/matched_abi.py check: a struct-returning (sret) call into a Ghidra / native callee is
    flagged (needs clang with an i686 target; skipped without one).

    python3 tools/tests/decomp_tools_test.py"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.dont_write_bytecode = True

import build_decomp  # noqa: E402
import gen_data  # noqa: E402
import matched_abi  # noqa: E402
import not_functions  # noqa: E402

S = "__SIZE_TYPE__"


def write(path, text, mode="w"):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, mode, **({} if "b" in mode else {"newline": ""})) as fh:
        fh.write(text)


class OpNewSize(unittest.TestCase):
    def rw(self, text):
        return build_decomp.op_new_size(text)[0]

    def test_declarations(self):
        cases = {
            "void *operator new(u32 size);": "void *operator new(%s size);" % S,
            "void *operator new(u32, Tag);": "void *operator new(%s, Tag);" % S,
            "void *operator new(unsigned int size, NoThrowTag t);": "void *operator new(%s size, NoThrowTag t);" % S,
            "void *operator new(unsigned,void*p);": "void *operator new(%s,void*p);" % S,
            "void *operator new(uint32_t n) { return 0; }": "void *operator new(%s n) { return 0; }" % S,
            "void *operator new[](u32 size, Heap *h, s32 a);": "void *operator new[](%s size, Heap *h, s32 a);" % S,
            "void *operator new [] (unsigned int n);": "void *operator new [] (%s n);" % S,
            "void *operator new(unsigned int, void *p);": "void *operator new(%s, void *p);" % S,
            "void *operator new(const unsigned int n);": "void *operator new(const %s n);" % S,
            "void *operator new(unsigned const int n);": "void *operator new(__SIZE_TYPE__ const n);",
            "void *operator new(unsigned int const n);": "void *operator new(__SIZE_TYPE__ const n);",
            "void *operator new(u32 n = 4);": "void *operator new(%s n = 4);" % S,
            "void *Foo::operator new(u32 n);": "void *Foo::operator new(%s n);" % S,
            "void *operator new(int unsigned n);": "void *operator new(%s n);" % S,
            "void *operator new(unsigned /* const marker */ int n);": "void *operator new(%s /* const marker */ n);" % S,
            "void *operator new(unsigned\r\nint n);": "void *operator new(%s\r\n n);" % S,
            "void *operator new(unsigned\r\n  int, void *p);": "void *operator new(%s\r\n  , void *p);" % S,
        }
        for src, want in cases.items():
            self.assertEqual(self.rw(src), want, src)

    def test_left_alone(self):
        for src in (
                "void *operator new(unsigned long n);",
                "void *operator new(size_t n);",
                "void *operator new(__SIZE_TYPE__ n);",
                "void *p = operator new(u32(n));",
                "void *p = ::operator new(unsigned(n) + 4);",
                "void *f(size_t u32, void *p) { return ::operator new(u32, p); }",
                "void *f(size_t u32, void *p) { return operator new(u32, p); }",
                "void *f(size_t u32, void *p) { return (void *)operator new(u32, p); }",
                "void *operator new(u32x n);",
                "void *operator new(unsigned short n);",
                "// void *operator new(u32 n);",
                "/* void *operator new(unsigned int n); */",
                'const char *s = "operator new(u32 n)";',
                "#define X 'operator new(u32 n)'"):
            self.assertEqual(self.rw(src), src, src)

    def test_mixed_line_keeps_comment(self):
        src = "void *operator new(u32 n); // was operator new(u32 n)\n"
        self.assertEqual(self.rw(src), "void *operator new(%s n); // was operator new(u32 n)\n" % S)

    def test_rewritten_text_compiles_x86_64(self):
        clang = shutil.which("clang")
        if not clang:
            self.skipTest("no clang")
        src = ("typedef unsigned int u32;\nstruct Tag {};\nstruct Tag2 {};\nstruct Tag3 {};\n"
               "void *operator new(u32 n, Tag);\nvoid *operator new[] (const unsigned int n, Tag);\n"
               "void *operator new(unsigned const int n, int, Tag);\n"
               "void *operator new(unsigned /* const marker */ int n, Tag2);\n"
               "void *operator new(unsigned\r\nint n, Tag3);\n"
               "void *operator new(u32, void *p);\n"
               "void *g(__SIZE_TYPE__ u32, void *p) { return ::operator new(u32, p); }\n"
               "void *f() { return operator new(u32(8), Tag()); }\n")
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "t.cpp")
            write(p, self.rw(src))
            r = subprocess.run([clang, "--target=x86_64-linux-gnu", "-fsyntax-only", "-x", "c++", p],
                               capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)

    def test_snapshot_tree_crlf_and_includers(self):
        with tempfile.TemporaryDirectory() as out:
            src = os.path.join(out, "src")
            hdr = os.path.join(src, "a", "heap.h")
            write(hdr, "#pragma once\r\nvoid *operator new(u32 n, int h);\r\n")
            write(os.path.join(src, "a", "f.cpp"), '#include "heap.h"\r\nint f() { return 1; }\r\n')
            write(os.path.join(src, "b", "g.cpp"), '#include "../a/mid.h"\nint g() { return 2; }\n')
            write(os.path.join(src, "a", "mid.h"), '#include "heap.h"\n')
            write(os.path.join(src, "c", "h.cpp"), '#include "other.h"\nint h() { return 3; }\n')
            write(os.path.join(src, "c", "other.h"), "int x;\n")
            write(os.path.join(src, "d", "own.cpp"), "void *operator new(unsigned int n) { return 0; }\r\n")
            old = time.time() - 1000
            for base, _, files in os.walk(src):
                for f in files:
                    os.utime(os.path.join(base, f), (old, old))
            n, touched = build_decomp.snapshot_op_new_size(out)
            self.assertEqual((n, touched), (2, 2))   # heap.h, own.cpp; f.cpp and g.cpp (through mid.h)
            with open(hdr, "rb") as fh:
                self.assertEqual(fh.read(), b"#pragma once\r\nvoid *operator new(__SIZE_TYPE__ n, int h);\r\n")
            with open(os.path.join(src, "d", "own.cpp"), "rb") as fh:
                self.assertEqual(fh.read(), b"void *operator new(__SIZE_TYPE__ n) { return 0; }\r\n")
            with open(os.path.join(src, "a", "f.cpp"), "rb") as fh:
                self.assertEqual(fh.read(), b'#include "heap.h"\r\nint f() { return 1; }\r\n')
            for rel, newer in (("a/f.cpp", True), ("b/g.cpp", True), ("c/h.cpp", False)):
                self.assertEqual(os.path.getmtime(os.path.join(src, rel)) > old + 1, newer, rel)
            # idempotent: nothing left to rewrite, nothing touched
            self.assertEqual(build_decomp.snapshot_op_new_size(out), (0, 0))

    def test_shared_include_and_cycle(self):
        with tempfile.TemporaryDirectory() as out:
            src = os.path.join(out, "src")
            alloc = os.path.join(out, "shared", "include", "alloc.h")
            write(alloc, "#pragma once\nvoid *operator new(u32 n, int h);\n")
            write(os.path.join(src, "inc", "a.h"), '#pragma once\n#include "b.h"\n#include <alloc.h>\n')
            write(os.path.join(src, "inc", "b.h"), '#pragma once\n#include "a.h"\n')
            write(os.path.join(src, "c1.cpp"), '#include "inc/a.h"\nint c1() { return 1; }\n')
            write(os.path.join(src, "c2.cpp"), '#include "inc/b.h"\nint c2() { return 2; }\n')
            write(os.path.join(src, "c3.cpp"), '#include <alloc.h>\nint c3() { return 3; }\n')
            write(os.path.join(src, "c4.cpp"), "int c4() { return 4; }\n")
            old = time.time() - 1000
            for base, _, files in os.walk(out):
                for f in files:
                    os.utime(os.path.join(base, f), (old, old))
            self.assertEqual(build_decomp.snapshot_op_new_size(out), (1, 3))
            for rel, newer in (("c1.cpp", True), ("c2.cpp", True), ("c3.cpp", True), ("c4.cpp", False)):
                self.assertEqual(os.path.getmtime(os.path.join(src, rel)) > old + 1, newer, rel)
            self.assertEqual(build_decomp.snapshot_op_new_size(out), (0, 0))

    def test_angled_sibling_include_and_precedence(self):
        with tempfile.TemporaryDirectory() as out:
            src = os.path.join(out, "src")
            write(os.path.join(src, "sub", "allocator.h"), "#pragma once\nvoid *operator new(u32 n, int h);\n")
            write(os.path.join(src, "sub", "probe.cpp"), "#include <allocator.h>\nint probe() { return 1; }\n")
            old = time.time() - 1000
            for base, _, files in os.walk(out):
                for f in files:
                    os.utime(os.path.join(base, f), (old, old))
            self.assertEqual(build_decomp.snapshot_op_new_size(out), (1, 1))
            self.assertTrue(os.path.getmtime(os.path.join(src, "sub", "probe.cpp")) > old + 1)

        with tempfile.TemporaryDirectory() as out:
            src = os.path.join(out, "src")
            write(os.path.join(out, "shared", "include", "alloc2.h"), "#pragma once\nint shared_only;\n")
            write(os.path.join(src, "sub", "alloc2.h"), "#pragma once\nvoid *operator new(u32 n, int h);\n")
            write(os.path.join(src, "sub", "use_angled.cpp"), "#include <alloc2.h>\nint a() { return 1; }\n")
            write(os.path.join(src, "sub", "use_quoted.cpp"), '#include "alloc2.h"\nint q() { return 2; }\n')
            old = time.time() - 1000
            for base, _, files in os.walk(out):
                for f in files:
                    os.utime(os.path.join(base, f), (old, old))
            self.assertEqual(build_decomp.snapshot_op_new_size(out), (1, 1))
            self.assertFalse(os.path.getmtime(os.path.join(src, "sub", "use_angled.cpp")) > old + 1)
            self.assertTrue(os.path.getmtime(os.path.join(src, "sub", "use_quoted.cpp")) > old + 1)

        with tempfile.TemporaryDirectory() as out:
            src = os.path.join(out, "src")
            write(os.path.join(src, "dirA", "local_alloc.h"), "#pragma once\nvoid *operator new(u32 n, int h);\n")
            write(os.path.join(src, "dirB", "mid.h"), "#pragma once\n#include <local_alloc.h>\n")
            write(os.path.join(src, "dirA", "consumer.cpp"), '#include "../dirB/mid.h"\nint c() { return 3; }\n')
            old = time.time() - 1000
            for base, _, files in os.walk(out):
                for f in files:
                    os.utime(os.path.join(base, f), (old, old))
            self.assertEqual(build_decomp.snapshot_op_new_size(out), (1, 1))
            self.assertTrue(os.path.getmtime(os.path.join(src, "dirA", "consumer.cpp")) > old + 1)

    def test_transitive_angled_shadowing_and_relay(self):
        with tempfile.TemporaryDirectory() as out:
            src = os.path.join(out, "src")
            write(os.path.join(src, "dirA", "alloc.h"), "#pragma once\nvoid *operator new(u32 n, int h);\n")
            write(os.path.join(src, "dirB", "alloc.h"), "#pragma once\nint unchanged_shadow;\n")
            write(os.path.join(src, "dirB", "mid.h"), "#pragma once\n#include <alloc.h>\n")
            write(os.path.join(src, "dirA", "probe.cpp"), '#include "../dirB/mid.h"\nint p() { return 1; }\n')
            old = time.time() - 1000
            for base, _, files in os.walk(out):
                for f in files:
                    os.utime(os.path.join(base, f), (old, old))
            self.assertEqual(build_decomp.snapshot_op_new_size(out), (1, 1))
            self.assertTrue(os.path.getmtime(os.path.join(src, "dirA", "probe.cpp")) > old + 1)

        with tempfile.TemporaryDirectory() as out:
            src = os.path.join(out, "src")
            write(os.path.join(src, "dirA", "alloc.h"), "#pragma once\nvoid *operator new(u32 n, int h);\n")
            write(os.path.join(src, "dirA", "relay.h"), '#pragma once\n#include "alloc.h"\n')
            write(os.path.join(src, "dirB", "mid.h"), "#pragma once\n#include <relay.h>\n")
            write(os.path.join(src, "dirA", "probe.cpp"), '#include "../dirB/mid.h"\nint p() { return 1; }\n')
            old = time.time() - 1000
            for base, _, files in os.walk(out):
                for f in files:
                    os.utime(os.path.join(base, f), (old, old))
            self.assertEqual(build_decomp.snapshot_op_new_size(out), (1, 1))
            self.assertTrue(os.path.getmtime(os.path.join(src, "dirA", "probe.cpp")) > old + 1)


class GenDataNotFunctions(unittest.TestCase):
    def test_fragments_never_function_pointers(self):
        self.assertIn("001AD3DC", not_functions.V4_NOT_FUNCTIONS)
        self.assertIn("005158F4", not_functions.V4_NOT_FUNCTIONS)
        self.assertIs(build_decomp.V4_NOT_FUNCTIONS, not_functions.V4_NOT_FUNCTIONS)
        with tempfile.TemporaryDirectory() as d:
            m = os.path.join(d, "map.json")
            x = os.path.join(d, "extra.json")
            json.dump({"001AD3DC": {"eu": "001AD3BC"}, "001AD140": {"eu": "001AD120"},
                       "0035005C": {"eu": "0035003C"}, "005158F4": {"eu": "005158CC"}}, open(m, "w"))
            json.dump({"005AD49C": "005AD470", "00600000": "005FFFE0"}, open(x, "w"))
            fn_of = gen_data.load_fn_of(m, x)
            self.assertEqual(fn_of, {0x001AD120: "func_001AD140", 0x005FFFE0: "func_00600000"})
            dec = os.path.join(d, "dec")
            os.makedirs(dec)
            json.dump({"starts": [0x001AD3DC, 0x001AD140, 0x005158F4]}, open(os.path.join(dec, "funcs.json"), "w"))
            self.assertEqual(gen_data.load_fn_of(None, None, dec), {0x001AD140: "func_001AD140"})


class MatchedAbiSret(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.out = os.path.join(self.tmp.name, "out")
        os.makedirs(os.path.join(self.out, "shared", "include"))
        probe = os.path.join(self.out, "src", "probe.c")
        write(probe, "int probe(void) { return 0; }\n")
        if not matched_abi.make_ir("src/probe.c", self.out, os.path.join(self.tmp.name, "ir")):
            self.skipTest("clang cannot emit i686 IR here (no i686 target / headers)")

    def tearDown(self):
        self.tmp.cleanup()

    def test_sret_call_into_ghidra_flagged(self):
        S3 = "struct S { int a, b, c; };\n"
        write(os.path.join(self.out, "src", "a.c"),
              S3 + "struct S func_00200100(int x);\nint func_00200000(int x) { struct S s = func_00200100(x); return s.a; }\n")
        write(os.path.join(self.out, "src", "b.c"),
              "void func_00200100(int *out, int x);\nint func_00200200(int x) { int o[3]; func_00200100(o, x); return o[0]; }\n")
        write(os.path.join(self.out, "src", "c.c"),
              S3 + "struct S func_00200300(int x) { struct S s = {x, x, x}; return s; }\n")
        write(os.path.join(self.out, "src", "d.c"),
              S3 + "struct S func_00200300(int x);\nint func_00200400(int x) { return func_00200300(x).b; }\n")
        matched = {"00200000": "src/a.c", "00200200": "src/b.c", "00200300": "src/c.c", "00200400": "src/d.c"}
        sigs = {"func_00200100": "void func_00200100(int *param_1,int param_2)"}
        flagged, st = matched_abi.check(matched, self.out, os.path.join(self.tmp.name, "ir"), sigs, args=False, abi=True,
                                        jobs=1, livein={}, log=lambda *_: None)
        self.assertTrue(any(r.startswith("sret: call") for r in flagged.get("00200000", [])), flagged)
        self.assertNotIn("00200200", flagged)
        # a matched sret definition falls back to Ghidra itself, so its sret callers do too
        self.assertTrue(any(r.startswith("sret:") for r in flagged.get("00200300", [])), flagged)
        self.assertTrue(any(r.startswith("sret: call") for r in flagged.get("00200400", [])), flagged)
        self.assertEqual(st["call_sret"], 2)

    def test_internal_sret_helper_not_flagged(self):
        S3 = "struct S { int a, b, c; };\n"
        write(os.path.join(self.out, "src", "e.c"),
              S3 + "static struct S func_00100048(int x) { struct S s = {x, x, x}; return s; }\n"
              "int func_00200500(int x) { return func_00100048(x).a; }\n")
        matched = {"00200500": "src/e.c"}
        sigs = {"func_00100048": "void func_00100048(int *out, int x)"}
        flagged, st = matched_abi.check(matched, self.out, os.path.join(self.tmp.name, "ir"), sigs, args=False, abi=True,
                                        jobs=1, livein={}, log=lambda *_: None)
        self.assertNotIn("00200500", flagged)
        self.assertEqual(st["call_sret"], 0)

    def test_localized_helper_sharing_primary_addr_not_flagged(self):
        S3 = "struct S { int a, b, c; };\n"
        write(os.path.join(self.out, "src", "f.c"),
              S3 + "struct S call_0x00100048(int x) { struct S s = {x, x, x}; return s; }\n"
              "int func_00100048(int x) { return call_0x00100048(x).a; }\n")
        matched = {"00100048": "src/f.c"}
        sigs = {"func_00100048": "int func_00100048(int x)"}
        flagged, st = matched_abi.check(matched, self.out, os.path.join(self.tmp.name, "ir"), sigs, args=False, abi=True,
                                        jobs=1, livein={}, log=lambda *_: None)
        self.assertNotIn("00100048", flagged)
        self.assertEqual(st["call_sret"], 0)

    def test_ambiguous_primary_sret_still_flagged(self):
        S3 = "struct S { int a, b, c; };\n"
        write(os.path.join(self.out, "src", "g.c"),
              S3 + "struct S f_00100048(int x) { struct S s = {x, x, x}; return s; }\n"
              "int call_0x00100048(int x) { return f_00100048(x).a; }\n")
        write(os.path.join(self.out, "src", "h.c"),
              S3 + "int f_0010004C(int x) { return x; }\n"
              "struct S call_0x0010004C(int x) { struct S s = {f_0010004C(x), 0, 0}; return s; }\n")
        matched = {"00100048": "src/g.c", "0010004C": "src/h.c"}
        sigs = {"func_00100048": "int func_00100048(int x)", "func_0010004C": "int func_0010004C(int x)"}
        flagged, st = matched_abi.check(matched, self.out, os.path.join(self.tmp.name, "ir"), sigs, args=False, abi=True,
                                        jobs=1, livein={}, log=lambda *_: None)
        self.assertTrue(any(r.startswith("sret:") for r in flagged.get("00100048", [])), flagged)
        self.assertTrue(any(r.startswith("sret:") for r in flagged.get("0010004C", [])), flagged)
        self.assertEqual(st["def_sret"], 2)

    def test_three_candidate_middle_sret_and_deterministic_layout_stats(self):
        S3 = "struct S { int a, b, c; };\n"
        write(os.path.join(self.out, "src", "i.c"),
              S3 + "int f_00100050(int x) { return x; }\n"
              "struct S fn_00100050(int x) { struct S s = {x, x, x}; return s; }\n"
              "int call_0x00100050(int x) { return f_00100050(x) + fn_00100050(x).a; }\n")
        matched = {"00100050": "src/i.c"}
        sigs = {"func_00100050": "int func_00100050(int x)"}
        flagged, st = matched_abi.check(matched, self.out, os.path.join(self.tmp.name, "ir"), sigs, args=False, abi=True,
                                        jobs=1, livein={}, log=lambda *_: None)
        self.assertTrue(any(r.startswith("sret:") for r in flagged.get("00100050", [])), flagged)
        self.assertEqual(st["def_sret"], 1)

        write(os.path.join(self.out, "src", "j.c"),
              "int f_00100054(long long b) { return (int)b; }\n"
              "int g_00100054(int a, double b) { return a + (int)b; }\n")
        ir_dir = os.path.join(self.tmp.name, "ir")
        probe_script = (
            "import json, sys; sys.path.insert(0, %r); import matched_abi; "
            "f, s = matched_abi.check({'00100054': 'src/j.c'}, %r, %r, "
            "{'func_00100054': 'int func_00100054(double a, long long b, int c)'}, "
            "args=False, abi=True, jobs=1, livein={}, log=lambda *_: None); "
            "print(json.dumps({'flagged': f, 'stats': dict(s)}, sort_keys=True))"
            % (os.path.join(ROOT, "tools"), self.out, ir_dir)
        )
        runs = []
        for seed in ("1", "3"):
            env = dict(os.environ, PYTHONHASHSEED=seed)
            r = subprocess.run([sys.executable, "-c", probe_script], capture_output=True, text=True, env=env, check=True)
            runs.append(json.loads(r.stdout))
        self.assertEqual(runs[0], runs[1])
        self.assertEqual(runs[0]["stats"].get("def_layout_i64"), 1)
        self.assertEqual(runs[0]["stats"].get("def_layout_double", 0), 0)

    def test_same_file_helper_call_not_flagged_by_argcheck(self):
        write(os.path.join(self.out, "src", "k.c"),
              "int fn_00100058(int a) { return a + 1; }\n"
              "int f_00100058(int a, int b) { return fn_00100058(a) + b; }\n")
        write(os.path.join(self.out, "src", "l.c"),
              "extern int func_0010005C(int a);\n"
              "int f_00100060(int a) { return func_0010005C(a); }\n")
        ir_dir = os.path.join(self.tmp.name, "ir")
        flagged, st = matched_abi.check(
            {"00100058": "src/k.c"}, self.out, ir_dir, {}, args=True, abi=False,
            jobs=1, livein={"00100058": ["r0", "r1"]}, log=lambda *_: None)
        self.assertNotIn("00100058", flagged)
        self.assertEqual(st["call_args"], 0)

        flagged2, st2 = matched_abi.check(
            {"00100060": "src/l.c"}, self.out, ir_dir, {}, args=True, abi=False,
            jobs=1, livein={"0010005C": ["r0", "r1"]}, log=lambda *_: None)
        self.assertTrue(any(r.startswith("args:") for r in flagged2.get("00100060", [])), flagged2)
        self.assertEqual(st2["call_args"], 1)

    def test_same_file_weak_export_call_still_checked_by_argcheck(self):
        write(os.path.join(self.out, "src", "m.c"),
              "int func_003F7CC4(int a) { return a + 1; }\n"
              "int helper_wrap(int a) { return func_003F7CC4(a); }\n")
        write(os.path.join(self.out, "src", "n.c"),
              "int func_003F7CC8(int a, int b) { return a + b; }\n"
              "int wrap2(int a, int b) { return func_003F7CC8(a, b); }\n")
        ir_dir = os.path.join(self.tmp.name, "ir")
        flagged, st = matched_abi.check(
            {"003F7CC4": "src/m.c", "003F7CC8": "src/n.c"}, self.out, ir_dir, {},
            args=True, abi=False, jobs=1,
            livein={"003F7CC4": ["r0", "r1"], "003F7CC8": ["r0", "r1"]}, log=lambda *_: None)
        self.assertTrue(any(r.startswith("args:") for r in flagged.get("003F7CC4", [])), flagged)
        self.assertNotIn("003F7CC8", flagged)
        self.assertEqual(st["call_args"], 1)

    def test_static_func_addr_is_internal_and_does_not_hide_primary(self):
        S3 = "struct S { int a, b, c; };\n"
        write(os.path.join(self.out, "src", "o.c"),
              "static int func_003F7CC4(int a) { return a + 1; }\n"
              "int f_003F7CC4(int a, int b) { return func_003F7CC4(a) + b; }\n")
        write(os.path.join(self.out, "src", "p.c"),
              S3 + "static int func_003F7CCC(int a) { return a + 1; }\n"
              "struct S f_003F7CCC(int a) { struct S s = {func_003F7CCC(a), a, 0}; return s; }\n")
        ir_dir = os.path.join(self.tmp.name, "ir")
        flagged, st = matched_abi.check(
            {"003F7CC4": "src/o.c"}, self.out, ir_dir, {}, args=True, abi=False,
            jobs=1, livein={"003F7CC4": ["r0", "r1"]}, log=lambda *_: None)
        self.assertNotIn("003F7CC4", flagged)
        self.assertEqual(st["call_args"], 0)

        flagged2, st2 = matched_abi.check(
            {"003F7CCC": "src/p.c"}, self.out, ir_dir, {"func_003F7CCC": "int func_003F7CCC(int a)"},
            args=False, abi=True, jobs=1, livein={}, log=lambda *_: None)
        self.assertTrue(any(r.startswith("sret:") for r in flagged2.get("003F7CCC", [])), flagged2)
        self.assertEqual(st2["def_sret"], 1)


if __name__ == "__main__":
    unittest.main(verbosity=1)
