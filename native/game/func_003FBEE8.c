/* USA 003FBEE8 (EU 003FBEC8): fog table builder. Fills out[0..127] with the fog factor of 128 depth
 * steps (1 = no fog, 0 = fog colour) and returns f(128) - f(127), the last entry's difference. Only
 * caller 00564B90 (scene fog setup), which hands the table to 003CC288 (PICA fog LUT words, 0xE6 / 0xE8).
 *
 *   out      r0   128 floats
 *   type     r1   0 linear, 1 exp, 2 exp2, 3 exp without far cut-off, 4 exp2 without; >= 5: nothing written, 0
 *   proj     r2   projection: [+0x28] a, [+0x2C] b, [+0x38] c, [+0x3C] d (view distance from window z)
 *   start    s0   fog +0x30        end  s1   fog +0x34        density  s2   fog +0x38
 *   z0       s3   camera +0x58     z1   s4   camera +0x5C
 *
 * Per step i (0..128): z = clamp((z0 - i/128) / (z1 - z0), -1, 0) (vcmpe: > 0 -> 0, < -1 -> -1),
 * dist = (-b - a*z) / (d + c*z) (vnmla / vmla / vdiv); dist <= start -> 1; types 0-2: dist > end -> 0;
 * else linear (end - dist) / (end - start), exp(-(dist - start) * density / (end - start)) or exp of the
 * negated square (vnmul). Literal pool EU 003FC1CC: 1.0, -1/128 (0xBC000000), -1.0, 0.0.
 *
 * What was wrong: the Ghidra text (ghidra_analyzed5_v4) dropped the result of every exp call (types
 * 1-4 stored a constant 0, i.e. full fog colour at every depth: Lorule cave rooms drew as one flat
 * dark-blue screen, Link included) and modelled the vcmpe / vmrs branches with an uninitialised
 * fpscr. Rewritten from the EU machine code, instruction by instruction; exp is the game's own
 * 00590B1C so the table matches the console. Confidence: high (whole function read; caller's
 * argument order checked at EU 00564B68..00564BB4). */
#include <stdint.h>

float func_00590B1C(float x);   /* expf */

static inline float rd(uint32_t a, uint32_t o) { return *(const float *)(uintptr_t)(a + o); }

static float fog_depth(int i, float z0, float inv) {
    float z = (z0 + (float)(uint32_t)i * -0.0078125f) * inv;
    if (z > 0.0f) z = 0.0f;
    else if (z < -1.0f) z = -1.0f;
    return z;
}

float func_003FBEE8(int out_, uint32_t type, int proj_, float start, float end, float density, float z0, float z1) {
    float *out = (float *)(uintptr_t)(uint32_t)out_;
    uint32_t proj = (uint32_t)proj_;
    if (type > 4) return 0.0f;
    float inv = 1.0f / (z1 - z0);
    float range = end - start;
    float v = 0.0f;
    for (int i = 0;; i++) {
        float z = fog_depth(i, z0, inv);
        float num = -rd(proj, 0x2C) - rd(proj, 0x28) * z;
        float den = rd(proj, 0x3C) + rd(proj, 0x38) * z;
        float dist = num / den;
        if (dist <= start) {
            v = 1.0f;
        } else if (type <= 2 && dist > end) {
            v = 0.0f;
        } else if (type == 0) {
            v = (end - dist) / range;
        } else {
            float x = (dist - start) * density / range;
            v = func_00590B1C(type == 2 || type == 4 ? -(x * x) : -x);
        }
        if (i >= 128) break;
        out[i] = v;
    }
    return v - out[127];
}
