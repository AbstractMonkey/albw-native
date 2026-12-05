/* Specialized fragment shader key canonicalization, hashing, deduplication & cache I/O.
 * See spec_key.h for the public interface and on-disk format.
 */
#include "spec_key.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* LUT bit indices matching fraglight.h (enum FLI_*) */
enum {
    SK_FLI_D0 = 0,
    SK_FLI_D1 = 1,
    SK_FLI_SP = 2,
    SK_FLI_FR = 3,
    SK_FLI_RB = 4,
    SK_FLI_RG = 5,
    SK_FLI_RR = 6,
    SK_FLI_COUNT = 7
};

/* Channel liveness bitmask (RGB vs Alpha) */
enum {
    CH_RGB = 1,
    CH_A = 2,
    CH_ALL = 3
};

static int cmb3_nargs(int32_t c) {
    switch (c) {
    case 1:
    case 2:
    case 3:
    case 5:
    case 6:
    case 7:
        return 2;
    case 4:
    case 8:
    case 9:
        return 3;
    default:
        /* 0 (REPLACE) and any out-of-range fallback in FS_TEV cmb3 return arg 0 only */
        return 1;
    }
}

static int cmb1_nargs(int32_t c) {
    switch (c) {
    case 1:
    case 2:
    case 3:
    case 5:
        return 2;
    case 4:
    case 8:
    case 9:
        return 3;
    default:
        /* 0 (REPLACE), 6/7 (not handled in cmb1), and out-of-range fallbacks return arg 0 only */
        return 1;
    }
}

static uint32_t nargs_nibble_mask(int n) {
    if (n <= 1) return 0x00Fu;
    if (n == 2) return 0x0FFu;
    return 0xFFFu;
}

