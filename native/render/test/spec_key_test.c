/* Standalone unit & property tests for native/render/spec_key.{h,c}.
 * Pure C11 + libc (no GL/SDL). Compile with both -m32 and -m64:
 *   clang -m32 -std=gnu11 -O1 -Wall -Wextra -Werror -fno-strict-aliasing \
 *         native/render/spec_key.c native/render/test/spec_key_test.c -lm -o /tmp/spec_key_test32
 * Optional CLI arg: path to a read-only copy of programs.cache to print real-world stats.
 */
#include "../spec_key.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(cond)                                                                         \
    do {                                                                                    \
        if (!(cond)) {                                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                 \
            g_failures++;                                                                   \
        }                                                                                   \
    } while (0)

static int32_t pack3(int a, int b, int c) {
    return (int32_t)(((unsigned)a & 15u) | (((unsigned)b & 15u) << 4) | (((unsigned)c & 15u) << 8));
}

/* Make a clean pass-through TEV pipeline (stages 1..5 copy prev -> prev). */
static void init_passthrough(SpecKey *k, int32_t base_id) {
    memset(k, 0, sizeof(*k));
    k->base_id = base_id;
    for (int i = 0; i < 6; i++) {
        k->src[i * 4 + 0] = pack3(i == 0 ? 0 : 15, 0, 0);
        k->src[i * 4 + 1] = pack3(i == 0 ? 0 : 15, 0, 0);
        k->src[i * 4 + 2] = 0;
        k->src[i * 4 + 3] = 0;
        k->cmb[i * 4 + 0] = 0;
        k->cmb[i * 4 + 1] = 0;
        k->cmb[i * 4 + 2] = 0;
        k->cmb[i * 4 + 3] = 0;
    }
}

/* ================================================================== 1. Layout */

static void test_layout(void) {
    CHECK(sizeof(SpecKey) == 264);
    CHECK(SPEC_KEY_REC_INTS == 66);
    CHECK(offsetof(SpecKey, base_id) == 0);
    CHECK(offsetof(SpecKey, src) == 1 * 4);
    CHECK(offsetof(SpecKey, cmb) == 25 * 4);
    CHECK(offsetof(SpecKey, buf) == 49 * 4);
    CHECK(offsetof(SpecKey, tc) == 51 * 4);
    CHECK(offsetof(SpecKey, fl) == 54 * 4);
}

/* ================================================================== 2. TEV operands & DOT3_RGBA */

static void test_tev_operands_and_dot3(void) {
    /* Verify arg masking for all combine ops (0..9 + out-of-range) */
    const int exp_rgb[12] = {1, 2, 2, 2, 3, 2, 2, 2, 3, 3, 1, 1};
    const int exp_a[12] = {1, 2, 2, 2, 3, 2, 1, 1, 3, 3, 1, 1};

    for (int c = 0; c < 12; c++) {
        SpecKey k;
        init_passthrough(&k, 0);
        /* Stage 5 with noisy upper bits and unused arg nibbles */
        k.cmb[5 * 4 + 0] = (c == 11) ? -1 : c;
        k.cmb[5 * 4 + 1] = (c == 11) ? -2 : c;
        k.src[5 * 4 + 0] = (int32_t)0x7ABC0345u;
        k.src[5 * 4 + 2] = (int32_t)0x7DEF0123u;
        k.src[5 * 4 + 1] = (int32_t)0x71230450u;
        k.src[5 * 4 + 3] = (int32_t)0x74560101u;
        k.cmb[5 * 4 + 2] = 1;
        k.cmb[5 * 4 + 3] = 2;
        k.tc[0] = 7;

        spec_key_canonicalize(&k, 0, 0);

        uint32_t mask_rgb = exp_rgb[c] == 1 ? 0x00Fu : exp_rgb[c] == 2 ? 0x0FFu : 0xFFFu;
        CHECK((uint32_t)k.src[5 * 4 + 0] == (0x0345u & mask_rgb));
        CHECK((uint32_t)k.src[5 * 4 + 2] == (0x0123u & mask_rgb));
        CHECK(k.cmb[5 * 4 + 0] == ((c <= 9) ? c : 0));
        CHECK(k.cmb[5 * 4 + 2] == 1);

        if (c == 7) {
            /* DOT3_RGBA ignores alpha inputs/combiner/scale completely */
            CHECK(k.src[5 * 4 + 1] == 0);
            CHECK(k.src[5 * 4 + 3] == 0);
            CHECK(k.cmb[5 * 4 + 1] == 0);
            CHECK(k.cmb[5 * 4 + 3] == 0);
        } else {
            uint32_t mask_a = exp_a[c] == 1 ? 0x00Fu : exp_a[c] == 2 ? 0x0FFu : 0xFFFu;
            CHECK((uint32_t)k.src[5 * 4 + 1] == (0x0450u & mask_a));
            CHECK((uint32_t)k.src[5 * 4 + 3] == (0x0101u & mask_a));
            int expected_ca = (c == 1 || c == 2 || c == 3 || c == 4 || c == 5 || c == 8 || c == 9) ? c : 0;
            CHECK(k.cmb[5 * 4 + 1] == expected_ca);
            CHECK(k.cmb[5 * 4 + 3] == 2);
        }
    }

    /* DOT3_RGBA on stage 4 where stage 5 ONLY reads prev.a (overwrites RGB with v_color):
     * Stage 4's RGB MUST remain live because DOT3_RGBA copies rgb.r -> prev.a! */
    {
        SpecKey k;
        init_passthrough(&k, 6);
        k.cmb[4 * 4 + 0] = 7; /* DOT3_RGBA */
        k.src[4 * 4 + 0] = pack3(1, 3, 14); /* fprim, t0, const(unused) */
        k.src[4 * 4 + 2] = pack3(0, 0, 1);
        k.src[4 * 4 + 1] = pack3(2, 4, 5); /* alpha ignored by DOT3_RGBA */
        k.src[4 * 4 + 3] = pack3(1, 1, 1);
        k.cmb[4 * 4 + 1] = 1;
        k.cmb[4 * 4 + 3] = 2;

        /* Stage 5: RGB = v_color (does NOT read prev.rgb), Alpha = prev.a */
        k.cmb[5 * 4 + 0] = 0;
        k.src[5 * 4 + 0] = pack3(0, 0, 0);
        k.cmb[5 * 4 + 1] = 0;
        k.src[5 * 4 + 1] = pack3(15, 0, 0);

        k.tc[0] = 7;
        k.fl[0] = 2;
        k.fl[1] = 0x7F;
        spec_key_canonicalize(&k, 1, 0);

        CHECK(k.cmb[4 * 4 + 0] == 7);
        CHECK(k.src[4 * 4 + 0] == pack3(1, 3, 0));
        CHECK(k.src[4 * 4 + 1] == 0);
        CHECK(k.cmb[4 * 4 + 1] == 0);
        CHECK(k.cmb[4 * 4 + 3] == 0);
        /* fprim.rgb is live through stage 4 DOT3_RGBA -> fl[0] must stay 2, t0 must stay enabled */
        CHECK(k.fl[0] == 2);
        CHECK(k.tc[0] == 1);
    }
}

/* ================================================================== 3. TEV Liveness & Buffer Delay */

