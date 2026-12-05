#!/usr/bin/env python3
"""Resolve an ALBW_PROFILE sample file to functions. Both captures share one format: the Linux build's
(native/runtime/prof.c, SIGPROF every 1 ms of CPU time) and the Windows loader's (windows/loader.c, a
thread that samples the game's threads' EIP ~1000 times a second).

usage: tools/prof_report.py <profile file> [binary (default build/albw)] [top N (default 40)]
                            [--loader-exe build/win/ALBW.exe] [--nm NM]
  binary         the game program that ran: build/albw on Linux, build/win/albw for a Windows capture
  --loader-exe   ALBW.exe of a Windows capture: names its "+offset" samples (MinGW nm symbols)
  --nm           nm for the game program (default: nm)
Prints samples per function (self time) with the share of all samples and of in-executable ones, the
split by region (decompiled game code func_XXXXXXXX / native port code / loader / SDL / GL driver /
system), the libraries outside the executable and, for a Windows capture, the sampled threads.

File format:
  # samples <total> in_text <n> outside <n> frames <n> [<key> <value> ...]   (first line)
  <hex address> <count>                          16-byte bucket of the executable's text segment
  @ <library> <symbol | +hex offset> <count>     outside samples (the last 65536); the library may
                                                 contain spaces (Windows paths), the offset is from its base
  # thread <id> <role> <samples> <idle>          Windows: per thread (role main / pthread / audio / other)
"""
import argparse, bisect, re, shutil, struct, subprocess, sys

GAME_RE = re.compile(r"^func_[0-9A-Fa-f]{8}$")   # decompiled 3DS functions (decomp/src/**/func_XXXXXXXX.c)


def parse_profile(path):
    """-> dict(header=str, info={key: value}, buckets=[(addr, count)], outside=[(lib, sym, count)],
    threads=[(tid, role, samples, idle)])"""
    hdr, info, buckets, outside, threads = "", {}, [], [], []
    with open(path) as fh:
        for lineno, line in enumerate(fh, 1):
            line = line.rstrip("\r\n")
            if not line.strip():
                continue
            if line.startswith("# thread "):
                f = line.split()
                if len(f) < 5:
                    sys.exit("%s:%d: malformed '# thread' line: %r" % (path, lineno, line))
                try:
                    samples = int(f[4])
                    idle = int(f[5]) if len(f) > 5 else 0
                except ValueError:
                    sys.exit("%s:%d: invalid '# thread' numbers: %r" % (path, lineno, line))
                threads.append((f[2], f[3], samples, idle))
            elif line.startswith("#"):
                if line.startswith("# samples") or not hdr:
                    hdr = line.strip()
                    f = hdr.split()[1:]
                    info = {f[i]: f[i + 1] for i in range(0, len(f) - 1, 2)}
            elif line.startswith("@ "):
                parts = line[2:].rsplit(None, 1)
                if len(parts) != 2 or not parts[0].strip():
                    sys.exit("%s:%d: malformed '@' line: %r" % (path, lineno, line))
                body, c = parts
                try:
                    cnt = int(c)
                except ValueError:
                    sys.exit("%s:%d: invalid sample count in '@' line: %r" % (path, lineno, line))
                lib, sym = body.rsplit(None, 1) if len(body.split()) > 1 else (body, "?")
                outside.append((lib, sym, cnt))
            else:
                f = line.split()
                if len(f) != 2:
                    sys.exit("%s:%d: expected '<hex> <count>': %r" % (path, lineno, line))
                try:
                    addr, cnt = int(f[0], 16), int(f[1])
                except ValueError:
                    sys.exit("%s:%d: invalid bucket entry: %r" % (path, lineno, line))
                buckets.append((addr, cnt))
    return dict(header=hdr, info=info, buckets=buckets, outside=outside, threads=threads)