void spec_key_canonicalize(SpecKey *k, int has_fl, int desktop_fl_on_only) {
    if (!k) return;

    /* Only bits 0..3 of tev_buf.{x,y} are tested in FS_TEV (i < 4). */
    uint32_t buf_rgb = (uint32_t)k->buf[0] & 0xFu;
    uint32_t buf_a = (uint32_t)k->buf[1] & 0xFu;

    /* Exact backward liveness over FS_TEV stages 5..0.
     * After stage 5, both prev.rgb (fog + o_color.rgb) and prev.a (alpha test + o_color.a) are live;
     * buf and next are dead after the loop finishes.
     */
    unsigned live_prev = CH_ALL;
    unsigned live_buf = 0;
    unsigned live_next = 0;

    unsigned used_fprim = 0; /* CH_RGB / CH_A */
    unsigned used_fsec = 0;  /* CH_RGB / CH_A */
    unsigned used_tex = 0;   /* bit 0: t0, bit 1: t1, bit 2: t2 */

    for (int i = 5; i >= 0; i--) {
        /* Reverse of:
         *   if (i < 4 && ((tev_buf.x >> i) & 1) != 0) next.rgb = prev.rgb;
         *   if (i < 4 && ((tev_buf.y >> i) & 1) != 0) next.a   = prev.a;
         */
        if (i < 4) {
            uint32_t bit = 1u << (unsigned)i;
            if ((buf_rgb & bit) != 0u) {
                if ((live_next & CH_RGB) != 0u) {
                    live_prev |= CH_RGB;
                    live_next &= ~CH_RGB;
                } else {
                    buf_rgb &= ~bit;
                }
            }
            if ((buf_a & bit) != 0u) {
                if ((live_next & CH_A) != 0u) {
                    live_prev |= CH_A;
                    live_next &= ~CH_A;
                } else {
                    buf_a &= ~bit;
                }
            }
        }

        /* Reverse of: buf = next; */
        live_next |= live_buf;
        live_buf = 0;

        /* Stage i computation:
         *   vec3 rgb = min(cmb3(m.x, a, b, c) * float(1 << m.z), 1.0);
         *   float al = (m.x == 7) ? rgb.r : min(cmb1(m.y, aa, ab, ac) * float(1 << m.w), 1.0);
         *   prev = vec4(rgb, al);
         */
        int32_t c_rgb = k->cmb[i * 4 + 0];
        int dot3_rgba = (c_rgb == 7);
        int need_rgb = ((live_prev & CH_RGB) != 0u) || (((live_prev & CH_A) != 0u) && dot3_rgba);
        int need_a = ((live_prev & CH_A) != 0u) && !dot3_rgba;

        unsigned new_prev = 0;
        unsigned new_buf = 0;

        if (need_rgb) {
            if (c_rgb < 0 || c_rgb > 9) {
                c_rgb = 0;
                k->cmb[i * 4 + 0] = 0;
            }
            int n = cmb3_nargs(c_rgb);
            uint32_t mask = nargs_nibble_mask(n);
            uint32_t s_rgb = (uint32_t)k->src[i * 4 + 0] & mask;
            uint32_t o_rgb = (uint32_t)k->src[i * 4 + 2] & mask;
            k->src[i * 4 + 0] = (int32_t)s_rgb;
            k->src[i * 4 + 2] = (int32_t)o_rgb;

            for (int j = 0; j < n; j++) {
                unsigned s = (s_rgb >> (unsigned)(j * 4)) & 15u;
                unsigned o = (o_rgb >> (unsigned)(j * 4)) & 15u;
                /* op_rgb: 2 (v.a) and 3 (1-v.a) read alpha only; all others read RGB */
                unsigned ch = (o == 2u || o == 3u) ? CH_A : CH_RGB;
                if (s == 15u) new_prev |= ch;
                else if (s == 13u) new_buf |= ch;
                else if (s == 1u) used_fprim |= ch;
                else if (s == 2u) used_fsec |= ch;
                else if (s == 3u) used_tex |= 1u;
                else if (s == 4u) used_tex |= 2u;
                else if (s == 5u) used_tex |= 4u;
            }
        } else {
            k->src[i * 4 + 0] = 0;
            k->src[i * 4 + 2] = 0;
            k->cmb[i * 4 + 0] = 0;
            k->cmb[i * 4 + 2] = 0;
        }

        if (need_a) {
            int32_t c_a = k->cmb[i * 4 + 1];
            int n = cmb1_nargs(c_a);
            if (n == 1 && c_a != 0) {
                c_a = 0;
                k->cmb[i * 4 + 1] = 0;
            }
            uint32_t mask = nargs_nibble_mask(n);
            uint32_t s_a = (uint32_t)k->src[i * 4 + 1] & mask;
            uint32_t o_a = (uint32_t)k->src[i * 4 + 3] & mask;
            k->src[i * 4 + 1] = (int32_t)s_a;
            k->src[i * 4 + 3] = (int32_t)o_a;

            for (int j = 0; j < n; j++) {
                unsigned s = (s_a >> (unsigned)(j * 4)) & 15u;
                unsigned o = (o_a >> (unsigned)(j * 4)) & 15u;
                /* op_a: 2..7 read r/g/b; 0, 1, and default (8..15) read alpha */
                unsigned ch = (o >= 2u && o <= 7u) ? CH_RGB : CH_A;
                if (s == 15u) new_prev |= ch;
                else if (s == 13u) new_buf |= ch;
                else if (s == 1u) used_fprim |= ch;
                else if (s == 2u) used_fsec |= ch;
                else if (s == 3u) used_tex |= 1u;
                else if (s == 4u) used_tex |= 2u;
                else if (s == 5u) used_tex |= 4u;
            }
        } else {
            k->src[i * 4 + 1] = 0;
            k->src[i * 4 + 3] = 0;
            k->cmb[i * 4 + 1] = 0;
            k->cmb[i * 4 + 3] = 0;
        }

        live_prev = new_prev;
        live_buf = new_buf;
    }

    k->buf[0] = (int32_t)buf_rgb;
    k->buf[1] = (int32_t)buf_a;

    /* Fragment lighting canonicalization (RENDER_FS_FRAGLIGHT). */
    int tev_uses_fl = ((used_fprim | used_fsec) != 0u);
    int fl_active = has_fl && (k->fl[0] != 0) && tev_uses_fl;

    if (!fl_active) {
        memset(k->fl, 0, sizeof(k->fl));
    } else if (desktop_fl_on_only) {
        k->fl[0] = 1;
        memset(&k->fl[1], 0, 11 * sizeof(k->fl[0]));
        /* In FL_ON mode, fl_cfg.z (bump mode/unit) is a runtime uniform, so preserve whatever
         * tc[0] enable bits are present on input (in the production two-pass flow, pass 1 with
         * desktop_fl_on_only=0 has already stripped unused units while keeping any active bump
         * unit, so bump-enabled and bump-disabled keys stay distinct). */
        used_tex |= 7u;
    } else {
        uint32_t luts = (uint32_t)k->fl[1] & 0x7Fu;
        /* fl[2] bits: 0..1 fsel, 2 clamp_hl, (3 unused), 4..5 bump_mode, 6..7 bump_sel, 8 bump_renorm */
        uint32_t mode = (uint32_t)k->fl[2] & 0x1F7u;

        unsigned bump_mode = (mode >> 4) & 3u;
        if (bump_mode == 0u) {
            mode &= ~(7u << 6); /* clear bump_sel (6..7) and bump_renorm (8) */
        } else {
            unsigned bs = (mode >> 6) & 3u;
            used_tex |= (bs == 0u) ? 1u : (bs == 1u) ? 2u : 4u;
        }

        /* Specular-only terms (D0, D1, RB, RG, RR, clamp_hl) only feed sec.rgb. */
        if ((used_fsec & CH_RGB) == 0u) {
            mode &= ~4u; /* clamp_hl */
            luts &= ~((1u << SK_FLI_D0) | (1u << SK_FLI_D1) |
                      (1u << SK_FLI_RB) | (1u << SK_FLI_RG) | (1u << SK_FLI_RR));
        }

        /* Spot attenuation (SP) multiplies dsum (prim.rgb) and ssum (sec.rgb). */
        if (((used_fprim | used_fsec) & CH_RGB) == 0u) {
            luts &= ~(1u << SK_FLI_SP);
        }

        /* Fresnel writes pa (fsel bit 0 -> prim.a) and sa (fsel bit 1 -> sec.a) only if FLI_FR is on. */
        if ((used_fprim & CH_A) == 0u) mode &= ~1u;
        if ((used_fsec & CH_A) == 0u) mode &= ~2u;
        if (((luts >> SK_FLI_FR) & 1u) == 0u) {
            mode &= ~3u;
        } else if ((mode & 3u) == 0u) {
            luts &= ~(1u << SK_FLI_FR);
        }

        k->fl[1] = (int32_t)luts;
        k->fl[2] = (int32_t)mode;
        k->fl[3] = (int32_t)((uint32_t)k->fl[3] & luts);
        for (int i = 0; i < SK_FLI_COUNT; i++) {
            if (((luts >> (unsigned)i) & 1u) == 0u) {
                k->fl[4 + i] = 0;
            }
        }
        k->fl[11] = 0; /* fl_in[1].w padding is never read */
    }

    /* Normalize texcfg tc[3] using live texture unit usage. */
    uint32_t tc0 = (uint32_t)k->tc[0] & (used_tex & 7u);
    k->tc[0] = (int32_t)tc0;
    if ((tc0 & 4u) == 0u) {
        k->tc[1] = 0;
    } else {
        k->tc[1] = (k->tc[1] != 0) ? 1 : 0;
    }
    if ((tc0 & 1u) == 0u) {
        k->tc[2] = 0;
    } else if (k->tc[2] != 1 && k->tc[2] != 2) {
        k->tc[2] = 0;
    }
}

