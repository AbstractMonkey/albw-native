/* Checks for native/compilefix/func_00591804.c (armcc libm tanf, issue #69): every quadrant
 * returns a value (the Ghidra text called a null "saved lr" in the odd quadrants), close to the
 * host tanf (the original's polynomial is within a few ulp), with the special cases of the ARM
 * code (NaN, +-inf -> EDOM and NaN, tiny -> x). Large arguments link against the production
 * Payne-Hanek reducer native/robust/func_005919C4.c with the standard 8-word 2/pi table. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdint.h>

float func_00591804(float x);
static int fails, nerrno, last_err;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
uint32_t func_00100986(uint32_t err) { nerrno++; last_err = (int)err; return 0; }
/* Standard binary expansion of 2/pi (8 words = 256 bits, covering all finite float exponents
 * up to FLT_MAX) read by the production Payne-Hanek reducer native/robust/func_005919C4.c. */
const uint32_t data_006C3A04[8] = {
    0x00000000u, 0xA2F9836Eu, 0x4E441529u, 0xFC2757D1u,
    0xF534DDC0u, 0xDB629599u, 0x3C439041u, 0xFE5163ABu,
};

static uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float from_bits(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
/* distance in ulps between two finite floats of the same sign */
static uint32_t ulps(float a, float b) {
    int32_t ia = (int32_t)bits(a), ib = (int32_t)bits(b);
    if ((ia < 0) != (ib < 0)) return (a == b) ? 0 : 0xFFFFFFFFu;
    return ia > ib ? (uint32_t)(ia - ib) : (uint32_t)(ib - ia);
}
/* relative error against the double-precision tan (tanf near a pole is ill-conditioned) */
static int close_to(float x, float got) {
    double want = tan((double)x);
    if (!isfinite(got)) return 0;
    double err = fabs((double)got - want), mag = fabs(want);
    return err <= 4e-6 * (mag > 1e-30 ? mag : 1e-30) || ulps(got, (float)want) <= 4;
}

int main(void) {
    /* odd quadrants (the crash): (pi/4, 3pi/4) mod pi, both signs, small and reduced ranges */
    const float odd[] = { 0.8f, 1.0f, 1.2f, 1.5f, 2.0f, 2.3f, -0.9f, -1.3f, -2.2f, 4.0f, 5.0f,
                          -4.5f, 100.6f, 1000.3f, 12000.9f };
    for (unsigned i = 0; i < sizeof odd / sizeof odd[0]; i++) {
        float r = func_00591804(odd[i]);
        if (!close_to(odd[i], r)) printf("  odd x=%g got %.9g want %.9g\n", odd[i], r, tan(odd[i]));
        CHECK(close_to(odd[i], r));
    }
    /* even quadrants and the Payne-Hanek range */
    const float even[] = { 0.001f, 0.1f, 0.5f, 0.78f, -0.6f, 3.0f, -3.1f, 6.0f, 20000.0f, -98765.4f, 1e6f,
                           1e10f, -1e20f, 3.4e38f };
    for (unsigned i = 0; i < sizeof even / sizeof even[0]; i++) {
        float r = func_00591804(even[i]);
        if (!close_to(even[i], r)) printf("  even x=%g got %.9g want %.9g\n", even[i], r, tan(even[i]));
        CHECK(close_to(even[i], r));
    }
    /* both sides of the 0x46490E49 Cody-Waite / Payne-Hanek threshold (positive and negative) */
    const uint32_t edge_bits[] = { 0x46490E48u, 0x46490E49u, 0xC6490E48u, 0xC6490E49u };
    for (unsigned i = 0; i < sizeof edge_bits / sizeof edge_bits[0]; i++) {
        float x = from_bits(edge_bits[i]);
        float r = func_00591804(x);
        if (!close_to(x, r)) printf("  edge 0x%08x x=%g got %.9g want %.9g\n", edge_bits[i], x, r, tan((double)x));
        CHECK(close_to(x, r));
    }
    /* sweep: half field-of-view angles of a projection, 1..179 degrees */
    for (int deg = 1; deg < 180; deg++) {
        float x = (float)deg * 0.017453292f * 0.5f;
        CHECK(close_to(x, func_00591804(x)));
    }
    /* tiny: x itself, no errno */
    CHECK(bits(func_00591804(1e-9f)) == bits(1e-9f) && bits(func_00591804(-0.0f)) == bits(-0.0f));
    CHECK(bits(func_00591804(1e-40f)) == bits(1e-40f) && nerrno == 0);
    /* NaN in -> NaN out, no errno; +-inf -> EDOM (1) and NaN */
    CHECK(isnan(func_00591804(NAN)) && nerrno == 0);
    CHECK(isnan(func_00591804(INFINITY)) && nerrno == 1 && last_err == 1);
    CHECK(isnan(func_00591804(-INFINITY)) && nerrno == 2);

    printf("tanf_test: %s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
