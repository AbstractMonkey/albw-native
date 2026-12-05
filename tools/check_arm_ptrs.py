#!/usr/bin/env python3
"""Link-time tripwire: reject raw 3DS EU ARM addresses (0x00100000..0x007FFFFF) in native C sources.

usage:
    python3 tools/check_arm_ptrs.py [path ...]

With no paths, scans all native decomp / generated initializer directories linked by tools/link.sh:
    native/game, native/compilefix, native/hot, native/robust,
    native/route, native/gameplay, native/framework, native/core

Catches:
  1. Any 3DS-range hex literal (0x00100000..0x007FFFFF) annotated as a subnormal float
     (`0x00XXXXXXu /* ... f */`), the signature of VFP block copies (`vldmia`/`vstmia {s*}`)
     mis-emitting code/data pointers as floats (see tools/decomp_initializer.py).
  2. Direct stores/assignments of raw 8-digit 3DS addresses (0x00100000..0x007FFFFF) into
     `data_XXXXXXXX` / `DAT_XXXXXXXX` globals or pointer-typed slots (`*(uintptr_t *)...`,
     `*(void **)...`, `*(uint32_t *)...`).
  3. Any raw 8-digit 3DS address literal in `decomp_initializer`-style static initializer files.

A line explicitly annotated with `/* raw-arm-ok */` is exempted.
Exits 0 if clean, 1 if any raw 3DS address is found.
"""

import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

DEFAULT_DIRS = (
    "native/game",
    "native/compilefix",
    "native/hot",
    "native/robust",
    "native/route",
    "native/gameplay",
    "native/framework",
    "native/core",
)

# 3DS EU .text (0x00100000..0x00692FFF) + .rodata/.data/.bss (0x00693000..0x007FFFFF)
RAW_ARM_HEX = r"0[xX]00[1-7][0-9A-Fa-f]{5}"

# Tokenizer over C source: skips strings, single-line char literals, comments, and preprocessor
# directives (including line continuations, so `#error don't` never masks subsequent code),
# while catching `0x00XXXXXXu /* ... f */` when the hex literal appears in live C code.
TOKEN_RE = re.compile(
    r'(?P<str>"(?:\\[\s\S]|[^"\\\n])*")'
    r"|(?P<chr>'(?:\\.|[^'\\\n])*')"
    r"|(?P<lcmt>//[^\n]*)"
    r"|(?P<bcmt>/\*[\s\S]*?\*/)"
    r"|(?P<pp>^[ \t]*#(?:\\\r?\n|[^\n])*)"
    r"|(?P<subnorm_f>(?<![A-Za-z0-9_])(?P<subnorm_addr>" + RAW_ARM_HEX + r")[uUlL]*\s*/\*[^*]*\bf\s*\*/)",
    re.MULTILINE,
)

INIT_HDR_RE = re.compile(r"decomp_initializer|static initiali[sz]er", re.IGNORECASE)

DIRECT_SLOT_RE = re.compile(
    r"(?:\b(?:data|DAT)_[0-9A-Fa-f]{8}\b"
    r"|\*\s*\(\s*(?:uintptr_t|void\s*\*|uint32_t)\s*\*\s*\)\s*[^=;\n!&|<>?:]+)"
    r"\s*(?<![!<>=+\-*/%&|^])=(?!=)\s*"
    r"(?:\(\s*(?:uintptr_t|uint32_t|void\s*\*)\s*\)\s*)?"
    r"(?P<addr>" + RAW_ARM_HEX + r")[uUlL]*\b"
)

ANY_RAW_ARM_RE = re.compile(r"(?<![A-Za-z0-9_])(?P<addr>" + RAW_ARM_HEX + r")[uUlL]*\b")


