/* compilefix: USA 00217C80 (EU 217C80) is one ARM instruction, `b 4F6884`: a thunk to 004F68AC. The
 * snapshot builds it from ghidra_fallback/ghidra_analyzed5_v4/002/func_00217C80.c, a second copy of the
 * unfixed Ghidra body of 004F68AC, and tools/build_decomp.py exports func_00217C80 as a weak alias of that
 * local copy, so native/compilefix/func_004F68AC.c (BOOT_LOG 147: virtual slot 0 of the objects at +0x800
 * / +0x804 called with `this`) never covered it: callers of func_00217C80 (the vtable word at 006D2DDC)
 * got the stale body, which calls those virtuals with no `this` (the delegate invoker 0068ACB0 then jumps
 * to 5.0f, the crash BOOT_LOG 147 fixed for 004F68AC). CLASS stale thunk alias (BOOT_LOG 235, 236).
 * Forward to the fixed function, as the ARM does. Test: thunk_alias_004F68AC (native/gameplay).
 * Confidence: high. */
#include "ghidra_types.h"

extern undefined4 func_004F68AC(int param_1,int param_2,undefined4 param_3,float *param_4);

undefined4 func_00217C80(int param_1,int param_2,undefined4 param_3,float *param_4)
{
    return func_004F68AC(param_1,param_2,param_3,param_4);
}