static void test_tev_liveness_and_buffer(void) {
    /* Case A: Stage 0 reads fprim, Stage 1 overwrites prev with v_color (no prev/buf read).
     * Stage 0 must be dead-code-eliminated and fl[0..11] zeroed! */
    {
        SpecKey k;
        init_passthrough(&k, 6);
        k.src[0 * 4 + 0] = pack3(1, 0, 0); /* fprim */
        k.src[0 * 4 + 1] = pack3(1, 0, 0);
        k.src[1 * 4 + 0] = pack3(0, 0, 0); /* v_color (kills prev from stage 0) */
        k.src[1 * 4 + 1] = pack3(0, 0, 0);
        k.fl[0] = 3;
        k.fl[1] = 0x7F;
        k.fl[2] = 0x155;
        k.fl[3] = 0x7F;
        for (int i = 0; i < 8; i++) k.fl[4 + i] = i;

        spec_key_canonicalize(&k, 1, 0);
        CHECK(k.src[0 * 4 + 0] == 0 && k.src[0 * 4 + 1] == 0);
        for (int i = 0; i < 12; i++) CHECK(k.fl[i] == 0);
    }

    /* Case B: 1-stage buffer delay!
     * Stage 0 computes fprim and sets buf_update_rgb (bit 0).
     * Stage 1 overwrites prev with v_color and sets buf_update_rgb (bit 1) (unused!).
     * Stage 2 reads buf (src=13 -> gets Stage 0's output!).
     * Stages 3..5 pass prev through and never read buf.
     * Result: Stage 0 RGB is LIVE (and fl stays active), bit 0 kept, bit 1 cleared! */
    {
        SpecKey k;
        init_passthrough(&k, 6);
        k.src[0 * 4 + 0] = pack3(1, 0, 0); /* fprim.rgb */
        k.src[0 * 4 + 1] = pack3(3, 0, 0); /* t0.a (dead, since buf_a bit 0 is 0 and stage 1 kills prev.a) */
        k.src[1 * 4 + 0] = pack3(0, 0, 0); /* v_color (kills prev.rgb) */
        k.src[1 * 4 + 1] = pack3(0, 0, 0); /* v_color (kills prev.a) */
        k.cmb[2 * 4 + 0] = 1;              /* MODULATE prev.rgb * buf.rgb */
        k.src[2 * 4 + 0] = pack3(15, 13, 0);
        k.buf[0] = 0x33; /* bits 0,1 plus bogus bits 4,5 */
        k.buf[1] = 0x3F; /* all dead since nothing reads buf.a */
        k.tc[0] = 1;
        k.fl[0] = 2;
        k.fl[1] = (1 << 2) | (1 << 0); /* SP + D0 */

        spec_key_canonicalize(&k, 1, 0);
        CHECK(k.buf[0] == 1);      /* bit 0 kept, bit 1 & bits 4..5 cleared */
        CHECK(k.buf[1] == 0);      /* all alpha buf updates dead */
        CHECK(k.src[0 * 4 + 0] == pack3(1, 0, 0));
        CHECK(k.src[0 * 4 + 1] == 0); /* stage 0 alpha was dead -> t0 unused */
        CHECK(k.tc[0] == 0);
        CHECK(k.fl[0] == 2);       /* fprim.rgb is live */
        CHECK(k.fl[1] == (1 << 2)); /* SP kept, D0 cleared since fsec not read */
    }

    /* Case C: Stage 0 sets buf_update_rgb (bit 0), Stage 1 reads buf (src=13).
     * Due to 1-stage delay, Stage 1's buf is initial tev_bufcol, NOT Stage 0's output!
     * Stages 2..5 do NOT read buf -> bit 0 is DEAD! */
    {
        SpecKey k;
        init_passthrough(&k, 6);
        k.src[0 * 4 + 0] = pack3(1, 0, 0); /* fprim */
        k.src[1 * 4 + 0] = pack3(13, 0, 0); /* reads initial buf, kills prev from stage 0 */
        k.src[1 * 4 + 1] = pack3(0, 0, 0);
        k.buf[0] = 1; /* bit 0: writes next after stage 0 -> only visible at stage >= 2 */
        k.fl[0] = 1;

        spec_key_canonicalize(&k, 1, 0);
        CHECK(k.buf[0] == 0);
        CHECK(k.src[0 * 4 + 0] == 0);
        CHECK(k.fl[0] == 0);
    }

    /* Case D: Cross-channel op dependency:
     * Stage 1 RGB uses op_rgb=2 (prev.a), Stage 1 Alpha uses op_a=2 (prev.r).
     * Stage 0 RGB uses fprim, Stage 0 Alpha uses t1. Both must stay live! */
    {
        SpecKey k;
        init_passthrough(&k, 6);
        k.src[0 * 4 + 0] = pack3(1, 0, 0); /* fprim.rgb -> prev_0.rgb */
        k.src[0 * 4 + 1] = pack3(4, 0, 0); /* t1.a -> prev_0.a */
        k.src[1 * 4 + 0] = pack3(15, 0, 0);
        k.src[1 * 4 + 2] = pack3(2, 0, 0); /* op_rgb=2: prev_0.a */
        k.src[1 * 4 + 1] = pack3(15, 0, 0);
        k.src[1 * 4 + 3] = pack3(2, 0, 0); /* op_a=2: prev_0.r */
        k.tc[0] = 2;
        k.fl[0] = 1;

        spec_key_canonicalize(&k, 1, 0);
        CHECK(k.src[0 * 4 + 0] == pack3(1, 0, 0));
        CHECK(k.src[0 * 4 + 1] == pack3(4, 0, 0));
        CHECK(k.tc[0] == 2);
        CHECK(k.fl[0] == 1);
    }
}

/* ================================================================== 4. tc & fl Canonicalization */

