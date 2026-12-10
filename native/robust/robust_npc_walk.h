/* Shared body of the NPC walk-enter template (51 functions, USA 0060BC9C..0063A680, one per NPC
 * class; members listed in native/BOOT_LOG.md entry 228). Each is a state-enter handler that starts
 * the NPC's walk: pick the walk animation, draw a random idle timer, set up path following, then
 * tail-call the next state step.
 *
 * Template identification: the stage-2 Ghidra bodies normalised as in robust_pmf.h (identifiers
 * \b(DAT|PTR|FUN|func|LAB|s)_\w+ -> X, hex constants -> N, whitespace collapsed) are identical for
 * exactly these 51 functions, and so is the EU disassembly with branch / bl offsets masked: 49
 * instructions + one literal-pool word, the same pool value 007124F0 (the game singleton whose
 * sead::Random is at +0x660, native/core/sead_random.c) and the same callees 00111A64
 * (Random::getU32) and 004BFF38 = USA 004BFF60 (Actor::setPath, native/hot/func_004BFF60.c).
 * EU 006257DC (USA 00625804), offsets relative to the function start:
 *   +0x08 ldrb r1, [r0, #0x857]; ... +0x1C ldr r3, [vtable, #0xAC]
 *   +0x24 ldrsb r1, [this + 0x85C]; cmp r1, #4; +0x2C mvnge r2, #0; movge r0, r4; bge +0x44
 *   +0x38 mov r0, r4; +0x3C mvn r2, #0; mov r1, #3; +0x44 blx r3       (both paths: r2 = -1)
 *   +0x48..+0x68 00111A64(*pool + 0x660); umull by 150; +150; strh -> [this + 0x848]
 *   +0x6C..+0x80 ldrsb [this + 0x85C] vs ldrb [this + 0x852]: s0 = [this + 0x8B8] (eq) / [this + 0x8B4]
 *   +0x84..+0xA8 004BFF60(this, 0, 0, [this + 0x857] == 3, stack {0, [this + 0x3E8], this + 0x3D0}, s0)
 *   +0xAC..+0xC0 re-read vtable, tail `bx` to vtable +0x98 with only r0 = this live.
 *
 * What was wrong in Ghidra: the animation virtual (vtable +0xAC, the same call 003103B4 makes with
 * r2 = 0) was printed with two arguments; the ARM sets r2 = -1 in both predecessors of the call
 * (mvnge in the anim >= 4 path, mvn in the default-anim-3 path) and the `blx` sits at their merge
 * point, which tools/indirect_args_scan.py did not follow before BOOT_LOG 228. The x86 receiver read
 * a stale stack word instead of -1. Everything else in the Ghidra text was right. */
#ifndef ALBW_ROBUST_NPC_WALK_H
#define ALBW_ROBUST_NPC_WALK_H
#include "robust.h"

extern uint32_t data_007124F0[];   /* game singleton (pool word 007124F0); sead::Random at +0x660 */
uint32_t func_00111A64(void *random);   /* sead::Random::getU32 (matched) */
/* Actor::setPath(self, u8 a, u8 b, u8 c, u8 d, u32 e, Path *p, f32 f): native/hot/func_004BFF60.c */
int func_004BFF60(uint32_t self_w, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e,
                  uint32_t p, float f);

typedef void (*albw_npc_anim_fn)(char *self, int32_t anim, int32_t arg); /* vtable +0xAC */
typedef uint32_t (*albw_npc_step_fn)(char *self);                       /* vtable +0x98 */

static inline uint32_t albw_npc_walk_enter(char *self) {
    int32_t anim = 3;
    if (FLD(self, 0x857, uint8_t) == 2 && FLD(self, 0x85C, int8_t) >= 4)
        anim = FLD(self, 0x85C, int8_t);
    char *vt = FLD(self, 0x00, char * ALBW_GP);
    GFN(albw_npc_anim_fn, FLD(vt, 0xAC, uint32_t))(self, anim, -1);
    uint32_t r = func_00111A64(GPTR_TO(char, data_007124F0[0]) + 0x660);
    FLD(self, 0x848, uint16_t) = (uint16_t)(((uint64_t)r * 150u >> 32) + 150u);
    float speed = (int32_t)FLD(self, 0x852, uint8_t) == (int32_t)FLD(self, 0x85C, int8_t)
                      ? FLD(self, 0x8B8, float) : FLD(self, 0x8B4, float);
    func_004BFF60(GPTR_OF(self), 0, 0, FLD(self, 0x857, uint8_t) == 3, 0, FLD(self, 0x3E8, uint32_t),
                  GPTR_OF(self + 0x3D0), speed);
    vt = FLD(self, 0x00, char * ALBW_GP);
    return GFN(albw_npc_step_fn, FLD(vt, 0x98, uint32_t))(self);
}

#endif
