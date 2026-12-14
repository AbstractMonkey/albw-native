/* USA 002FF4C0 (EU 002FF49C): render texture clear, virtual +0x10 of the render-texture class
 * (vtable EU 006DE858; native/PAINTING.md "Render textures in main memory").
 *
 *   (rt, cpu) -> the end pointer of the last CPU clear (the ARM tail-calls memset / memclr), else 0.
 *   The GPU pass knowingly differs: the ARM tail-calls 003CB5F0 there too and hands back whatever
 *   it leaves in r0, but 003CB5F0 returns nothing (void here), so the port returns 0. Both callers
 *   (002C30E8, 002C2FFC) call virtual +0x10 as a statement and ignore the value.
 *   Nothing while flag 0x20000000 of +0x188 is set. Else the clear colour
 *   (+0x88, 16 bytes) is copied to the colour buffer's clear value (+0x4C), then:
 *     cpu == 0 (the render-texture pass 002C30E8, for every texture; 0014C108 skips the pass while
 *       TaskRender +0x210 is nonzero or bit 0 of +0x218 is set): GPU MemoryFill
 *       (003CB5F0) of the buffers that are in VRAM: colour + depth (3), colour only (1), or depth
 *       only (2, depth clear value +0x70 = 1.0).
 *     cpu != 0 (TaskRender 0014B370 -> 002C2FFC, every texture on each TaskRender run, not gated
 *       by +0x210): CPU clear of the buffers that are NOT in VRAM, which MemoryFill cannot reach:
 *       depth (+0x60, +0x68 x +0x6C 16-bit values) to 0xFF bytes = far, colour (+0x3C, +0x84
 *       bytes) to 0.
 *   Flags of +0x188 (002FF8A4): 0x10000000 colour buffer in VRAM, 0x08000000 depth buffer in VRAM.
 *
 * Which render textures have a buffer outside VRAM: 002FF8A4 puts a texture's depth in the
 * manager's shared VRAM depth buffer unless its creator passes one. Yuga Ganon's painting (final
 * battle, 002F36B4) renders his flat model into a 256x256 texture whose 16-bit depth buffer comes
 * from the main heap (the shared one is 128x128): GPU pass "colour only", CPU pass "depth".
 *
 * Port fix: the renderer keeps render-target contents in GL (sdk/gfx.c, render/render.c), so the
 * CPU memset never reached the GL depth surface at that address. It kept the depth of the first
 * frame drawn into it, every later draw of the flat model failed the depth test (LESS), and Yuga
 * Ganon's painting stayed empty on the wall. gfx_cpu_fill now applies each CPU clear to the GL
 * surface as well (same bytes: depth all 0xFF, colour all 0). The memory writes stay as on the 3DS.
 * Everything else follows the ARM (EU 2FF49C..2FF590). Confidence: high (instruction level). */
#include "ghidra_types.h"

extern void *func_0010E3C4(void *dst, const void *src, uint n);   /* memcpy (sdk/memory.c) */
extern void *func_001164C4(void *dst, uint n, int c);
extern void *func_001164F4(void *dst, uint n);
extern void func_003CB5F0(undefined4 *param_1, uint param_2, int param_3);
void gfx_cpu_fill(uint start, uint size, uint value, int bits);   /* sdk/gfx.c */

#define F(off, T) (*(T *)(uintptr_t)(rt + (off)))   /* field of the render texture (a game address) */

undefined4 func_002FF4C0(uint rt, int cpu) {
    if (F(0x188, uint) & 0x20000000) return 0;
    func_0010E3C4(&F(0x4c, uint), &F(0x88, uint), 0x10);
    uint flags = F(0x188, uint);
    int color_vram = (flags & 0x10000000) != 0, depth_vram = (flags & 0x08000000) != 0;
    if (cpu != 0) {
        undefined4 ret = 0;
        if (!depth_vram) {   /* depth: 0xFF bytes (EU 2FF4E8 / 2FF50C: memset(+0x60, w * h * 2, 0xFF)) */
            uint depth = F(0x60, uint), bytes = F(0x68, uint) * F(0x6c, uint) * 2;
            ret = (undefined4)(uintptr_t)func_001164C4((void *)(uintptr_t)depth, bytes, 0xff);
            gfx_cpu_fill(depth, bytes, 0xFFFFFFFFu, 32);
        }
        if (!color_vram) {   /* colour: zero (EU 2FF524: memclr(+0x3C, +0x84)) */
            uint color = F(0x3c, uint), bytes = F(0x84, uint);
            ret = (undefined4)(uintptr_t)func_001164F4((void *)(uintptr_t)color, bytes);
            gfx_cpu_fill(color, bytes, 0, 32);
        }
        return ret;
    }
    if (color_vram) {
        func_003CB5F0(&F(0x3c, undefined4), depth_vram ? 3 : 1, 0);
    } else if (depth_vram) {
        F(0x70, float) = 1.0f;   /* EU 2FF578 vldr s0, =1.0; vstr s0, [r4, #0x70] */
        func_003CB5F0(&F(0x3c, undefined4), 2, 0);
    }
    return 0;
}
