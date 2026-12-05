/* Specialized fragment shader key canonicalization, hashing, deduplication & cache I/O.
 *
 * Pure standard C11 (zero GL/SDL dependencies) so it compiles cleanly under both -m32 and -m64
 * and runs in headless unit tests.
 *
 * On-disk programs.cache format:
 *   8-byte magic:  "ALBWSPC1" (legacy) or "ALBWSPC2" (canonicalized & deduplicated)
 *   8-byte header: int32_t hdr[2] = { rprog_count, max_variants }
 *   N records:     SpecKey (66 x int32_t = 264 bytes each, up to SPEC_KEY_MAX_RECS)
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define SPEC_KEY_REC_INTS 66
#define SPEC_KEY_MAX_RECS 8192

#define SPEC_CACHE_MAGIC_V1 "ALBWSPC1"
#define SPEC_CACHE_MAGIC_V2 "ALBWSPC2"

typedef struct {
    int32_t base_id;
    int32_t src[24];
    int32_t cmb[24];
    int32_t buf[2];
    int32_t tc[3];
    int32_t fl[12];
} SpecKey;

_Static_assert(sizeof(SpecKey) == SPEC_KEY_REC_INTS * sizeof(int32_t),
               "SpecKey must match on-disk 66 int32 record layout");
_Static_assert(sizeof(SpecKey) == 264, "SpecKey must be 264 bytes");

/* Canonicalize dead/don't-care fields in `k` without altering live GLSL output of FS_TEV /
 * RENDER_FS_FRAGLIGHT. Idempotent: applying twice yields the exact same SpecKey.
 *   has_fl:             non-zero if the base program compiles RENDER_FS_FRAGLIGHT (#if FL)
 *   desktop_fl_on_only: non-zero to collapse active fragment lighting into a single FL_ON=1 key
 *                       (fl[0]=1, fl[1..11]=0), leaving detailed fl_cfg/fl_in as uniforms.
 */
void spec_key_canonicalize(SpecKey *k, int has_fl, int desktop_fl_on_only);

/* 64-bit hash and exact structural equality over all 66 int32_t fields of SpecKey. */
uint64_t spec_key_hash(const SpecKey *k);
int spec_key_equal(const SpecKey *a, const SpecKey *b);

/* Open-addressing hash set of unique SpecKey values. */
typedef struct {
    SpecKey *keys;
    uint64_t *hashes;
    uint8_t *used;
    size_t cap;
    size_t count;
} SpecSet;

/* Initialize set (initial_cap == 0 uses a sensible default). Returns 1 on success, 0 on OOM. */
int spec_set_init(SpecSet *s, size_t initial_cap);
void spec_set_free(SpecSet *s);
/* Returns 1 if present, 0 if absent. */
int spec_set_contains(const SpecSet *s, const SpecKey *k);
/* Returns 1 if newly inserted, 0 if already present, -1 on OOM. */
int spec_set_insert(SpecSet *s, const SpecKey *k);
size_t spec_set_count(const SpecSet *s);

/* Load statistics populated by spec_cache_load(). */
typedef struct {
    int version;            /* 0 = missing/invalid/mismatch, 1 = ALBWSPC1, 2 = ALBWSPC2 */
    size_t raw_records;     /* total full records read from disk */
    size_t invalid_records; /* records skipped due to out-of-range base_id */
    size_t dup_records;     /* records dropped as duplicates */
    size_t loaded_records;  /* unique records stored in *out_keys */
    int truncated_tail;     /* 1 if file had a partial trailing record */
    int changed_by_canon;   /* 1 if any valid record changed under canonicalization */
} SpecCacheStats;

/* Load programs.cache (ALBWSPC1 or ALBWSPC2) matching {rprog_count, max_variants}.
 *   canonicalize:       non-zero to run spec_key_canonicalize() before deduplicating
 *                       (using has_fl = (rec.base_id >= rprog_count))
 *   desktop_fl_on_only: passed to spec_key_canonicalize() when canonicalize != 0
 *   out_keys:           receives malloc'd array of unique SpecKey records (NULL if 0); caller frees
 *   out_count:          receives count of unique records
 *   out_stats:          optional (may be NULL) load diagnostics
 * Returns 1 if file had a valid matching header, 0 if missing/invalid/mismatched, -1 on OOM.
 */
int spec_cache_load(const char *path,
                    int32_t rprog_count,
                    int32_t max_variants,
                    int canonicalize,
                    int desktop_fl_on_only,
                    SpecKey **out_keys,
                    size_t *out_count,
                    SpecCacheStats *out_stats);

/* Rewrite `path` in ALBWSPC2 format with {rprog_count, max_variants} and `count` records
 * (clamped to SPEC_KEY_MAX_RECS). Uses a temporary file + rename so an existing file is not
 * corrupted on write failure. Returns 1 on success, 0 on error.
 */
int spec_cache_compact(const char *path,
                       int32_t rprog_count,
                       int32_t max_variants,
                       const SpecKey *keys,
                       size_t count);
