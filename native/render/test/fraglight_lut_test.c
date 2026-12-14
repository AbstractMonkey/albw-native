/* Host test of native/render/fraglight_lut.h (fragment-lighting LUT data words -> fl_lut rows).
 *
 * The tables are encoded here the way citro3d's LightLut_FromArray / LightLut_FromFunc do (value
 * 0.12, delta to the next entry sign-magnitude 1.11), decoded with fraglight_lut_word, and sampled
 * with a C copy of RENDER_FS_FRAGLIGHT's fl_lut_u / fl_lut_s (value + delta * fraction). A falling
 * table must come out as the smooth curve it encodes: no jump between neighbouring samples larger
 * than the curve's own slope allows (the banding this guards against was a drop of ~1.0 inside every
 * falling entry, one contour line per entry). fraglight_lut_repair_v1 (save states of older builds) must
 * turn every old decode into the new one. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../fraglight_lut.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
#define NEAR(a, b, eps) (fabsf((a) - (b)) <= (eps))

/* citro3d LightLut_FromArray: data[i] value, data[i + 256] difference to the next entry */
static uint32_t encode(float in, float diff) {
    uint32_t val = 0, val2 = 0;
    if (in > 0.0f) { in *= 0x1000; val = in < 0x1000 ? (uint32_t)in : 0xFFF; }
    if (diff != 0.0f) {
        if (diff < 0) { diff = -diff; val2 = 0x800; }
        diff *= 0x800;
        val2 |= diff < 0x800 ? (uint32_t)diff : 0x7FF;
    }
    return val | val2 << 12;
}

/* as citro3d LightLut_FromFunc: 256 entries of f over [0, 1] (unsigned) or [-1, 1] (signed, two's
 * complement index: 0..127 positive, 128..255 negative), each with the difference to the next one */
static void encode_func(float (*f)(float), int negative, uint32_t w[256]) {
    int min = negative ? -128 : 0, max = negative ? 128 : 256;
    for (int i = min; i < max; i++) {
        float v = f((float)i / (float)max), next = f((float)(i + 1) / (float)max);
        w[negative ? (i & 0xFF) : i] = encode(v, next - v);
    }
}

static void decode(const uint32_t w[256], float e[256][2]) {
    for (int i = 0; i < 256; i++) fraglight_lut_word(w[i], e[i]);
}

/* RENDER_FS_FRAGLIGHT fl_lut_u / fl_lut_s (fraglight.c), float for float */
static float lut_u(const float e[256][2], float x) {
    x = fminf(fmaxf(x, 0.0f), 1.0f) * 256.0f;
    int i = (int)x < 255 ? (int)x : 255;
    return e[i][0] + e[i][1] * (x - (float)i);
}
static float lut_s(const float e[256][2], float x) {
    x = fminf(fmaxf(x, -1.0f), 1.0f) * 128.0f;
    int i = (int)floorf(x);
    i = i < -128 ? -128 : i > 127 ? 127 : i;
    float d = x - (float)i;
    if (i < 0) i += 256;
    return e[i][0] + e[i][1] * d;
}

/* a Fresnel-like falloff (Schlick), a falling cosine lobe, a rising specular power */
static float f_fresnel(float x) { float k = 1.0f - x; return 0.04f + 0.96f * k * k * k * k * k; }
static float f_fall(float x) { return 0.5f + 0.5f * cosf(3.14159265f * x); }
static float f_spec(float x) { return powf(fmaxf(x, 0.0f), 8.0f); }
static float f_signed(float x) { return 0.5f - 0.45f * x * fabsf(x); }   /* falls over [-1, 1] */

/* sampled densely: the decoded table follows f, and no step between neighbouring samples exceeds
 * the curve's own change plus quantisation (a contour line would) */
