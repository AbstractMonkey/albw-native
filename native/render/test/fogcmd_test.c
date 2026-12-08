/* Host test of native/render/fogcmd.c (the fog command walker behind h3d_translate_fog).
 * The command shapes are the game's own: 001708A0 (fog off, 0x000100E0), 00565130 (mode + colour,
 * then 0xE6 + the 0x210-byte LUT burst), between native markers and CALL slots. */
#include <limits.h>
#include <stdio.h>

#include "../fogcmd.h"

#define MARK 0xA1B7C0DEu

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

typedef struct { int n; uint32_t reg[300], val[300], mask[300]; } Writes;
static void collect(void *ctx, uint32_t reg, uint32_t value, uint32_t mask) {
    Writes *w = ctx;
    if (w->n < 300) { w->reg[w->n] = reg; w->val[w->n] = value; w->mask[w->n] = mask; w->n++; }
}

static int runs(const uint32_t *w, uint32_t n, FogRun *out, int max) {
    uint32_t pos = 0;
    int k = 0;
    FogRun r;
    while (k < max && fogcmd_next_run(w, n, &pos, MARK, &r)) out[k++] = r;
    return k;
}

static void test_fog_off_between_markers(void) {
    /* 00170378's markers, 001708A0's fog-off pair, a CALL marker + its size slot */
    uint32_t w[] = {0x00100001, MARK, 0x00100002, MARK, 0, 0x000100E0, 0x00100003, MARK, 0x12, 0};
    FogRun r[4];
    CHECK(runs(w, 10, r, 4) == 1);
    CHECK(r[0].first == 4 && r[0].end == 6 && r[0].ncmd == 1);
    Writes wr = {0};
    fogcmd_writes(w, &r[0], MARK, collect, &wr);
    CHECK(wr.n == 1 && wr.reg[0] == 0xE0 && wr.val[0] == 0 && wr.mask[0] == 1);
}

static void test_fog_on_with_lut(void) {
    /* 00565130 with a new fog index: mode 5 + z flip, colour, LUT index 0, 128 LUT words */
    uint32_t w[2 + 4 + 2 + 130 + 2];
    uint32_t i = 0;
    w[i++] = 0x00100001; w[i++] = MARK;
    w[i++] = 5u | 1u << 16; w[i++] = 0x000500E0;
    w[i++] = 0x0032FF; w[i++] = 0x000F00E1;
    w[i++] = 0; w[i++] = 0x000F00E6;
    w[i++] = 0x1000; w[i++] = 0x07FF00E8;   /* 127 extra words, padded to an even count */
    for (int k = 1; k < 128; k++) w[i++] = 0x1000u + (uint32_t)k;
    w[i++] = 0;
    w[i++] = 0x00100002; w[i++] = MARK;
    CHECK(i == sizeof w / 4);
    FogRun r[4];
    CHECK(runs(w, i, r, 4) == 1);
    CHECK(r[0].first == 2 && r[0].end == 2 + 4 + 2 + 130 && r[0].ncmd == 4);
    Writes wr = {0};
    fogcmd_writes(w, &r[0], MARK, collect, &wr);
    CHECK(wr.n == 3 + 128);
    CHECK(wr.reg[0] == 0xE0 && wr.val[0] == 0x10005 && wr.mask[0] == 5);
    CHECK(wr.reg[1] == 0xE1 && wr.val[1] == 0x32FF && wr.mask[1] == 0xF);
    CHECK(wr.reg[2] == 0xE6 && wr.val[2] == 0);
    CHECK(wr.reg[3] == 0xE8 && wr.val[3] == 0x1000 && wr.reg[130] == 0xE8 && wr.val[130] == 0x1000 + 127);
}

