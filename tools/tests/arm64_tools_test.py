#!/usr/bin/env python3
"""The experimental Android ARM64 build's own tools (tools/arm64): when the layout bridge executable is
rebuilt, and when tools/arm64/link.py's retry mode may reuse a native object (no NDK, no LLVM
development headers: llvm-config and clang++ are stand-ins in a temporary directory); and the bridge's
golden IR and AArch64 assembly (Golden: needs the pinned LLVM, tools/llvm_version, with its development
headers, else skipped with a message).

    python3 tools/tests/arm64_tools_test.py
    python3 tools/tests/arm64_tools_test.py --regen   # rewrite the golden inputs and expected outputs
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools", "arm64"))
sys.dont_write_bytecode = True

import compile as a64  # noqa: E402

PIN = open(os.path.join(ROOT, "tools", "llvm_version")).read().strip()


def write(path, text, mtime_ns=None):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    if mtime_ns is not None:
        os.utime(path, ns=(mtime_ns, mtime_ns))


@unittest.skipIf(os.name == "nt", "stand-in tools are shell scripts")
class BridgeRebuild(unittest.TestCase):
    """build_bridge rebuilds the bridge when what it is built from changes (its source text, the LLVM
    it is built against), whatever the timestamps say, and never otherwise."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        t = Path(self.tmp.name)
        self.saved = a64.HERE
        a64.HERE = t / "arm64"
        self.src = a64.HERE / "layout_bridge.cpp"
        self.old = time.time_ns() - 3600 * 10**9
        write(self.src, "// bridge v1\n", self.old)
        self.bin = t / "llvm" / "bin"
        self.version = t / "llvm-version"
        self.log = t / "clang++.log"
        write(self.version, PIN + ".1.0\n")
        write(self.bin / "llvm-config",
              '#!/bin/sh\nif [ "$1" = --version ]; then cat "%s"; exit 0; fi\necho\n' % self.version)
        write(self.bin / "clang++",
              '#!/bin/sh\necho build >> "%s"\nwhile [ $# -gt 0 ]; do\n'
              '  if [ "$1" = -o ]; then echo bridge > "$2"; fi; shift\ndone\n' % self.log)
        self.tool_version = t / "tool-version"   # what the stand-in clang and llc report
        write(self.tool_version, PIN + ".1.0\n")
        write(self.bin / "clang", '#!/bin/sh\necho "Ubuntu clang version $(cat "%s")"\n' % self.tool_version)
        write(self.bin / "llc", '#!/bin/sh\necho "LLVM (http://llvm.org/):"\n'
                                'echo "  LLVM version $(cat "%s")"\n' % self.tool_version)
        for f in ("llvm-config", "clang++", "clang", "llc"):
            os.chmod(self.bin / f, 0o755)
        self.out = t / "arm64-tools"

    def tearDown(self):
        a64.HERE = self.saved
        self.tmp.cleanup()

    def builds(self):
        return len(self.log.read_text().splitlines()) if self.log.exists() else 0

    def test_built_once(self):
        exe = a64.build_bridge(self.bin, self.out)
        self.assertTrue(exe.exists())
        a64.build_bridge(self.bin, self.out)
        self.assertEqual(self.builds(), 1)

    def test_source_text_changed_older_timestamp(self):
        """an edit that keeps an old timestamp (a checkout, cp -p) still rebuilds"""
        a64.build_bridge(self.bin, self.out)
        write(self.src, "// bridge v2\n", self.old)
        a64.build_bridge(self.bin, self.out)
        self.assertEqual(self.builds(), 2)

    def test_llvm_release_changed(self):
        """another LLVM (llvm-config --version), same source: the bridge links against other libraries"""
        a64.build_bridge(self.bin, self.out)
        write(self.version, PIN + ".1.1\n")
        a64.build_bridge(self.bin, self.out)
        self.assertEqual(self.builds(), 2)

    def test_newer_timestamp_same_text_no_rebuild(self):
        a64.build_bridge(self.bin, self.out)
        os.utime(self.src)
        a64.build_bridge(self.bin, self.out)
        self.assertEqual(self.builds(), 1)

    def test_pin_enforced_for_the_bridge(self):
        """tools/llvm_version is the one LLVM major: a bridge built against another is refused"""
        major = str(int(PIN) + 1)
        write(self.version, major + ".1.0\n")
        with self.assertRaisesRegex(RuntimeError, "tools/llvm_version"):
            a64.build_bridge(self.bin, self.out)
        self.assertEqual(self.builds(), 0)

    def test_pin_enforced_for_clang_and_llc(self):
        """the frontend (clang) and backend (llc) next to llvm-config must be the pinned major too"""
        write(self.tool_version, str(int(PIN) - 1) + ".1.0\n")
        with self.assertRaisesRegex(RuntimeError, "tools/llvm_version"):
            a64.build_bridge(self.bin, self.out)

    def test_pin_matches(self):
        self.assertEqual(a64.check_llvm_pin(self.bin), int(PIN))

    def test_tampered_executable_rebuilt(self):
        exe = a64.build_bridge(self.bin, self.out)
        exe.write_text("something else\n")
        a64.build_bridge(self.bin, self.out)
        self.assertEqual(self.builds(), 2)