def nm_symbols(nm, binary):
    """sorted [(address, name)] of a binary's code symbols"""
    try:
        res = subprocess.run([nm, "-n", "-C", binary], capture_output=True, text=True)
    except OSError as e:
        sys.exit("cannot run %s: %s" % (nm, e))
    if res.returncode != 0:
        msg = res.stderr.strip() or ("exit %d" % res.returncode)
        sys.exit("%s %s failed: %s" % (nm, binary, msg))
    syms = []
    for line in res.stdout.splitlines():
        parts = line.split(" ", 2)
        if len(parts) == 3 and parts[0] and parts[1] in "TtWw":
            syms.append((int(parts[0], 16), parts[2]))
    return syms


def pe_image_base(path):
    """the preferred image base in a PE file's optional header (nm's addresses are relative to it)"""
    try:
        with open(path, "rb") as fh:
            dos = fh.read(0x40)
            if len(dos) < 0x40 or dos[:2] != b"MZ":
                sys.exit("%s: not a valid PE file (missing MZ header)" % path)
            off = struct.unpack_from("<I", dos, 0x3C)[0]
            fh.seek(off)
            pe = fh.read(64)
    except OSError as e:
        sys.exit("cannot read %s: %s" % (path, e))
    if len(pe) < 24 + 32 or pe[:4] != b"PE\x00\x00":
        sys.exit("%s: not a valid PE file (bad PE header at %#x)" % (path, off))
    magic = struct.unpack_from("<H", pe, 24)[0]
    if magic == 0x10B:
        return struct.unpack_from("<I", pe, 24 + 28)[0]
    if magic == 0x20B:
        return struct.unpack_from("<Q", pe, 24 + 24)[0]
    sys.exit("%s: unsupported PE optional header magic %#x" % (path, magic))


def leaf(lib):
    return lib.replace("\\", "/").rsplit("/", 1)[-1]


def lib_region(lib):
    l = leaf(lib).lower()
    if l == "albw.exe":
        return "loader (ALBW.exe)"
    if l == "albw":
        return "game program, outside its text"
    if l.startswith("sdl3") or l.startswith("libsdl3"):
        return "SDL3"
    if (l in ("opengl32.dll", "libgallium_wgl.dll", "libgl.so.1", "libglx.so.0", "libegl.so.1") or l.startswith("libgallium")
            or l.startswith("nvogl") or l.startswith("atio") or l.startswith("ig") and "icd" in l or "_dri" in l
            or l.startswith("libglx_") or l.startswith("libegl_") or l.startswith("libnvidia-gl")):
        return "OpenGL driver"
    if l == "[anonymous]" or l == "?":
        return "no module (thunks, JIT, unknown)"
    if l.endswith(".dll"):
        return "Windows system / other DLLs"
    return "system / other libraries"