uint64_t spec_key_hash(const SpecKey *k) {
    uint64_t h = 1469598103934665603ULL;
    const uint32_t *w = (const uint32_t *)k;
    for (size_t i = 0; i < SPEC_KEY_REC_INTS; i++) {
        h = (h ^ (uint64_t)w[i]) * 1099511628211ULL;
    }
    /* SplitMix64 avalanche finalizer for strong low-bit dispersion */
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    h *= 0xc4ceb9fe1a85ec53ULL;
    h ^= h >> 33;
    return h;
}

int spec_key_equal(const SpecKey *a, const SpecKey *b) {
    return memcmp(a, b, sizeof(SpecKey)) == 0;
}

/* ================================================================== SpecSet */

static size_t next_pow2(size_t v) {
    if (v <= 16) return 16;
    v--;
    v |= v >> 1;
    v |= v >> 2;
    v |= v >> 4;
    v |= v >> 8;
    v |= v >> 16;
#if SIZE_MAX > 0xFFFFFFFFu
    v |= v >> 32;
#endif
    return v + 1;
}

static int spec_set_alloc_tables(size_t cap, SpecKey **out_keys, uint64_t **out_hashes, uint8_t **out_used) {
    if (cap == 0 || cap > SIZE_MAX / sizeof(SpecKey) || cap > SIZE_MAX / sizeof(uint64_t)) {
        return 0;
    }
    SpecKey *keys = (SpecKey *)malloc(cap * sizeof(SpecKey));
    uint64_t *hashes = (uint64_t *)malloc(cap * sizeof(uint64_t));
    uint8_t *used = (uint8_t *)calloc(cap, sizeof(uint8_t));
    if (!keys || !hashes || !used) {
        free(keys);
        free(hashes);
        free(used);
        return 0;
    }
    *out_keys = keys;
    *out_hashes = hashes;
    *out_used = used;
    return 1;
}

