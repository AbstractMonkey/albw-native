/* compilefix: USA 00381C40 (EU 381C1C) is one ARM instruction, `b 4F4A40`: a thunk to 004F4A68. The
 * snapshot builds it from ghidra_fallback/ghidra_analyzed5_v4/003/func_00381C40.c, a second copy of the
 * unconverted Ghidra body of 004F4A68, and tools/build_decomp.py exports func_00381C40 as a weak alias of
 * that local copy, so native/compilefix/func_004F4A68.c (BOOT_LOG 178: y and z of the vector 005445F8
 * returns in s0..s2, read through albw_s012_get) never covered it: callers of func_00381C40 (the
 * function-pointer words at 006970E0 and 006970F0) got the stale body, which takes y and z from the
 * uninitialised in_s1 / in_s2. CLASS stale thunk alias (BOOT_LOG 235, 236). Forward to the fixed function,
 * as the ARM does. Confidence: high. */
#include "ghidra_types.h"

extern undefined4 func_004F4A68(int param_1,int param_2);

undefined4 func_00381C40(int param_1,int param_2)
{
    return func_004F4A68(param_1,param_2);
}