static void test_not_fog(void) {
    /* 0xE0 with byte 1 (combiner buffer bits) in the mask, reserved header bits 28..30,
       a gas register in a consecutive write, a header whose parameters run past the range */
    CHECK(!fogcmd_is_fog(0x000300E0));
    CHECK(!fogcmd_is_fog(0x000F00E0));
    CHECK(!fogcmd_is_fog(0x000800E0));
    CHECK(!fogcmd_is_fog(0x000000E0));      /* no byte enabled: padding */
    CHECK(!fogcmd_is_fog(0x100500E0));      /* reserved header bits 28..30 */
    CHECK(!fogcmd_is_fog(0x400100E0));
    CHECK(!fogcmd_is_fog(0x900100E0));
    CHECK(!fogcmd_is_fog(0x801F00E1));      /* E1, E2 */
    CHECK(!fogcmd_is_fog(0x000F00E7));
    CHECK(!fogcmd_is_fog(0x000F0041));
    CHECK(fogcmd_is_fog(0x801500E0));       /* E0, E1 */
    CHECK(fogcmd_is_fog(0x803F00E8));       /* E8..EB */
    CHECK(fogcmd_is_fog(0x000400E0));       /* z flip alone */
    uint32_t w[] = {1, 0x000300E0, 0, 0x002F00E1};   /* the E1 command needs 2 more words */
    FogRun r[2];
    CHECK(runs(w, 4, r, 2) == 0);
    uint32_t w2[] = {0x32FF, 0x001F00E1, 0xDEAD};   /* one extra word, cut off at 2 words */
    CHECK(runs(w2, 2, r, 2) == 0);
    uint32_t w3[] = {0, 0x400100E0};
    CHECK(runs(w3, 2, r, 2) == 0);
    /* a non-command word with reserved bits 28..30 must not skip over a real fog command */
    uint32_t w4[] = {0, 0x402F0041, 0, 0x000100E0};
    CHECK(runs(w4, 4, r, 2) == 1 && r[0].first == 2 && r[0].end == 4);
}

static void test_zero_mask_and_truncated(void) {
    FogRun r[2];
    /* zero-mask burst with fog-shaped payload words must be skipped whole, not parsed as fog */
    uint32_t zm1[] = {0, 0x00200041, 0, 0x000100E0};
    CHECK(runs(zm1, 4, r, 2) == 0);
    /* odd extra count zero-mask burst whose alignment padding holds a fog-shaped word */
    uint32_t zm2[] = {0, 0x00100041, 0xDEAD, 0x000100E0};
    CHECK(runs(zm2, 4, r, 2) == 0);
    /* zero-mask burst skipped whole followed by a real fog command */
    uint32_t zm3[] = {0, 0x00200041, 0, 0x000100E0, 5, 0x000500E0};
    CHECK(runs(zm3, 6, r, 2) == 1 && r[0].first == 4 && r[0].end == 6 && r[0].ncmd == 1);
    /* truncated non-fog bursts (both normal and zero-mask) stop before reading payload words */
    uint32_t tr1[] = {7, 0x004F0041, 0, 0x000100E0};
    CHECK(runs(tr1, 4, r, 2) == 0);
    uint32_t tr2[] = {0, 0x00400041, 0, 0x000100E0};
    CHECK(runs(tr2, 4, r, 2) == 0);
    /* valid run immediately before a truncated burst still returns the valid run, then stops */
    uint32_t tr3[] = {0, 0x000100E0, 7, 0x004F0041, 0, 0x000100E0};
    uint32_t pos = 0;
    CHECK(fogcmd_next_run(tr3, 6, &pos, MARK, &r[0]) == 1 && r[0].first == 0 && r[0].end == 2 && pos == 2);
    CHECK(fogcmd_next_run(tr3, 6, &pos, MARK, &r[1]) == 0 && pos == 6);
}

