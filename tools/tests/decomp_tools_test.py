#!/usr/bin/env python3
"""Unit tests (no ROM, no decomp build) for three snapshot-build safety nets:

  - tools/build_decomp.py op_new_size / snapshot_op_new_size: the x86-64 snapshot build's
    `operator new(u32 ...)` -> `operator new(__SIZE_TYPE__ ...)` rewrite (declarations only; no
    comment, literal or call expression; line endings kept; includers of a rewritten header rebuilt);
  - tools/gen_data.py load_fn_of: switch-case fragments (tools/not_functions.py) are never
    relocated as function pointers;
  - tools/matched_abi.py check: a struct-returning (sret) call into a Ghidra / native callee is
    flagged (needs clang with an i686 target; skipped without one);
  - native/albw_native.h __packed: armcc's field qualifier keeps its layout on 32-bit ARM (compile
    only; skipped without clang).

    python3 tools/tests/decomp_tools_test.py"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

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


class MatchedAbiOwnLivein(unittest.TestCase):
    """The 00521060 class (PR #90 crash): a matched definition that declares fewer register
    parameters than its ARM code reads at entry. `void func_00521060() { func_00521064(); }` is a
    NOP falling through into 00521064 with r0 = this on ARM; on i386 func_00521064 read garbage."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.out = os.path.join(self.tmp.name, "out")
        self.ir = os.path.join(self.tmp.name, "ir")
        os.makedirs(os.path.join(self.out, "shared", "include"))
        write(os.path.join(self.out, "src", "probe.c"), "int probe(void) { return 0; }\n")
        if not matched_abi.make_ir("src/probe.c", self.out, self.ir):
            self.skipTest("clang cannot emit i686 IR here (no i686 target / headers)")

    def tearDown(self):
        self.tmp.cleanup()

    def run_check(self, matched, livein, sigs=None, args=True, abi=False):
        return matched_abi.check(matched, self.out, self.ir, sigs or {}, args=args, abi=abi, jobs=1,
                                 livein=livein, log=lambda *_: None)

    def test_nop_fallthrough_forwarder_flagged(self):
        write(os.path.join(self.out, "src", "fwd.cpp"),
              'extern "C" void func_00521064();\nextern "C" void func_00521060(){ func_00521064(); }\n')
        # the callee's live-in set is what the stale table had ([]): the call check alone is blind
        flagged, st = self.run_check({"00521060": "src/fwd.cpp"}, {"00521060": ["r0"], "00521064": []})
        self.assertTrue(any(r.startswith("args: definition takes nothing, EU code reads r0") for r in
                            flagged.get("00521060", [])), flagged)
        self.assertEqual(st["def_args"], 1)
        self.assertEqual(st["call_args"], 0)

    def test_uninitialized_local_standing_in_for_live_in_flagged(self):
        write(os.path.join(self.out, "src", "heap.c"),
              "extern void *func_0010CEE0(unsigned n, void *heap, int a);\n"
              "void func_00496FEC(char *a0) { void *heap; *(void **)(a0 + 0x38F0) = func_0010CEE0(0x22, heap, 4); }\n")
        flagged, st = self.run_check({"00496FEC": "src/heap.c"},
                                     {"00496FEC": ["r0", "r1"], "0010CEE0": ["r0", "r1", "r2"]})
        self.assertTrue(any("EU code reads r1" in r for r in flagged.get("00496FEC", [])), flagged)
        self.assertEqual(st["def_args"], 1)

    def test_definition_covering_its_live_ins_not_flagged(self):
        write(os.path.join(self.out, "src", "ok.c"), "int func_00521064(char *p) { return (*(unsigned *)(p + 0x39C) & 7) != 0; }\n")
        flagged, st = self.run_check({"00521064": "src/ok.c"}, {"00521064": ["r0"]})
        self.assertNotIn("00521064", flagged)
        self.assertEqual(st["def_args"], 0)

    def test_cpp_method_parameters_after_dereferenceable_counted(self):
        # `this` is `ptr noundef nonnull align 4 dereferenceable(8) %0`: the old lazy RE_DEFINE
        # stopped at its `)` and saw one parameter, so (this, r1) looked like it dropped r1
        write(os.path.join(self.out, "src", "m.cpp"),
              "struct Node { int a, b; void set(unsigned v); };\n"
              "void Node::set(unsigned v) { a = (int)v; }\n"
              'extern "C" void func_0057EA74(Node *n, unsigned v) { n->set(v); }\n')
        flagged, st = self.run_check({"0057EA74": "src/m.cpp"}, {"0057EA74": ["r0", "r1"]})
        self.assertNotIn("0057EA74", flagged)
        defs, _ = matched_abi.parse_ir(os.path.join(self.ir, "src", "m.cpp.ll"))
        self.assertEqual(defs["_ZN4Node3setEj"]["kinds"], ["i", "i"])

    def test_dropped_ghidra_parameter_flagged(self):
        write(os.path.join(self.out, "src", "drop.cpp"),
              'extern "C" void func_00521064();\nextern "C" void func_00521060(){ func_00521064(); }\n')
        flagged, st = self.run_check({"00521060": "src/drop.cpp"}, {}, args=False, abi=True,
                                     sigs={"func_00521060": "bool func_00521060(int param_1)"})
        self.assertTrue(any(r.startswith("layout: definition drops") for r in flagged.get("00521060", [])), flagged)
        self.assertEqual(st["def_dropped"], 1)

    def test_dropped_parameter_the_code_never_reads_not_flagged(self):
        # Ghidra prototypes over-approximate (r2/r3 a function never reads): only a live-in counts
        write(os.path.join(self.out, "src", "over.c"), "int func_0014D6CC(char *p) { return p[4]; }\n")
        sig = {"func_0014D6CC": "int func_0014D6CC(int param_1,int param_2,int param_3,int param_4)"}
        flagged, st = self.run_check({"0014D6CC": "src/over.c"}, {"0014D6CC": ["r0"]}, args=False, abi=True, sigs=sig)
        self.assertNotIn("0014D6CC", flagged)
        self.assertEqual(st["def_dropped"], 0)
        flagged, st = self.run_check({"0014D6CC": "src/over.c"}, {"0014D6CC": ["r0", "r2"]}, args=False, abi=True, sigs=sig)
        self.assertTrue(any("drops Ghidra register parameter(s) r2 " in r for r in flagged.get("0014D6CC", [])), flagged)

    def test_binds_the_out_of_line_root_not_an_inline_member(self):
        # 00270B6C: both methods carry the address; the build binds create() (pick_primary: the
        # inline add() is inlined away), which takes r0-r3; binding add() flagged r2/r3 falsely
        write(os.path.join(self.out, "src", "c.cpp"),
              "struct Child; extern \"C\" unsigned func_0010CF28(unsigned, unsigned, unsigned);\n"
              "struct Container_00270B6C { int count, max; Child **e;\n"
              "  void add(Child *c) { if (count < max) e[count++] = c; }\n"
              "  Child *create(unsigned heap, Child *init, unsigned owner); };\n"
              "Child *Container_00270B6C::create(unsigned heap, Child *init, unsigned owner) {\n"
              "  if (!func_0010CF28(0x70, heap, 4)) init = 0; add(init); return init; }\n")
        flagged, st = self.run_check({"00270B6C": "src/c.cpp"}, {"00270B6C": ["r0", "r1", "r2", "r3"]})
        self.assertNotIn("00270B6C", flagged)
        self.assertEqual(st["def_args"], 0)

    def test_allowlisted_address_not_flagged(self):
        write(os.path.join(self.out, "src", "al.c"), "void func_00555CFC(char *p) { p[0] = 1; }\n")
        flagged, _ = self.run_check({"00555CFC": "src/al.c"}, {"00555CFC": ["r0", "r2", "r3"]})
        self.assertNotIn("00555CFC", flagged)
        write(os.path.join(self.out, "src", "nal.c"), "void func_00555D00(char *p) { p[0] = 1; }\n")
        flagged, _ = self.run_check({"00555D00": "src/nal.c"}, {"00555D00": ["r0", "r2", "r3"]})
        self.assertIn("00555D00", flagged)

    ROOTS = ("struct S { int k; void helper(int v); int run(int a, int b, int c); };\n"
             "void S::helper(int v) { k = v; }\n"
             "int S::run(int a, int b, int c) { helper(a + b + c); return k; }\n")

    def test_binds_the_single_call_root_when_no_name_carries_the_address(self):
        # setStateName-style sources: several out-of-line definitions, none named for the
        # address; the one no other definition calls is what the build keeps (call_roots)
        write(os.path.join(self.out, "src", "r.cpp"), self.ROOTS)
        detail = {}
        flagged, st = matched_abi.check({"00400000": "src/r.cpp"}, self.out, self.ir, {}, args=True, abi=False,
                                        jobs=1, livein={"00400000": ["r0", "r1", "r2", "r3"]},
                                        log=lambda *_: None, detail=detail)
        self.assertNotIn("00400000", flagged)
        self.assertEqual((st["unbound"], detail["unbound"]), (0, []))

    def test_bound_symbol_overrides_the_heuristics(self):
        write(os.path.join(self.out, "src", "r.cpp"), self.ROOTS)
        flagged, st = matched_abi.check({"00400000": "src/r.cpp"}, self.out, self.ir, {}, args=True, abi=False,
                                        jobs=1, livein={"00400000": ["r0", "r1", "r2", "r3"]},
                                        log=lambda *_: None, bound={"00400000": "_ZN1S6helperEi"})
        self.assertTrue(any("EU code reads r2,r3" in r for r in flagged.get("00400000", [])), flagged)

    def test_unbindable_address_reported_not_silently_skipped(self):
        write(os.path.join(self.out, "src", "u.cpp"),
              "struct T { int k; void a(int v); void b(int v); };\n"
              "void T::a(int v) { k = v; }\nvoid T::b(int v) { k = -v; }\n")
        detail = {}
        flagged, st = matched_abi.check({"00400010": "src/u.cpp"}, self.out, self.ir, {}, jobs=1,
                                        livein={"00400010": ["r0", "r1"]}, log=lambda *_: None, detail=detail)
        self.assertEqual((st["unbound"], detail["unbound"]), (1, ["00400010"]))
        self.assertEqual(detail["ir_failed"], [])

    def test_ir_failure_reported(self):
        write(os.path.join(self.out, "src", "bad.c"), "this is not C\n")
        detail = {}
        matched_abi.check({"00400020": "src/bad.c"}, self.out, self.ir, {}, jobs=1, livein={},
                          log=lambda *_: None, detail=detail)
        self.assertEqual(detail["ir_failed"], ["src/bad.c"])

    def test_allow_flags_waives_only_the_audited_address(self):
        src = "union FB { float f; unsigned u; };\nint func_%s(char *p, union FB v) { return p[0] + (int)v.u; }\n"
        sig = lambda a: {"func_" + a: "int func_%s(int param_1,int param_2)" % a}
        rule = {"00400080": [("layout: by-value aggregate", "EU 00400080: test")]}
        write(os.path.join(self.out, "src", "w.c"), src % "00400080")
        detail = {}
        with mock.patch.dict(matched_abi.ALLOW_FLAGS, rule, clear=True):
            flagged, st = matched_abi.check({"00400080": "src/w.c"}, self.out, self.ir, sig("00400080"), args=False,
                                            abi=True, jobs=1, livein={}, log=lambda *_: None, detail=detail)
            self.assertNotIn("00400080", flagged)
            self.assertEqual(st["waived"], 1)
            self.assertTrue(detail["waived"]["00400080"][0].startswith("layout: by-value aggregate"))
            write(os.path.join(self.out, "src", "w2.c"), src % "00400084")
            flagged, st = self.run_check({"00400084": "src/w2.c"}, {}, sigs=sig("00400084"), args=False, abi=True)
            self.assertTrue(any(r.startswith("layout: by-value aggregate") for r in flagged.get("00400084", [])), flagged)
            self.assertEqual(st["waived"], 0)

    def test_call_typed_like_the_linked_ghidra_prototype(self):
        # 0020CE20 -> 001E8500: Ghidra types the integer r2 as `float param_3`. Passing the bits as a
        # float matches the linked text on i386 and x86-64 (no flag); passing an int is the x86-64
        # %edx-vs-%xmm0 defect (layout flag), even though i386 slot bits agree
        sig = {"func_00400300": "void func_00400300(int param_1,float *param_2,float param_3,float fparam_0)"}
        lv = {"00400300": ["r0", "r1", "r2", "s0"]}
        write(os.path.join(self.out, "src", "fb.c"),
              "extern void func_00400300(int, float *, float, float);\n"
              "void func_00400304(int o, float *c) { union { int i; float f; } r2 = { 200 }; func_00400300(o, c, r2.f, 15.0f); }\n")
        flagged, st = matched_abi.check({"00400304": "src/fb.c"}, self.out, self.ir, sig, args=True, abi=True,
                                        jobs=1, livein=lv, log=lambda *_: None,
                                        ghidra_owned={"00400300": sig["func_00400300"]})
        self.assertNotIn("00400304", flagged)
        write(os.path.join(self.out, "src", "fi.c"),
              "extern void func_00400300(int, float *, int, float);\n"
              "void func_00400308(int o, float *c) { func_00400300(o, c, 200, 15.0f); }\n")
        flagged, st = self.run_check({"00400308": "src/fi.c"}, lv, sigs=sig, args=True, abi=True)
        self.assertTrue(any(r.startswith("layout: call func_00400300") for r in flagged.get("00400308", [])), flagged)

    def test_ghidra_register_names_only_for_a_ghidra_owned_callee(self):
        # an iif call matching a `float param_3` Ghidra prototype is right only when that Ghidra
        # text is what links: if native/ owns the callee (`unsigned` third parameter), x86-64
        # passes %xmm0 where it reads %edx, so the call must fail on the ARM live-in r2
        sig = {"func_00400310": "void func_00400310(int param_1,int param_2,float param_3)"}
        lv = {"00400310": ["r0", "r1", "r2"]}
        write(os.path.join(self.out, "src", "gn.c"),
              "extern void func_00400310(int, int, float);\n"
              "void func_00400314(int a, int b) { union { unsigned i; float f; } r2 = { 1 }; func_00400310(a, b, r2.f); }\n")
        common = dict(args=True, abi=False, jobs=1, livein=lv, log=lambda *_: None)
        for owned in (None, {}, {"00400318": sig["func_00400310"].replace("00400310", "00400318")}):
            # not known / native-owned / another address
            flagged, st = matched_abi.check({"00400314": "src/gn.c"}, self.out, self.ir, sig, ghidra_owned=owned, **common)
            self.assertTrue(any("callee reads r2" in r for r in flagged.get("00400314", [])), (owned, flagged))
        flagged, st = matched_abi.check({"00400314": "src/gn.c"}, self.out, self.ir, sig,
                                        ghidra_owned={"00400310": sig["func_00400310"]}, **common)
        self.assertNotIn("00400314", flagged)

    def test_object_cross_check_fails_closed(self):
        write(os.path.join(self.out, "src", "r.cpp"), self.ROOTS)
        lv = {"00400000": ["r0", "r1", "r2", "r3"]}

        def mism(bound):
            d = {}
            matched_abi.check({"00400000": "src/r.cpp"}, self.out, self.ir, {}, jobs=1, livein=lv,
                              log=lambda *_: None, bound=bound, detail=d)
            return d["binding_mismatch"]
        self.assertEqual(mism({}), {"00400000": ("_ZN1S3runEiii", None)})              # no binding
        self.assertEqual(mism({"00400000": "_ZN1S5otherEv"}),
                         {"00400000": ("_ZN1S3runEiii", "_ZN1S5otherEv")})               # not in the IR
        self.assertEqual(mism({"00400000": "_ZN1S3runEiii"}), {})

    def test_constructor_c1_c2_only_when_one_function(self):
        # plain class: clang emits C1 as an IR alias of C2, so a C1 binding is the C2 definition
        write(os.path.join(self.out, "src", "c1.cpp"),
              "struct P_00400320 { int d; P_00400320(int x); };\nP_00400320::P_00400320(int x) { d = x; }\n")
        d = {}
        matched_abi.check({"00400320": "src/c1.cpp"}, self.out, self.ir, {}, jobs=1, livein={}, log=lambda *_: None,
                          bound={"00400320": "_ZN10P_00400320C1Ei"}, detail=d)
        self.assertEqual(d["binding_mismatch"], {})
        self.assertEqual(matched_abi.ir_aliases(os.path.join(self.ir, "src", "c1.cpp.ll")).get("_ZN10P_00400320C1Ei"),
                         "_ZN10P_00400320C2Ei")
        # virtual base: C1 (this, x) and C2 (this, VTT, x) are two functions; binding the other one
        # is a mismatch
        write(os.path.join(self.out, "src", "c2.cpp"),
              "struct V { int v; };\nstruct Q_00400324 : virtual V { int d; Q_00400324(int x); };\n"
              "Q_00400324::Q_00400324(int x) { d = x; }\n")
        defs, _ = matched_abi.parse_ir(matched_abi.make_ir("src/c2.cpp", self.out, self.ir))
        c1, c2 = "_ZN10Q_00400324C1Ei", "_ZN10Q_00400324C2Ei"
        self.assertNotEqual(defs[c1]["kinds"], defs[c2]["kinds"])
        self.assertFalse(matched_abi.same_function(defs, c1, c2))
        d = {}
        matched_abi.check({"00400324": "src/c2.cpp"}, self.out, self.ir, {}, jobs=1, livein={}, log=lambda *_: None,
                          bound={"00400324": c2}, detail=d)
        self.assertEqual(list(d["binding_mismatch"]), ["00400324"])
        same = {c1: {"kinds": ["i", "i"], "sret": False}, c2: {"kinds": ["i", "i"], "sret": False}}
        self.assertTrue(matched_abi.same_function(same, c1, c2))

    def test_static_constructor_binds_the_sub_i_function(self):
        # 0059B17C-style: the file's only function is the compiler's _GLOBAL__sub_I_* (internal in
        # the IR); the build aliases func_<A> to it (CTORS, from the ROM): IR-only must too
        write(os.path.join(self.out, "src", "func_00400090.cpp"),
              "struct G { G(); int x; };\nG g_00400090;\n")
        detail = {}
        flagged, st = matched_abi.check({"00400090": "src/func_00400090.cpp"}, self.out, self.ir, {}, jobs=1,
                                        livein={"00400090": []}, log=lambda *_: None, detail=detail)
        self.assertEqual(detail["unbound"], [])
        self.assertTrue(detail["bindings"]["00400090"].startswith("_GLOBAL__sub_I_"), detail["bindings"])

    def test_tied_definitions_carrying_the_address_flagged(self):
        # 0057EA74: Node::set and the recursive Node::setAll both carry the address; at -O1 set is
        # inlined, both are call roots and the build took the shorter name (the wrong function)
        write(os.path.join(self.out, "src", "n.cpp"),
              "struct Node_00400094 { Node_00400094 *a; unsigned v; void set(unsigned x); void setAll(unsigned x); };\n"
              "void Node_00400094::set(unsigned x) { v = x; }\n"
              "void Node_00400094::setAll(unsigned x) { set(x); if (a) a->setAll(x); }\n")
        flagged, st = self.run_check({"00400094": "src/n.cpp"}, {"00400094": ["r0", "r1"]})
        self.assertTrue(any(r.startswith("binding: 2 out-of-line definitions") for r in flagged.get("00400094", [])), flagged)
        self.assertEqual(st["binding_ambiguous"], 1)

    def test_binding_mismatch_with_the_built_object_reported(self):
        write(os.path.join(self.out, "src", "r.cpp"), self.ROOTS)
        detail = {}
        matched_abi.check({"00400000": "src/r.cpp"}, self.out, self.ir, {}, jobs=1,
                          livein={"00400000": ["r0", "r1", "r2", "r3"]}, log=lambda *_: None,
                          bound={"00400000": "_ZN1S6helperEi"}, detail=detail)
        self.assertEqual(detail["binding_mismatch"], {"00400000": ("_ZN1S3runEiii", "_ZN1S6helperEi")})
        detail = {}
        matched_abi.check({"00400000": "src/r.cpp"}, self.out, self.ir, {}, jobs=1,
                          livein={"00400000": ["r0", "r1", "r2", "r3"]}, log=lambda *_: None,
                          bound={"00400000": "_ZN1S3runEiii"}, detail=detail)
        self.assertEqual(detail["binding_mismatch"], {})

    def test_bound_symbols_reads_the_alias_location(self):
        if not shutil.which("llvm-readelf"):
            self.skipTest("no llvm-readelf")
        src = os.path.join(self.tmp.name, "b.c")
        write(src, "int setStateName(int a, int b) { return a + b; }\n"
                   "int func_00400030(int, int) __attribute__((weak, alias(\"setStateName\")));\n"
                   "int func_00400040(int a) { return a; }\n")
        obj = os.path.join(self.out, "obj", "src", "b.c.final.o")
        os.makedirs(os.path.dirname(obj), exist_ok=True)
        if subprocess.run(["clang", "--target=i686-linux-gnu", "-c", src, "-o", obj]).returncode:
            self.skipTest("clang cannot build an i686 object here")
        got = matched_abi.bound_symbols({"00400030": "src/b.c", "00400040": "src/b.c", "00400050": "src/b.c"},
                                        self.out, jobs=1)
        self.assertEqual(got, {"00400030": "setStateName", "00400040": "func_00400040"})

    def test_bound_symbols_reads_impl_exports_and_func_aliases(self):
        # returns-this functions are exported as func_<A>__impl (946 in the snapshot), and a
        # variant source defines its function under another func_ name (v_0027BF18_from_00138DC0)
        if not shutil.which("llvm-readelf"):
            self.skipTest("no llvm-readelf")
        src = os.path.join(self.tmp.name, "i.c")
        write(src, "void reset(int a, int b) { (void)a; (void)b; }\n"
                   "void func_004000A0__impl(int, int) __attribute__((weak, alias(\"reset\")));\n"
                   "void func_004000B0__impl(int a) { (void)a; }\n"
                   "int func_00138DC0(int a) { return a + 1; }\n"
                   "int func_004000C0(int) __attribute__((weak, alias(\"func_00138DC0\")));\n")
        obj = os.path.join(self.out, "obj", "src", "i.c.final.o")
        os.makedirs(os.path.dirname(obj), exist_ok=True)
        if subprocess.run(["clang", "--target=i686-linux-gnu", "-c", src, "-o", obj]).returncode:
            self.skipTest("clang cannot build an i686 object here")
        got = matched_abi.bound_symbols({"004000A0": "src/i.c", "004000B0": "src/i.c", "004000C0": "src/i.c"},
                                        self.out, jobs=1)
        self.assertEqual(got, {"004000A0": "reset", "004000B0": "func_004000B0", "004000C0": "func_00138DC0"})

    def test_bound_symbols_ignores_a_local_copy(self):
        # a later owner keeps func_<A> local (another object exports it): no binding there
        if not shutil.which("llvm-readelf"):
            self.skipTest("no llvm-readelf")
        src = os.path.join(self.tmp.name, "l.c")
        write(src, "static int func_004000D0(int a) { return a; }\nint func_004000D4(int a) { return func_004000D0(a); }\n")
        obj = os.path.join(self.out, "obj", "src", "l.c.final.o")
        os.makedirs(os.path.dirname(obj), exist_ok=True)
        if subprocess.run(["clang", "--target=i686-linux-gnu", "-O0", "-c", src, "-o", obj]).returncode:
            self.skipTest("clang cannot build an i686 object here")
        got = matched_abi.bound_symbols({"004000D0": "src/l.c", "004000D4": "src/l.c"}, self.out, jobs=1)
        self.assertEqual(got, {"004000D4": "func_004000D4"})


class MatchedAbiNativeOverrides(unittest.TestCase):
    def test_sources_definitions_only(self):
        with tempfile.TemporaryDirectory() as d:
            write(os.path.join(d, "native", "compilefix", "a.c"),
                  "/* uint func_00400100(uint a) { */\n"
                  "#include <stdint.h>\n#define X(p) (*(uint32_t *)(p))\n"
                  "uint32_t func_00400104(uint32_t a)\n{\n    return a;\n}\n"
                  "static int func_00400108(void) { return 0; }\n"
                  "extern int func_0040010C(int a);\nint func_00400110(int a);\n"
                  "#if 0\nint func_00400114(void) { return 1; }\n#else\nint func_00400118(void) { return 2; }\n#endif\n"
                  "#if 0\nint func_00400130(void) { return 1; }\n#elif 0\nint func_00400134(void) { return 1; }\n#endif\n"
                  "#if 0\nint func_00400138(void) { return 1; }\n#elif 1\nint func_0040013C(void) { return 1; }\n"
                  "#else\nint func_00400140(void) { return 1; }\n#endif\n"
                  "#ifdef SOMETHING\nint func_00400144(void) { return 1; }\n#else\nint func_00400148(void) { return 1; }\n#endif\n"
                  "extern int func_0040014C(void) { return 0; }\nextern int func_00400150(void);\n"
                  "void *func_0040011C(void *, int) __attribute__((alias(\"helper\")));\n"
                  "void func_00400120__impl(char *self) { (void)self; }\n"
                  "int caller(void) { return func_0040010C(1); }\n")
            write(os.path.join(d, "native", "route", "alt", "b.c"), "int func_00400124(void) { return 0; }\n")
            write(os.path.join(d, "native", "game", "test", "c.c"), "int func_00400128(void) { return 0; }\n")
            got = matched_abi.native_source_overrides(d)
            # #if 0 / #elif 0: neither; #if 0 / #elif 1 / #else: the #elif only; an undecidable
            # #ifdef keeps both branches; an extern *definition* counts, an extern prototype not
            self.assertEqual(sorted(got), ["00400104", "00400118", "0040011C", "00400120", "0040013C",
                                           "00400144", "00400148", "0040014C"])

    def test_literal_true_elif_after_undecided_if_ends_the_group(self):
        # #if UNKNOWN / #elif 1 / #else: if UNKNOWN is false the #elif runs, if true the #if runs;
        # either way the #else is dead and its definition is no override
        text = ("#if UNKNOWN\nint func_00400160(void) { return 0; }\n#elif 1\nint func_00400164(void) { return 1; }\n"
                "#else\nint func_00400168(void) { return 2; }\n#endif\nint func_0040016C(void) { return 3; }\n")
        kept = matched_abi.strip_if0(text)
        self.assertNotIn("func_00400168", kept)
        self.assertIn("func_00400160", kept)
        self.assertIn("func_00400164", kept)
        self.assertIn("func_0040016C", kept)
        with tempfile.TemporaryDirectory() as d:
            write(os.path.join(d, "native", "compilefix", "e.c"), text)
            self.assertEqual(sorted(matched_abi.native_source_overrides(d)), ["00400160", "00400164", "0040016C"])

    def test_boolret_adapters_are_not_overrides(self):
        # 701 matched bodies (0010179C: func_0010179C wraps the matched func_0010179C__bool) were
        # exempted when build/native_defs.txt, written after boolret.o joined the link, was read
        got = matched_abi.native_source_overrides()
        self.assertNotIn("0010179C", got)
        self.assertIn("00383DF8", got)
        self.assertIn("00109D78", got)
        built = os.path.join(ROOT, "build", "native_overrides.txt")
        if os.path.exists(built):   # a linked tree: the objects' set equals the sources' set
            self.assertEqual(matched_abi.native_overrides(built), set(got))

    def test_parses_native_defs(self):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "native_defs.txt")
            write(p, "func_00383DF8\nfunc_00109D78__impl\nfunc_00109d78\ndata_0070FB60\nfunc_0010C864_x\n")
            self.assertEqual(matched_abi.native_overrides(p), {"00383DF8", "00109D78"})
            self.assertEqual(matched_abi.native_overrides(os.path.join(d, "missing")), set())


