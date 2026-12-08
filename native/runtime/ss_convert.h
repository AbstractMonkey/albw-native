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

/* The game's RomFS archive object (EU 0x00704940 = albw_data + 0x5940: game data, at the same address
 * in every build) caches the four RomFS level-3 metadata tables in the game heap. Descriptors
 * {u32 ptr, u32 size, u32 0, u32 owner = the archive} at +0x70 dir hash, +0x80 dir meta, +0x90 file
 * hash, +0xA0 file meta; +0xB0 is the u32 file-data offset. The tables hold offsets, sizes and
 * indices, never pointers: a file's data offset is a plain integer that can fall in the binary's
 * range (FieldDark12.szs 0x09399A30), so ss_convert.c must not relocate them, and savestate.c
 * restores copies that older conversions rewrote (USA 002761A0 crash: a wrong FieldDark12 offset
 * made the stage archive load fail, and the stage BYAML came back NULL). */
#define SS_ROMFS_ARCH_OFF   (0x00704940u - 0x006FF000u)   /* from albw_data (EU .data base) */
#define SS_ROMFS_ARCH_BYTES 0xB8u
#define SS_ROMFS_NTABLES    4
typedef struct { uint32_t va, size; } SsSpan;

/* arch: SS_ROMFS_ARCH_BYTES of the archive object, which lives at arch_va. Fills the tables
 * in level-3 header order (dir hash, dir meta, file hash, file meta); 1 = all four are valid. */
static inline int ss_romfs_tables(const uint8_t *arch, uint32_t arch_va, SsSpan out[SS_ROMFS_NTABLES]) {
    for (int i = 0; i < SS_ROMFS_NTABLES; i++) {
        const uint8_t *d = arch + 0x70u + (size_t)i * 0x10u;
        uint32_t p = ss_kcl_rd32(d), n = ss_kcl_rd32(d + 4);
        if (!p || !n || (p & 3u) || p > 0xFFFFFFFFu - n || ss_kcl_rd32(d + 8) || ss_kcl_rd32(d + 12) != arch_va)
            return 0;
        for (int j = 0; j < i; j++)
            if (p < out[j].va + out[j].size && out[j].va < p + n) return 0;
        out[i] = (SsSpan){p, n};
    }
    return 1;
}

/* Validate the RomFS level-3 header against the mounted archive object (+0xB0 data offset and
 * table sizes): func_0010F240 reads the four tables sequentially from 0x28..data_off, so every
 * declared offset must sit at that sequential boundary inside [0x28, data_off]. */
static inline int ss_romfs_hdr_ok(const uint32_t hdr[10], uint32_t data_off,
                                  const SsSpan t[SS_ROMFS_NTABLES]) {
    if (hdr[0] != 0x28u || hdr[9] != data_off || data_off < 0x28u) return 0;
    uint32_t pos = 0x28u;
    for (int i = 0; i < SS_ROMFS_NTABLES; i++) {
        uint32_t off = hdr[1 + 2 * i], sz = hdr[2 + 2 * i];
        if (off != pos || sz != t[i].size || sz > data_off - off) return 0;
        pos += sz;
    }
    return 1;
}

/* bytes from va to the end of the span holding it, 0 when no span holds it */
static inline uint32_t ss_span_skip(const SsSpan *s, int n, uint32_t va) {
    for (int i = 0; i < n; i++)
        if (va >= s[i].va && va - s[i].va < s[i].size) return s[i].size - (va - s[i].va);
    return 0;
}

/* copy want over have where they differ; the number of differing bytes */
static inline size_t ss_restore_bytes(uint8_t *have, const uint8_t *want, size_t n) {
    size_t d = 0;
    for (size_t i = 0; i < n; i++)
        if (have[i] != want[i]) { have[i] = want[i]; d++; }
    return d;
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