def report(prof, binary, top, loader_exe=None, nm="nm", out=sys.stdout):
    p = parse_profile(prof)
    info = p["info"]
    if not p["header"]:
        sys.exit("%s: no '# samples' header (not an ALBW_PROFILE file)" % prof)
    total, intext = int(info.get("samples", 0)), int(info.get("in_text", 0))
    noutside = int(info.get("outside", 0))
    syms = nm_symbols(nm, binary)
    addrs = [a for a, _ in syms]
    per = {}
    for a, c in p["buckets"]:
        i = bisect.bisect_right(addrs, a) - 1
        name = syms[i][1] if i >= 0 else "?"
        per[name] = per.get(name, 0) + c
    # name the loader's own samples ("ALBW.exe +rva") with its MinGW symbols
    outside = p["outside"]
    if loader_exe and any(leaf(l).lower() == "albw.exe" for l, _, _ in outside):
        pe_nm = next((t for t in ("i686-w64-mingw32-nm", "llvm-nm", nm) if shutil.which(t)), nm)
        lsyms = nm_symbols(pe_nm, loader_exe)
        laddrs = [a for a, _ in lsyms]
        base = pe_image_base(loader_exe)
        named = []
        for lib, sym, c in outside:
            if leaf(lib).lower() == "albw.exe" and sym.startswith("+"):
                i = bisect.bisect_right(laddrs, base + int(sym[1:], 16)) - 1
                sym = lsyms[i][1] if i >= 0 else sym
            named.append((lib, sym, c))
        agg = {}
        for lib, sym, c in named:
            agg[(lib, sym)] = agg.get((lib, sym), 0) + c
        outside = [(l, s, c) for (l, s), c in agg.items()]

    w = out.write
    w(p["header"] + "\n")
    plat = info.get("platform", "linux (file without a platform field)")
    extra = []
    if "seconds" in info and float(info["seconds"]) > 0:
        extra.append("%.1f s, %.0f ticks/s" % (float(info["seconds"]), int(info.get("ticks", 0)) / float(info["seconds"])))
    if "idle" in info:
        extra.append("%s idle thread-ticks not sampled" % info["idle"])
    w("platform %s%s\n" % (plat, (": " + ", ".join(extra)) if extra else ""))
    w("%8s %6s %6s  %s\n" % ("samples", "%all", "%exe", "function"))
    for name, c in sorted(per.items(), key=lambda x: -x[1])[:top]:
        w("%8d %5.1f%% %5.1f%%  %s\n" % (c, 100.0 * c / max(total, 1), 100.0 * c / max(intext, 1), name))

    # regions: in-text exact; outside scaled from the ring (the last 65536) to all outside samples
    ring = sum(c for _, _, c in outside)
    scale = noutside / ring if ring else 0.0
    regions = {}
    for name, c in per.items():
        r = "game program: decompiled game code (func_XXXXXXXX)" if GAME_RE.match(name) else "game program: native port code"
        regions[r] = regions.get(r, 0) + c
    for lib, _, c in outside:
        r = lib_region(lib)
        regions[r] = regions.get(r, 0) + c * scale
    w("\nby region%s:\n" % (" (outside the text: estimated from the last %d of %d samples)" % (ring, noutside) if ring and ring != noutside else ""))
    for r, c in sorted(regions.items(), key=lambda x: -x[1]):
        w("%8d %5.1f%%  %s\n" % (round(c), 100.0 * c / max(total, 1), r))

    if outside:
        libs = {}
        for lib, _, c in outside:
            libs[leaf(lib)] = libs.get(leaf(lib), 0) + c
        w("\noutside the executable (last %d samples), by library:\n" % ring)
        for lib, c in sorted(libs.items(), key=lambda x: -x[1])[:12]:
            w("%8d %5.1f%%  %s\n" % (c, 100.0 * c / ring, lib))
        w("by symbol:\n")
        for lib, sym, c in sorted(outside, key=lambda x: (-x[2], x[0], x[1]))[:top // 2]:
            w("%8d %5.1f%%  %s  %s\n" % (c, 100.0 * c / ring, leaf(lib), sym))
    if p["threads"]:
        w("\nthreads (samples while using CPU / idle ticks):\n")
        quiet = 0
        for tid, role, s, idle in sorted(p["threads"], key=lambda x: (-x[2], x[0])):
            if s:
                w("%8d %5.1f%%  thread %s %s (idle %d)\n" % (s, 100.0 * s / max(total, 1), tid, role, idle))
            else:
                quiet += 1
        if quiet:
            w("%8s         %d more thread(s) never used CPU while sampled\n" % ("", quiet))
    return p


def main(argv=None):
    ap = argparse.ArgumentParser(description="Resolve an ALBW_PROFILE sample file (Linux or Windows capture) to functions.",
                                 usage="%(prog)s <profile file> [binary] [top N] [--loader-exe ALBW.exe] [--nm NM]")
    ap.add_argument("profile")
    ap.add_argument("binary", nargs="?", default="build/albw")
    ap.add_argument("top", nargs="?", type=int, default=40)
    ap.add_argument("--loader-exe")
    ap.add_argument("--nm", default="nm")
    a = ap.parse_args(argv)
    report(a.profile, a.binary, a.top, a.loader_exe, a.nm)


if __name__ == "__main__":
    main()