class MatchedAbiRomFreeSnapshot(unittest.TestCase):
    """--snapshot needs no ROM and no build: IR from <snap>/src (headers <snap>/include)."""

    def test_clean_snapshot_run(self):
        with tempfile.TemporaryDirectory() as d:
            snap = os.path.join(d, "snap")
            write(os.path.join(snap, "include", "t.h"), "typedef unsigned int u32;\n")
            write(os.path.join(snap, "src", "src", "m", "func_00400200.c"),
                  '#include "t.h"\nu32 func_00400200(u32 a) { return a + 1; }\n')
            write(os.path.join(snap, "src", "src", "m", "c.cpp"), "struct G { G(); int x; };\nG g_00400204;\n")
            write(os.path.join(snap, "src", "ghidra_fallback", "g", "004", "func_00400208.c"),
                  "extern uint func_00400200(uint param_1);\nuint func_00400208(uint param_1)\n{\n"
                  "  return func_00400200(param_1);\n}\n")
            write(os.path.join(snap, "jobs.json"), json.dumps([["src/m/func_00400200.c", ["00400200"]],
                                                              ["src/m/c.cpp", ["00400204"]],
                                                              ["ghidra_fallback/g/004/func_00400208.c", ["00400208"]]]))
            r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "matched_abi.py"), "--snapshot", snap,
                                "--decomp-out", os.path.join(d, "does_not_exist"), "--ir-dir", os.path.join(d, "ir"),
                                "--report", os.path.join(d, "out", "abi.json"), "--fail"],
                               capture_output=True, text=True, cwd=d)
            if r.returncode and "unable to" in r.stderr and "target" in r.stderr:
                self.skipTest("clang cannot emit i686 IR here")
            self.assertEqual(r.returncode, 0, r.stdout[-2000:] + r.stderr[-2000:])
            self.assertIn("absent (IR bindings only)", r.stdout)
            rep = json.load(open(os.path.join(d, "out", "abi.json")))
            self.assertEqual(rep["dispositions"], {"checked": 2})
            self.assertEqual((rep["unbound"], rep["ir_failed"], rep["flagged"]), ([], [], {}))


