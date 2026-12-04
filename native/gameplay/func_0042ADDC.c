/* USA 0042ADDC <- EU 0042ADBC: collision narrow phase, capsule shape vs. plane shape
 *     uint32_t func_0042ADDC(CapsuleShape *cap, PlaneShape *pl, HitInfo *hit);
 *   cap+0x58 = p0[3], cap+0x64 = p1[3], cap+0x70 = radius;
 *   pl+0x58  = normal[3], pl+0x64 = dist.
 *   Normalizes capsule axis (p1 - p0) via func_0068A458 (which returns segment length in s0),
 *   picks the endpoint closest to the plane in the normal direction (p0 - axis*len if dot > 0,
 *   p0 + axis*len if dot < 0, p0 if dot == 0 or NaN), computes penetration depth = radius - dot(n, pt - n*d),
 *   and reports hit when depth > 0 (not <= 0).
 *
 * What was wrong in the Ghidra C + retfix:
 *   1. Dropped float length returned in s0 by func_0068A458 (passed uninitialized fVar2 = 0.0f).
 *   2. Ghidra inverted `ble` + `bhs` around `vcmpe.f32 s1, #0` into `if (NAN(dot) || NAN(0.0f))`,
 *      breaking the endpoint selection sign check.
 *
 * Verified instruction-by-instruction against EU 0042ADBC-0042AFA0 (DAT_0042afa0 == 0.0f). */
#include "gameplay.h"
#pragma STDC FP_CONTRACT OFF

void func_00115C54(float *out, const float *a, const float *b);  /* a + b */
void func_00115C70(float *out, const float *a, const float *b);  /* a - b */
void func_00115D70(float *out, const float *v, float s);         /* v * s */
float func_0068A458(float *out_unit, const float *in);           /* normalize, returns length in s0/st(0) */

uint32_t func_0042ADDC(uint32_t cap_w, uint32_t pl_w, uint32_t hit_w) {
    char *cap = (char *)gp_ptr(cap_w);
    char *pl = (char *)gp_ptr(pl_w);
    char *hit = (char *)gp_ptr(hit_w);

    float diff[3], axis[3], pt[3], scaled[3];
    func_00115C70(diff, (const float *)AT(cap, 0x64), (const float *)AT(cap, 0x58));
    float len = func_0068A458(axis, diff);

    float nx = FLD(pl, 0x58, float);
    float ny = FLD(pl, 0x5C, float);
    float nz = FLD(pl, 0x60, float);
    memcpy(pt, AT(cap, 0x58), 12);

    float dot = axis[0] * nx + axis[1] * ny + axis[2] * nz;
    if (VCMP_GT(dot, 0.0f)) {
        func_00115D70(scaled, axis, len);
        func_00115C70(pt, pt, scaled);
    } else if (VCMP_LO(dot, 0.0f)) {
        func_00115D70(scaled, axis, len);
        func_00115C54(pt, pt, scaled);
    }

    float plane_pt[3], rel[3];
    func_00115D70(plane_pt, (const float *)AT(pl, 0x58), FLD(pl, 0x64, float));
    func_00115C70(rel, pt, plane_pt);

    float radius = FLD(cap, 0x70, float);
    float depth = radius - (nx * rel[0] + ny * rel[1] + nz * rel[2]);
    if (VCMP_LS(depth, 0.0f))
        return 0;

    if (hit) {
        float nrad[3];
        FLD(hit, 0x1C, float) = depth;
        FLD(hit, 0x04, uint32_t) = FLD(pl, 0x58, uint32_t);
        FLD(hit, 0x08, uint32_t) = FLD(pl, 0x5C, uint32_t);
        FLD(hit, 0x0C, uint32_t) = FLD(pl, 0x60, uint32_t);
        func_00115D70(nrad, (const float *)AT(hit, 0x04), radius);
        func_00115C70((float *)AT(hit, 0x10), pt, nrad);
    }
    return 1;
}