int spec_set_init(SpecSet *s, size_t initial_cap) {
    if (!s) return 0;
    memset(s, 0, sizeof(*s));
    size_t cap = next_pow2(initial_cap ? initial_cap : 64);
    if (!spec_set_alloc_tables(cap, &s->keys, &s->hashes, &s->used)) {
        return 0;
    }
    s->cap = cap;
    s->count = 0;
    return 1;
}

void spec_set_free(SpecSet *s) {
    if (!s) return;
    free(s->keys);
    free(s->hashes);
    free(s->used);
    memset(s, 0, sizeof(*s));
}

static int spec_set_grow(SpecSet *s) {
    size_t new_cap = (s->cap == 0) ? 64 : (s->cap <= SIZE_MAX / 2 ? s->cap * 2 : 0);
    if (new_cap == 0) return 0;

    SpecKey *new_keys = NULL;
    uint64_t *new_hashes = NULL;
    uint8_t *new_used = NULL;
    if (!spec_set_alloc_tables(new_cap, &new_keys, &new_hashes, &new_used)) {
        return 0;
    }

    size_t mask = new_cap - 1;
    for (size_t i = 0; i < s->cap; i++) {
        if (!s->used[i]) continue;
        size_t idx = (size_t)s->hashes[i] & mask;
        while (new_used[idx]) {
            idx = (idx + 1) & mask;
        }
        new_used[idx] = 1;
        new_hashes[idx] = s->hashes[i];
        new_keys[idx] = s->keys[i];
    }

    free(s->keys);
    free(s->hashes);
    free(s->used);
    s->keys = new_keys;
    s->hashes = new_hashes;
    s->used = new_used;
    s->cap = new_cap;
    return 1;
}

int spec_set_contains(const SpecSet *s, const SpecKey *k) {
    if (!s || !k || s->cap == 0 || s->count == 0) return 0;
    uint64_t h = spec_key_hash(k);
    size_t mask = s->cap - 1;
    size_t idx = (size_t)h & mask;
    while (s->used[idx]) {
        if (s->hashes[idx] == h && spec_key_equal(&s->keys[idx], k)) {
            return 1;
        }
        idx = (idx + 1) & mask;
    }
    return 0;
}

int spec_set_insert(SpecSet *s, const SpecKey *k) {
    if (!s || !k) return -1;
    if (s->cap == 0 || (s->count + 1) * 10 >= s->cap * 7) {
        if (!spec_set_grow(s)) return -1;
    }
    uint64_t h = spec_key_hash(k);
    size_t mask = s->cap - 1;
    size_t idx = (size_t)h & mask;
    while (s->used[idx]) {
        if (s->hashes[idx] == h && spec_key_equal(&s->keys[idx], k)) {
            return 0;
        }
        idx = (idx + 1) & mask;
    }
    s->used[idx] = 1;
    s->hashes[idx] = h;
    s->keys[idx] = *k;
    s->count++;
    return 1;
}

size_t spec_set_count(const SpecSet *s) {
    return s ? s->count : 0;
}

/* ================================================================== Disk Cache I/O */

