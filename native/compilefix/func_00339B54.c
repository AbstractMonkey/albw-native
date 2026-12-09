/* compilefix: USA 00339B54 (EU 00339B30), written from the disassembly: pins the result-pointer
 * calling convention of the effect start 004A1B9C on x86 (an ABI guard, not a behaviour change).
 *     u32 f(Actor *actor, int state);   actor state-table delegate, always returns 1
 *   if (state == 0) {
 *     Handle *h = actor + 0x98C;                 {u32 effect, u32 id}, 8 bytes
 *     if (actor[0x344]) {
 *       if (h->effect && h->effect[0x1C] == h->id) 00110848(h->effect);    kill the old one
 *       *h = 004A1B9C(actor[0x344], "Notice");    8-byte struct: ARM passes &result in r0
 *     } else h->effect = h->id = 0;
 *   }
 *   return 1;
 * Why a native definition: upstream albw-decomp-ai 10a229df rematched this function
 * (src/work8/lead/matched_1020/00339B54_replace_arity2.c) with `Handle func_004A1B9C(unsigned,
 * const char *)`, a struct returned BY VALUE. Byte-identical on ARM, but natively the callee is
 * the Ghidra 004A1B9C (`uint32_t f(int *result, int anim, uint32_t *name)`, result pointer as an ordinary
 * first argument, as its 44 Ghidra callers pass it), so that source would break both builds:
 *   i386:   the caller expects the callee to pop the hidden pointer (`ret $4`): clang emits
 *           `addl $0xc, %esp` after the call, the Ghidra callee returns with a plain `ret`, esp
 *           ends 4 bytes low and the handle is loaded from the pushed argument words
 *           (effect = a stack address, id = actor[0x344]);
 *   x86-64: a 16-byte {Effect *, unsigned} comes back in rax:rdx and no result pointer is
 *           passed, so the callee writes the handle through rdi = actor[0x344] (memory corruption).
 * The snapshot's matched source (9b615ded, 00339B54.c) passes the pointer explicitly and is
 * correct; this file keeps that behaviour whatever source the decomp snapshot carries
 * (tools/matched_abi.py flags sret DEFINITIONS, not sret calls into a Ghidra callee).
 * The extra arguments the old source passed to 00110848 (live-in r0 only) are dropped.
 * Verified against EU 00339B30-00339BAC instruction by instruction (pool 00339BAC "Notice";
 * the handle copy is an ldrd/strd pair of the two words). Confidence: high. */
#include <stdint.h>

extern uint32_t func_004A1B9C(int *param_1, int param_2, uint32_t *param_3);
extern void *func_00110848(int param_1);

#define F32(base, off) (*(uint32_t *)((char *)(uintptr_t)(base) + (off)))

uint32_t func_00339B54(uint32_t actor, uint32_t state)
{
    if (state != 0)
        return 1;
    uint32_t h = actor + 0x98C;
    uint32_t anim = F32(actor, 0x344);
    if (anim != 0) {
        uint32_t effect = F32(h, 0);
        if (effect != 0 && F32(effect, 0x1C) == F32(h, 4))
            func_00110848((int)effect);
        int result[2];
        func_004A1B9C(result, (int)F32(actor, 0x344), (uint32_t *)"Notice");
        F32(h, 0) = (uint32_t)result[0];
        F32(h, 4) = (uint32_t)result[1];
    } else {
        F32(h, 0) = 0;
        F32(h, 4) = 0;
    }
    return 1;
}
