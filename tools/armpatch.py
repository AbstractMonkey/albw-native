#!/usr/bin/env python3
"""Hard-float fixes patched into the linked 32-bit ARM Android library (tools/link.sh), in place.

Some Ghidra prototypes type an INTEGER register argument as float (`float param_3`: the original
passes it in r2). On i386 an int and a float argument share one stack slot, so the x86 builds are
right; the hard-float ARM build passes and reads a float argument in s0, so the decompiled function
reads garbage when its caller (here the game's own state table) puts the value in r2.

Why a patch and not a corrected source: a corrected function compiles to a different size, which
moves every later function and the data after .text. Save states made by the previous build then
no longer load (runtime/ss_convert.c cannot yet re-target ARM return addresses or GOT-relative
values). The patch changes a few instruction words of the function the build already contains:
nothing moves.

  tools/armpatch.py <libmain.so>

Each patch finds its instructions by pattern inside the named function and checks the code around
them; if the compiler produced something else, the build stops here (re-derive the patch from the
disassembly: llvm-objdump -d --disassemble-symbols=<function>).

Patches:
  func_00349214  player state (USA 00349214, EU 003491F0): `param_3 != 0.0` is `cmp r2, #0` in the
                 original (EU 003491F4). With s0 garbage the A-button interaction check 00348558 never
                 ran: Link could not touch the weather vane (no save prompt). The function keeps
                 param_3 in a callee-saved VFP register (vmov.f32 sN, s0 at entry) and tests it after a
                 memset call (r2 is gone by then). Patched: entry `vmov sN, r2` (the raw r2 bits;
                 vmov does not flush or convert), test `vmov r0, sN; cmp r0, #0` (an integer test: a
                 small integer read as a float is a denormal, and flush-to-zero mode would call it 0).
                 r0 is free there: both paths after the branch load r0 before reading it.
"""
import struct
import subprocess
import sys


def symbols(path):
    out = subprocess.run(["llvm-nm", "--defined-only", "-S", path], capture_output=True, text=True, check=True).stdout
    syms = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 4:
            syms[parts[3]] = (int(parts[0], 16), int(parts[1], 16))
    return syms


def text_offset(path):
    """file offset = address - (section address - section offset) for .text"""
    out = subprocess.run(["llvm-readelf", "-S", "-W", path], capture_output=True, text=True, check=True).stdout
    for line in out.splitlines():
        p = line.replace("[", " ").replace("]", " ").split()
        if len(p) > 4 and p[1] == ".text":
            return int(p[3], 16) - int(p[4], 16)
    raise SystemExit("armpatch: no .text in %s" % path)


def writes_r0(w):
    """ARM instruction (cond AL) that loads or computes r0 without reading it: ldr r0, [rN, ...] with
    rN != r0, or mov r0, ..."""
    if (w & 0x0C500000) == 0x04100000 and (w >> 12) & 0xF == 0 and (w >> 16) & 0xF != 0:   # LDR r0, [rN]
        return True
    if (w & 0x0DEF0000) == 0x01A00000 and (w >> 12) & 0xF == 0:                            # MOV r0, op2
        return True
    return False


def patch_00349214(code, base):
    words = [struct.unpack_from("<I", code, i)[0] for i in range(0, len(code) - 3, 4)]
    # entry: vmov.f32 sN, s0 (VMOV register, single: cond 1110 1D11 0000 Vd 1010 01M0 Vm, Vm:M = 0)
    for i, w in enumerate(words[:16]):
        if (w & 0xFFBF0FFF) == 0xEEB00A40:
            sreg = ((w >> 12) & 0xF) << 1 | (w >> 22) & 1
            entry = i
            break
    else:
        raise SystemExit("armpatch: func_00349214: no `vmov.f32 sN, s0` at entry")
    vd, d = sreg >> 1, sreg & 1
    vcmp = 0xEEB50A40 | d << 22 | vd << 12          # vcmp.f32 sN, #0
    for i in range(entry + 1, min(len(words) - 3, entry + 40)):
        if words[i] == vcmp and words[i + 1] == 0xEEF1FA10:   # vmrs APSR_nzcv, fpscr
            test = i
            break
    else:
        raise SystemExit("armpatch: func_00349214: no `vcmp.f32 s%d, #0; vmrs` after the entry" % sreg)
    br = words[test + 2]
    if (br >> 24) & 0xF != 0xA or br >> 28 not in (0x0, 0x1):   # beq / bne
        raise SystemExit("armpatch: func_00349214: no beq/bne after the test")
    target = test + 2 + 2 + ((br & 0xFFFFFF) ^ 0x800000) - 0x800000
    if not (0 <= target < len(words)) or not writes_r0(words[test + 3]) or not writes_r0(words[target]):
        raise SystemExit("armpatch: func_00349214: r0 is not free after the test")
    for j in range(entry + 1, test):   # no VFP instruction in between (none may touch sN)
        w = words[j]
        if (w >> 25) & 7 in (6, 7) and (w >> 9) & 7 == 5:   # coprocessor 10 / 11 (VFP)
            raise SystemExit("armpatch: func_00349214: VFP code between entry and test (s%d may change)" % sreg)
    vmov_s_r2 = 0xEE002A10 | vd << 16 | d << 7     # vmov sN, r2
    vmov_r0_s = 0xEE100A10 | vd << 16 | d << 7     # vmov r0, sN
    return {entry: vmov_s_r2, test: vmov_r0_s, test + 1: 0xE3500000}   # cmp r0, #0


PATCHES = {"func_00349214": patch_00349214}


def main():
    path = sys.argv[1]
    syms = symbols(path)
    delta = text_offset(path)
    data = bytearray(open(path, "rb").read())
    done = []
    for name, fn in PATCHES.items():
        if name not in syms:
            raise SystemExit("armpatch: %s not in %s" % (name, path))
        addr, size = syms[name]
        off = addr - delta
        new = fn(bytes(data[off:off + size]), addr)
        for idx, w in new.items():
            struct.pack_into("<I", data, off + 4 * idx, w)
        done.append(name)
    open(path, "wb").write(data)
    print("armpatch: %s" % ", ".join(done))


if __name__ == "__main__":
    main()