static void test_tc_and_fl_canonicalize(void) {
    /* !has_fl zeroes fl[0..11] even if TEV reads src==1 */
    {
        SpecKey k;
        init_passthrough(&k, 2);
        k.src[0 * 4 + 0] = pack3(1, 0, 0);
        k.fl[0] = 4;
        k.fl[1] = 0x7F;
        k.fl[2] = 0x1F7;
        k.fl[3] = 0x7F;
        k.fl[4] = 3;
        spec_key_canonicalize(&k, 0, 0);
        for (int i = 0; i < 12; i++) CHECK(k.fl[i] == 0);
    }

    /* fl[0] == 0 zeroes fl[1..11] */
    {
        SpecKey k;
        init_passthrough(&k, 6);
        k.src[0 * 4 + 0] = pack3(1, 0, 0);
        k.fl[0] = 0;
        k.fl[1] = 0x7F;
        k.fl[2] = 0x1FF;
        k.fl[3] = 0x7F;
        for (int i = 0; i < 8; i++) k.fl[4 + i] = i + 1;
        spec_key_canonicalize(&k, 1, 0);
        for (int i = 0; i < 12; i++) CHECK(k.fl[i] == 0);
    }

    /* desktop_fl_on_only collapses active FL to fl[0]=1, fl[1..11]=0, and preserves tc[0] */
    {
        SpecKey k;
        init_passthrough(&k, 6);
        k.src[0 * 4 + 0] = pack3(1, 0, 0); /* fprim */
        k.tc[0] = 7; /* t0, t1, t2 enabled (could be read by runtime bump uniform) */
        k.tc[1] = 5; /* non-zero -> normalized to 1 */
        k.tc[2] = 2; /* proj -> preserved */
        k.fl[0] = 4;
        k.fl[1] = 0x7F;
        k.fl[2] = 0x155;
        k.fl[3] = 0x7F;
        for (int i = 0; i < 8; i++) k.fl[4 + i] = i;

        spec_key_canonicalize(&k, 1, 1);
        CHECK(k.fl[0] == 1);
        for (int i = 1; i < 12; i++) CHECK(k.fl[i] == 0);
        CHECK(k.tc[0] == 7);
        CHECK(k.tc[1] == 1);
        CHECK(k.tc[2] == 2);
    }

    /* desktop_fl_on_only == 0: LUT masking (RR on, RG/RB off), bump_mode==0 clears bits 6..8,
     * slot 7 (fl[11]) cleared, tc[1]/tc[2] cleared when t2/t0 disabled */
    {
        SpecKey k;
        init_passthrough(&k, 6);
        k.cmb[0 * 4 + 0] = 2; /* ADD fprim.rgb + fsec.rgb */
        k.src[0 * 4 + 0] = pack3(1, 2, 0);
        k.src[0 * 4 + 1] = pack3(0, 0, 0); /* v_color.a -> neither fprim.a nor fsec.a read */
        k.tc[0] = 0;
        k.tc[1] = 1;
        k.tc[2] = 1;

        k.fl[0] = 3;
        /* Enable D0(0), SP(2), FR(3), RR(6); disable D1(1), RB(4), RG(5) */
        k.fl[1] = (1 << 0) | (1 << 2) | (1 << 3) | (1 << 6) | 0xF80;
        /* fsel=3, clamp_hl=1, unused bit3=1, bump_mode=0, bump_sel=2, bump_renorm=1 */
        k.fl[2] = 3 | 4 | 8 | (0 << 4) | (2 << 6) | (1 << 8) | (1 << 12);
        k.fl[3] = 0xFF; /* abs all set */
        for (int i = 0; i < 8; i++) k.fl[4 + i] = i + 1;

        spec_key_canonicalize(&k, 1, 0);
        CHECK(k.tc[0] == 0 && k.tc[1] == 0 && k.tc[2] == 0);
        CHECK(k.fl[0] == 3);
        /* FR(3) cleared because neither fprim.a nor fsec.a is read! D0(0), SP(2), RR(6) kept. */
        int exp_luts = (1 << 0) | (1 << 2) | (1 << 6);
        CHECK(k.fl[1] == exp_luts);
        /* fsel cleared, unused bit3 cleared, bump bits 6..8 cleared -> only clamp_hl (4) remains */
        CHECK(k.fl[2] == 4);
        CHECK(k.fl[3] == exp_luts);
        CHECK(k.fl[4 + 0] == 1); /* D0 kept */
        CHECK(k.fl[4 + 1] == 0); /* D1 cleared */
        CHECK(k.fl[4 + 2] == 3); /* SP kept */
        CHECK(k.fl[4 + 3] == 0); /* FR cleared */
        CHECK(k.fl[4 + 4] == 0); /* RB cleared */
        CHECK(k.fl[4 + 5] == 0); /* RG cleared */
        CHECK(k.fl[4 + 6] == 7); /* RR kept */
        CHECK(k.fl[4 + 7] == 0); /* padding slot 7 always cleared */
    }

    /* Bump map enabled (bm=1, bs=1 -> t1, renorm=1) preserves t1 in tc[0] and bump bits in fl[2] */
    {
        SpecKey k;
        init_passthrough(&k, 6);
        k.src[0 * 4 + 0] = pack3(1, 0, 0); /* fprim.rgb */
        k.src[0 * 4 + 1] = pack3(1, 0, 0); /* fprim.a */
        k.tc[0] = 7;
        k.tc[1] = 1;
        k.tc[2] = 1;
        k.fl[0] = 1;
        k.fl[1] = (1 << 3); /* FR */
        k.fl[2] = 1 | (1 << 4) | (1 << 6) | (1 << 8); /* fsel=1, bm=1, bs=1(t1), renorm=1 */
        k.fl[3] = (1 << 3);
        k.fl[4 + 3] = 2; /* FR sel = N.V */

        spec_key_canonicalize(&k, 1, 0);
        CHECK(k.tc[0] == 2); /* only t1 kept (used by bump) */
        CHECK(k.tc[1] == 0); /* t2 disabled -> tc[1] zeroed */
        CHECK(k.tc[2] == 0); /* t0 disabled -> tc[2] zeroed */
        CHECK(k.fl[1] == (1 << 3));
        CHECK(k.fl[2] == (1 | (1 << 4) | (1 << 6) | (1 << 8)));
        CHECK(k.fl[3] == (1 << 3));
        CHECK(k.fl[4 + 3] == 2);
    }

    /* Only fprim.a read with FR off: fl[0] MUST remain > 0 so pa=1.0 (not 0.0 when n==0)! */
    {
        SpecKey k;
        init_passthrough(&k, 6);
        k.src[0 * 4 + 0] = pack3(0, 0, 0); /* v_color.rgb */
        k.src[0 * 4 + 1] = pack3(1, 0, 0); /* fprim.a */
        k.fl[0] = 2;
        k.fl[1] = 0x7F;
        k.fl[2] = 0; /* fsel=0 */
        spec_key_canonicalize(&k, 1, 0);
        CHECK(k.fl[0] == 2);
        CHECK(k.fl[1] == 0); /* no LUT affects pa when fsel==0 */
        CHECK(k.fl[2] == 0);
    }
}

/* ================================================================== 5. CPU Reference FS_TEV Fuzz */

typedef struct {
    float r, g, b, a;
} Vec4;

