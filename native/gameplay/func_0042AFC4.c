/* USA 0042AFC4 <- EU 0042AFA4: collision narrow phase, segment/ray vs. primitive shape
 *     uint32_t func_0042AFC4(Segment *seg, Shape *shape, HitInfo *hit);
 *   seg+0x04 = p0[3], seg+0x10 = p1[3], shape+0x54 = uint16_t shape_type:
 *     5 = plane   (func_0042CF00(shape, p0, dir, hit, len))
 *     6 = sphere  (func_0042D218(shape, p0, dir, hit, len); if hit -> func_004363B4(hit), return 1)
 *     8 = OBB/box (func_0042BD5C(shape, p0, dir, hit, len, 0.0f))
 *     9 = capsule (func_0042D464(shape, p0, dir, hit, len))
 *
 * What was wrong in the Ghidra C + retfix: func_0068A458 normalizes (p1 - p0) and returns the
 * segment length in s0 (st(0) on i386), which ARM passed directly as the 5th float argument to all
 * four narrow-phase tests. Ghidra typed func_0068A458 void and retfix redirected calls in decomp/
 * to func_0068A458__x87pop, so clang passed uninitialized fVar6 (= 0.0f with auto-var-init=zero).
 * Every segment raycast against any primitive shape had length 0, breaking downward conveyor-belt
 * floor checks in Thieves' Hideout (Player::canMergeIntoWall -> 0052E454 -> 004A8030 -> 00589A8C)
 * and preventing merging into the north brick wall from the conveyor belt.
 *
 * Verified instruction-by-instruction against EU 0042AFA4-0042B104 (DAT_0042b104 == 0.0f). */
#include "gameplay.h"
#pragma STDC FP_CONTRACT OFF

void func_00115C70(float *out, const float *a, const float *b); /* a - b */
float func_0068A458(float *out_unit, const float *in);          /* normalize, returns length in s0/st(0) */
int func_0042CF00(uint32_t shape_w, const float *p, const float *dir, uint32_t hit_w, float len);
int func_0042D218(uint32_t shape_w, const float *p, const float *dir, uint32_t hit_w, float len);
uint8_t func_0042BD5C(uint32_t shape_w, const float *p, const float *dir, uint32_t hit_w, float len, float margin);
int func_0042D464(uint32_t shape_w, const float *p, const float *dir, uint32_t hit_w, float len);
void func_004363B4(uint32_t hit_w);

uint32_t func_0042AFC4(uint32_t seg_w, uint32_t shape_w, uint32_t hit_w) {
    char *seg = (char *)gp_ptr(seg_w);
    char *shape = (char *)gp_ptr(shape_w);
    uint16_t type = FLD(shape, 0x54, uint16_t);
    if (type != 5 && type != 6 && type != 8 && type != 9)
        return 0;

    const float *p0 = (const float *)AT(seg, 0x04);
    const float *p1 = (const float *)AT(seg, 0x10);
    float delta[3], dir[3];
    func_00115C70(delta, p1, p0);
    float len = func_0068A458(dir, delta);

    switch (type) {
    case 5:
        return (uint32_t)func_0042CF00(shape_w, p0, dir, hit_w, len);
    case 6:
        if (!func_0042D218(shape_w, p0, dir, hit_w, len))
            return 0;
        if (hit_w)
            func_004363B4(hit_w);
        return 1;
    case 8:
        return (uint32_t)func_0042BD5C(shape_w, p0, dir, hit_w, len, 0.0f);
    case 9:
        return (uint32_t)func_0042D464(shape_w, p0, dir, hit_w, len);
    default:
        return 0;
    }
}
