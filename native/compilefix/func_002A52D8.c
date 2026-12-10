/* compilefix: USA 002A52D8 (EU 002A52B4), written from the EU ARM. Not a compile failure: the
 * matched source (decomp/src/src/work8/sol2/variants/002A52D8_1.cpp, kept from 9b615ded)
 * declares `void func_002917A4(void*, f32, void*, int)` and calls (player, 0.5f, pos, 0). On ARM
 * that order is free (0.5f in s0), but on i386 the linked callee (native/gameplay/func_002917A4.c:
 * player, float *pos, u8 flag, float power) read 0x3F000000 as `pos` and the low byte of the
 * real pointer as `flag`. The ARM call (EU 002A52D8..002A52EC):
 *   mov r2, #0 ; vldr s0, =0x3F000000 (0.5f) ; add r1, r0, #0x14 (r0 = [this + 0x43C])
 *   ldr r0, =0x0070FB60 ; ldr r0, [r0] ; bl 002917CC (USA func_002917A4)
 * The rest is the matched body: 0034C8F0([this+0x43C], [this+0xBF4], r1) == 0 -> return 0;
 * after the call 002A405C(this) != 0 -> strb 1 at +0xB98, strb 0 at +0xB91,
 * 00662128(this + 0x9E0, 4); return 1. Confidence: high (instruction-level). */
#include <stdint.h>

extern uint32_t data_0070FB60;                                   /* EU pool word 002A5328 */
/* the linked definitions' types: native/hot/func_0034C8F0.c, native/gameplay/func_002917A4.c,
 * the matched 002A405C, native/robust/func_00662128.c (a char * state machine: a full pointer) */
int func_0034C8F0(uint32_t self_w, uint32_t model, uint32_t hit_w);
int func_002917A4(uint32_t player_w, float *pos, uint8_t flag, float power);
unsigned func_002A405C(unsigned a0);
void func_00662128(char *sm, uint32_t newState);

#define CF2A5_W(p, o) (*(uint32_t *)(uintptr_t)((uint32_t)(p) + (o)))
#define CF2A5_B(p, o) (*(uint8_t *)(uintptr_t)((uint32_t)(p) + (o)))

int func_002A52D8(uint32_t self, int a1)
{
    if (func_0034C8F0(CF2A5_W(self, 0x43C), CF2A5_W(self, 0xBF4), (uint32_t)a1) == 0)
        return 0;
    func_002917A4(data_0070FB60, (float *)(uintptr_t)(CF2A5_W(self, 0x43C) + 0x14), 0, 0.5f);
    if (func_002A405C(self) != 0) {
        CF2A5_B(self, 0xB98) = 1;
        CF2A5_B(self, 0xB91) = 0;
        func_00662128((char *)(uintptr_t)(self + 0x9E0), 4);
    }
    return 1;
}
