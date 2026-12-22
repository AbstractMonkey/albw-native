/* The top screen's right-eye pass (docs/specs/SPEC-low-end-rendering.md 4.1).
 *
 * Every tick the game draws the left eye (0014C108) and then the right eye (USA 0014C804, EU
 * 0014C804), also with the 3D slider at 0. The port never shows the right eye's picture (sdk/gfx.c
 * 00601658 shows display slots 0 and 1; the right eye is slot 2), so its scene draws are half of the
 * top screen's work for nothing. The pass tests a bit before each group of draws, in two words of the
 * TaskRender object that the game itself uses to leave them out:
 *   +0x21c  1 opaque scene, 2 layout callbacks and the conditional overlay, 4 effect passes 0 and 1
 *   +0x218  1 translucent scene, 2 late scene, 4 effect pass 2
 * This wrapper sets them for the length of the pass only: the bottom pass (0014B788) and the next
 * tick's left pass test the same words. +0x21c bit 0x20 (the fader callbacks, 0014A40C) is left as the
 * game has it: those callbacks also write state that later passes read.
 *
 * The original runs unmodified with ALBW_RIGHT_EYE=1, and on a tick with a screen capture waiting
 * (+0x1d0, the number of queued requests: 00231CE4 queues one per eye for a menu backdrop or a
 * transition): the pass takes the right eye's copy, and a skipped scene would give it an undrawn image.
 * (While the byte +0x210 is not 0 the original draws no scene and takes no capture; the requests wait.)
 *
 * The decompiled 0014C804 stays as it is (native/wraps.txt exports it as func_0014C804__decomp). This
 * object is saved in save states (tools/gen_ssmap.py), so it keeps no static or global state: the
 * switch lives in sdk/gfx.c, as for sdk/render_early.c. */
#include <stdint.h>

#include "gfx_right_eye.h"

void func_0014C804__decomp(uint32_t self, uint32_t a, uint32_t b, uint32_t c);

#define SKIP_218 0x07u   /* translucent scene, late scene, effect pass 2 */
#define SKIP_21C 0x07u   /* opaque scene, layout callbacks + overlay, effect passes 0 and 1; never 0x20 */

/* (TaskRender, pass-through register words) */
void func_0014C804(uint32_t self, uint32_t a, uint32_t b, uint32_t c) {
    uint32_t *w218 = (uint32_t *)(uintptr_t)(self + 0x218);
    uint32_t *w21c = (uint32_t *)(uintptr_t)(self + 0x21c);
    int full = albw_gfx_right_eye_enabled() || *(const int32_t *)(uintptr_t)(self + 0x1d0) > 0;
    albw_gfx_right_eye_trace(self, full);
    if (full) {
        func_0014C804__decomp(self, a, b, c);
        return;
    }
    uint32_t old218 = *w218, old21c = *w21c;
    *w218 = old218 | SKIP_218;
    *w21c = old21c | SKIP_21C;
    func_0014C804__decomp(self, a, b, c);
    *w218 = old218;
    *w21c = old21c;
}
