/* Save states across builds (ss_convert.c). */
#ifndef ALBW_SS_CONVERT_H
#define ALBW_SS_CONVERT_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "runtime.h"

/* Save-state static/runtime range table caps (shared with savestate.c and tools/gen_ssmap.py).
 * Reserve 8 slots for runtime-registered ranges (mixer.c + snd.c currently use 4). */
#define SS_MAX_RANGES        256
#define SS_MAX_STATIC_RANGES (SS_MAX_RANGES - 8)

/* Shared structural parser for Nintendo KCL collision headers (used by ss_convert.c to skip
 * KCL bodies during heap word relocation and by savestate.c to repair legacy corrupted prisms). */
typedef struct {
    uint32_t nrm_o, prm_o, oct_o;
    uint32_t n_pos, n_nrm, n_prm, nroot;
} KclHdr;

static inline int ss_kcl_f32_finite(uint32_t bits) {
    return (bits & 0x7F800000u) != 0x7F800000u;
}

static inline uint32_t ss_kcl_rd32(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static inline float ss_kcl_rd_f32(const uint8_t *p) {
    float f;
    memcpy(&f, p, 4);
    return f;
}

static inline int ss_kcl_parse_hdr(const uint8_t *hdr, size_t avail, uint32_t base, KclHdr *out) {
    if (avail < 0x60u || base > 0xFFFFFFFFu - 0x3Cu) return 0;
    if (ss_kcl_rd32(hdr + 0x00) != base + 0x3Cu) return 0;
    uint32_t nrm_p = ss_kcl_rd32(hdr + 0x04), prm_p = ss_kcl_rd32(hdr + 0x08), oct_p = ss_kcl_rd32(hdr + 0x0C);
    if (nrm_p < base || prm_p < base || oct_p < base) return 0;
    uint32_t nrm_o = nrm_p - base, prm_o = prm_p - base, oct_o = oct_p - base;
    if (nrm_o <= 0x3Cu || ((nrm_o - 0x3Cu) % 12u) != 0) return 0;
    if (prm_o > 0xFFFFFFFFu - 16u || prm_o + 16u <= nrm_o || ((prm_o + 16u - nrm_o) % 12u) != 0) return 0;
    if (oct_o <= prm_o + 16u || ((oct_o - prm_o) % 16u) != 0) return 0;
    if (oct_o >= avail || oct_o > 0x400000u) return 0;
    uint32_t n_pos = (nrm_o - 0x3Cu) / 12u;
    uint32_t n_nrm = (prm_o + 16u - nrm_o) / 12u;
    uint32_t n_prm = (oct_o - prm_o) / 16u - 1u;
    if (n_pos == 0 || n_pos > 65535u || n_nrm < 4u || n_nrm > 65535u || n_prm == 0 || n_prm > 65535u) return 0;
    if (!ss_kcl_f32_finite(ss_kcl_rd32(hdr + 0x10)) || !ss_kcl_f32_finite(ss_kcl_rd32(hdr + 0x14)) ||
        !ss_kcl_f32_finite(ss_kcl_rd32(hdr + 0x18)) || !ss_kcl_f32_finite(ss_kcl_rd32(hdr + 0x1C)) ||
        !ss_kcl_f32_finite(ss_kcl_rd32(hdr + 0x38)))
        return 0;
    float thick = ss_kcl_rd_f32(hdr + 0x10), srad = ss_kcl_rd_f32(hdr + 0x38);
    if (!(thick > 0.0f && thick < 10000.0f) || !(srad >= 0.0f && srad < 10000.0f)) return 0;
    uint32_t raw_mx = ss_kcl_rd32(hdr + 0x20), raw_my = ss_kcl_rd32(hdr + 0x24), raw_mz = ss_kcl_rd32(hdr + 0x28);
    if (raw_mx == 0 || raw_my == 0 || raw_mz == 0) return 0;
    uint32_t mx = ~raw_mx, my = ~raw_my, mz = ~raw_mz;
    if ((mx & (mx + 1u)) != 0 || (my & (my + 1u)) != 0 || (mz & (mz + 1u)) != 0) return 0;
    uint32_t csh = ss_kcl_rd32(hdr + 0x2C), ysh = ss_kcl_rd32(hdr + 0x30), zsh = ss_kcl_rd32(hdr + 0x34);
    if (csh > 24u || ysh > 24u || zsh > 24u || ysh > zsh) return 0;
    uint32_t nx = (mx >> csh) + 1u, ny = (my >> csh) + 1u, nz = (mz >> csh) + 1u;
    if (nx == 0 || ny == 0 || nz == 0 || nx > 256u || ny > 256u || nz > 256u) return 0;
    uint64_t max_slot = (uint64_t)(nx - 1u) | ((uint64_t)(ny - 1u) << ysh) | ((uint64_t)(nz - 1u) << zsh);
    uint64_t nroot = max_slot + 1u;
    if (nroot == 0 || nroot > 65536u || (uint64_t)oct_o + nroot * 4u > (uint64_t)avail) return 0;
    out->nrm_o = nrm_o;
    out->prm_o = prm_o;
    out->oct_o = oct_o;
    out->n_pos = n_pos;
    out->n_nrm = n_nrm;
    out->n_prm = n_prm;
    out->nroot = (uint32_t)nroot;
    return 1;
}

/* where the variable-length records of a state keep their lengths / stack addresses */
typedef struct { uint32_t mh_size, mh_len_off, mh_sp_off, th_size, th_len_off, th_sp_off; } SsLayout;
/* a saved range: "static" (tools/gen_ssmap.py) or a module's named range (albw_ss_add_range) */
typedef struct { uint32_t addr, size; const char *name; } SsRangeInfo;

/* save: append the trailer that lets other builds convert the state */
void ss_convert_write_trailer(SsBuf *b, const SsLayout *lay, const SsRangeInfo *r, int nr);
/* load: rewrite a state of another build (st: the whole body) for this build's ranges cur;
 * 0 ok, -1 with a reason in why */
int ss_convert(SsBuf *st, const SsLayout *lay, const SsRangeInfo *cur, int ncur, char *why, size_t wl);
#endif
