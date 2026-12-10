/* compilefix: USA 00383DF8 (EU 00383DD4), written from the EU ARM. Not a compile failure: the
 * snapshot's matched source (decomp/src/src/work8/lead/matched_1020/00383DF8_replace_pragma1126.c)
 * is the Ghidra text `void FUN_00383df8(int param_1)` with `uint in_r1;` uninitialised and passed
 * to FUN_003838a8, so on i386 the selector argument was stack garbage. The ARM keeps the incoming
 * r1 untouched up to the first call:
 *   00383DDC mov r4, r0 ; 00383DE0 bl 00383884 (USA func_003838A8, r0 = this, r1 = incoming r1)
 * and 003838A8 reads it at entry (EU 00383888 `movs r4, r1`: selector 0 / 1 / 0x18..0x20). The one
 * native caller passes it (native/compilefix/func_003B8744.c: `func_00383DF8(.., 0)`).
 * Fix: the second (register) parameter is declared and passed on; the rest is the matched body
 * with func_ names: two 002C11E8 conversions into the 0x5C-byte frame buffer at sp (r1 = the
 * 003838A8 result both times, `mov r1, r5`), each handed to 0016898C for the objects at +0x1C and
 * +0x20, then 00169A80 + 00168E9C(obj, [this+0x14], 0) for +0x1C and +0x20. Fields are read as
 * 32-bit words (game memory, same layout on x86-64); the callees are declared with their linked
 * types (00169A80's r1-r3 are unused there). Confidence: high (instruction-level). */
#include "ghidra_types.h"

/* the linked definitions' types: Ghidra 003838A8 (int, int) -> int; native/robust/func_002C11E8.c,
 * native/hot/func_0016898C.c, native/hot/func_00169A80.c, native/robust/func_00168E9C.c */
extern int func_003838A8(int param_1, int param_2);
extern uint32_t func_002C11E8(char *self, uint32_t first, uint32_t v54, uint8_t v58);
extern int func_0016898C(uint32_t self_w, uint32_t req_w);
extern int func_00169A80(uint32_t self_w, uint32_t unused1, uint32_t unused2, uint32_t unused3);
extern void func_00168E9C(char *self, char *model, int force);

#define CF383_W(o) (*(uint32_t *)(uintptr_t)((uint32_t)param_1 + (o)))
#define CF383_P(o) ((char *)(uintptr_t)CF383_W(o))

void func_00383DF8(int param_1, uint param_2)
{
    _Alignas(8) char buf[0x5c];
    int sel = func_003838A8(param_1, (int)param_2);
    func_0016898C(CF383_W(0x1c), func_002C11E8(buf, (uint32_t)sel, 1, 0));
    func_0016898C(CF383_W(0x20), func_002C11E8(buf, (uint32_t)sel, 1, 0));
    func_00169A80(CF383_W(0x1c), 0, 0, 0);
    func_00168E9C(CF383_P(0x1c), CF383_P(0x14), 0);
    func_00169A80(CF383_W(0x20), 0, 0, 0);
    func_00168E9C(CF383_P(0x20), CF383_P(0x14), 0);
}