int spec_cache_load(const char *path,
                    int32_t rprog_count,
                    int32_t max_variants,
                    int canonicalize,
                    int desktop_fl_on_only,
                    SpecKey **out_keys,
                    size_t *out_count,
                    SpecCacheStats *out_stats) {
    SpecCacheStats stats;
    memset(&stats, 0, sizeof(stats));
    if (out_keys) *out_keys = NULL;
    if (out_count) *out_count = 0;

    if (!path || rprog_count <= 0 || max_variants < 0 || !out_keys || !out_count) {
        if (out_stats) *out_stats = stats;
        return 0;
    }

    FILE *f = fopen(path, "rb");
    if (!f) {
        if (out_stats) *out_stats = stats;
        return 0;
    }

    char magic[8];
    int32_t hdr[2];
    if (fread(magic, 1, 8, f) != 8 || fread(hdr, sizeof(hdr), 1, f) != 1) {
        fclose(f);
        if (out_stats) *out_stats = stats;
        return 0;
    }

    int ver = 0;
    if (memcmp(magic, SPEC_CACHE_MAGIC_V1, 8) == 0) ver = 1;
    else if (memcmp(magic, SPEC_CACHE_MAGIC_V2, 8) == 0) ver = 2;

    if (ver == 0 || hdr[0] != rprog_count || hdr[1] != max_variants) {
        fclose(f);
        if (out_stats) *out_stats = stats;
        return 0;
    }
    stats.version = ver;

    SpecSet seen;
    if (!spec_set_init(&seen, 128)) {
        fclose(f);
        if (out_stats) *out_stats = stats;
        return -1;
    }

    SpecKey *arr = NULL;
    size_t cap = 0;
    size_t count = 0;
    int64_t max_base_id = (int64_t)rprog_count + (int64_t)max_variants;
    const size_t max_scan = (size_t)SPEC_KEY_MAX_RECS * 8u;

    for (size_t scanned = 0; scanned < max_scan; scanned++) {
        SpecKey rec;
        size_t n = fread(&rec, 1, sizeof(rec), f);
        if (n == 0) break;
        if (n < sizeof(rec)) {
            stats.truncated_tail = 1;
            break;
        }
        stats.raw_records++;

        if (rec.base_id < 0 || (int64_t)rec.base_id >= max_base_id) {
            stats.invalid_records++;
            continue;
        }

        if (canonicalize) {
            SpecKey orig = rec;
            int has_fl = (rec.base_id >= rprog_count);
            spec_key_canonicalize(&rec, has_fl, desktop_fl_on_only);
            if (!spec_key_equal(&orig, &rec)) {
                stats.changed_by_canon = 1;
            }
        }

        int ins = spec_set_insert(&seen, &rec);
        if (ins < 0) {
            free(arr);
            spec_set_free(&seen);
            fclose(f);
            if (out_stats) *out_stats = stats;
            return -1;
        }
        if (ins == 0) {
            stats.dup_records++;
            continue;
        }

        if (count == cap) {
            size_t new_cap = cap ? cap * 2 : 64;
            if (new_cap > SPEC_KEY_MAX_RECS) new_cap = SPEC_KEY_MAX_RECS;
            SpecKey *tmp = (SpecKey *)realloc(arr, new_cap * sizeof(SpecKey));
            if (!tmp) {
                free(arr);
                spec_set_free(&seen);
                fclose(f);
                if (out_stats) *out_stats = stats;
                return -1;
            }
            arr = tmp;
            cap = new_cap;
        }
        arr[count++] = rec;
        if (count >= SPEC_KEY_MAX_RECS) break;
    }

    fclose(f);
    spec_set_free(&seen);

    stats.loaded_records = count;
    *out_keys = arr;
    *out_count = count;
    if (out_stats) *out_stats = stats;
    return 1;
}

int spec_cache_compact(const char *path,
                       int32_t rprog_count,
                       int32_t max_variants,
                       const SpecKey *keys,
                       size_t count) {
    if (!path || rprog_count <= 0 || max_variants < 0) return 0;
    if (count > 0 && !keys) return 0;
    if (count > SPEC_KEY_MAX_RECS) count = SPEC_KEY_MAX_RECS;

    size_t plen = strlen(path);
    char *tmp_path = (char *)malloc(plen + 8);
    char *bak_path = (char *)malloc(plen + 8);
    if (!tmp_path || !bak_path) {
        free(tmp_path);
        free(bak_path);
        return 0;
    }
    memcpy(tmp_path, path, plen);
    memcpy(tmp_path + plen, ".tmp", 5);
    memcpy(bak_path, path, plen);
    memcpy(bak_path + plen, ".bak", 5);

    FILE *f = fopen(tmp_path, "wb");
    if (!f) {
        free(tmp_path);
        free(bak_path);
        return 0;
    }

    int32_t hdr[2] = {rprog_count, max_variants};
    int ok = 1;
    if (fwrite(SPEC_CACHE_MAGIC_V2, 1, 8, f) != 8) ok = 0;
    if (ok && fwrite(hdr, sizeof(hdr), 1, f) != 1) ok = 0;
    if (ok && count > 0 && fwrite(keys, sizeof(SpecKey), count, f) != count) ok = 0;
    if (ok && fflush(f) != 0) ok = 0;
    if (fclose(f) != 0) ok = 0;

    if (!ok) {
        remove(tmp_path);
        free(tmp_path);
        free(bak_path);
        return 0;
    }

    /* Atomic replace on POSIX; on Windows where rename over an existing file fails, swap via .bak */
    if (rename(tmp_path, path) != 0) {
        remove(bak_path);
        int had_orig = (rename(path, bak_path) == 0);
        if (rename(tmp_path, path) != 0) {
            if (had_orig) (void)rename(bak_path, path);
            remove(tmp_path);
            free(tmp_path);
            free(bak_path);
            return 0;
        }
        if (had_orig) remove(bak_path);
    }

    free(tmp_path);
    free(bak_path);
    return 1;
}
