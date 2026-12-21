/* Apply translation recipes to the player's archives in memory. Offsets refer
 * to decompressed data. Keep the original container type for the game loader. */
#include "archive.h"
#include "../assets/yaz0.h"
#include "../sdk/region_sarc.h"   /* yaz0_encode */
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

__asm__(".pushsection .rodata\n.hidden arabic_blob\narabic_blob:\n"
        ".incbin \"native/arabic/recipes.bin\"\n"
        ".hidden arabic_blob_usa\narabic_blob_usa:\n"
        ".incbin \"native/arabic/recipes_usa.bin\"\n.popsection");
extern const unsigned char arabic_blob[], arabic_blob_usa[];

typedef struct {
    const char *path;
    uint32_t offset, compressed, instructions, input, raw, output, crc;
} Recipe;
/* the European ROM's EU/ and EU_English/ archives, and Archive/ files (the same in both ROMs) */
static const Recipe recipes[] = {
#include "index.inc"
};
/* the American ROM's US/ and US_English/ archives (recipes_usa.bin). They hold the same translated files as the
 * European ones, so a copy from 0x80000000 | k takes byte k of the European recipe's instructions for the same
 * archive (EU... for US...), where those files' bytes already are: a USA recipe adds only where they go. */
static const Recipe recipes_usa[] = {
#include "index_usa.inc"
};
#define COUNT(a) (sizeof a / sizeof *a)
#define FROM_EU 0x80000000u

/* in both ROMs: not in a region folder (EU/, EU_English/, US/, US_English/) */
static int shared(const char *path) { return strncmp(path, "EU", 2) && strncmp(path, "US", 2); }

/* the archives Arabic replaces in this ROM: its region's and the shared ones */
size_t arabic_archive_count(int usa) {
    size_t n = usa ? COUNT(recipes_usa) : 0;
    for (size_t i = 0; i < COUNT(recipes); i++) n += !usa || shared(recipes[i].path);
    return n;
}

static const Recipe *lookup(const char *path, int *usa) {
    for (size_t i = 0; i < COUNT(recipes); i++)
        if (!strcmp(path, recipes[i].path)) return *usa = 0, recipes + i;
    for (size_t i = 0; i < COUNT(recipes_usa); i++)
        if (!strcmp(path, recipes_usa[i].path)) return *usa = 1, recipes_usa + i;
    return NULL;
}

size_t arabic_archive_size(const char *path) {
    int usa = 0;
    const Recipe *r = lookup(path, &usa);
    return r ? r->input : 0;
}

/* a recipe's instructions (malloc), or NULL */
static uint8_t *instructions(const Recipe *r, const unsigned char *blob) {
    uint8_t *ops = malloc(r->instructions);
    uLongf bytes = r->instructions;
    if (ops && (uncompress(ops, &bytes, blob + r->offset, r->compressed) != Z_OK || bytes != r->instructions)) {
        free(ops);
        ops = NULL;
    }
    return ops;
}

/* CRC-32 (zlib's), by table: about 12 MB is checked per Arabic launch. Windows'
 * zlib bridge exposes uncompress only for decoding, so no zlib crc32. */
static uint32_t checksum(const uint8_t *p, size_t n) {
    static uint32_t table[256];
    if (!table[1])   /* the mount runs once, under the fs lock */
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & -(c & 1));
            table[i] = c;
        }
    uint32_t c = ~0u;
    while (n--) c = table[(c ^ *p++) & 255] ^ (c >> 8);
    return ~c;
}

/* Yaz0 permits distances 1..4096 and lengths 3..273. Keep a short
 * hash chain in a sliding window so even large boot archives stay cheap. */
