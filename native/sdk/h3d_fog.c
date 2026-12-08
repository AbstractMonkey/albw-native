/* Per-element fog of the model draws on the native renderer.
 *
 * USA 001708A0 (EU 001708A0) draws one model element (material + mesh) into the frame's command list
 * and first sets that element's fog: elements whose material has fog off (material flag 0x10 clear)
 * get 0xE0 = 0 (mask 1, literal 0x000100E0); the others get 00565130's 0xE0 mode 5 + z flip and
 * 0xE1 colour, plus the 0x210-byte 0xE6 / 0xE8.. LUT block when the scene fog index changes (the
 * table 00564B90 builds per scene: entry +0 enable, +1 z flip, +2 colour, +8 the LUT words of
 * 003CC288). These are raw command words between the native markers of 00170378, the material /
 * mesh blob CALLs and 00565204, so the renderer never saw them: the fog state of every model draw
 * was whatever the scene fog writer (0026EB74) or the effect pass last left, usually fog on for the
 * whole frame. Materials authored without fog were fogged: Lorule Castle 5F's full-screen black
 * backdrop (depth ~0.999, fog factor 0.137) became a flat red rectangle in the fog colour
 * (220, 43, 0) where the 3DS shows black.
 *
 * The decompiled body stays as it is (native/wraps.txt exports it as func_001708A0__decomp); the
 * fog commands it wrote, at the command cursor from its entry to its return, are rewritten in place
 * into ROP_FOG markers by h3d_translate_fog (sdk/h3d.c, render/fogcmd.h), in stream order before the
 * element's draw. Nothing else in the range changes. */
#include <stdint.h>

int h3d_translate_fog(uint32_t start, uint32_t end);
void func_001708A0__decomp(uint32_t elem, uint32_t *ctx, uint32_t norm);

/* (element, command cursor {current, ...}, 1 = also write the normal matrix / hemisphere block) */
void func_001708A0(uint32_t elem, uint32_t *ctx, uint32_t norm) {
    uint32_t a = ctx ? ctx[0] : 0;
    func_001708A0__decomp(elem, ctx, norm);
    uint32_t e = ctx ? ctx[0] : 0;
    if (a && e > a && e - a < (1u << 20)) h3d_translate_fog(a, e);
}