static void check_smooth(const char *name, float (*f)(float), int negative) {
    uint32_t w[256];
    float e[256][2];
    encode_func(f, negative, w);
    decode(w, e);
    const int N = 8192;
    float lo = negative ? -1.0f : 0.0f, prev = 0.0f, worst_err = 0.0f, worst_step = 0.0f;
    int steps = 0;
    for (int k = 0; k <= N; k++) {
        float x = lo + (1.0f - lo) * (float)k / (float)N;
        float v = negative ? lut_s(e, x) : lut_u(e, x);
        float err = fabsf(v - f(x));
        if (err > worst_err) worst_err = err;
        if (k) {
            float xp = lo + (1.0f - lo) * (float)(k - 1) / (float)N;
            float step = fabsf(v - prev) - fabsf(f(x) - f(xp));
            if (step > worst_step) worst_step = step;
            if (step > 8.0f / 4096.0f) steps++;
        }
        prev = v;
    }
    if (worst_err > 6.0f / 4096.0f || steps)
        fprintf(stderr, "  %s: max error %.4f, max excess step %.4f, %d contour steps\n", name, worst_err, worst_step, steps);
    CHECK(worst_err <= 6.0f / 4096.0f);
    CHECK(steps == 0);
}

static void test_words(void) {
    float e[2];
    fraglight_lut_word(0x005400, e);   /* value 0x400, delta +5 */
    CHECK(NEAR(e[0], 1024.0f / 4095.0f, 1e-6f) && NEAR(e[1], 5.0f / 2047.0f, 1e-6f));
    fraglight_lut_word(0x805400, e);   /* value 0x400, delta -5 (sign bit 23, magnitude 5) */
    CHECK(NEAR(e[0], 1024.0f / 4095.0f, 1e-6f) && NEAR(e[1], -5.0f / 2047.0f, 1e-6f));
    fraglight_lut_word(0x800FFF, e);   /* -0 */
    CHECK(NEAR(e[0], 1.0f, 1e-6f) && e[1] == 0.0f);
    fraglight_lut_word(0xFFF000, e);   /* the largest fall */
    CHECK(e[0] == 0.0f && NEAR(e[1], -1.0f, 1e-6f));
    fraglight_lut_word(0x7FF000, e);   /* the largest rise */
    CHECK(NEAR(e[1], 1.0f, 1e-6f));
    fraglight_lut_word(0xFF000123u, e);   /* bits 24-31 are not part of the entry */
    CHECK(NEAR(e[0], 0x123 / 4095.0f, 1e-6f) && e[1] == 0.0f);
}

/* the decode of builds before the fix (two's-complement delta): what FLR1 save-state sections hold */
static void decode_v1(uint32_t w, float e[2]) {
    e[0] = (float)(w & 0xFFF) / 4095.0f;
    e[1] = (float)((int32_t)(w << 8) >> 20) / 2047.0f;
}

/* every 24-bit entry: an old decode repaired is bit for bit the new decode */
static void test_repair_v1_exhaustive(void) {
    unsigned bad = 0;
    for (uint32_t w = 0; w < 1u << 24; w++) {
        float o[2], n[2];
        decode_v1(w, o);
        fraglight_lut_repair_v1(o);
        fraglight_lut_word(w, n);
        if (memcmp(o, n, sizeof o)) {   /* bytes: the sign of a zero delta counts too */
            if (!bad++) fprintf(stderr, "  repair %06x: %g %g, want %g %g\n", (unsigned)w, o[0], o[1], n[0], n[1]);
        }
    }
    CHECK(bad == 0);
}

int main(void) {
    test_words();
    test_repair_v1_exhaustive();
    check_smooth("fresnel (unsigned, falling)", f_fresnel, 0);
    check_smooth("cosine (unsigned, falling)", f_fall, 0);
    check_smooth("specular (unsigned, rising)", f_spec, 0);
    check_smooth("signed (falling over [-1, 1])", f_signed, 1);
    if (fails) { fprintf(stderr, "fraglight_lut_test: %d failure(s)\n", fails); return 1; }
    printf("fraglight_lut_test: ok\n");
    return 0;
}
