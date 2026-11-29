#!/usr/bin/env python3
"""Hard-float -> soft-float call thunks for the Android build (tools/link.sh ALBW_ARCH=android).

The game and the native layer are built hard-float (floats in VFP registers, the 3DS's own ABI);
Android's libraries are soft-float (floats in core registers). SDL and OpenGL are declared with
pcs("aapcs") in the source, but the C library's float functions are compiler builtins, where that
attribute is ignored, and the compiler also calls some of them by itself. So every reference to such
a function in our objects goes to __wrap_<name> (the linker's --wrap=<name>), a thunk that moves the
arguments into the soft-float places, calls the real function (__real_<name>) and moves the result
back. (--wrap, not renaming the references in one merged object: the link map then still names each
object, which the save-state map needs, tools/gen_ssmap.py.)

  hf_thunks.py <undefined-symbols.txt> <thunks.s> <wrap-flags.txt>

Signatures: return type, then the argument types: f float, d double, i int-sized word (int, long,
pointer), v void (return only). Functions not listed take and return only integer-sized values, or
are variadic (always soft-float): they need no thunk.
"""
import sys

SIG = {}
def add(names, sig):
    for n in names.split():
        SIG[n] = sig

# <math.h>, float and double
add("sinf cosf tanf asinf acosf atanf sinhf coshf tanhf asinhf acoshf atanhf expf exp2f expm1f logf log2f log10f "
    "log1pf logbf sqrtf cbrtf floorf ceilf truncf roundf rintf nearbyintf fabsf erff erfcf tgammaf lgammaf", "f:f")
add("sin cos tan asin acos atan sinh cosh tanh asinh acosh atanh exp exp2 expm1 log log2 log10 log1p logb sqrt "
    "cbrt floor ceil trunc round rint nearbyint fabs erf erfc tgamma lgamma", "d:d")
add("atan2f powf fmodf hypotf fminf fmaxf fdimf copysignf remainderf nextafterf", "f:ff")
add("atan2 pow fmod hypot fmin fmax fdim copysign remainder nextafter", "d:dd")
add("fmaf", "f:fff")
add("fma", "d:ddd")
add("ldexpf scalbnf", "f:fi")
add("ldexp scalbn", "d:di")
add("frexpf modff", "f:fi")      # second argument: a pointer
add("frexp modf", "d:di")
add("lrintf lroundf ilogbf", "i:f")
add("lrint lround ilogb", "i:d")
add("sincosf", "v:fii")
add("sincos", "v:dii")
add("remquof", "f:ffi")
add("remquo", "d:ddi")
add("nanf", "f:i")
add("nan", "d:i")
# <stdlib.h>
add("atof", "d:i")
add("strtod", "d:ii")
add("strtof", "f:ii")
add("strtold", "d:ii")   # long double = double on 32-bit ARM


def thunk(name, sig):
    ret, args = sig.split(":")
    # hard-float places: core registers for words in order, s/d registers for floats/doubles
    core = 0
    vfp_s = 0     # next free single-precision register (doubles take an even pair)
    hard = []
    for a in args:
        if a == "i":
            hard.append(("r", core)); core += 1
        elif a == "f":
            hard.append(("s", vfp_s)); vfp_s += 1
        else:
            vfp_s += vfp_s & 1
            hard.append(("d", vfp_s // 2)); vfp_s += 2
    # soft-float places: core registers r0-r3 in argument order (doubles in an even pair)
    soft, r = [], 0
    for a in args:
        if a == "d":
            r += r & 1
            soft.append(r); r += 2
        else:
            soft.append(r); r += 1
    if r > 4:
        sys.exit("hf_thunks: %s: arguments beyond r3 not supported" % name)
    out = [".globl __wrap_%s" % name, ".type __wrap_%s,%%function" % name, ".p2align 2",
           "__wrap_%s:" % name, "  push {r4, lr}"]
    # words move up (soft index >= hard index): last first so none is overwritten
    for k in reversed(range(len(args))):
        kind, src = hard[k]
        if kind == "r" and soft[k] != src:
            out.append("  mov r%d, r%d" % (soft[k], src))
    for k, a in enumerate(args):
        kind, src = hard[k]
        if kind == "s":
            out.append("  vmov r%d, s%d" % (soft[k], src))
        elif kind == "d":
            out.append("  vmov r%d, r%d, d%d" % (soft[k], soft[k] + 1, src))
    out.append("  bl __real_%s" % name)
    if ret == "f":
        out.append("  vmov s0, r0")
    elif ret == "d":
        out.append("  vmov d0, r0, r1")
    out += ["  pop {r4, pc}", ".size __wrap_%s, .-__wrap_%s" % (name, name), ""]
    return out


def main():
    undef = set(open(sys.argv[1]).read().split())
    used = sorted(n for n in undef if n in SIG)
    asm = [".syntax unified", ".arm", ".fpu neon-fp-armv8", ".text", ""]
    for n in used:
        asm += thunk(n, SIG[n])
    asm.append('.section .note.GNU-stack,"",%progbits')
    open(sys.argv[2], "w").write("\n".join(asm) + "\n")
    open(sys.argv[3], "w").write("".join("-Wl,--wrap=%s\n" % n for n in used))
    print("hf_thunks: %d soft-float library functions behind thunks: %s" % (len(used), " ".join(used)))


if __name__ == "__main__":
    main()