class RetryRecord(unittest.TestCase):
    """tools/arm64/link.py ALBW_ARM64_RETRY=1 reuses a native object only when the record written with
    it still matches: the same commands, the same tools, every file the compiler read unchanged."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        t = Path(self.tmp.name)
        self.src = t / "src.c"
        self.hdr = t / "inc" / "a.h"
        write(self.src, '#include "inc/a.h"\nint f(void) { return A; }\n')
        write(self.hdr, "#define A 1\n")
        self.obj = t / "obj" / "src.o"
        write(self.obj, "object\n")
        self.dep = t / "obj" / "src.d"
        write(self.dep, "%s: %s \\\n  %s\n" % (self.obj.with_suffix(".native.ll"), self.src, self.hdr))
        self.cmds = [["clang", "-O2", str(self.src)], ["bridge", "in", "out"], ["llc", "x"]]
        self.tools = "bridge sha + llc --version"
        a64.write_input_record(self.obj, self.cmds, self.dep, self.tools)

    def tearDown(self):
        self.tmp.cleanup()

    def reusable(self, cmds=None, tools=None):
        return a64.input_record_matches(self.obj, cmds or self.cmds, tools or self.tools)

    def test_unchanged_reused(self):
        self.assertTrue(self.reusable())

    def test_header_changed(self):
        write(self.hdr, "#define A 2\n")
        self.assertFalse(self.reusable())

    def test_source_changed(self):
        write(self.src, "int f(void) { return 3; }\n")
        self.assertFalse(self.reusable())

    def test_command_changed(self):
        self.assertFalse(self.reusable(cmds=[["clang", "-O1", str(self.src)], *self.cmds[1:]]))

    def test_tools_changed(self):
        self.assertFalse(self.reusable(tools="another bridge"))

    def test_object_changed(self):
        write(self.obj, "another object\n")
        self.assertFalse(self.reusable())

    def test_no_record(self):
        os.remove(str(self.obj) + a64.INPUT_RECORD_SUFFIX)
        self.assertFalse(self.reusable())

    def test_dependency_edited_during_compile(self):
        """a file the compiler read changed after the compile started: the object may hold the old
        text, so no record vouches for it"""
        started = time.time_ns()
        time.sleep(0.01)
        write(self.hdr, "#define A 3\n")
        a64.write_input_record(self.obj, self.cmds, self.dep, self.tools, started)
        self.assertFalse(self.reusable())

    def test_missing_dependency_not_reused(self):
        """a file the compiler read that is gone (when the record is written, and still): a fresh compile
        would fail, so the object is not reused"""
        os.remove(self.hdr)
        a64.write_input_record(self.obj, self.cmds, self.dep, self.tools, time.time_ns() - 10**9)
        self.assertFalse(self.reusable())

    def tool_dir(self, name, clang_version):
        d = Path(self.tmp.name) / name
        for tool, text in (("llc", "LLVM version 23.1.0"), ("clang", clang_version)):
            write(d / tool, "#!/bin/sh\necho '%s'\n" % text)
            os.chmod(d / tool, 0o755)
        return d

    def test_retry_tools_compiler_environment(self):
        """CPATH and the other variables clang reads change an object without changing a command (F4)"""
        bridge = Path(self.tmp.name) / "bridge"
        write(bridge, "bridge\n")
        d = self.tool_dir("llvm", "clang version 23.1.0")
        saved = os.environ.pop("CPATH", None)
        try:
            plain = a64.retry_tools(bridge, d)
            os.environ["CPATH"] = "/somewhere"
            self.assertNotEqual(plain, a64.retry_tools(bridge, d))
        finally:
            os.environ.pop("CPATH", None)
            if saved is not None:
                os.environ["CPATH"] = saved

    def test_retry_tools_clang_identity(self):
        """another clang in place of the old one, next to the same llc (F4)"""
        bridge = Path(self.tmp.name) / "bridge"
        write(bridge, "bridge\n")
        before = a64.retry_tools(bridge, self.tool_dir("llvm", "clang version 23.1.0"))
        import buildcache   # (on sys.path once retry_tools ran)
        buildcache._TOOL_IDS.clear()   # a later build: `--version` asked again
        self.assertNotEqual(before, a64.retry_tools(bridge, self.tool_dir("llvm", "clang version 23.1.1")))

    def test_dep_paths_with_spaces(self):
        spaced = Path(self.tmp.name) / "a b" / "c.h"
        write(spaced, "x\n")
        write(self.dep, "%s: %s %s\n" % (self.obj, self.src, str(spaced).replace(" ", "\\ ")))
        a64.write_input_record(self.obj, self.cmds, self.dep, self.tools)
        self.assertTrue(self.reusable())
        write(spaced, "y\n")
        self.assertFalse(self.reusable())


class NdkPin(unittest.TestCase):
    """the NDK revision the ARM64 port is tested with: one value, the default the other build scripts use"""

    def test_same_default_everywhere(self):
        for rel in ("tools/link.sh", "tools/build_decomp.py", "tools/gen_stubs.py"):
            with self.subTest(file=rel):
                self.assertIn(a64.TESTED_NDK, open(os.path.join(ROOT, rel)).read())
        self.assertIn(a64.TESTED_NDK, open(os.path.join(ROOT, "tools", "arm64", "README.md")).read())

    def test_revision_read(self):
        with tempfile.TemporaryDirectory() as t:
            write(Path(t) / "source.properties", "Pkg.Desc = Android NDK\nPkg.Revision = 30.0.14904198\n")
            self.assertEqual(a64.ndk_revision(t), "30.0.14904198")
            self.assertEqual(a64.ndk_revision(Path(t) / "missing"), None)

    def test_other_revision_warns_once(self):
        import contextlib
        import io
        with tempfile.TemporaryDirectory() as t:
            (Path(t) / "toolchains" / "llvm" / "prebuilt" / "linux-x86_64").mkdir(parents=True)
            (Path(t) / "toolchains" / "llvm" / "prebuilt" / "darwin-x86_64").mkdir(parents=True)
            saved = list(a64._NDK_WARNED)
            try:
                for rev, warns in (("30.0.14904198-beta1", False), ("29.0.1", True)):
                    del a64._NDK_WARNED[:]
                    write(Path(t) / "source.properties", "Pkg.Revision = %s\n" % rev)
                    err = io.StringIO()
                    with contextlib.redirect_stderr(err):
                        a64.ndk_toolchain(t)
                    self.assertEqual("tested with" in err.getvalue(), warns, (rev, err.getvalue()))
            finally:
                a64._NDK_WARNED[:] = saved


TOOLS = os.path.join(ROOT, "tools")


def gen_stubs_eval(code, env):
    """run `code` after `import gen_stubs` in a fresh interpreter (gen_stubs picks its folders from
    ALBW_ARCH when imported); its stdout"""
    r = subprocess.run([sys.executable, "-c", "import gen_stubs\n" + code], cwd=TOOLS,
                       env=dict(os.environ, PYTHONDONTWRITEBYTECODE="1", **env), capture_output=True, text=True)
    if r.returncode:
        raise AssertionError("gen_stubs: exit %d: %s%s" % (r.returncode, r.stdout, r.stderr))
    return r.stdout


@unittest.skipIf(os.name == "nt", "stand-in tools are shell scripts")
class LinuxSdl(unittest.TestCase):
    """--arch linux-arm64: the link (tools/arm64/link.py) and the tripwire stubs (tools/gen_stubs.py) use the
    one SDL3 pkg-config names; gen_stubs searching its own folders could read another SDL3, or none, than
    the one linked (PR #188 review F2)"""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.t = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def test_pkgconfig_selection(self):
        pc = self.t / "pkg-config"
        write(pc, '#!/bin/sh\ncase "$*" in\n'
                  '  "--cflags sdl3") echo "-I/opt/sdl/include -D_REENTRANT" ;;\n'
                  '  "--libs sdl3") echo "-L/opt/sdl/lib -lSDL3" ;;\n'
                  '  "--variable=libdir sdl3") echo "/opt/sdl/lib" ;;\n'
                  '  *) exit 1 ;;\nesac\n')
        os.chmod(pc, 0o755)
        cflags, libs, libdir = a64.sdl3_pkgconfig(str(pc))
        self.assertEqual(cflags, ["-I/opt/sdl/include", "-D_REENTRANT"])
        self.assertEqual(libs, ["-L/opt/sdl/lib", "-lSDL3"])
        self.assertEqual(libdir, "/opt/sdl/lib")

    def test_pkgconfig_prefix_with_a_space(self):
        """pkg-config prints shell words: a space in the prefix is escaped (or quoted), not a separator"""
        for libdir in ("/opt/my sdl/lib", "/opt/my\\ sdl/lib"):   # as it is; escaped (pkgconf 1.8)
            with self.subTest(libdir=libdir):
                pc = self.t / "pkg-config"
                write(pc, '#!/bin/sh\ncase "$*" in\n'
                          "  '--cflags sdl3') printf '%s\\n' '-I/opt/my\\ sdl/include -D_REENTRANT' ;;\n"
                          "  '--libs sdl3') printf '%s\\n' '-L\"/opt/my sdl/lib\" -lSDL3' ;;\n"
                          "  '--variable=libdir sdl3') printf '%s\\n' '" + libdir + "' ;;\n"
                          '  *) exit 1 ;;\nesac\n')
                os.chmod(pc, 0o755)
                self.assertEqual(a64.sdl3_pkgconfig(str(pc)),
                                 (["-I/opt/my sdl/include", "-D_REENTRANT"], ["-L/opt/my sdl/lib", "-lSDL3"],
                                  "/opt/my sdl/lib"))

    def test_pkgconfig_no_libdir(self):
        pc = self.t / "pkg-config"
        write(pc, '#!/bin/sh\necho\n')
        os.chmod(pc, 0o755)
        with self.assertRaises(RuntimeError):
            a64.sdl3_pkgconfig(str(pc))

    def test_gen_stubs_reads_the_selected_sdl(self):
        sdl = self.t / "sdl" / "lib"
        write(sdl / "libSDL3.so.0", "")
        out = gen_stubs_eval("print(gen_stubs._find('libSDL3.so.0'))",
                             {"ALBW_ARCH": "linux-arm64", "ALBW_SDL3_LIBDIR": str(sdl)})
        self.assertEqual(out.strip(), str(sdl / "libSDL3.so.0"))

    def test_gen_stubs_selected_sdl_missing(self):
        """the folder pkg-config named has no libSDL3.so.0: an error, not another SDL3 from elsewhere"""
        sdl = self.t / "empty"
        sdl.mkdir()
        r = subprocess.run([sys.executable, "-c", "import gen_stubs; gen_stubs._find('libSDL3.so.0')"], cwd=TOOLS,
                           env=dict(os.environ, ALBW_ARCH="linux-arm64", ALBW_SDL3_LIBDIR=str(sdl)),
                           capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn(str(sdl), r.stderr)

    def test_other_arches_ignore_the_variable(self):
        """ALBW_SDL3_LIBDIR is the Linux ARM64 link's: the x86 build keeps its own search (build/deps first)"""
        sdl = self.t / "sdl"
        write(sdl / "libSDL3.so.0", "")
        out = gen_stubs_eval("print(repr(gen_stubs._sdl_dirs()))", {"ALBW_ARCH": "", "ALBW_SDL3_LIBDIR": str(sdl)})
        self.assertNotIn(str(sdl), out)

    def test_link_py_passes_its_selection(self):
        """link.py takes its SDL3 flags and folder from sdl3_pkgconfig, links against that folder first and
        hands it to gen_stubs.py"""
        text = (Path(ROOT) / "tools" / "arm64" / "link.py").read_text()
        for line in ("SDL_CFLAGS, SDL_LIBS, SDL_LIBDIR = sdl3_pkgconfig()",
                     "os.environ['ALBW_SDL3_LIBDIR'] = SDL_LIBDIR", "'-L', SDL_LIBDIR, *SDL_LIBS"):
            self.assertTrue(line in text, "link.py: no %r" % line)
        self.assertFalse("['pkg-config'" in text, "link.py runs pkg-config itself")


class LinuxSysroot(unittest.TestCase):
    """--arch linux-arm64: the ARM32 frontend reads an armv7 hard-float glibc sysroot (ALBW_ARMV7_SYSROOT),
    never the NDK's headers or Android macros; android-arm64 keeps the NDK's (PR #188 review F4)"""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.t = Path(self.tmp.name)
        self.saved = os.environ.pop("ALBW_ARMV7_SYSROOT", None)
        self.sysroot = self.t / "armv7"
        write(self.sysroot / "usr" / "include" / "gnu" / "stubs-hard.h", "\n")

    def tearDown(self):
        os.environ.pop("ALBW_ARMV7_SYSROOT", None)
        if self.saved is not None:
            os.environ["ALBW_ARMV7_SYSROOT"] = self.saved
        self.tmp.cleanup()

    def test_sysroot_selected(self):
        os.environ["ALBW_ARMV7_SYSROOT"] = str(self.sysroot)
        self.assertEqual(a64.frontend_sysroot(None), ["--sysroot=" + str(self.sysroot.resolve())])

    def test_sysroot_missing(self):
        with self.assertRaises(RuntimeError):
            a64.frontend_sysroot(None)

    def test_sysroot_not_hard_float_glibc(self):
        """a folder without gnu/stubs-hard.h (no sysroot, a soft-float or an AArch64 one) is refused"""
        other = self.t / "aarch64"
        write(other / "usr" / "include" / "gnu" / "stubs-lp64.h", "\n")
        os.environ["ALBW_ARMV7_SYSROOT"] = str(other)
        with self.assertRaises(RuntimeError):
            a64.frontend_sysroot(None)

    def front(self, ndk):
        cmds, _ = a64.game_commands(self.t / "src.c", self.t / "obj" / "src.o", ndk, self.t / "llvm", self.t / "bridge")
        return cmds[0]

    def test_linux_frontend(self):
        os.environ["ALBW_ARMV7_SYSROOT"] = str(self.sysroot)
        cmd = self.front(None)
        self.assertIn("--target=armv7a-linux-gnueabihf", cmd)
        self.assertIn("--sysroot=" + str(self.sysroot.resolve()), cmd)
        self.assertEqual([f for f in cmd if "ANDROID" in f or "androideabi" in f], [])

    def test_android_frontend_unchanged(self):
        ndk = self.t / "ndk"
        (ndk / "toolchains" / "llvm" / "prebuilt" / "linux-x86_64").mkdir(parents=True)
        (ndk / "toolchains" / "llvm" / "prebuilt" / "darwin-x86_64").mkdir(parents=True)
        write(ndk / "source.properties", "Pkg.Revision = %s\n" % a64.TESTED_NDK)
        os.environ["ALBW_ARMV7_SYSROOT"] = str(self.sysroot)   # not read for Android
        cmd = self.front(ndk)
        tc = a64.ndk_toolchain(ndk)
        self.assertEqual(cmd[1:8], ["--target=armv7a-linux-gnueabihf", "--sysroot=" + str(tc / "sysroot"),
                                    "-isystem", str(tc / "sysroot" / "usr" / "include" / "arm-linux-androideabi"),
                                    "-D__ANDROID__", "-D__ANDROID_API__=24", "-D__ANDROID_MIN_SDK_VERSION__=24"])

    def test_build_decomp_flags(self):
        """build_decomp.py --arch linux-arm64: the ARM flags, position-independent, emulated TLS, no Android"""
        sys.path.insert(0, TOOLS)
        try:
            import build_decomp as bd
        finally:
            sys.path.remove(TOOLS)
        self.assertEqual(bd.LINUX_ARM64_FLAGS[:len(bd.ARM_FLAGS)], bd.ARM_FLAGS)
        self.assertIn("-fPIC", bd.LINUX_ARM64_FLAGS)
        self.assertIn("-femulated-tls", bd.LINUX_ARM64_FLAGS)
        self.assertEqual([f for f in bd.LINUX_ARM64_FLAGS if "ANDROID" in f or "sysroot" in f], [])
        text = (Path(TOOLS) / "build_decomp.py").read_text()
        self.assertTrue("FPFLAGS = LINUX_ARM64_FLAGS + frontend_sysroot(None)" in text,
                        "build_decomp.py: --arch linux-arm64 does not take the frontend's sysroot")


BRIDGE_SOURCE = Path(ROOT) / "tools" / "arm64" / "layout_bridge.cpp"


def bridge_names(table):
    """the names in one of layout_bridge.cpp's HOST_POINTER_* tables"""
    m = re.search(r"\b%s\[\] = \{(.*?)\};" % table, BRIDGE_SOURCE.read_text(), re.S)
    if not m:
        raise AssertionError("layout_bridge.cpp: no table %s" % table)
    return re.findall(r'"(\w+)"', m.group(1))


def code_only(text):
    """C text without its comments and the contents of its string and character literals"""
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'',
                  lambda m: '""' if m.group(0)[0] in "\"'" else " ", text, flags=re.S)


def host_pointer_uses(text):
    """the C library names in a game source that would leave a host pointer in 32 bits: what
    layout_bridge.cpp refuses, less what compile.py GAME_SHIMS replaces, and the spellings the C library's
    headers turn into such a function (errno; ctype.h's tests, tables behind __ctype_b_loc on glibc)"""
    names = set(bridge_names("HOST_POINTER_FUNCTIONS")) - set(a64.GAME_SHIMS)
    code = code_only(text)
    found = [n for n in re.findall(r"\b([A-Za-z_]\w*)\s*\(", code) if n in names]
    found += re.findall(r"\b(?:errno|%s)\b" % "|".join(bridge_names("HOST_POINTER_GLOBALS")), code)
    found += re.findall(r"#\s*include\s*<(ctype\.h)>", code)
    found += [m.group(1) for m in re.finditer(r"\b(strto(?:l|ul|ll|ull|f|d|ld))\s*\([^,;]*,\s*([^,)]*)", code)
              if m.group(2).strip() not in ("NULL", "0")]
    return found


class HostPointers(unittest.TestCase):
    """The game-layout sources (link.py GAME_DIRS) keep a pointer in 32 bits, a C library function gives a
    64-bit one: none may be used there (PR #188 review G1: getenv, a crash with ALBW_FS_LOG=1). The ARM64
    compile refuses them (layout_bridge.cpp); no CI job runs it, so the sources are read here."""

    def game_sources(self):
        text = (Path(ROOT) / "tools" / "arm64" / "link.py").read_text()
        dirs = re.findall(r"'(\w+)'", re.search(r"^GAME_DIRS = \((.*?)\)", text, re.M | re.S).group(1))
        self.assertIn("compilefix", dirs)
        # compiled natively (64-bit pointers), not through the bridge
        native = re.findall(r"'(native/[\w/]+\.c)'", re.search(r"native_varargs = \{(.*?)\}", text, re.S).group(1))
        self.assertTrue(native)
        self.assertEqual([n for n in native if not (Path(ROOT) / n).is_file()], [])
        return [p for d in dirs for ext in ("*.c", "*.h") for p in sorted((Path(ROOT) / "native" / d).glob(ext))
                if p.relative_to(ROOT).as_posix() not in native]

    def test_natively_compiled_overrides_exempt(self):
        """link.py's native_varargs files keep 64-bit pointers: a host pointer there is no fault"""
        names = {p.name for p in self.game_sources()}
        self.assertNotIn("crt_thumb.c", names)
        self.assertIn("func_003C854C.c", names)

    def test_game_sources(self):
        sources = self.game_sources()
        self.assertGreater(len(sources), 3000)
        bad = ["%s: %s" % (p.relative_to(ROOT), ", ".join(sorted(set(uses))))
               for p in sources for uses in [host_pointer_uses(p.read_text(errors="replace"))] if uses]
        self.assertEqual(bad, [], "host pointers in 32-bit game code (tools/arm64/README.md, Host pointers)")

    def test_scan(self):
        for text, want in (("FILE *f = fopen(p, m);", ["fopen"]), ("char *s = strerror (errno);", ["strerror", "errno"]),
                           ("fputs(s, stdout);", ["stdout"]), ("#include <ctype.h>\n", ["ctype.h"]),
                           ("n = strtoul(e, &end, 16);", ["strtoul"]), ("n = strtoul(e, NULL, 16);", []),
                           ('puts("malloc(1)"); /* fopen(x) */ // errno\n', []), ("char *e = getenv(n);", []),
                           ("o->malloc_size = x; my_malloc(3);", [])):
            with self.subTest(text=text):
                self.assertEqual(host_pointer_uses(text), want)


def host_tool(name):
    return shutil.which(name)


@unittest.skipIf(os.name == "nt" or not (host_tool("clang") and host_tool("llvm-ar") and host_tool("llvm-nm")),
                 "needs clang, llvm-ar and llvm-nm on PATH")
class LinuxStubs(unittest.TestCase):
    """ALBW_ARCH=linux-arm64 gen_stubs.py: what the system provides is never stubbed: the C library, SDL3
    from the folder link.py chose, the compiler runtime archive (libgcc.a: the outline atomics __aarch64_*),
    the lld section bounds; a game function nobody defines still is (PR #188 review F4). Host-built
    stand-in libraries, a stand-in clang for --print-libgcc-file-name."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        t = self.t = Path(self.tmp.name)
        clang = host_tool("clang")

        def shared(path, body):
            src = t / (path.name + ".c")
            write(src, body)
            path.parent.mkdir(parents=True, exist_ok=True)
            subprocess.run([clang, "-shared", "-fPIC", "-nostdlib", str(src), "-o", str(path)], check=True)

        self.lib = t / "lib"
        shared(self.lib / "libc.so.6", "int fake_libc_fn(void) { return 0; }\n")
        shared(self.lib / "libm.so.6", "int fake_libm_fn(void) { return 0; }\n")
        shared(self.lib / "libz.so.1", "int fake_zlib_fn(void) { return 0; }\n")
        # glibc before 2.34: threads and dlopen in their own libraries
        shared(self.lib / "libpthread.so.0", "int fake_pthread_fn(void) { return 0; }\n")
        shared(self.lib / "libdl.so.2", "int fake_dl_fn(void) { return 0; }\n")
        # an SDL3 in the default folders that is not the one pkg-config chose
        shared(self.lib / "libSDL3.so.0", "int decoy_sdl_fn(void) { return 0; }\n")
        self.sdl = t / "sdl"
        shared(self.sdl / "libSDL3.so.0", "int SDL_Init(int f) { return f; }\n")
        rt = t / "rt"
        write(rt / "atomics.c", "int __aarch64_cas4_acq_rel(int a) { return a; }\n")
        subprocess.run([clang, "-c", str(rt / "atomics.c"), "-o", str(rt / "atomics.o")], check=True)
        subprocess.run([host_tool("llvm-ar"), "rc", str(rt / "libgcc.a"), str(rt / "atomics.o")], check=True)
        self.bin = t / "bin"
        write(self.bin / "clang", '#!/bin/sh\n[ "$1" = --print-libgcc-file-name ] && echo "%s" && exit 0\nexit 1\n'
              % (rt / "libgcc.a"))
        os.chmod(self.bin / "clang", 0o755)
        # a game object that calls all of them, a decoy and a missing game function
        write(t / "game.c", "\n".join("extern int %s(void);" % f for f in self.CALLED)
              + "\nextern char __start_albw_layout_fixups[];\n"
              + "int game(void) { return %s + (int)(long)__start_albw_layout_fixups; }\n"
              % " + ".join("%s()" % f for f in self.CALLED))
        self.obj = t / "game.o"
        subprocess.run([clang, "-c", str(t / "game.c"), "-o", str(self.obj)], check=True)

    CALLED = ("fake_libc_fn", "fake_libm_fn", "fake_zlib_fn", "fake_pthread_fn", "fake_dl_fn", "SDL_Init", "__aarch64_cas4_acq_rel",
              "decoy_sdl_fn", "func_00123456")

    def tearDown(self):
        self.tmp.cleanup()

    def stubs(self, **env):
        code = ("import sys\ngen_stubs._DIRS = [%r]\nsys.argv = ['gen_stubs.py', %r]\ngen_stubs.main()\n"
                % (str(self.lib), str(self.obj)))
        return gen_stubs_eval(code, dict({"ALBW_ARCH": "linux-arm64", "ALBW_SDL3_LIBDIR": str(self.sdl),
                                          "PATH": str(self.bin) + os.pathsep + os.environ["PATH"]}, **env))

    def stubbed(self, text):
        return set(re.findall(r'__asm__\("([^"]+)"\)', text))

    def test_system_names_not_stubbed(self):
        got = self.stubbed(self.stubs())
        for name in ("fake_libc_fn", "fake_libm_fn", "fake_zlib_fn", "SDL_Init", "__aarch64_cas4_acq_rel",
                     "__start_albw_layout_fixups"):
            self.assertNotIn(name, got)
        self.assertIn("func_00123456", got)

    def test_threads_and_dl_in_their_own_libraries(self):
        """glibc before 2.34 has pthread_* in libpthread.so.0 and dl* in libdl.so.2: a stub would shadow them
        and end the game at its first thread (PR #188 review G2); a glibc without the two files works too"""
        self.assertEqual({"fake_pthread_fn", "fake_dl_fn"} & self.stubbed(self.stubs()), set())
        os.remove(self.lib / "libpthread.so.0")
        os.remove(self.lib / "libdl.so.2")
        got = self.stubbed(self.stubs())
        self.assertLessEqual({"fake_pthread_fn", "fake_dl_fn"}, got)
        self.assertNotIn("fake_libc_fn", got)

    def test_link_py_links_threads(self):
        """link.py links them: -pthread (libpthread.so.0) and -ldl, nothing more on glibc 2.34 and later"""
        text = (Path(ROOT) / "tools" / "arm64" / "link.py").read_text()
        self.assertTrue("'-lz', '-ldl', '-pthread', '-rdynamic'" in text, "link.py: no -ldl -pthread in the Linux link")

    def test_other_arches_read_the_same_libraries(self):
        """the x86 build reads what it read before"""
        out = gen_stubs_eval("gen_stubs._find = lambda n: n\nprint(gen_stubs._system_libs())", {"ALBW_ARCH": ""})
        self.assertEqual(out.strip(), "['libc.so.6', 'libm.so.6', 'libSDL3.so.0', 'libz.so.1']")

    def test_sdl_from_the_chosen_folder_only(self):
        """the decoy SDL3 in the default folders provides nothing: its function is stubbed"""
        self.assertIn("decoy_sdl_fn", self.stubbed(self.stubs()))

    def test_default_folders(self):
        out = gen_stubs_eval("print('\\n'.join(gen_stubs._DIRS))", {"ALBW_ARCH": "linux-arm64"})
        self.assertEqual(out.split(), ["/usr/lib", "/usr/lib/aarch64-linux-gnu", "/lib/aarch64-linux-gnu", "/usr/lib64"])


def exe_layout():
    sys.path.insert(0, os.path.join(ROOT, "tools", "arm64"))
    import exe_layout as m   # noqa: E402  (tools/arm64/exe_layout.py)
    return m


LAYOUT_H = Path(ROOT) / "native" / "runtime" / "arm64_layout.h"
READELF = """
Elf file type is EXEC (Executable file)
Entry point 0x66001000
There are 4 program headers, starting at offset 64

Program Headers:
  Type           Offset   VirtAddr           PhysAddr           FileSiz  MemSiz   Flg Align
  PHDR           0x000040 0x0000000066000040 0x0000000066000040 0x0000e0 0x0000e0 R   0x8
  LOAD           0x000000 0x0000000066000000 0x0000000066000000 0x000120 0x000120 R   0x10000
  LOAD           0x000120 0x%016x 0x%016x 0x000010 0x%06x R E 0x10000
  GNU_STACK      0x000000 0x0000000000000000 0x0000000000000000 0x000000 0x000000 RW  0x0
"""


class LinuxExeLayout(unittest.TestCase):
    """tools/arm64/link.py, --arch linux-arm64: after the link, every LOAD segment of build/arm64-linux/albw
    lies in runtime/arm64_layout.h's game range, below 2 GiB, as build_apk.sh checks libmain.so (game code
    keeps addresses in 32-bit words; PR #188 review F5). Synthetic readelf listings, and small AArch64
    executables when clang, ld.lld and llvm-readelf can make them."""

    def setUp(self):
        self.m = exe_layout()
        self.base, self.span = self.m.game_range(LAYOUT_H.read_text())

    def problems(self, vaddr, memsz):
        return self.m.check(self.m.load_segments(READELF % (vaddr, vaddr, memsz)), self.base, self.span)

    def test_game_range_read(self):
        self.assertEqual((self.base, self.span), (0x66000000, 0x04000000))
        self.assertLessEqual(self.base + self.span, self.m.LIMIT)

    def test_segments_read(self):
        self.assertEqual(self.m.load_segments(READELF % (0x66010000, 0x66010000, 0x20)),
                         [(0x66000000, 0x120), (0x66010000, 0x20)])

    def test_inside_accepted(self):
        self.assertEqual(self.problems(0x66010000, 0x10), [])
        self.assertEqual(self.problems(0x69FFFFF0, 0x10), [], "ending exactly at the range's end")

    def test_past_the_range_refused(self):
        self.assertTrue(self.problems(0x69FFFFF0, 0x20))

    def test_above_2gib_refused(self):
        self.assertTrue(self.problems(0x80000000, 0x10))
        # whatever the header says: a layout whose range reaches past 2 GiB is refused too
        self.assertTrue(self.m.check([(0x7FFF0000, 0x20000)], 0x7FFF0000, 0x10000000))
        # ... even while the executable itself still ends below it
        self.assertEqual(len(self.m.check([(0x7FFF0000, 0x10)], 0x7FFF0000, 0x10000000)), 1)

    def test_below_the_range_refused(self):
        self.assertTrue(self.problems(0x60000000, 0x10))

    def test_no_load_segment_refused(self):
        self.assertTrue(self.m.check([], self.base, self.span))

    def test_link_py_checks_the_executable(self):
        text = (Path(ROOT) / "tools" / "arm64" / "link.py").read_text()
        self.assertTrue("exe_layout.check_executable(LLVM / 'llvm-readelf', out, layout)" in text,
                        "link.py does not check the Linux executable's layout")


def aarch64_exe_tools():
    for t in ("clang", "ld.lld", "llvm-readelf"):
        if not host_tool(t):
            return "no %s" % t
    return None


@unittest.skipIf(os.name == "nt" or aarch64_exe_tools(), "AArch64 executables: %s" % aarch64_exe_tools())
class LinuxExeLayoutElf(unittest.TestCase):
    """the same check on real (tiny, freestanding) AArch64 executables linked as link.py links the game"""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.t = Path(self.tmp.name)
        write(self.t / "exe.c", "#ifdef BIG\nchar big[0x04000000];\n#endif\n"
                                "int data = 1;\nint start(void) { return data; }\n")

    def tearDown(self):
        self.tmp.cleanup()

    def exe(self, name, base, *flags):
        out = self.t / name
        subprocess.run([host_tool("clang"), "--target=aarch64-linux-gnu", "-ffreestanding", "-nostdlib", "-static",
                        "-no-pie", "-fuse-ld=lld", "-O1", "-Wl,--image-base=%#x" % base, "-Wl,-e,start", *flags,
                        str(self.t / "exe.c"), "-o", str(out)], check=True)
        return out

    def run_check(self, exe):
        return subprocess.run([sys.executable, os.path.join(ROOT, "tools", "arm64", "exe_layout.py"),
                               host_tool("llvm-readelf"), str(exe), str(LAYOUT_H)], capture_output=True, text=True)

    def test_at_the_game_base(self):
        r = self.run_check(self.exe("ok", 0x66000000))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("fits the game range", r.stdout)

    def test_too_big(self):
        r = self.run_check(self.exe("big", 0x66000000, "-DBIG"))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("game range", r.stderr)

    def test_above_2gib(self):
        r = self.run_check(self.exe("high", 0x90000000))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("2 GiB", r.stderr)


GOLDEN = Path(ROOT) / "tools" / "arm64" / "tests" / "golden"
# the ARM32 frontend flags of tools/arm64/compile.py game_commands, minus the NDK sysroot (the golden
# sources include only clang's own headers)
FRONT = ["--target=armv7a-linux-gnueabihf", "-S", "-emit-llvm", "-O1", "-g0", "-w", "-fPIC",
         "-ffunction-sections", "-fdata-sections", "-fno-common", "-fno-strict-aliasing", "-fwrapv",
         "-ftrivial-auto-var-init=zero", "-ffp-contract=off", "-fsigned-char", "-march=armv8-a",
         "-mfpu=neon-fp-armv8", "-mfloat-abi=hard"]
LLC = ["-relocation-model=pic", "-filetype=asm", "--function-sections", "--data-sections", "--emulated-tls"]
REJECTED = {"va_start": "va_start", "va_copy": "va_copy", "va_arg": "va_arg"}


def pinned_llvm():
    """(bin dir, None) of the pinned LLVM with development headers, or (None, why not)."""
    cand = os.environ.get("ALBW_LLVM_BIN") or "/usr/lib/llvm-%s/bin" % PIN
    b = Path(cand)
    cfg = b / "llvm-config"
    if not cfg.exists():
        return None, "no %s (LLVM %s, tools/llvm_version)" % (cfg, PIN)
    try:
        ver = subprocess.check_output([str(cfg), "--version"], text=True).strip()
        inc = Path(subprocess.check_output([str(cfg), "--includedir"], text=True).strip())
    except (OSError, subprocess.CalledProcessError) as e:
        return None, "%s failed: %s" % (cfg, e)
    if ver.split(".")[0] != PIN:
        return None, "%s is LLVM %s, the pin is %s" % (cfg, ver, PIN)
    if not (inc / "llvm" / "IR" / "Module.h").exists():
        return None, "LLVM %s development headers missing (%s)" % (PIN, inc)
    for t in ("clang", "clang++", "llc"):
        if not (b / t).exists():
            return None, "no %s in %s" % (t, b)
    return b, None


LLVM_BIN, NO_LLVM = pinned_llvm() if os.name != "nt" else (None, "Windows host")


def normalize(text):
    """bridge output without the lines that name the input path"""
    return "".join(l for l in text.splitlines(True)
                   if not l.startswith("; ModuleID") and not l.startswith("source_filename"))


def bridge_exe():
    return a64.build_bridge(LLVM_BIN, Path(ROOT) / "build" / "arm64-tools")


def golden_inputs():
    return sorted(p for p in GOLDEN.glob("*.ll") if not p.name.endswith(".expected.ll"))


@unittest.skipIf(LLVM_BIN is None, "golden IR skipped: %s" % NO_LLVM)
class Golden(unittest.TestCase):
    """The bridge's output for tiny modules, pinned: an LLVM bump or a bridge change that alters what it
    makes shows here as a diff (review it, then --regen). Game-layout variadic definitions are refused."""

    @classmethod
    def setUpClass(cls):
        cls.bridge = bridge_exe()
        cls.tmp = tempfile.TemporaryDirectory()

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def lower(self, src):
        out = Path(self.tmp.name) / (src.stem + ".out.ll")
        r = subprocess.run([str(self.bridge), str(src), str(out)], capture_output=True, text=True)
        return r, out

    def test_inputs_present(self):
        names = {p.stem for p in golden_inputs()}
        self.assertIn("layout", names)
        self.assertTrue(set(REJECTED) <= names, names)

    def test_layout_ir(self):
        src = GOLDEN / "layout.ll"
        r, out = self.lower(src)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(normalize(out.read_text()), (GOLDEN / "layout.expected.ll").read_text())

    def test_layout_asm(self):
        r, out = self.lower(GOLDEN / "layout.ll")
        self.assertEqual(r.returncode, 0, r.stderr)
        asm = Path(self.tmp.name) / "layout.s"
        subprocess.run([str(LLVM_BIN / "llc"), *LLC, str(out), "-o", str(asm)], check=True)
        self.assertEqual(normalize_asm(asm.read_text()), (GOLDEN / "layout.expected.s").read_text())

    def test_variadics_refused(self):
        for name, what in REJECTED.items():
            with self.subTest(name=name):
                r, out = self.lower(GOLDEN / (name + ".ll"))
                self.assertNotEqual(r.returncode, 0, "%s.ll was lowered" % name)
                self.assertIn("unsupported variadic", r.stderr)
                self.assertIn(what, r.stderr)

    def refusals(self, body):
        """the bridge's exit code and messages for a module of game code"""
        src = Path(self.tmp.name) / "host.ll"
        write(src, 'target datalayout = "e-m:e-p:32:32-Fi8-i64:64-v128:64:128-a:0:32-n32-S64"\n'
                   'target triple = "armv7a-unknown-linux-gnueabihf"\n' + body)
        r, _ = self.lower(src)
        return r.returncode, re.findall(r"unsupported host pointer: (\w+)", r.stderr), r.stderr

    def test_host_pointers_refused(self):
        """every C library function in the bridge's list, and stdout: a host pointer in 32 bits (review G1)"""
        names = bridge_names("HOST_POINTER_FUNCTIONS")
        self.assertIn("getenv", names)
        body = "".join("declare ptr @%s()\n" % n for n in names) + "@stdout = external global ptr\n"
        body += "define void @game() {\n" + "".join("  call ptr @%s()\n" % n for n in names)
        body += "  %f = load ptr, ptr @stdout\n  ret void\n}\n"
        code, refused, err = self.refusals(body)
        self.assertNotEqual(code, 0)
        self.assertEqual(sorted(refused), sorted(names + ["stdout"]), err)

    def test_end_pointer(self):
        """strtoul(s, &end, 16) stores 8 bytes over the game's four-byte `end`; a null end is fine"""
        body = ("declare i32 @%s(ptr, ptr, i32)\ndefine i32 @game(ptr %%s, ptr %%end) {\n"
                "  %%n = call i32 @%s(ptr %%s, ptr %s, i32 16)\n  ret i32 %%n\n}\n")
        for name in ("strtoul", "__isoc23_strtoul"):
            self.assertEqual(self.refusals(body % (name, name, "null"))[:2], (0, []))
            self.assertEqual(self.refusals(body % (name, name, "%end"))[1], [name])

    def test_safe_calls_lowered(self):
        """functions that return into an argument, and a game function with a C library name, are not refused"""
        code, refused, err = self.refusals(
            "declare ptr @memchr(ptr, i32, i32)\ndefine ptr @malloc(i32 %n) {\n  ret ptr null\n}\n"
            "define ptr @game(ptr %p) {\n  %q = call ptr @malloc(i32 4)\n"
            "  %r = call ptr @memchr(ptr %p, i32 0, i32 4)\n  ret ptr %r\n}\n")
        self.assertEqual((code, refused), (0, []), err)


def x86_64_linux():
    return sys.platform.startswith("linux") and os.uname().machine == "x86_64"


@unittest.skipIf(LLVM_BIN is None or not x86_64_linux(), "needs x86-64 Linux and the pinned LLVM: %s" % NO_LLVM)
class GameGetenv(unittest.TestCase):
    """What a game-layout source reads through getenv, run: the ARM32 frontend and the layout bridge as the
    build uses them (compile.py game_commands), the lowered module then compiled for this x86-64 host,
    whose address space 271 is the same zero-extended four-byte pointer (PR #188 review G1)."""

    GAME = """char *getenv(const char *); int atoi(const char *); int strcmp(const char *, const char *);
int game_flag(void) { const char *e = getenv("ALBW_FS_LOG"); return e && *e == '1'; }
int game_margin(void) { const char *e = getenv("ALBW_CULL_MARGIN"); return e && *e ? atoi(e) : 15; }
int game_player(void) { const char *e = getenv("ALBW_STATE_TRACE"); return e && e[0] == 'p' && !strcmp(e, "player"); }
int game_unset(void) { return getenv("ALBW_NOT_SET_ANYWHERE") == 0; }
"""
    HOST_LAYOUT = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"

    def test_values(self):
        with tempfile.TemporaryDirectory() as tmp:
            t = Path(tmp)
            write(t / "armv7" / "usr" / "include" / "gnu" / "stubs-hard.h", "\n")
            write(t / "game.c", self.GAME)
            saved = os.environ.get("ALBW_ARMV7_SYSROOT")
            os.environ["ALBW_ARMV7_SYSROOT"] = str(t / "armv7")
            try:
                commands, (_, lowered) = a64.game_commands(t / "game.c", t / "game.o", None, LLVM_BIN, bridge_exe())
            finally:
                os.environ.pop("ALBW_ARMV7_SYSROOT")
                if saved is not None:
                    os.environ["ALBW_ARMV7_SYSROOT"] = saved
            for command in commands[:2]:
                r = subprocess.run(command, capture_output=True, text=True)
                self.assertEqual(r.returncode, 0, r.stderr)
            text = re.sub(r'^target triple = .*$', 'target triple = "x86_64-unknown-linux-gnu"',
                          lowered.read_text(), flags=re.M)
            text = re.sub(r'^target datalayout = .*$', 'target datalayout = "%s"' % self.HOST_LAYOUT, text, flags=re.M)
            write(t / "host.ll", text)
            clang = str(LLVM_BIN / "clang")
            subprocess.run([str(LLVM_BIN / "llc"), "-relocation-model=static", "-filetype=obj", str(t / "host.ll"),
                            "-o", str(t / "game.o")], check=True)
            arm64 = Path(ROOT) / "tools" / "arm64"
            subprocess.run([clang, "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-no-pie", "-pthread",
                            "-DGAME_ENV_POOL=256", str(arm64 / "tests" / "game_env_test.c"), str(arm64 / "game_env.c"),
                            str(t / "game.o"), "-o", str(t / "test")], check=True)
            r = subprocess.run([str(t / "test")], capture_output=True, text=True,
                               env=dict(os.environ, ALBW_FS_LOG="1", ALBW_CULL_MARGIN="37", ALBW_STATE_TRACE="player"))
            self.assertEqual(r.returncode, 0, "exit %d: %s" % (r.returncode, r.stderr))
            self.assertEqual(r.stderr.count("TEST_LONG: no room"), 1, r.stderr)


def normalize_asm(text):
    """llc output without the file name it names"""
    return "".join(l for l in text.splitlines(True) if not l.lstrip().startswith(".file"))


def regen():
    if LLVM_BIN is None:
        sys.exit("cannot regenerate: %s" % NO_LLVM)
    for c in sorted(GOLDEN.glob("*.c")):
        subprocess.run([str(LLVM_BIN / "clang"), *FRONT, c.name, "-o", c.stem + ".ll"], check=True, cwd=GOLDEN)
    bridge = bridge_exe()
    with tempfile.TemporaryDirectory() as t:
        out = Path(t) / "layout.out.ll"
        subprocess.run([str(bridge), str(GOLDEN / "layout.ll"), str(out)], check=True)
        (GOLDEN / "layout.expected.ll").write_text(normalize(out.read_text()))
        asm = Path(t) / "layout.s"
        subprocess.run([str(LLVM_BIN / "llc"), *LLC, str(out), "-o", str(asm)], check=True)
        (GOLDEN / "layout.expected.s").write_text(normalize_asm(asm.read_text()))
    print("regenerated %s (review the diff)" % GOLDEN)


if __name__ == "__main__":
    if "--regen" in sys.argv:
        regen()
    else:
        unittest.main(verbosity=2)
