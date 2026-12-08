/* PICA fog register commands in a command list: see fogcmd.h. */
#include "fogcmd.h"

enum { U_MARK, U_FOG, U_CMD, U_ZERO, U_OTHER, U_TRUNC };

static int fog_reg(uint32_t r) { return r == 0xE1 || r == 0xE6 || (r >= 0xE8 && r <= 0xEF); }

int fogcmd_is_fog(uint32_t h) {
    uint32_t reg = h & 0xFFFF, mask = (h >> 16) & 0xF, cnt = (h >> 20) & 0xFF;
    if (((h >> 28) & 7) || !mask) return 0;
    if (reg == 0xE0 && (mask & 0xA)) return 0;   /* byte 1: combiner buffer bits, byte 3: unused */
    for (uint32_t k = 0; k <= cnt; k++) {
        uint32_t r = fogcmd_reg(h, k);
        if (r != 0xE0 && !fog_reg(r)) return 0;
        if (!(h >> 31)) break;                     /* every word writes the same register */
    }
    return 1;
}

/* the unit at w[i] (i even, i < n && n - i >= 2): its length in words (even, >= 2, or n - i on U_TRUNC) and kind */
static uint32_t unit_at(const uint32_t *w, uint32_t n, uint32_t i, uint32_t mark, int *kind) {
    uint32_t h = w[i + 1];
    if (h == mark) { *kind = U_MARK; return 2; }
    uint32_t reg = h & 0xFFFF, mask = (h >> 16) & 0xF, cnt = (h >> 20) & 0xFF;
    if (((h >> 28) & 7) || reg >= 0x300) {
        *kind = U_OTHER;
        return 2;
    }
    if (!w[i] && !h) { *kind = U_ZERO; return 2; }
    if (!h) { *kind = U_OTHER; return 2; }   /* CALL size slot {size, 0} */
    if (cnt > n - i - 2) { *kind = U_TRUNC; return n - i; }
    *kind = (mask && fogcmd_is_fog(h)) ? U_FOG : U_CMD;
    return (2u + cnt + 1u) & ~1u;
}

int fogcmd_next_run(const uint32_t *w, uint32_t n, uint32_t *pos, uint32_t mark, FogRun *run) {
    uint32_t i = *pos & ~1u;
    int in = 0;
    while (i < n && n - i >= 2) {
        int kind;
        uint32_t len = unit_at(w, n, i, mark, &kind);
        if (kind == U_FOG) {
            if (!in) { in = 1; run->first = i; run->ncmd = 0; }
            run->ncmd++;
            i = (len >= n - i) ? n : i + len;
            run->end = i;
            continue;
        }
        if (in && kind != U_ZERO) break;   /* zero padding does not end a run */
        i = (len >= n - i) ? n : i + len;
    }
    if (in) { *pos = run->end; return 1; }
    *pos = n;
    return 0;
}

void fogcmd_writes(const uint32_t *w, const FogRun *run, uint32_t mark,
                   void (*fn)(void *ctx, uint32_t reg, uint32_t value, uint32_t mask), void *ctx) {
    for (uint32_t i = run->first; i < run->end && run->end - i >= 2;) {
        int kind;
        uint32_t len = unit_at(w, run->end, i, mark, &kind);
        if (kind == U_FOG) {
            uint32_t h = w[i + 1], mask = (h >> 16) & 0xF, cnt = (h >> 20) & 0xFF;
            for (uint32_t k = 0; k <= cnt; k++) fn(ctx, fogcmd_reg(h, k), k ? w[i + 1 + k] : w[i], mask);
        }
        i = (len >= run->end - i) ? run->end : i + len;
    }
}