static float clampf(float x, float lo, float hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

static Vec4 ref_src(int s, Vec4 v_color, Vec4 fprim, Vec4 fsec, Vec4 t0, Vec4 t1, Vec4 t2, Vec4 buf, Vec4 k, Vec4 prev) {
    switch (s) {
    case 0:
        return (Vec4){clampf(v_color.r, 0, 1), clampf(v_color.g, 0, 1), clampf(v_color.b, 0, 1), clampf(v_color.a, 0, 1)};
    case 1: return fprim;
    case 2: return fsec;
    case 3: return t0;
    case 4: return t1;
    case 5: return t2;
    case 13: return buf;
    case 14: return k;
    case 15: return prev;
    default: return (Vec4){0, 0, 0, 0};
    }
}

static void ref_op_rgb(int o, Vec4 v, float out[3]) {
    switch (o) {
    case 1: out[0] = 1 - v.r; out[1] = 1 - v.g; out[2] = 1 - v.b; break;
    case 2: out[0] = out[1] = out[2] = v.a; break;
    case 3: out[0] = out[1] = out[2] = 1 - v.a; break;
    case 4: out[0] = out[1] = out[2] = v.r; break;
    case 5: out[0] = out[1] = out[2] = 1 - v.r; break;
    case 8: out[0] = out[1] = out[2] = v.g; break;
    case 9: out[0] = out[1] = out[2] = 1 - v.g; break;
    case 12: out[0] = out[1] = out[2] = v.b; break;
    case 13: out[0] = out[1] = out[2] = 1 - v.b; break;
    default: out[0] = v.r; out[1] = v.g; out[2] = v.b; break;
    }
}

static float ref_op_a(int o, Vec4 v) {
    switch (o) {
    case 1: return 1 - v.a;
    case 2: return v.r;
    case 3: return 1 - v.r;
    case 4: return v.g;
    case 5: return 1 - v.g;
    case 6: return v.b;
    case 7: return 1 - v.b;
    default: return v.a;
    }
}

static void ref_cmb3(int c, const float a[3], const float b[3], const float d[3], float out[3]) {
    for (int i = 0; i < 3; i++) {
        switch (c) {
        case 1: out[i] = a[i] * b[i]; break;
        case 2: out[i] = fminf(a[i] + b[i], 1.0f); break;
        case 3: out[i] = clampf(a[i] + b[i] - 0.5f, 0.0f, 1.0f); break;
        case 4: out[i] = a[i] * d[i] + b[i] * (1.0f - d[i]); break;
        case 5: out[i] = fmaxf(a[i] - b[i], 0.0f); break;
        case 8: out[i] = fminf(a[i] * b[i] + d[i], 1.0f); break;
        case 9: out[i] = fminf(a[i] + b[i], 1.0f) * d[i]; break;
        default: out[i] = a[i]; break;
        }
    }
    if (c == 6 || c == 7) {
        float dp = (a[0] - 0.5f) * (b[0] - 0.5f) + (a[1] - 0.5f) * (b[1] - 0.5f) + (a[2] - 0.5f) * (b[2] - 0.5f);
        float v = clampf(4.0f * dp, 0.0f, 1.0f);
        out[0] = out[1] = out[2] = v;
    }
}

static float ref_cmb1(int c, float a, float b, float d) {
    switch (c) {
    case 1: return a * b;
    case 2: return fminf(a + b, 1.0f);
    case 3: return clampf(a + b - 0.5f, 0.0f, 1.0f);
    case 4: return a * d + b * (1.0f - d);
    case 5: return fmaxf(a - b, 0.0f);
    case 8: return fminf(a * b + d, 1.0f);
    case 9: return fminf(a + b, 1.0f) * d;
    default: return a;
    }
}

/* Exact CPU reference model of FS_TEV + simplified synthetic fl_compute using every fl bit.
 * `fl_runtime` supplies the active fl_cfg/fl_in values (matching either baked constants under
 * SPEC_FL or live runtime uniforms when desktop_fl_on_only collapses active FL to fl[0]=1).
 * `spot_mask` models per-light spot attenuation flag (f & 8 in fraglight.c). */
static Vec4 ref_eval_fs_split(const SpecKey *k,
                              const int32_t fl_runtime[12],
                              int has_fl,
                              int spot_mask,
                              Vec4 v_color,
                              Vec4 tex0_2d,
                              Vec4 tex0_cube,
                              Vec4 tex0_proj,
                              Vec4 tex1,
                              Vec4 tex2_tc1,
                              Vec4 tex2_tc2,
                              Vec4 tev_bufcol,
                              const Vec4 tev_const[6]) {
    Vec4 t0 = {0, 0, 0, 0}, t1 = {0, 0, 0, 0}, t2 = {0, 0, 0, 0};
    if ((k->tc[0] & 1) != 0) {
        if (k->tc[2] == 1) t0 = tex0_cube;
        else if (k->tc[2] == 2) t0 = tex0_proj;
        else t0 = tex0_2d;
    }
    if ((k->tc[0] & 2) != 0) t1 = tex1;
    if ((k->tc[0] & 4) != 0) t2 = (k->tc[1] != 0) ? tex2_tc1 : tex2_tc2;

    Vec4 fprim = {0, 0, 0, 0}, fsec = {0, 0, 0, 0};
    if (has_fl && k->fl[0] != 0 && fl_runtime && fl_runtime[0] != 0) {
        /* Synthetic model matching exact dependency graph of RENDER_FS_FRAGLIGHT */
        int bm = (fl_runtime[2] >> 4) & 3;
        float bump_v = 0.0f;
        if (bm != 0) {
            int bs = (fl_runtime[2] >> 6) & 3;
            Vec4 bt = (bs == 0) ? t0 : (bs == 1) ? t1 : t2;
            bump_v = 0.1f * bt.r + 0.07f * bt.g + (((fl_runtime[2] >> 8) & 1) ? 0.03f : 0.01f * bt.b) + 0.02f * (float)bm;
        }
        float n_f = (float)fl_runtime[0] * 0.05f;
        /* In fraglight.c: f bit 3 (8) is set iff (spot_mask & (1<<id)) && (fl_cfg.y & (1<<FLI_SP)). */
        float sp = (spot_mask && (((fl_runtime[1] >> 2) & 1) != 0))
                       ? (0.5f + 0.05f * (float)fl_runtime[4 + 2] + (((fl_runtime[3] >> 2) & 1) ? 0.02f : 0.0f))
                       : 1.0f;
        float d0 = (((fl_runtime[1] >> 0) & 1) != 0)
                       ? (0.3f + 0.04f * (float)fl_runtime[4 + 0] + (((fl_runtime[3] >> 0) & 1) ? 0.02f : 0.0f))
                       : 1.0f;
        float d1 = (((fl_runtime[1] >> 1) & 1) != 0)
                       ? (0.4f + 0.04f * (float)fl_runtime[4 + 1] + (((fl_runtime[3] >> 1) & 1) ? 0.02f : 0.0f))
                       : 1.0f;
        float rr = (((fl_runtime[1] >> 6) & 1) != 0)
                       ? (0.25f + 0.03f * (float)fl_runtime[4 + 6] + (((fl_runtime[3] >> 6) & 1) ? 0.02f : 0.0f))
                       : 1.0f;
        float rg = (((fl_runtime[1] >> 5) & 1) != 0)
                       ? (0.25f + 0.03f * (float)fl_runtime[4 + 5] + (((fl_runtime[3] >> 5) & 1) ? 0.02f : 0.0f))
                       : rr;
        float rb = (((fl_runtime[1] >> 4) & 1) != 0)
                       ? (0.25f + 0.03f * (float)fl_runtime[4 + 4] + (((fl_runtime[3] >> 4) & 1) ? 0.02f : 0.0f))
                       : rr;
        float chl = (((fl_runtime[2] >> 2) & 1) != 0) ? 0.7f : 1.0f;
        float pa = 1.0f, sa = 1.0f;
        int fsel = fl_runtime[2] & 3;
        if ((((fl_runtime[1] >> 3) & 1) != 0) && fsel != 0) {
            float fr = clampf(0.2f + 0.05f * (float)fl_runtime[4 + 3] + (((fl_runtime[3] >> 3) & 1) ? 0.04f : 0.0f) + bump_v, 0, 1);
            if ((fsel & 1) != 0) pa = fr;
            if ((fsel & 2) != 0) sa = fr;
        }
        fprim.r = clampf((0.2f + n_f + bump_v) * sp, 0, 1);
        fprim.g = clampf((0.3f + n_f + bump_v) * sp, 0, 1);
        fprim.b = clampf((0.4f + n_f + bump_v) * sp, 0, 1);
        fprim.a = clampf(pa, 0, 1);
        fsec.r = clampf((d0 * 0.3f + d1 * rr * 0.4f + bump_v) * chl * sp, 0, 1);
        fsec.g = clampf((d0 * 0.3f + d1 * rg * 0.4f + bump_v) * chl * sp, 0, 1);
        fsec.b = clampf((d0 * 0.3f + d1 * rb * 0.4f + bump_v) * chl * sp, 0, 1);
        fsec.a = clampf(sa, 0, 1);
    }

    Vec4 prev = {0, 0, 0, 0};
    Vec4 buf = tev_bufcol;
    Vec4 next = tev_bufcol;
    for (int i = 0; i < 6; i++) {
        uint32_t sx = (uint32_t)k->src[i * 4 + 0];
        uint32_t sy = (uint32_t)k->src[i * 4 + 1];
        uint32_t sz = (uint32_t)k->src[i * 4 + 2];
        uint32_t sw = (uint32_t)k->src[i * 4 + 3];
        int mx = k->cmb[i * 4 + 0], my = k->cmb[i * 4 + 1], mz = k->cmb[i * 4 + 2], mw = k->cmb[i * 4 + 3];
        Vec4 kv = tev_const[i];

        float a[3], b[3], c[3], rgb[3];
        ref_op_rgb((int)(sz & 15u), ref_src((int)(sx & 15u), v_color, fprim, fsec, t0, t1, t2, buf, kv, prev), a);
        ref_op_rgb((int)((sz >> 4) & 15u), ref_src((int)((sx >> 4) & 15u), v_color, fprim, fsec, t0, t1, t2, buf, kv, prev), b);
        ref_op_rgb((int)((sz >> 8) & 15u), ref_src((int)((sx >> 8) & 15u), v_color, fprim, fsec, t0, t1, t2, buf, kv, prev), c);
        ref_cmb3(mx, a, b, c, rgb);
        float srgb = (float)(1 << mz);
        for (int j = 0; j < 3; j++) rgb[j] = fminf(rgb[j] * srgb, 1.0f);

        float al;
        if (mx == 7) {
            al = rgb[0];
        } else {
            float aa = ref_op_a((int)(sw & 15u), ref_src((int)(sy & 15u), v_color, fprim, fsec, t0, t1, t2, buf, kv, prev));
            float ab = ref_op_a((int)((sw >> 4) & 15u), ref_src((int)((sy >> 4) & 15u), v_color, fprim, fsec, t0, t1, t2, buf, kv, prev));
            float ac = ref_op_a((int)((sw >> 8) & 15u), ref_src((int)((sy >> 8) & 15u), v_color, fprim, fsec, t0, t1, t2, buf, kv, prev));
            al = fminf(ref_cmb1(my, aa, ab, ac) * (float)(1 << mw), 1.0f);
        }

        prev = (Vec4){rgb[0], rgb[1], rgb[2], al};
        buf = next;
        if (i < 4 && ((((uint32_t)k->buf[0] >> (unsigned)i) & 1u) != 0u)) {
            next.r = prev.r;
            next.g = prev.g;
            next.b = prev.b;
        }
        if (i < 4 && ((((uint32_t)k->buf[1] >> (unsigned)i) & 1u) != 0u)) {
            next.a = prev.a;
        }
    }
    return prev;
}

static Vec4 ref_eval_fs(const SpecKey *k,
                        int has_fl,
                        Vec4 v_color,
                        Vec4 tex0_2d,
                        Vec4 tex0_cube,
                        Vec4 tex0_proj,
                        Vec4 tex1,
                        Vec4 tex2_tc1,
                        Vec4 tex2_tc2,
                        Vec4 tev_bufcol,
                        const Vec4 tev_const[6]) {
    return ref_eval_fs_split(k, k->fl, has_fl, 1, v_color, tex0_2d, tex0_cube, tex0_proj, tex1,
                             tex2_tc1, tex2_tc2, tev_bufcol, tev_const);
}

static uint32_t xorshift32(uint32_t *st) {
    uint32_t x = *st;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *st = x;
    return x;
}

static void random_spec_key(uint32_t *rng, SpecKey *k) {
    static const int srcs[10] = {0, 1, 2, 3, 4, 5, 6, 13, 14, 15};
    memset(k, 0, sizeof(*k));
    k->base_id = (int32_t)(xorshift32(rng) % 66u);
    for (int i = 0; i < 6; i++) {
        int sr0 = srcs[xorshift32(rng) % 10u], sr1 = srcs[xorshift32(rng) % 10u], sr2 = srcs[xorshift32(rng) % 10u];
        int sa0 = srcs[xorshift32(rng) % 10u], sa1 = srcs[xorshift32(rng) % 10u], sa2 = srcs[xorshift32(rng) % 10u];
        k->src[i * 4 + 0] = pack3(sr0, sr1, sr2) | (int32_t)((xorshift32(rng) & 3u) << 12);
        k->src[i * 4 + 1] = pack3(sa0, sa1, sa2) | (int32_t)((xorshift32(rng) & 3u) << 12);
        k->src[i * 4 + 2] = pack3((int)(xorshift32(rng) & 15u), (int)(xorshift32(rng) & 15u), (int)(xorshift32(rng) & 15u));
        k->src[i * 4 + 3] = pack3((int)(xorshift32(rng) & 15u), (int)(xorshift32(rng) & 15u), (int)(xorshift32(rng) & 15u));
        k->cmb[i * 4 + 0] = (int32_t)(xorshift32(rng) % 12u); /* includes out-of-range 10, 11 */
        k->cmb[i * 4 + 1] = (int32_t)(xorshift32(rng) % 12u);
        k->cmb[i * 4 + 2] = (int32_t)(xorshift32(rng) % 3u);
        k->cmb[i * 4 + 3] = (int32_t)(xorshift32(rng) % 3u);
    }
    k->buf[0] = (int32_t)(xorshift32(rng) & 0xFFu);
    k->buf[1] = (int32_t)(xorshift32(rng) & 0xFFu);
    k->tc[0] = (int32_t)(xorshift32(rng) & 0x1Fu);
    k->tc[1] = (int32_t)(xorshift32(rng) & 0x3u);
    k->tc[2] = (int32_t)(xorshift32(rng) & 0x3u);
    k->fl[0] = (int32_t)(xorshift32(rng) % 5u); /* 0..4 */
    k->fl[1] = (int32_t)(xorshift32(rng) & 0xFFu);
    k->fl[2] = (int32_t)(xorshift32(rng) & 0x3FFu);
    k->fl[3] = (int32_t)(xorshift32(rng) & 0xFFu);
    for (int i = 0; i < 8; i++) k->fl[4 + i] = (int32_t)(xorshift32(rng) & 7u);
}

static void test_fuzz_equivalence_and_idempotency(void) {
    uint32_t rng = 0x12345678u;
    const Vec4 v_color = {0.23f, 0.57f, 0.81f, 0.44f};
    const Vec4 tex0_2d = {0.11f, 0.29f, 0.67f, 0.91f};
    const Vec4 tex0_cube = {0.73f, 0.41f, 0.19f, 0.37f};
    const Vec4 tex0_proj = {0.61f, 0.83f, 0.13f, 0.53f};
    const Vec4 tex1 = {0.31f, 0.64f, 0.92f, 0.25f};
    const Vec4 tex2_tc1 = {0.47f, 0.15f, 0.88f, 0.72f};
    const Vec4 tex2_tc2 = {0.85f, 0.52f, 0.27f, 0.63f};
    const Vec4 tev_bufcol = {0.39f, 0.77f, 0.51f, 0.18f};
    const Vec4 tev_const[6] = {
        {0.12f, 0.34f, 0.56f, 0.78f}, {0.91f, 0.21f, 0.43f, 0.65f},
        {0.33f, 0.66f, 0.99f, 0.11f}, {0.55f, 0.44f, 0.33f, 0.22f},
        {0.71f, 0.17f, 0.82f, 0.28f}, {0.26f, 0.62f, 0.49f, 0.94f},
    };

    for (int iter = 0; iter < 4000; iter++) {
        SpecKey orig;
        random_spec_key(&rng, &orig);

        for (int has_fl = 0; has_fl <= 1; has_fl++) {
            for (int spot_mask = 0; spot_mask <= 1; spot_mask++) {
                /* Semantic equivalence check under full specialization (desktop_fl_on_only = 0) */
                SpecKey c0 = orig;
                spec_key_canonicalize(&c0, has_fl, 0);

                Vec4 r_orig = ref_eval_fs_split(&orig, orig.fl, has_fl, spot_mask, v_color, tex0_2d, tex0_cube,
                                                tex0_proj, tex1, tex2_tc1, tex2_tc2, tev_bufcol, tev_const);
                Vec4 r_can0 = ref_eval_fs_split(&c0, c0.fl, has_fl, spot_mask, v_color, tex0_2d, tex0_cube,
                                                tex0_proj, tex1, tex2_tc1, tex2_tc2, tev_bufcol, tev_const);
                CHECK(fabsf(r_orig.r - r_can0.r) < 1e-6f);
                CHECK(fabsf(r_orig.g - r_can0.g) < 1e-6f);
                CHECK(fabsf(r_orig.b - r_can0.b) < 1e-6f);
                CHECK(fabsf(r_orig.a - r_can0.a) < 1e-6f);

                /* Semantic equivalence under desktop_fl_on_only = 1:
                 * When c1.fl[0] != 0, SPEC_FL is omitted and fl_cfg/fl_in remain runtime uniforms
                 * holding orig.fl; when c1.fl[0] == 0, SPEC_FL bakes fl_cfg=0. */
                SpecKey c1 = orig;
                spec_key_canonicalize(&c1, has_fl, 1);
                const int32_t *fl_u = (c1.fl[0] != 0) ? orig.fl : c1.fl;
                Vec4 r_can1 = ref_eval_fs_split(&c1, fl_u, has_fl, spot_mask, v_color, tex0_2d, tex0_cube,
                                                tex0_proj, tex1, tex2_tc1, tex2_tc2, tev_bufcol, tev_const);
                CHECK(fabsf(r_orig.r - r_can1.r) < 1e-6f);
                CHECK(fabsf(r_orig.g - r_can1.g) < 1e-6f);
                CHECK(fabsf(r_orig.b - r_can1.b) < 1e-6f);
                CHECK(fabsf(r_orig.a - r_can1.a) < 1e-6f);

                /* Semantic equivalence of production two-pass canonicalization:
                 * pass 1 lossless (desktop_fl_on_only = 0) -> pass 2 desktop FL_ON (1). */
                SpecKey c01 = c0;
                spec_key_canonicalize(&c01, has_fl, 1);
                const int32_t *fl_u01 = (c01.fl[0] != 0) ? orig.fl : c01.fl;
                Vec4 r_can01 = ref_eval_fs_split(&c01, fl_u01, has_fl, spot_mask, v_color, tex0_2d, tex0_cube,
                                                 tex0_proj, tex1, tex2_tc1, tex2_tc2, tev_bufcol, tev_const);
                CHECK(fabsf(r_orig.r - r_can01.r) < 1e-6f);
                CHECK(fabsf(r_orig.g - r_can01.g) < 1e-6f);
                CHECK(fabsf(r_orig.b - r_can01.b) < 1e-6f);
                CHECK(fabsf(r_orig.a - r_can01.a) < 1e-6f);
            }

            /* Idempotency check for single-pass (0, 1) and two-pass (0 -> 1) canonicalization */
            for (int fl_on = 0; fl_on <= 1; fl_on++) {
                SpecKey k1 = orig;
                spec_key_canonicalize(&k1, has_fl, fl_on);
                SpecKey k2 = k1;
                spec_key_canonicalize(&k2, has_fl, fl_on);
                CHECK(spec_key_equal(&k1, &k2));
            }
            {
                SpecKey k01 = orig;
                spec_key_canonicalize(&k01, has_fl, 0);
                spec_key_canonicalize(&k01, has_fl, 1);
                SpecKey k01_again = k01;
                spec_key_canonicalize(&k01_again, has_fl, 1);
                CHECK(spec_key_equal(&k01, &k01_again));
            }
        }
    }
}

/* ================================================================== 5b. Desktop FL_ON + Debug Mode Checks */

static void test_desktop_fl_on_and_debug_expectations(void) {
    const Vec4 v_color = {0.25f, 0.50f, 0.75f, 0.90f};
    const Vec4 tex0_2d = {0.15f, 0.35f, 0.65f, 0.85f};
    const Vec4 tex0_cube = {0.62f, 0.31f, 0.21f, 0.41f};
    const Vec4 tex0_proj = {0.55f, 0.72f, 0.19f, 0.66f};
    const Vec4 tex1 = {0.28f, 0.64f, 0.91f, 0.33f};
    const Vec4 tex2_tc1 = {0.42f, 0.19f, 0.83f, 0.77f};
    const Vec4 tex2_tc2 = {0.81f, 0.49f, 0.23f, 0.58f};
    const Vec4 tev_bufcol = {0.40f, 0.70f, 0.50f, 0.20f};
    const Vec4 tev_const[6] = {
        {0.1f, 0.2f, 0.3f, 0.4f}, {0.5f, 0.6f, 0.7f, 0.8f},
        {0.2f, 0.4f, 0.6f, 0.8f}, {0.9f, 0.7f, 0.5f, 0.3f},
        {0.3f, 0.5f, 0.7f, 0.9f}, {0.8f, 0.6f, 0.4f, 0.2f},
    };

    /* 1. Bump mapping on each texture unit (bs = 0, 1, 2) under desktop_fl_on_only = 1:
     * TEV only reads fprim (never directly reads t0/t1/t2), yet bump_mode != 0 samples bs.
     * desktop_fl_on_only=1 MUST preserve tc[0] so runtime uniform fl_cfg.z can read any unit. */
    for (int bs = 0; bs < 3; bs++) {
        for (int bm = 1; bm <= 2; bm++) {
            SpecKey orig;
            init_passthrough(&orig, 6);
            orig.src[0 * 4 + 0] = pack3(1, 0, 0); /* fprim.rgb */
            orig.src[0 * 4 + 1] = pack3(1, 0, 0); /* fprim.a */
            orig.tc[0] = (1 << bs);               /* only bump unit enabled */
            orig.tc[1] = 1;
            orig.tc[2] = 2;
            orig.fl[0] = 2;
            orig.fl[1] = (1 << 0) | (1 << 2) | (1 << 3); /* D0 | SP | FR */
            orig.fl[2] = 3 | (bm << 4) | (bs << 6) | (1 << 8);
            orig.fl[3] = orig.fl[1];
            orig.fl[4 + 2] = 4;
            orig.fl[4 + 3] = 2;

            SpecKey c1 = orig;
            spec_key_canonicalize(&c1, 1, 1);
            CHECK(c1.fl[0] == 1);
            CHECK((c1.tc[0] & (1 << bs)) != 0); /* bump texture unit preserved */
            if (bs == 2) CHECK(c1.tc[1] == 1);
            if (bs == 0) CHECK(c1.tc[2] == 2);

            for (int spot = 0; spot <= 1; spot++) {
                Vec4 r_orig = ref_eval_fs_split(&orig, orig.fl, 1, spot, v_color, tex0_2d, tex0_cube,
                                                tex0_proj, tex1, tex2_tc1, tex2_tc2, tev_bufcol, tev_const);
                Vec4 r_c1 = ref_eval_fs_split(&c1, orig.fl, 1, spot, v_color, tex0_2d, tex0_cube,
                                              tex0_proj, tex1, tex2_tc1, tex2_tc2, tev_bufcol, tev_const);
                CHECK(fabsf(r_orig.r - r_c1.r) < 1e-6f);
                CHECK(fabsf(r_orig.g - r_c1.g) < 1e-6f);
                CHECK(fabsf(r_orig.b - r_c1.b) < 1e-6f);
                CHECK(fabsf(r_orig.a - r_c1.a) < 1e-6f);
            }
        }
    }

    /* 2. Fresnel (fsel = 1, 2, 3) & spot attenuation via per-light spot_mask (0 vs 1):
     * Verify desktop_fl_on_only = 1 produces exact parity with runtime orig.fl. */
    for (int fsel = 0; fsel <= 3; fsel++) {
        for (int fr_on = 0; fr_on <= 1; fr_on++) {
            for (int sp_on = 0; sp_on <= 1; sp_on++) {
                SpecKey orig;
                init_passthrough(&orig, 7);
                orig.cmb[0 * 4 + 0] = 2; /* ADD fprim.rgb + fsec.rgb */
                orig.src[0 * 4 + 0] = pack3(1, 2, 0);
                orig.cmb[0 * 4 + 1] = 1; /* MODULATE fprim.a * fsec.a */
                orig.src[0 * 4 + 1] = pack3(1, 2, 0);
                orig.fl[0] = 3;
                orig.fl[1] = (1 << 0) | (sp_on << 2) | (fr_on << 3) | (1 << 6);
                orig.fl[2] = fsel | 4; /* fsel + clamp_hl */
                orig.fl[3] = orig.fl[1];
                orig.fl[4 + 2] = 4;
                orig.fl[4 + 3] = 2;

                SpecKey c1 = orig;
                spec_key_canonicalize(&c1, 1, 1);
                CHECK(c1.fl[0] == 1);

                for (int spot = 0; spot <= 1; spot++) {
                    Vec4 r_orig = ref_eval_fs_split(&orig, orig.fl, 1, spot, v_color, tex0_2d, tex0_cube,
                                                    tex0_proj, tex1, tex2_tc1, tex2_tc2, tev_bufcol, tev_const);
                    Vec4 r_c1 = ref_eval_fs_split(&c1, orig.fl, 1, spot, v_color, tex0_2d, tex0_cube,
                                                  tex0_proj, tex1, tex2_tc1, tex2_tc2, tev_bufcol, tev_const);
                    CHECK(fabsf(r_orig.r - r_c1.r) < 1e-6f);
                    CHECK(fabsf(r_orig.g - r_c1.g) < 1e-6f);
                    CHECK(fabsf(r_orig.b - r_c1.b) < 1e-6f);
                    CHECK(fabsf(r_orig.a - r_c1.a) < 1e-6f);
                }
            }
        }
    }

    /* 3. ALBW_FS_DEBUG expectations:
     * When ALBW_FS_DEBUG != 0 (DBGOUT 1..7), FS_TEV overrides o_color directly with t0 / fprim / fsec
     * even if TEV stages only read v_color! Therefore canonicalization MUST be bypassed when dbg != 0
     * (spec_cache_load(..., canonicalize=0, ...)); verify canonicalize=1 strips unused t0/fl while
     * canonicalize=0 preserves them intact. */
    {
        SpecKey dbg_key;
        init_passthrough(&dbg_key, 6);
        dbg_key.src[0 * 4 + 0] = pack3(0, 0, 0); /* TEV only reads v_color */
        dbg_key.src[0 * 4 + 1] = pack3(0, 0, 0);
        dbg_key.tc[0] = 1;                       /* t0 enabled (used by DBGOUT == 1/5) */
        dbg_key.fl[0] = 2;                       /* FL active (used by DBGOUT == 3/6) */
        dbg_key.fl[1] = (1 << 0) | (1 << 6);

        SpecKey canon = dbg_key;
        spec_key_canonicalize(&canon, 1, 0);
        CHECK(canon.tc[0] == 0 && canon.fl[0] == 0); /* normal mode strips dead t0/fl */

        const char *tmp = "/tmp/spec_key_test_dbg_cache.bin";
        CHECK(spec_cache_compact(tmp, 6, 60, &dbg_key, 1) == 1);
        SpecKey *loaded = NULL;
        size_t n = 0;
        SpecCacheStats st;
        /* dbg != 0 loads with canonicalize=0 -> preserves tc[0] and fl[0..11] untouched */
        CHECK(spec_cache_load(tmp, 6, 60, 0, 0, &loaded, &n, &st) == 1);
        CHECK(n == 1 && spec_key_equal(&loaded[0], &dbg_key));
        free(loaded);
        remove(tmp);
    }
}

/* ================================================================== 6. SpecSet & Hashing */

static void test_spec_set_and_hash(void) {
    /* Zero-initialized set works cleanly */
    SpecSet s;
    memset(&s, 0, sizeof(s));
    SpecKey probe;
    init_passthrough(&probe, 0);
    CHECK(spec_set_count(&s) == 0);
    CHECK(spec_set_contains(&s, &probe) == 0);
    CHECK(spec_set_insert(&s, &probe) == 1);
    CHECK(spec_set_count(&s) == 1);
    CHECK(spec_set_contains(&s, &probe) == 1);
    CHECK(spec_set_insert(&s, &probe) == 0);
    spec_set_free(&s);
    spec_set_free(&s); /* double free safe */

    /* Resize & stress test with 5000 unique keys */
    CHECK(spec_set_init(&s, 16) == 1);
    const int N = 5000;
    SpecKey *keys = (SpecKey *)malloc((size_t)N * sizeof(SpecKey));
    CHECK(keys != NULL);
    uint32_t rng = 0xCAFEBABEu;
    for (int i = 0; i < N; i++) {
        random_spec_key(&rng, &keys[i]);
        keys[i].base_id = i; /* guarantee uniqueness */
        CHECK(spec_set_insert(&s, &keys[i]) == 1);
    }
    CHECK(spec_set_count(&s) == (size_t)N);

    for (int i = 0; i < N; i++) {
        CHECK(spec_set_contains(&s, &keys[i]) == 1);
        CHECK(spec_set_insert(&s, &keys[i]) == 0);
    }

    /* Single-bit flips across every int32 field must not match */
    SpecKey base;
    init_passthrough(&base, 10000);
    uint64_t h0 = spec_key_hash(&base);
    int diff_hashes = 0;
    for (size_t w = 0; w < SPEC_KEY_REC_INTS; w++) {
        SpecKey mod = base;
        int32_t *words = (int32_t *)&mod;
        words[w] ^= 1;
        CHECK(!spec_key_equal(&base, &mod));
        CHECK(spec_set_contains(&s, &mod) == 0);
        if (spec_key_hash(&mod) != h0) diff_hashes++;
    }
    CHECK(diff_hashes == SPEC_KEY_REC_INTS);

    free(keys);
    spec_set_free(&s);
}

/* ================================================================== 7. Disk Cache Load & Compact */

static void test_cache_io(void) {
    const char *path = "/tmp/spec_key_test_cache.bin";
    remove(path);

    SpecKey *loaded = NULL;
    size_t n = 0;
    SpecCacheStats st;

    /* Missing file -> 0 */
    CHECK(spec_cache_load(path, 6, 60, 1, 0, &loaded, &n, &st) == 0);
    CHECK(loaded == NULL && n == 0 && st.version == 0);

    /* Corrupt/short file -> 0 */
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    fwrite("BADMAGIC", 1, 8, f);
    fclose(f);
    CHECK(spec_cache_load(path, 6, 60, 1, 0, &loaded, &n, &st) == 0);
    CHECK(st.version == 0);

    /* Write ALBWSPC1 with:
     *   rec0: base_id=1 (valid)
     *   rec1: base_id=1 (exact duplicate of rec0)
     *   rec2: base_id=1 (different dead arg nibble -> duplicates rec0 after canonicalize!)
     *   rec3: base_id=999 (out-of-range invalid)
     *   rec4: base_id=7 (H3D with active FL)
     *   trailing 37 junk bytes (truncated tail)
     */
    SpecKey r0, r2, r3, r4;
    init_passthrough(&r0, 1);
    r0.src[0 * 4 + 0] = pack3(3, 0, 0);
    r0.tc[0] = 1;

    r2 = r0;
    r2.src[0 * 4 + 0] = pack3(3, 14, 15); /* unused arg1/arg2 for REPLACE */
    r2.fl[0] = 3;                         /* ignored because base_id < 6 (!has_fl) */

    init_passthrough(&r3, 999);

    init_passthrough(&r4, 7);
    r4.src[0 * 4 + 0] = pack3(1, 0, 0); /* fprim */
    r4.fl[0] = 2;
    r4.fl[1] = (1 << 2);
    r4.fl[4 + 2] = 4;

    f = fopen(path, "wb");
    CHECK(f != NULL);
    int32_t hdr[2] = {6, 60};
    fwrite(SPEC_CACHE_MAGIC_V1, 1, 8, f);
    fwrite(hdr, sizeof(hdr), 1, f);
    fwrite(&r0, sizeof(SpecKey), 1, f);
    fwrite(&r0, sizeof(SpecKey), 1, f);
    fwrite(&r2, sizeof(SpecKey), 1, f);
    fwrite(&r3, sizeof(SpecKey), 1, f);
    fwrite(&r4, sizeof(SpecKey), 1, f);
    uint8_t junk[37];
    memset(junk, 0xAB, sizeof(junk));
    fwrite(junk, 1, sizeof(junk), f);
    fclose(f);

    /* Wrong header counts -> 0 */
    CHECK(spec_cache_load(path, 7, 60, 1, 0, &loaded, &n, &st) == 0);
    CHECK(spec_cache_load(path, 6, 61, 1, 0, &loaded, &n, &st) == 0);

    /* Load without canonicalize: rec0, rec2, rec4 are 3 unique; rec1 is 1 dup; rec3 is 1 invalid */
    CHECK(spec_cache_load(path, 6, 60, 0, 0, &loaded, &n, &st) == 1);
    CHECK(st.version == 1);
    CHECK(st.raw_records == 5);
    CHECK(st.invalid_records == 1);
    CHECK(st.dup_records == 1);
    CHECK(st.loaded_records == 3 && n == 3);
    CHECK(st.truncated_tail == 1);
    CHECK(st.changed_by_canon == 0);
    free(loaded);

    /* Load with canonicalize (desktop_fl_on_only = 0): rec2 collapses into rec0 -> 2 unique! */
    CHECK(spec_cache_load(path, 6, 60, 1, 0, &loaded, &n, &st) == 1);
    CHECK(st.version == 1);
    CHECK(st.raw_records == 5);
    CHECK(st.invalid_records == 1);
    CHECK(st.dup_records == 2);
    CHECK(st.loaded_records == 2 && n == 2);
    CHECK(st.truncated_tail == 1);
    CHECK(st.changed_by_canon == 1);

    /* Compact to ALBWSPC2 and reload */
    CHECK(spec_cache_compact(path, 6, 60, loaded, n) == 1);
    SpecKey *reloaded = NULL;
    size_t n2 = 0;
    CHECK(spec_cache_load(path, 6, 60, 1, 0, &reloaded, &n2, &st) == 1);
    CHECK(st.version == 2);
    CHECK(st.raw_records == 2);
    CHECK(st.invalid_records == 0);
    CHECK(st.dup_records == 0);
    CHECK(st.loaded_records == 2 && n2 == 2);
    CHECK(st.truncated_tail == 0);
    CHECK(st.changed_by_canon == 0);
    CHECK(spec_key_equal(&loaded[0], &reloaded[0]));
    CHECK(spec_key_equal(&loaded[1], &reloaded[1]));

    /* Compact overwrite again (tests replacing existing file) */
    CHECK(spec_cache_compact(path, 6, 60, reloaded, n2) == 1);

    free(loaded);
    free(reloaded);
    remove(path);
}

/* ================================================================== 8. Optional Real Cache Report */

static void inspect_real_cache(const char *path) {
    SpecKey *raw_unique = NULL, *canon0 = NULL, *canon1 = NULL;
    size_t n_raw = 0, n_c0 = 0, n_c1 = 0;
    SpecCacheStats st_raw, st_c0, st_c1;

    /* Read header first so we use exact {rprog_count, max_variants} from the file */
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "ERROR: cannot open %s\n", path);
        g_failures++;
        return;
    }
    char magic[8];
    int32_t hdr[2];
    if (fread(magic, 1, 8, f) != 8 || fread(hdr, sizeof(hdr), 1, f) != 1) {
        fclose(f);
        fprintf(stderr, "ERROR: bad header in %s\n", path);
        g_failures++;
        return;
    }
    fclose(f);

    int ok_raw = spec_cache_load(path, hdr[0], hdr[1], 0, 0, &raw_unique, &n_raw, &st_raw);
    int ok_c0 = spec_cache_load(path, hdr[0], hdr[1], 1, 0, &canon0, &n_c0, &st_c0);
    int ok_c1 = spec_cache_load(path, hdr[0], hdr[1], 1, 1, &canon1, &n_c1, &st_c1);
    CHECK(ok_raw == 1 && ok_c0 == 1 && ok_c1 == 1);

    size_t base_raw = 0, h3d_raw = 0, base_c0 = 0, h3d_c0 = 0, base_c1 = 0, h3d_c1 = 0;
    uint32_t rng = 0x5EED1234u;
    for (size_t i = 0; i < n_raw; i++) {
        if (raw_unique[i].base_id < hdr[0]) base_raw++;
        else h3d_raw++;

        /* Verify semantic equivalence of canonicalization on every real game record */
        int has_fl = (raw_unique[i].base_id >= hdr[0]);
        SpecKey can = raw_unique[i];
        spec_key_canonicalize(&can, has_fl, 0);
        for (int s = 0; s < 8; s++) {
            Vec4 vc = {(float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f,
                       (float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f};
            Vec4 t0a = {(float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f,
                        (float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f};
            Vec4 t0b = {(float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f,
                        (float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f};
            Vec4 t0c = {(float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f,
                        (float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f};
            Vec4 t1 = {(float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f,
                       (float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f};
            Vec4 t2a = {(float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f,
                        (float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f};
            Vec4 t2b = {(float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f,
                        (float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f};
            Vec4 bc = {(float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f,
                       (float)(xorshift32(&rng) & 255u) / 255.f, (float)(xorshift32(&rng) & 255u) / 255.f};
            Vec4 kc[6];
            for (int j = 0; j < 6; j++) {
                kc[j].r = (float)(xorshift32(&rng) & 255u) / 255.f;
                kc[j].g = (float)(xorshift32(&rng) & 255u) / 255.f;
                kc[j].b = (float)(xorshift32(&rng) & 255u) / 255.f;
                kc[j].a = (float)(xorshift32(&rng) & 255u) / 255.f;
            }
            Vec4 o0 = ref_eval_fs(&raw_unique[i], has_fl, vc, t0a, t0b, t0c, t1, t2a, t2b, bc, kc);
            Vec4 o1 = ref_eval_fs(&can, has_fl, vc, t0a, t0b, t0c, t1, t2a, t2b, bc, kc);
            CHECK(fabsf(o0.r - o1.r) < 1e-6f);
            CHECK(fabsf(o0.g - o1.g) < 1e-6f);
            CHECK(fabsf(o0.b - o1.b) < 1e-6f);
            CHECK(fabsf(o0.a - o1.a) < 1e-6f);
        }
    }
    for (size_t i = 0; i < n_c0; i++) {
        if (canon0[i].base_id < hdr[0]) base_c0++;
        else h3d_c0++;
        SpecKey again = canon0[i];
        spec_key_canonicalize(&again, again.base_id >= hdr[0], 0);
        CHECK(spec_key_equal(&canon0[i], &again));
    }
    for (size_t i = 0; i < n_c1; i++) {
        if (canon1[i].base_id < hdr[0]) base_c1++;
        else h3d_c1++;
        SpecKey again = canon1[i];
        spec_key_canonicalize(&again, again.base_id >= hdr[0], 1);
        CHECK(spec_key_equal(&canon1[i], &again));
    }

    printf("REAL CACHE REPORT (%s):\n", path);
    printf("  header:            %.8s rprog_count=%d max_variants=%d\n", magic, hdr[0], hdr[1]);
    printf("  raw records:       %zu (invalid=%zu, truncated_tail=%d)\n", st_raw.raw_records, st_raw.invalid_records,
           st_raw.truncated_tail);
    printf("  raw unique:        %zu (base=%zu, h3d=%zu, exact_dups=%zu)\n", n_raw, base_raw, h3d_raw,
           st_raw.dup_records);
    printf("  canon (fl_on=0):   %zu (base=%zu, h3d=%zu, dups=%zu, -%.1f%% vs raw_unique)\n", n_c0, base_c0, h3d_c0,
           st_c0.dup_records, n_raw ? 100.0 * (double)(n_raw - n_c0) / (double)n_raw : 0.0);
    printf("  canon (fl_on=1):   %zu (base=%zu, h3d=%zu, dups=%zu, -%.1f%% vs raw_unique)\n", n_c1, base_c1, h3d_c1,
           st_c1.dup_records, n_raw ? 100.0 * (double)(n_raw - n_c1) / (double)n_raw : 0.0);

    free(raw_unique);
    free(canon0);
    free(canon1);
}

int main(int argc, char **argv) {
    test_layout();
    test_tev_operands_and_dot3();
    test_tev_liveness_and_buffer();
    test_tc_and_fl_canonicalize();
    test_fuzz_equivalence_and_idempotency();
    test_desktop_fl_on_and_debug_expectations();
    test_spec_set_and_hash();
    test_cache_io();
    if (argc > 1) {
        inspect_real_cache(argv[1]);
    }
    if (g_failures == 0) {
        printf("spec_key_test (%zu-bit): ALL PASSED\n", sizeof(void *) * 8);
        return 0;
    }
    fprintf(stderr, "spec_key_test (%zu-bit): %d FAILURES\n", sizeof(void *) * 8, g_failures);
    return 1;
}