def collect_files(paths, explicit=False):
    out = []
    for p in paths:
        full = p if os.path.isabs(p) else os.path.join(ROOT, p)
        if os.path.isfile(full):
            out.append(full)
        elif os.path.isdir(full):
            for entry in sorted(os.listdir(full)):
                if entry.endswith(".c"):
                    fp = os.path.join(full, entry)
                    if os.path.isfile(fp):
                        out.append(fp)
        elif explicit:
            sys.stderr.write(f"check_arm_ptrs: error: path not found: {p}\n")
            sys.exit(2)
    return out


def strip_for_code_lines(text):
    """Return (code_only_text, subnorm_f_hits) preserving exact newlines."""
    out = []
    pos = 0
    subnorm_hits = []
    for m in TOKEN_RE.finditer(text):
        out.append(text[pos : m.start()])
        tok = m.group(0)
        kind = m.lastgroup
        if kind == "subnorm_f":
            lineno = text.count("\n", 0, m.start()) + 1
            addr = m.group("subnorm_addr")
            subnorm_hits.append((lineno, addr))
            # Replace with spaces so Rule 2/3 don't double-report the exact same token,
            # while preserving exact newlines.
            out.append(re.sub(r"[^\n]", " ", tok))
        else:
            out.append(re.sub(r"[^\n]", " ", tok))
        pos = m.end()
    out.append(text[pos:])
    return "".join(out), subnorm_hits


def scan_file(path):
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        text = f.read()
    orig_lines = text.splitlines()
    is_init = bool(INIT_HDR_RE.search(text[:800]))
    code_only, subnorm_hits = strip_for_code_lines(text)
    code_lines = code_only.splitlines()

    hits = []
    seen = set()

    def record(lineno, addr, reason):
        orig = orig_lines[lineno - 1] if 1 <= lineno <= len(orig_lines) else ""
        if "raw-arm-ok" in orig:
            return
        key = (lineno, addr.upper())
        if key in seen:
            return
        seen.add(key)
        hits.append((lineno, addr, reason, orig.strip()))

    for lineno, addr in subnorm_hits:
        record(lineno, addr, "subnormal-float-tagged raw 3DS address")

    if "0x00" in code_only or "0X00" in code_only:
        for m in DIRECT_SLOT_RE.finditer(code_only):
            lineno = code_only.count("\n", 0, m.start("addr")) + 1
            record(lineno, m.group("addr"), "direct raw 3DS address assignment")
        if is_init:
            for lineno, line in enumerate(code_lines, 1):
                if "0x00" not in line and "0X00" not in line:
                    continue
                for m in ANY_RAW_ARM_RE.finditer(line):
                    record(lineno, m.group("addr"), "raw 3DS address in static initializer")

    return hits


def display_path(path):
    try:
        rel = os.path.relpath(path, ROOT)
        if not rel.startswith(".."):
            return rel.replace("\\", "/")
    except ValueError:
        pass
    return path


def main(argv=None):
    ap = argparse.ArgumentParser(description="Check native C sources for raw 3DS ARM pointers.")
    ap.add_argument("paths", nargs="*", help="Files or directories to scan (default: native decomp dirs)")
    ap.add_argument("-q", "--quiet", action="store_true", help="Suppress summary line on success")
    args = ap.parse_args(argv)

    targets = args.paths if args.paths else list(DEFAULT_DIRS)
    files = collect_files(targets, explicit=bool(args.paths))
    total_hits = 0
    for fp in files:
        hits = scan_file(fp)
        if hits:
            rel = display_path(fp)
            for lineno, addr, reason, snippet in hits:
                sys.stderr.write(f"{rel}:{lineno}: error: {reason} ({addr}): {snippet}\n")
            total_hits += len(hits)

    if total_hits:
        sys.stderr.write(
            f"check_arm_ptrs: FAILED ({total_hits} raw 3DS address(es) across {len(files)} file(s))\n"
        )
        return 1
    if not args.quiet:
        print(f"check_arm_ptrs: ok ({len(files)} files scanned, 0 raw 3DS addresses)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
