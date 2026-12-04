/* USA 001E9020 <- EU 001E9020: wall-walker candidate-face comparator (passed to cocktail sort 0048C258
 * by 0064CB28, 0064E9F4, 00650A24, 00649E18, 0064B4A0).
 *     int32_t func_001E9020(const Cand *a, const Cand *b);
 *   Cand+0x00 = face ptr, Cand+0x04 = dot(face_normal, move_dir), Cand+0x08 = abs(plane_dist).
 *   Primary key: +0x08 ascending (closest plane first).
 *   Tie-breaker: +0x04 ascending (concave < 0 before coplanar 0 before convex > 0).
 *
 * What was wrong in the Ghidra C (ghidra_analyzed5_v4/001/func_001E9020.c):
 *   Ghidra emitted "WARNING: Removing unreachable block (ram,0x001e905c)" and dropped the entire
 *   +0x04 tie-breaker, returning -1 on every +0x08 tie. When a static brick wall's hidden end cap
 *   and an adjacent dynamic wall (e.g. Dark Palace MapFloatRoom spinning stained-glass wall) meet
 *   at dist == 0, the sort failed to prefer the coplanar continuation face (+0x04 == 0.0) over the
 *   90-degree convex end cap (+0x04 == +1.0), so merged Link wrapped into the zero-gap seam behind
 *   the puzzle block and clipped to the other side of the room.
 *
 * Verified instruction-by-instruction against EU 001E9020-001E9068. */
#include "gameplay.h"
#pragma STDC FP_CONTRACT OFF

int32_t func_001E9020(uint32_t a_w, uint32_t b_w) {
    const char *a = (const char *)gp_ptr(a_w);
    const char *b = (const char *)gp_ptr(b_w);

    float da = FLD(a, 0x08, float);
    float db = FLD(b, 0x08, float);
    if (VCMP_GT(db, da))        /* 001e9028 vcmpe.f32 s0(db), s1(da); bgt -> -1 */
        return -1;
    if (VCMP_NE(da, db))        /* 001e9034 vcmp.f32 s1(da), s0(db); bne -> +1 */
        return 1;

    float ca = FLD(a, 0x04, float);
    float cb = FLD(b, 0x04, float);
    if (!VCMP_HS(ca, cb))       /* 001e9048 vcmpe.f32 s0(ca), s1(cb); bhs 1e905c; else -> -1 */
        return -1;
    if (VCMP_LE(ca, cb))        /* 001e905c movle r0, #0; ble -> 0 */
        return 0;
    return 1;                   /* 001e9064 mov r0, #1 */
}
