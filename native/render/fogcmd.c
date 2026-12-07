/* PICA fog register commands in a command list: see fogcmd.h. */
#include "fogcmd.h"

enum { U_MARK, U_FOG, U_CMD, U_ZERO, U_OTHER };

static int fog_reg(uint32_t r) { return r == 0xE1 || r == 0xE6 || (r >= 0xE8 && r <= 0xEF); }

int fogcmd_is_fog(uint32_t h) {
    uint32_t reg = h & 0xFFFF, mask = (h >> 16) & 0xF, cnt = (h >> 20) & 0xFF;
    if (!mask) return 0;
    if (reg == 0xE0 && (mask & 0xA)) return 0;   /* byte 1: combiner buffer bits, byte 3: unused */
    for (uint32_t k = 0; k <= cnt; k++) {
        uint32_t r = fogcmd_reg(h, k);
        if (r != 0xE0 && !fog_reg(r)) return 0;
        if (!(h >> 31)) break;                     /* every word writes the same register */
    }
    return 1;
}

/* the unit at w[i] (i even, i + 1 < n): its length in words (even, >= 2) and kind */
static uint32_t unit_at(const uint32_t *w, uint32_t n, uint32_t i, uint32_t mark, int *kind) {
    uint32_t h = w[i + 1];
    if (h == mark) { *kind = U_MARK; return 2; }
    uint32_t reg = h & 0xFFFF, mask = (h >> 16) & 0xF, cnt = (h >> 20) & 0xFF;
    if (!mask || reg >= 0x300 || i + 2 + cnt > n) {
        *kind = (!w[i] && !h) ? U_ZERO : U_OTHER;
        return 2;
    }
    *kind = fogcmd_is_fog(h) ? U_FOG : U_CMD;
    return (2 + cnt + 1) & ~1u;
}

int fogcmd_next_run(const uint32_t *w, uint32_t n, uint32_t *pos, uint32_t mark, FogRun *run) {
    uint32_t i = *pos & ~1u;
    int in = 0;
    while (i + 1 < n) {
        int kind;
        uint32_t len = unit_at(w, n, i, mark, &kind);
        if (kind == U_FOG) {
            if (!in) { in = 1; run->first = i; run->ncmd = 0; }
            run->ncmd++;
            i += len;
            if (i > n) i = n;
            run->end = i;
            continue;
        }
        if (in && kind != U_ZERO) break;   /* zero padding does not end a run */
        i += len;
    }
    if (in) { *pos = run->end; return 1; }
    *pos = n;
    return 0;
}

void fogcmd_writes(const uint32_t *w, const FogRun *run, uint32_t mark,
                   void (*fn)(void *ctx, uint32_t reg, uint32_t value, uint32_t mask), void *ctx) {
    for (uint32_t i = run->first; i + 1 < run->end;) {
        int kind;
        uint32_t len = unit_at(w, run->end, i, mark, &kind);
        if (kind == U_FOG) {
            uint32_t h = w[i + 1], mask = (h >> 16) & 0xF, cnt = (h >> 20) & 0xFF;
            for (uint32_t k = 0; k <= cnt; k++) fn(ctx, fogcmd_reg(h, k), k ? w[i + 1 + k] : w[i], mask);
        }
        i += len;
    }
}