static void test_overflow_and_split_lut_shape(void) {
    FogRun r;
    uint32_t pos = UINT32_MAX - 1u;
    CHECK(fogcmd_next_run(NULL, UINT32_MAX, &pos, MARK, &r) == 0 && pos == UINT32_MAX);
    pos = UINT32_MAX;
    CHECK(fogcmd_next_run(NULL, UINT32_MAX, &pos, MARK, &r) == 0 && pos == UINT32_MAX);
    pos = 0;
    CHECK(fogcmd_next_run(NULL, 0, &pos, MARK, &r) == 0 && pos == 0);
    pos = 0;
    CHECK(fogcmd_next_run(NULL, 1, &pos, MARK, &r) == 0 && pos == 1);

    /* split LUT upload shape: 0xE6 = 64 in one buffer, 0xE8 entry in the next */
    uint32_t b1[] = {64, 0x000F00E6};
    uint32_t b2[] = {0x2000u, 0x000F00E8};
    pos = 0;
    CHECK(fogcmd_next_run(b1, 2, &pos, MARK, &r) == 1 && r.first == 0 && r.end == 2);
    Writes wr = {0};
    fogcmd_writes(b1, &r, MARK, collect, &wr);
    CHECK(wr.n == 1 && wr.reg[0] == 0xE6 && wr.val[0] == 64 && wr.mask[0] == 0xF);
    pos = 0;
    CHECK(fogcmd_next_run(b2, 2, &pos, MARK, &r) == 1 && r.first == 0 && r.end == 2);
    wr.n = 0;
    fogcmd_writes(b2, &r, MARK, collect, &wr);
    CHECK(wr.n == 1 && wr.reg[0] == 0xE8 && wr.val[0] == 0x2000u && wr.mask[0] == 0xF);
}

static void test_runs_split_and_padding(void) {
    uint32_t w[] = {
        0, 0x000100E0,            /* run 1 */
        0, 0,                     /* zero padding (003CC1E4): the run goes on */
        0x123456, 0x000F00E1,
        7, 0x002F0041,            /* other register, 2 extra words that look like a fog header */
        0, 0x000100E0,
        0, 0x00100009,            /* a marker token in the header slot is just a token */
        0x00100004, MARK,
        5, 0x000500E0,            /* run 2 */
    };
    uint32_t n = sizeof w / 4;
    FogRun r[4];
    CHECK(runs(w, n, r, 4) == 2);
    CHECK(r[0].first == 0 && r[0].end == 6 && r[0].ncmd == 2);
    CHECK(r[1].first == 14 && r[1].end == 16 && r[1].ncmd == 1);
    Writes wr = {0};
    fogcmd_writes(w, &r[0], MARK, collect, &wr);
    CHECK(wr.n == 2 && wr.reg[0] == 0xE0 && wr.reg[1] == 0xE1 && wr.val[1] == 0x123456);
}

static void test_alignment_and_end(void) {
    /* an odd start position is rounded down; the last command's padding word may be missing */
    uint32_t w[] = {0, 0x000100E0, 9, 0x001F00E1, 0xAB};
    uint32_t pos = 1;
    FogRun r;
    CHECK(fogcmd_next_run(w, 5, &pos, MARK, &r) == 1);
    CHECK(r.first == 0 && r.end == 5 && r.ncmd == 2 && pos == 5);
    CHECK(fogcmd_next_run(w, 5, &pos, MARK, &r) == 0 && pos == 5);
    Writes wr = {0};
    fogcmd_writes(w, &r, MARK, collect, &wr);
    CHECK(wr.n == 3 && wr.reg[1] == 0xE1 && wr.val[1] == 9 && wr.reg[2] == 0xE1 && wr.val[2] == 0xAB);
}

int main(void) {
    test_fog_off_between_markers();
    test_fog_on_with_lut();
    test_not_fog();
    test_zero_mask_and_truncated();
    test_overflow_and_split_lut_shape();
    test_runs_split_and_padding();
    test_alignment_and_end();
    if (fails) { fprintf(stderr, "fogcmd_test: %d failure(s)\n", fails); return 1; }
    printf("fogcmd_test: ok\n");
    return 0;
}
