/* compilefix: USA 00591804 (EU 005917DC), written from the disassembly: armcc libm tanf(float x)
 * (float in s0, result in s0). Sibling of sinf 0059163C / cosf 005909A0 (native/robust), same
 * argument reduction:
 *   |x| < pi/4 (bits << 1 < 0x7E921FB6): q = 0, or q = -1 when tiny (bits << 1 < 0x73000000);
 *   |x| < 12867.6: Cody-Waite with 2/pi = 0x3F22F983, round via +-2^23, pi/2 split
 *                  0x3FC90000 / 0x39FDA000 / 0x33A22000 / 0x2C34611A;
 *   else: 005919C4 (Payne-Hanek, returns r, sets q).
 *   q < 0: NaN -> x + x; +-inf -> errno = EDOM (00100986(1)), 0/0;
 *          tiny -> raise underflow if subnormal (0058FBFC class 4 -> 005919B4), return x.
 *   t = r + r * (z * P(z)), z = r * r, P = 0x3EAAAA29 + z*(0x3E08A135 + z*(0x3D59B5AC +
 *       z*(0x3CCE768A + z*(0x3B066D0C + z*0x3C22E9BB))));
 *   q even: t;  q odd: -1.0f / t  (-cot r).
 *
 * What was wrong (issue #69, the final-cutscene crash "jumped to a null / low address" with
 * [esp+0] = func_00591804+0x1a4, called from the view setup 00498470 under update_views):
 * Ghidra turned the function's conditional `ldr pc, [sp], #4` returns into "indirect jump as
 * call" statements through its saved-lr frame slot (`code *in_lr`, never set natively): the
 * odd-quadrant path called `(**(code **)((int)&local_10 + 0xc))()` (a call to null) instead of
 * returning -1/t, and the +-inf path called `(*local_4)()` the same way. tan() of an angle in
 * (pi/4, 3pi/4) (mod pi), e.g. a projection with a vertical field of view above 90 degrees,
 * therefore crashed every time. The two `return`s are restored; the rest matches the ARM.
 *
 * Verified against EU 005917DC-00591998 instruction by instruction (pool 0059194C-00591988;
 * vmla/vmls written as separate multiply then add/sub, VFP does not fuse them; the 2^23
 * rounding through float temporaries as in the robust sinf/cosf). Confidence: high. */
#include <stdint.h>
#include <string.h>

float func_005919C4(uint32_t *q, uint32_t xbits);   /* native/robust: returns the reduced arg */
uint32_t func_00100986(uint32_t err);                /* *__errno() = err */

static inline float tan_f_of(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static inline uint32_t tan_u_of(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

float func_00591804(float x) {
    uint32_t bits = tan_u_of(x);
    int32_t q;
    float r = x;
    if ((bits << 1) < 0x7E921FB6u) {
        q = (0x73000000u > (bits << 1)) ? -1 : 0;
    } else if ((bits & 0x7FFFFFFFu) < 0x46490E49u) {
        volatile float t = x * tan_f_of(0x3F22F983);
        volatile float n;
        if (bits & 0x80000000u) {
            t = t - 8388608.0f;
            n = t + 8388608.0f;
        } else {
            t = t + 8388608.0f;
            n = t - 8388608.0f;
        }
        float nf = n;
        q = (int32_t)nf & 3;
        float p;
        p = nf * tan_f_of(0x3FC90000); r = r - p;
        p = nf * tan_f_of(0x39FDA000); r = r - p;
        p = nf * tan_f_of(0x33A22000); r = r - p;
        p = nf * tan_f_of(0x2C34611A); r = r - p;
    } else {
        uint32_t uq;
        r = func_005919C4(&uq, bits);
        q = (int32_t)uq;
    }
    if (q < 0) {
        uint32_t rb = tan_u_of(r) << 1;
        if (rb > 0xFF000000u)
            return r + r;                       /* NaN */
        if (rb == 0xFF000000u) {                /* +-inf */
            func_00100986(1);
            volatile float z = 0.0f;
            return z / z;
        }
        /* tiny: 0058FBFC == 4 means subnormal (exponent 0, mantissa != 0) */
        if ((rb << 8) != 0 && (rb >> 24) == 0) {
            volatile float u = tan_f_of(0x10000000);
            u = u * u;                          /* 005919B4: raise underflow */
        }
        return r;
    }
    float z = r * r, b;
    float a = tan_f_of(0x3B066D0C); b = z * tan_f_of(0x3C22E9BB); a = a + b;
    float c = tan_f_of(0x3CCE768A); b = z * a; c = c + b;
    float d = tan_f_of(0x3D59B5AC); b = z * c; d = d + b;
    float e = tan_f_of(0x3E08A135); b = z * d; e = e + b;
    float f = tan_f_of(0x3EAAAA29); b = z * e; f = f + b;
    float s = f * z;
    float t = r; b = r * s; t = t + b;
    if ((q & 1) == 0)
        return t;
    return tan_f_of(0xBF800000) / t;            /* -1 / t */
}