uint8_t *yaz0_encode(const uint8_t *p, uint32_t n, size_t *size) {
    uint32_t *head = calloc(65536 + 4096, sizeof *head);
    uint8_t *out = malloc(16 + n + (n + 7) / 8);
    if (!head || !out) { free(head); free(out); return NULL; }
    uint32_t *prev = head + 65536;
    memcpy(out, "Yaz0", 4);
    for (int j = 0; j < 4; j++) out[4+j] = n >> (24-8*j);
    memset(out + 8, 0, 8);
    size_t at = 16;
    for (uint32_t i = 0; i < n;) {
        size_t flags = at++;
        out[flags] = 0;
        for (int bit = 7; bit >= 0 && i < n; bit--) {
            uint32_t best = 1, dist = 0;
            for (uint32_t k = 0; k < best && i+k+2 < n; k++) {
                uint32_t j = i+k;
                unsigned h = ((p[j]*257u + p[j+1])*257u + p[j+2]) & 65535;
                uint32_t link = head[h];
                if (!k) {
                    for (int tries = 0; link && tries < 64; tries++) {
                        uint32_t a = link-1;
                        if (i-a > 4096) break;
                        uint32_t len = 0;
                        while (len < 273 && i+len < n && p[a+len] == p[i+len]) len++;
                        if (len >= 3 && len > best) { best = len; dist = i-a-1; }
                        if (best == 273) break;
                        link = prev[a & 4095];
                    }
                }
                prev[j & 4095] = head[h];
                head[h] = j+1;
            }
            if (best == 1) {
                out[flags] |= 1u << bit;
                out[at++] = p[i];
            } else {
                out[at++] = (best < 18 ? (best-2) << 4 : 0) | (dist >> 8);
                out[at++] = dist;
                if (best >= 18) out[at++] = best-18;
            }
            i += best;
        }
    }
    free(head);
    *size = at;
    /* the buffer was sized for no compression; the archive stays resident */
    uint8_t *fit = realloc(out, at);
    return fit ? fit : out;
}

/* Run a recipe's instructions (ops, bytes long): exactly out bytes into dst, from the player's archive (src, raw bytes
 * decompressed) and, for a USA recipe, the European recipe's instructions (pool, pool_n bytes; NULL for a European
 * recipe). 0 = done; -1 = an instruction out of bounds or the wrong length. archive_ops_test runs it. */
static int apply_ops(const uint8_t *ops, uint32_t bytes, const uint8_t *src, uint32_t raw, const uint8_t *pool,
                     uint32_t pool_n, uint8_t *dst, uint32_t out) {
    uint32_t used = 0;
    for (size_t i = 0; i < bytes;) {
        /* LE length, LE source offset or UINT32_MAX followed by literal bytes; USA recipes: FROM_EU | offset in pool */
        uint32_t len, off;
        if (bytes-i < 8) return -1;
        memcpy(&len, ops+i, 4);
        memcpy(&off, ops+i+4, 4);
        i += 8;
        if (len > out-used) return -1;
        if (off == UINT32_MAX) {
            if (len > bytes-i) return -1;
            memcpy(dst+used, ops+i, len);
            i += len;
        } else if (off & FROM_EU) {
            off &= ~FROM_EU;
            if (!pool || off > pool_n || len > pool_n-off) return -1;
            memcpy(dst+used, pool+off, len);
        } else {
            if (off > raw || len > raw-off) return -1;
            memcpy(dst+used, src+off, len);
        }
        used += len;
    }
    return used == out ? 0 : -1;
}

uint8_t *arabic_archive(const char *path, const uint8_t *src, size_t *size) {
    int usa = 0, eu_usa = 1;
    const Recipe *r = lookup(path, &usa), *eu = NULL;
    if (!r) return NULL;
    if (usa) {   /* the European recipe of the same archive: US... -> EU... */
        char name[128];
        size_t k = strlen(path);
        if (k >= sizeof name) return NULL;
        memcpy(name, path, k + 1);
        memcpy(name, "EU", 2);
        if (!(eu = lookup(name, &eu_usa)) || eu_usa) return NULL;
    }
    int packed = yaz0_is(src, r->input);
    uint8_t *raw = packed ? malloc(r->raw) : NULL;
    uint8_t *ops = NULL, *pool = NULL, *dst = malloc(r->output), *result = NULL;
    uint32_t bytes = r->instructions, pool_n = eu ? eu->instructions : 0;
    if (!dst) goto done;
    if (packed) {
        if (!raw || yaz0_size(src, r->input) != r->raw ||
            yaz0_decompress(src, r->input, raw, r->raw)) goto done;
        src = raw;
    } else if (r->input != r->raw) goto done;
    if (checksum(src, r->raw) != r->crc || !(ops = instructions(r, usa ? arabic_blob_usa : arabic_blob)) ||
        (eu && !(pool = instructions(eu, arabic_blob)))) goto done;
    if (apply_ops(ops, bytes, src, r->raw, pool, pool_n, dst, r->output)) goto done;
    if (packed) result = yaz0_encode(dst, r->output, size);
    else { result = dst; dst = NULL; *size = r->output; }
done:
    free(raw);
    free(ops);
    free(pool);
    free(dst);
    return result;
}
