/* compilefix: USA 002A6B98 (EU 2A6B74) is one ARM instruction, `b 4F4A40`: a thunk to 004F4A68. The
 * snapshot builds it from ghidra_fallback/ghidra_analyzed5_v4/002/func_002A6B98.c, a second copy of the
 * unconverted Ghidra body of 004F4A68, and tools/build_decomp.py exports func_002A6B98 as a weak alias of
 * that local copy, so native/compilefix/func_004F4A68.c (BOOT_LOG 178: y and z of the vector 005445F8
 * returns in s0..s2, read through albw_s012_get) never covered it: callers of func_002A6B98 (the
 * function-pointer words at 006969C8 and 006969F0) got the stale body, which takes y and z from the
 * uninitialised in_s1 / in_s2. CLASS stale thunk alias (BOOT_LOG 235, 236). Forward to the fixed function,
 * as the ARM does. Confidence: high. */
#include "ghidra_types.h"

extern undefined4 func_004F4A68(int param_1,int param_2);

undefined4 func_002A6B98(int param_1,int param_2)
{
    return func_004F4A68(param_1,param_2);
}