class MatchedAbiSnapshotOwners(unittest.TestCase):
    """An address several jobs.json rows list belongs to the first row (link order) whose object
    exports func_<A> (ld -r keeps the first weak definition)."""

    def test_first_exporting_row_owns(self):
        with tempfile.TemporaryDirectory() as d:
            snap = os.path.join(d, "snap")
            os.makedirs(os.path.join(snap, "include"))
            S = lambda p, t: write(os.path.join(snap, "src", p), t)
            # 00400500: a variant row first that binds 00400504 to func_00400500 (so build_one
            # localizes func_00400500 there), then the real owner
            S("src/v_00400504_from_00400500.c", "int func_00400500(int a) { return a + 1; }\n")
            S("src/func_00400500.c", "int func_00400500(int a) { return a + 2; }\n")
            # 00400508: a Ghidra row lists it but defines two other functions; the matched row owns it
            S("ghidra_fallback/g/004/func_0040050C.c", "int func_0040050C(int param_1)\n{\n  return param_1;\n}\n"
                                                       "int func_00400510(int param_1)\n{\n  return param_1;\n}\n")
            S("src/func_00400508.c", "int func_00400508(int a) { return a; }\n")
            # 00400514: two matched rows both export it: the first wins
            S("src/first_00400514.c", "int func_00400514(int a) { return a; }\n")
            S("src/second_00400514.c", "int func_00400514(int a) { return -a; }\n")
            # 00400518: the Ghidra row defines it first, a later matched row loses
            S("ghidra_fallback/g/004/func_00400518.c", "int func_00400518(int param_1)\n{\n  return param_1;\n}\n")
            S("src/late_00400518.c", "int func_00400518(int a) { return a; }\n")
            write(os.path.join(snap, "jobs.json"), json.dumps([
                ["src/v_00400504_from_00400500.c", ["00400500", "00400504"]],
                ["src/func_00400500.c", ["00400500"]],
                ["ghidra_fallback/g/004/func_0040050C.c", ["0040050C", "00400510", "00400508"]],
                ["src/func_00400508.c", ["00400508"]],
                ["src/first_00400514.c", ["00400514"]], ["src/second_00400514.c", ["00400514"]],
                ["ghidra_fallback/g/004/func_00400518.c", ["00400518"]], ["src/late_00400518.c", ["00400518"]]]))
            got = matched_abi.snapshot_sources(snap, os.path.join(d, "ir"), jobs=1)
            if not os.path.isdir(os.path.join(d, "ir")):
                self.skipTest("clang cannot emit i686 IR here")
            self.assertEqual(got, {"00400500": "src/func_00400500.c", "00400504": "src/v_00400504_from_00400500.c",
                                   "00400508": "src/func_00400508.c", "00400514": "src/first_00400514.c"})

    def test_row_exports_localize_rule(self):
        self.assertEqual(matched_abi.row_exports(["00138DC0", "004D74C4"],
                                                 {"00138DC0": "func_00138DC0", "004D74C4": "func_00138DC0"}),
                         ["004D74C4"])
        self.assertEqual(matched_abi.row_exports(["00100110", "00100118"], {"00100110": "func_00100110"}),
                         ["00100110"])


