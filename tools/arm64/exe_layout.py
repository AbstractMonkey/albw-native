#!/usr/bin/env python3
"""The Linux ARM64 executable's layout, checked after the link (tools/arm64/link.py, --arch linux-arm64).

Game code keeps code and data addresses in 32-bit words, so everything it can see must sit below 2 GiB.
The executable is linked position-dependent at runtime/arm64_layout.h's ALBW_A64_GAME_BASE: every LOAD
segment must lie in the game range (ALBW_A64_GAME_BASE .. + ALBW_A64_GAME_SPAN, clear of the layout's
heaps, stacks and VRAM), which itself ends at or below 2 GiB. packaging/android/build_apk.sh checks
libmain.so the same way (PR #188 review F5; tools/tests/arm64_tools_test.py LinuxExeLayout).

    python3 tools/arm64/exe_layout.py <llvm-readelf> <executable> [runtime/arm64_layout.h]
"""
from pathlib import Path
import re
import subprocess
import sys

LIMIT = 0x80000000   # 2 GiB
LAYOUT_H = Path(__file__).resolve().parents[2] / 'native/runtime/arm64_layout.h'


def game_range(header_text):
    """(ALBW_A64_GAME_BASE, ALBW_A64_GAME_SPAN) from arm64_layout.h's text"""
    def value(name):
        m = re.search(r'^#define %s +(0x[0-9a-fA-F]+)u' % name, header_text, re.M)
        if not m:
            raise ValueError('arm64_layout.h: no ' + name)
        return int(m.group(1), 16)
    return value('ALBW_A64_GAME_BASE'), value('ALBW_A64_GAME_SPAN')


def load_segments(readelf_text):
    """[(address, size in memory)] of the LOAD program headers in `readelf -lW` output"""
    out = []
    for line in readelf_text.splitlines():
        fields = line.split()
        if len(fields) >= 6 and fields[0] == 'LOAD':
            out.append((int(fields[2], 16), int(fields[5], 16)))
    return out


def check(segments, base, span):
    """what is wrong with an executable of these LOAD segments for the game range base + span ([] if nothing)"""
    if not segments:
        return ['no LOAD segment']
    problems = []
    if base + span > LIMIT:
        problems.append(f'the game range {base:#x} +{span:#x} reaches past 2 GiB')
    for vaddr, memsz in segments:
        end = vaddr + memsz
        if end > LIMIT:
            problems.append(f'LOAD segment {vaddr:#x}..{end:#x} reaches past 2 GiB')
        if vaddr < base or end > base + span:
            problems.append(f'LOAD segment {vaddr:#x}..{end:#x} is outside the game range {base:#x} +{span:#x}')
    return problems


def check_executable(readelf, exe, layout_text):
    """check an executable with llvm-readelf; SystemExit naming the problems, else a line saying where it is"""
    base, span = game_range(layout_text)
    segments = load_segments(subprocess.check_output([str(readelf), '-lW', str(exe)], text=True))
    problems = check(segments, base, span)
    if problems:
        raise SystemExit(f'{exe}: does not fit the game range (runtime/arm64_layout.h), below 2 GiB:\n  '
                         + '\n  '.join(problems))
    end = max(v + s for v, s in segments)
    print(f'{Path(exe).name}: {min(v for v, _ in segments):#x}..{end:#x} fits the game range '
          f'{base:#x} +{span:#x} (below 2 GiB)', flush=True)


def main(argv):
    if len(argv) not in (3, 4):
        sys.stderr.write(__doc__)
        return 2
    layout = Path(argv[3]) if len(argv) == 4 else LAYOUT_H
    check_executable(argv[1], argv[2], layout.read_text())
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
