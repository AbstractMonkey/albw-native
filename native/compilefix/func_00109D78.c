/* compilefix: USA 00109D78 (EU 00109D78), written from the EU ARM. Not a compile failure: the
 * matched source (decomp/src/src/work8/lead/matched_1020/00109D78.c) calls
 * `func_0010C864(t1 + 0x28, kt2, 1.0f)` with kt2 = the vtable word that is merely left in r1 on
 * ARM; the linked callee is the Ghidra `func_0010C864(undefined4 *param_1, float fparam_0)`, so on
 * i386 it read the vtable address as its float (and stored it into both float fields). The ARM:
 *   00109D88 bl 0010C4E4 (r0 = a0) ; 00109D8C ldr r1, =ro_006D68A0 ; str r1, [r0]
 *   00109D9C strd r4, r5, [r0, #0x14] (a1, a2) ; vstr 0.0f at +0x1C ; 0x3E97C37D at +0x20, +0x24
 *   00109DAC vldr s0, =0x3F800000 ; add r0, r0, #0x28 ; bl 0010C864   (r0, s0 only)
 *   00109DB8 sub r0, r0, #0x28 ; 0.0f at +0x40, +0x44 ; strb 1 at +0x48 ; return r0
 * A native definition also replaces the returns-this thunk (tools/link.sh skips it): the return
 * is the ARM r0 above. Fields are 32-bit game-memory words. Confidence: high (instruction-level). */
#include "ghidra_types.h"

extern char ro_006D68A0[];                                       /* EU pool word 00109DD4 */
extern undefined4 func_0010C4E4(undefined4 *param_1);
extern undefined4 *func_0010C864(undefined4 *param_1, float fparam_0);

#define CF109_W(p, o) (*(uint *)(uintptr_t)((uint)(p) + (o)))
#define CF109_F(p, o) (*(float *)(uintptr_t)((uint)(p) + (o)))

uint func_00109D78(uint a0, uint a1, uint a2)
{
    uint t = (uint)func_0010C4E4((undefined4 *)(uintptr_t)a0);
    CF109_W(t, 0x00) = (uint)(uintptr_t)ro_006D68A0;
    CF109_W(t, 0x14) = a1;
    CF109_W(t, 0x18) = a2;
    CF109_F(t, 0x1C) = 0.0f;
    CF109_F(t, 0x20) = 0.2964133322238922f;                    /* 0x3E97C37D */
    CF109_F(t, 0x24) = 0.2964133322238922f;
    uint r = (uint)(uintptr_t)func_0010C864((undefined4 *)(uintptr_t)(t + 0x28), 1.0f) - 0x28;
    CF109_F(r, 0x40) = 0.0f;
    CF109_F(r, 0x44) = 0.0f;
    *(unsigned char *)(uintptr_t)(r + 0x48) = 1;
    return r;
}