class MatchedAbiSnapshotMode(unittest.TestCase):
    """tools/matched_abi.py --snapshot end to end (in-process, a stand-in live-in table): the
    owner of each address, the Ghidra prototype a callee links with, and -DALBW_V4 as
    build_decomp --snapshot compiles."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.d = self.tmp.name
        self.snap = os.path.join(self.d, "snap")
        os.makedirs(os.path.join(self.snap, "include"))
        probe = os.path.join(self.d, "probe")
        write(os.path.join(probe, "src", "p.c"), "int p(void) { return 0; }\n")
        if not matched_abi.make_ir("src/p.c", probe, os.path.join(self.d, "pir")):
            self.skipTest("clang cannot emit i686 IR here")

    def tearDown(self):
        self.tmp.cleanup()

    def src(self, path, text):
        write(os.path.join(self.snap, "src", path), text)

    def jobs(self, rows):
        write(os.path.join(self.snap, "jobs.json"), json.dumps(rows))

    def run_main(self, livein, decomp_out=None):
        """(exit code, stdout, report) of `matched_abi.py --snapshot <snap> --fail`."""
        import contextlib
        import io
        lp = os.path.join(self.d, "livein.json")
        write(lp, json.dumps({u: {"final": r} for u, r in livein.items()}))
        rep = os.path.join(self.d, "rep", "abi.json")
        argv = ["matched_abi.py", "--snapshot", self.snap, "--ir-dir", os.path.join(self.d, "ir"),
                "--decomp-out", decomp_out or os.path.join(self.d, "no_build"), "--report", rep, "--fail"]
        out = io.StringIO()
        code = 0
        with mock.patch.object(sys, "argv", argv), mock.patch.object(matched_abi, "LIVEIN2", lp), \
                mock.patch.dict(os.environ, {}), contextlib.redirect_stdout(out):
            os.environ.pop("ALBW_CONVERT_V4", None)
            try:
                matched_abi.main()
            except SystemExit as e:
                code = e.code
        return code, out.getvalue(), json.load(open(rep))

    def test_callee_typed_like_the_winning_rows_definition(self):
        # Sol's probe: row 1 (func_00400600.c, `float param_3`) also binds 00400604 to its only
        # definition, so build_one localizes func_00400600 there; row 2 exports 00400600 aliased
        # to func_00400608(..., uint param_3). The iif float-bits call matches row 1's prototype but
        # what links reads r2: flagged, and --fail exits 1
        G = "ghidra_fallback/g/004/"
        self.src(G + "func_00400600.c", "void func_00400600(int param_1,int param_2,float param_3)\n{\n  return;\n}\n")
        self.src(G + "func_00400608.c", "void func_00400608(int param_1,int param_2,uint param_3)\n{\n  return;\n}\n")
        self.src("src/m/func_0040060C.c",
                 "extern void func_00400600(int, int, float);\n"
                 "void func_0040060C(int a, int b) { union { unsigned i; float f; } r2 = { 1 }; func_00400600(a, b, r2.f); }\n")
        lv = {"00400600": ["r0", "r1", "r2"], "0040060C": ["r0", "r1"]}
        rows = [[G + "func_00400600.c", ["00400600", "00400604"]], [G + "func_00400608.c", ["00400608", "00400600"]],
                ["src/m/func_0040060C.c", ["0040060C"]]]
        self.jobs(rows)
        _, owner, protos = matched_abi.snapshot_owners(self.snap, os.path.join(self.d, "ir"), jobs=1)
        self.assertEqual(owner["00400600"], 1)
        self.assertEqual(protos["00400600"], "void func_00400600(int param_1,int param_2,uint param_3)")
        code, out, rep = self.run_main(lv)
        self.assertEqual(code, 1, out)
        self.assertTrue(any("callee reads r2" in r for r in rep["flagged"].get("0040060C", [])), rep["flagged"])
        # control: with only row 1 linking func_00400600, the float prototype is what links
        self.jobs([[G + "func_00400600.c", ["00400600"]], rows[2]])
        code, out, rep = self.run_main(lv)
        self.assertEqual((code, rep["flagged"]), (0, {}), out)

    def test_multiline_ghidra_prototype_still_checked(self):
        # 00263D84 -> 004FBA18 (Ice Hinox death, PR #90): Ghidra wraps the callee's definition over
        # two lines, with its floats last. The matched caller declares them fifth and sixth (the same
        # ARM s0 / s1), so on i386 the callee read 0.4f as its int duration. The line break made
        # ghidra_kinds() give up, and the call went unchecked
        G = "ghidra_fallback/g/004/"
        self.src(G + "func_00400700.c",
                 "undefined4 func_00400700(int param_1,undefined1 param_2,undefined1 param_3,int param_4,int param_5,\n"
                 "                  undefined1 param_6,ushort param_7,float fparam_0,float fparam_1)\n"
                 "{\n  return 0;\n}\n")
        self.src("src/m/00400704.cpp",
                 'extern "C" void func_00400700(void*, int, int, int, float, float, int, int, int);\n'
                 'extern "C" void func_00400704(void *s) { func_00400700(s, 9, 10, -1, 0.4f, 0.0f, 16, 1, 0x7fff); }\n')
        rows = [[G + "func_00400700.c", ["00400700"]], ["src/m/00400704.cpp", ["00400704"]]]
        self.jobs(rows)
        sigs = matched_abi.snapshot_sigs(self.snap)
        self.assertEqual(matched_abi.ghidra_kinds(sigs["func_00400700"]), list("iiiiiiiff"))
        lv = {"00400700": ["r0", "r1", "r2", "r3", "s0", "s1"], "00400704": ["r0"]}
        code, out, rep = self.run_main(lv)
        self.assertEqual(code, 1, out)
        self.assertTrue(any(r.startswith("layout: call func_00400700") for r in rep["flagged"].get("00400704", [])),
                        rep["flagged"])
        # control: the same call with the floats where the Ghidra definition has them
        self.src("src/m/00400704.cpp",
                 'extern "C" void func_00400700(void*, int, int, int, int, int, int, float, float);\n'
                 'extern "C" void func_00400704(void *s) { func_00400700(s, 9, 10, -1, 16, 1, 0x7fff, 0.4f, 0.0f); }\n')
        code, out, rep = self.run_main(lv)
        self.assertEqual((code, rep["flagged"]), (0, {}), out)

    def test_albw_v4_parity_and_object_owner_cross_check(self):
        # row 1 defines func_00400700 only under ALBW_V4 (ghidra_types.h's round-3 switch); build_decomp
        # --snapshot always compiles with it, so row 1 owns the address in the link
        self.src("src/m/v_00400700.c", "#ifdef ALBW_V4\nint func_00400700(int a) { return a + 1; }\n#else\n"
                                        "int k1(int a) { return a; }\nint k2(int a) { return -a; }\n#endif\n")
        self.src("src/m/func_00400700.c", "int func_00400700(int a) { return a + 2; }\n")
        self.jobs([["src/m/v_00400700.c", ["00400700"]], ["src/m/func_00400700.c", ["00400700"]]])
        with mock.patch.dict(os.environ, {}):
            os.environ.pop("ALBW_CONVERT_V4", None)
            self.assertEqual(matched_abi.snapshot_sources(self.snap, os.path.join(self.d, "ir"), jobs=1),
                             {"00400700": "src/m/func_00400700.c"})   # without the flag: the wrong row
            self.assertNotIn("-DALBW_V4", matched_abi.ir_cmd("x.c", "inc", False))
            os.environ["ALBW_CONVERT_V4"] = "1"
            self.assertIn("-DALBW_V4", matched_abi.ir_cmd("x.c", "inc", False))
        lv = {"00400700": ["r0"]}
        code, out, rep = self.run_main(lv)
        self.assertEqual((code, rep["matched"]), (0, {"00400700": "src/m/v_00400700.c"}), out)
        if not shutil.which("llvm-readelf"):
            self.skipTest("no llvm-readelf")
        # built objects: faithful ones agree; if row 1's object does not export it, row 2's
        # definition links and --fail reports the owner mismatch
        built = os.path.join(self.d, "built")

        def obj(path, text):
            s = os.path.join(self.d, "o", os.path.basename(path))
            write(s, text)
            o = os.path.join(built, "obj", path + ".final.o")
            os.makedirs(os.path.dirname(o), exist_ok=True)
            if subprocess.run(["clang", "--target=i686-linux-gnu", "-c", s, "-o", o]).returncode:
                self.skipTest("clang cannot build an i686 object here")
        obj("src/m/v_00400700.c", "int func_00400700(int a) { return a + 1; }\n")
        obj("src/m/func_00400700.c", "int func_00400700(int a) { return a + 2; }\n")
        code, out, rep = self.run_main(lv, built)
        self.assertEqual((code, rep["owner_mismatch"]), (0, {}), out)
        obj("src/m/v_00400700.c", "static int func_00400700(int a) { return a + 1; }\nint k(int a) { return func_00400700(a); }\n")
        code, out, rep = self.run_main(lv, built)
        self.assertEqual(code, 1, out)
        self.assertEqual(rep["owner_mismatch"], {"00400700": ["src/m/v_00400700.c", "src/m/func_00400700.c"]})
        self.assertIn("OWNER_MISMATCH 00400700", out)
        # the other way round, with every binding agreeing: the snapshot's owner of 00400710 is
        # row 2 (row 1 binds nothing), but row 1's built object exports func_00400710 ahead of it
        self.src("src/m/w_00400710.c", "int k3(int a) { return a; }\nint k4(int a) { return -a; }\n")
        self.src("src/m/func_00400710.c", "int func_00400710(int a) { return a + 3; }\n")
        self.jobs([["src/m/v_00400700.c", ["00400700"]], ["src/m/func_00400700.c", ["00400700"]],
                   ["src/m/w_00400710.c", ["00400710"]], ["src/m/func_00400710.c", ["00400710"]]])
        obj("src/m/v_00400700.c", "int func_00400700(int a) { return a + 1; }\n")
        obj("src/m/w_00400710.c", "int func_00400710(int a) { return a; }\n")
        obj("src/m/func_00400710.c", "int func_00400710(int a) { return a + 3; }\n")
        code, out, rep = self.run_main({"00400700": ["r0"], "00400710": ["r0"]}, built)
        self.assertEqual((rep["binding_mismatch"], rep["owner_mismatch"]),
                         ({}, {"00400710": ["src/m/func_00400710.c", "src/m/w_00400710.c"]}), out)
        self.assertEqual(code, 1, out)


class MatchedAbiShippedCallLayouts(unittest.TestCase):
    """The snapshot's matched sources whose calls into a Ghidra callee with a wrapped (multi-line)
    prototype were never layout-checked (PR #90): each must pass the call into the linked Ghidra
    definition in that definition's i386 order. 00263D84 (Ice Hinox death reaction -> 004FBA18)
    passed 0.4f where 004FBA18 reads its int duration, so a killed Ice Hinox froze until the 180-frame
    fallback; 002AE550 -> 002AFEF0 swapped its param_4 / param_5."""

    SHIPPED = {"00263D84": "src/work8/lead/matched_1020/00263D84.cpp",
               "002AE550": "src/work8/lead/matched_1020/002AE550.c"}

    def test_calls_match_the_ghidra_definitions(self):
        snap = os.path.join(ROOT, "decomp")
        with tempfile.TemporaryDirectory() as d:
            probe = os.path.join(d, "probe")
            write(os.path.join(probe, "src", "p.c"), "int p(void) { return 0; }\n")
            if not matched_abi.make_ir("src/p.c", probe, os.path.join(d, "pir")):
                self.skipTest("clang cannot emit i686 IR here")
            sigs = matched_abi.snapshot_sigs(snap)
            with mock.patch.dict(os.environ, {"ALBW_CONVERT_V4": "1"}):
                flagged, st = matched_abi.check(self.SHIPPED, os.path.join(snap, "src"), os.path.join(d, "ir"), sigs,
                                                args=False, abi=True, jobs=1, livein={}, log=lambda *_: None,
                                                inc_dir=os.path.join(snap, "include"))
        self.assertEqual(st["ir_failed"], 0)
        self.assertEqual(flagged, {})

    def test_call_values_in_ghidra_order(self):
        # the layout check above sees types, not values: pin the values each slot carries, checked
        # against the ARM call (r0-r3, s0/s1, stack) the matched source was proved on
        want = {"00263D84": ["func_004FBA18(self, 9, 10, -1, 16, 1, 0x7fff, 0.4f, 0.0f);",
                             "func_004FBA18(self, 11, 12, -1, 16, 0, 0x7fff, 0.4f, 0.0f);"],
                "002AE550": ["func_002AFEF0(p,0,w,1,0,0.0f);"]}
        for a, calls in want.items():
            text = open(os.path.join(ROOT, "decomp", "src", self.SHIPPED[a])).read()
            for c in calls:
                self.assertIn(c, text, a)


class MatchedAbiGhidraPrototypeParsing(unittest.TestCase):
    """Comments inside a Ghidra parameter list do not change a parameter's kind or register."""

    def test_comment_inside_parameter(self):
        sig = "void func_00400700(int param_1,float /* scale */ fparam_0,\n    int /* n */ param_2)"
        self.assertEqual(matched_abi.ghidra_kinds(sig), ["i", "f", "i"])
        self.assertEqual(matched_abi.ghidra_regs(sig), {"r0", "s0", "r1"})


class MatchedAbiAllowlist(unittest.TestCase):
    """ALLOW_DEF_LIVEIN stays tight: every entry names a function whose livein2 entry still has
    an entry read beyond r0 (otherwise the exception is stale and must go) and gives ARM proof."""

    def test_entries_are_live_and_documented(self):
        lv = json.load(open(os.path.join(ROOT, "native", "robust", "tools", "livein2.json")))
        self.assertLessEqual(len(matched_abi.ALLOW_DEF_LIVEIN), 12)
        for a, why in matched_abi.ALLOW_DEF_LIVEIN.items():
            self.assertRegex(a, r"^[0-9A-F]{8}$")
            self.assertIn(a, lv)
            self.assertTrue(set(lv[a]["final"]) & {"r1", "r2", "r3"}, "%s: stale allowlist entry" % a)
            self.assertIn("EU ", why)

    def test_flag_waivers_are_documented(self):
        self.assertLessEqual(len(matched_abi.ALLOW_FLAGS), 6)
        for a, rules in matched_abi.ALLOW_FLAGS.items():
            self.assertRegex(a, r"^[0-9A-F]{8}$")
            for pat, why in rules:
                self.assertTrue(pat.startswith("layout: "), pat)   # never an args (live-in) waiver
                self.assertIn("EU " + a, why)


class DefineParams(unittest.TestCase):
    def test_balanced_parameter_list(self):
        line = ("define dso_local void @_ZN13Node_0057EA743setEj(ptr noundef nonnull align 4 "
                "dereferenceable(64) %0, i32 noundef %1) #0 align 2 {")
        m = matched_abi.RE_DEFINE.match(line)
        self.assertIsNotNone(m)
        params = matched_abi.split_top(matched_abi.define_params(line, m.end("name")))
        self.assertEqual([matched_abi.arg_kind(p) for p in params], ["i", "i"])

    def test_parse_ir_counts_all_parameters(self):
        with tempfile.TemporaryDirectory() as d:
            ll = os.path.join(d, "x.ll")
            write(ll, "define dso_local noundef nonnull align 4 dereferenceable(40) ptr @_ZN7AnimArrixEi("
                      "ptr noundef nonnull align 4 dereferenceable(24) %0, i32 noundef %1) #0 comdat align 2 {\n"
                      "  ret ptr %0\n}\n")
            defs, _ = matched_abi.parse_ir(ll)
            self.assertEqual(defs["_ZN7AnimArrixEi"]["kinds"], ["i", "i"])


class LiveinMemoryOperands(unittest.TestCase):
    """native/robust/tools/livein.py: a load/store's address registers are read even when
    capstone's regs_access() omits them (5.0.1: `ldr r0, [r0, #0x39c]` reads nothing)."""

    @classmethod
    def setUpClass(cls):
        sys.path.insert(0, os.path.join(ROOT, "native", "robust", "tools"))
        import armregs
        cls.armregs = armregs

    def test_operand_text(self):
        f = self.armregs.mem_operand_reads
        self.assertEqual(f("r0, [r0, #0x39c]"), {"r0"})
        self.assertEqual(f("r0, [r1, r2, lsl #2]"), {"r1", "r2"})
        self.assertEqual(f("r0, [r1], r2"), {"r1", "r2"})
        self.assertEqual(f("r2, r3, [r2]"), {"r2"})
        self.assertEqual(f("r0, [pc, #8]"), {"pc"})
        self.assertEqual(f("r0, [sp, #4]!"), {"sp"})
        self.assertEqual(f("r0, r1, r2"), set())
        self.assertEqual(f("r0!, {r1, r2}"), set())

    def test_capstone_decoded_base_equals_destination(self):
        try:
            import capstone
        except ImportError:
            self.skipTest("no capstone")
        md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
        ins = next(md.disasm(bytes.fromhex("9c0390e5"), 0x52103C))  # EU 0052103C, USA 00521064
        self.assertEqual((ins.mnemonic, ins.op_str), ("ldr", "r0, [r0, #0x39c]"))
        self.assertIn("r0", self.armregs.mem_operand_reads(ins.op_str))

    def test_table_has_00521064_reading_r0(self):
        lv = json.load(open(os.path.join(ROOT, "native", "robust", "tools", "livein2.json")))
        self.assertIn("r0", lv["00521064"]["final"])
        self.assertIn("r0", lv["00521060"]["final"])


class Livein3MatchesLivein2(unittest.TestCase):
    """native/robust/tools/livein3.json is livein2.json plus vpush/d-register float registers
    (tools/livein3.py). A stale copy (132 keys livein2 no longer has, 93 integer disagreements,
    00521064 without r0) is what the systemic rebuild consumed; regenerate with tools/livein3.py."""

    def test_same_keys_and_integer_registers(self):
        T = os.path.join(ROOT, "native", "robust", "tools")
        l2 = json.load(open(os.path.join(T, "livein2.json")))
        l3 = json.load(open(os.path.join(T, "livein3.json")))
        self.assertEqual(sorted(set(l3) - set(l2)), [], "livein3 keys livein2 lacks: regenerate")
        self.assertEqual(sorted(set(l2) - set(l3)), [], "livein2 keys livein3 lacks: regenerate")
        ints = {"r0", "r1", "r2", "r3"}
        bad = sorted(k for k in l2 if set(l3[k]["final"]) & ints != set(l2[k]["final"]) & ints)
        self.assertEqual(bad, [])
        extra = sorted(k for k in l2 if not set(l2[k]["final"]) <= set(l3[k]["final"]))
        self.assertEqual(extra, [], "livein3 must only add registers")
        self.assertIn("r0", l3["00521064"]["final"])


class ExtraFunctionsNoMapCollision(unittest.TestCase):
    def test_no_extra_eu_start_is_a_map_start(self):
        emap = json.load(open(os.path.join(ROOT, "decomp", "eu_usa_map.json")))
        extra = json.load(open(os.path.join(ROOT, "native", "extra_functions.json")))
        map_eu = {int(v["eu"], 16) for v in emap.values()}
        hits = sorted("%s -> EU %s" % (u, e) for u, e in extra.items() if int(e, 16) in map_eu)
        self.assertEqual(hits, [], "native/extra_functions.json names EU starts the map already names")
        eus = [int(e, 16) for e in extra.values()]
        self.assertEqual(len(eus), len(set(eus)), "duplicate EU starts inside native/extra_functions.json")
        self.assertFalse(set(extra) & set(emap), "an extra USA name is also a map USA name")


class PackedFieldTest(unittest.TestCase):
    """0056F89C writes { u32 a; __packed u64 b; } into its callers' stack (0067FB90, 0068010C read the
    pointer at offset 4). An x86 compiler puts b at 4 anyway; ARM aligns a u64 to 8 unless __packed
    is honoured, which broke all text there (PR #187)."""

    def test_out_layout_of_0056F89C(self):
        clang = shutil.which("clang")
        if not clang:
            self.skipTest("no clang")
        src = os.path.join(ROOT, "decomp", "src", "src", "work8", "lead", "matched_1020", "0056F89C.c")
        text = ('#include "%s"\n'
                '_Static_assert(__builtin_offsetof(struct Out, b) == 4, "Out.b offset");\n'
                '_Static_assert(sizeof(struct Out) == 12, "Out size");\n'
                '_Static_assert(_Alignof(struct Out) == 4, "Out alignment");\n' % src.replace(os.sep, "/"))
        for target in ("armv7-linux-gnueabihf", "i686-linux-gnu"):
            with self.subTest(target=target), tempfile.TemporaryDirectory() as d:
                p = os.path.join(d, "t.c")
                write(p, text)
                r = subprocess.run([clang, "--target=" + target, "-std=gnu11", "-w", "-ffreestanding", "-nostdlibinc", "-fsyntax-only", "-include",
                                    os.path.join(ROOT, "native", "albw_native.h"), p], capture_output=True, text=True)
                self.assertEqual(r.returncode, 0, r.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=1)
