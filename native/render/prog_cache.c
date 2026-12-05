#include "prog_cache.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
static unsigned long prog_cache_pid(void) { return (unsigned long)_getpid(); }
#else
#include <unistd.h>
static unsigned long prog_cache_pid(void) { return (unsigned long)getpid(); }
#endif

typedef struct {
    uint64_t hash;
    size_t   key_off;
    uint32_t key_len;
    uint32_t binary_format;
    size_t   blob_off;
    uint32_t bin_len;
    uint32_t crc32;
    uint8_t  valid;
} ProgCacheEntry;

struct ProgCache {
    FILE           *fp;
    uint64_t        env_hash;
    uint64_t        max_bytes;
    uint64_t        file_bytes;
    ProgCacheEntry *entries;
    size_t          entry_count;
    size_t          valid_count;
    size_t          entry_cap;
    uint32_t       *buckets;      /* 0 = empty, else entry index + 1 */
    size_t          bucket_cap;   /* always 0 or power of two */
    uint8_t        *key_data;
    size_t          key_len;
    size_t          key_cap;
    uint8_t        *blob_data;
    size_t          blob_len;
    size_t          blob_cap;
    int             blobs_freed;
};

static const uint32_t k_crc32_tab[256] = {
    0x00000000u, 0x77073096u, 0xEE0E612Cu, 0x990951BAu, 0x076DC419u, 0x706AF48Fu, 0xE963A535u, 0x9E6495A3u,
    0x0EDB8832u, 0x79DCB8A4u, 0xE0D5E91Eu, 0x97D2D988u, 0x09B64C2Bu, 0x7EB17CBDu, 0xE7B82D07u, 0x90BF1D91u,
    0x1DB71064u, 0x6AB020F2u, 0xF3B97148u, 0x84BE41DEu, 0x1ADAD47Du, 0x6DDDE4EBu, 0xF4D4B551u, 0x83D385C7u,
    0x136C9856u, 0x646BA8C0u, 0xFD62F97Au, 0x8A65C9ECu, 0x14015C4Fu, 0x63066CD9u, 0xFA0F3D63u, 0x8D080DF5u,
    0x3B6E20C8u, 0x4C69105Eu, 0xD56041E4u, 0xA2677172u, 0x3C03E4D1u, 0x4B04D447u, 0xD20D85FDu, 0xA50AB56Bu,
    0x35B5A8FAu, 0x42B2986Cu, 0xDBBBC9D6u, 0xACBCF940u, 0x32D86CE3u, 0x45DF5C75u, 0xDCD60DCFu, 0xABD13D59u,
    0x26D930ACu, 0x51DE003Au, 0xC8D75180u, 0xBFD06116u, 0x21B4F4B5u, 0x56B3C423u, 0xCFBA9599u, 0xB8BDA50Fu,
    0x2802B89Eu, 0x5F058808u, 0xC60CD9B2u, 0xB10BE924u, 0x2F6F7C87u, 0x58684C11u, 0xC1611DABu, 0xB6662D3Du,
    0x76DC4190u, 0x01DB7106u, 0x98D220BCu, 0xEFD5102Au, 0x71B18589u, 0x06B6B51Fu, 0x9FBFE4A5u, 0xE8B8D433u,
    0x7807C9A2u, 0x0F00F934u, 0x9609A88Eu, 0xE10E9818u, 0x7F6A0DBBu, 0x086D3D2Du, 0x91646C97u, 0xE6635C01u,
    0x6B6B51F4u, 0x1C6C6162u, 0x856530D8u, 0xF262004Eu, 0x6C0695EDu, 0x1B01A57Bu, 0x8208F4C1u, 0xF50FC457u,
    0x65B0D9C6u, 0x12B7E950u, 0x8BBEB8EAu, 0xFCB9887Cu, 0x62DD1DDFu, 0x15DA2D49u, 0x8CD37CF3u, 0xFBD44C65u,
    0x4DB26158u, 0x3AB551CEu, 0xA3BC0074u, 0xD4BB30E2u, 0x4ADFA541u, 0x3DD895D7u, 0xA4D1C46Du, 0xD3D6F4FBu,
    0x4369E96Au, 0x346ED9FCu, 0xAD678846u, 0xDA60B8D0u, 0x44042D73u, 0x33031DE5u, 0xAA0A4C5Fu, 0xDD0D7CC9u,
    0x5005713Cu, 0x270241AAu, 0xBE0B1010u, 0xC90C2086u, 0x5768B525u, 0x206F85B3u, 0xB966D409u, 0xCE61E49Fu,
    0x5EDEF90Eu, 0x29D9C998u, 0xB0D09822u, 0xC7D7A8B4u, 0x59B33D17u, 0x2EB40D81u, 0xB7BD5C3Bu, 0xC0BA6CADu,
    0xEDB88320u, 0x9ABFB3B6u, 0x03B6E20Cu, 0x74B1D29Au, 0xEAD54739u, 0x9DD277AFu, 0x04DB2615u, 0x73DC1683u,
    0xE3630B12u, 0x94643B84u, 0x0D6D6A3Eu, 0x7A6A5AA8u, 0xE40ECF0Bu, 0x9309FF9Du, 0x0A00AE27u, 0x7D079EB1u,
    0xF00F9344u, 0x8708A3D2u, 0x1E01F268u, 0x6906C2FEu, 0xF762575Du, 0x806567CBu, 0x196C3671u, 0x6E6B06E7u,
    0xFED41B76u, 0x89D32BE0u, 0x10DA7A5Au, 0x67DD4ACCu, 0xF9B9DF6Fu, 0x8EBEEFF9u, 0x17B7BE43u, 0x60B08ED5u,
    0xD6D6A3E8u, 0xA1D1937Eu, 0x38D8C2C4u, 0x4FDFF252u, 0xD1BB67F1u, 0xA6BC5767u, 0x3FB506DDu, 0x48B2364Bu,
    0xD80D2BDAu, 0xAF0A1B4Cu, 0x36034AF6u, 0x41047A60u, 0xDF60EFC3u, 0xA867DF55u, 0x316E8EEFu, 0x4669BE79u,
    0xCB61B38Cu, 0xBC66831Au, 0x256FD2A0u, 0x5268E236u, 0xCC0C7795u, 0xBB0B4703u, 0x220216B9u, 0x5505262Fu,
    0xC5BA3BBEu, 0xB2BD0B28u, 0x2BB45A92u, 0x5CB36A04u, 0xC2D7FFA7u, 0xB5D0CF31u, 0x2CD99E8Bu, 0x5BDEAE1Du,
    0x9B64C2B0u, 0xEC63F226u, 0x756AA39Cu, 0x026D930Au, 0x9C0906A9u, 0xEB0E363Fu, 0x72076785u, 0x05005713u,
    0x95BF4A82u, 0xE2B87A14u, 0x7BB12BAEu, 0x0CB61B38u, 0x92D28E9Bu, 0xE5D5BE0Du, 0x7CDCEFB7u, 0x0BDBDF21u,
    0x86D3D2D4u, 0xF1D4E242u, 0x68DDB3F8u, 0x1FDA836Eu, 0x81BE16CDu, 0xF6B9265Bu, 0x6FB077E1u, 0x18B74777u,
    0x88085AE6u, 0xFF0F6A70u, 0x66063BCAu, 0x11010B5Cu, 0x8F659EFFu, 0xF862AE69u, 0x616BFFD3u, 0x166CCF45u,
    0xA00AE278u, 0xD70DD2EEu, 0x4E048354u, 0x3903B3C2u, 0xA7672661u, 0xD06016F7u, 0x4969474Du, 0x3E6E77DBu,
    0xAED16A4Au, 0xD9D65ADCu, 0x40DF0B66u, 0x37D83BF0u, 0xA9BCAE53u, 0xDEBB9EC5u, 0x47B2CF7Fu, 0x30B5FFE9u,
    0xBDBDF21Cu, 0xCABAC28Au, 0x53B39330u, 0x24B4A3A6u, 0xBAD03605u, 0xCDD70693u, 0x54DE5729u, 0x23D967BFu,
    0xB3667A2Eu, 0xC4614AB8u, 0x5D681B02u, 0x2A6F2B94u, 0xB40BBE37u, 0xC30C8EA1u, 0x5A05DF1Bu, 0x2D02EF8Du,
};

static uint32_t crc32_update(uint32_t crc, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) {
        crc = k_crc32_tab[(crc ^ (uint32_t)p[i]) & 0xFFu] ^ (crc >> 8);
    }
    return crc;
}

uint32_t prog_cache_crc32(const void *data, size_t len) {
    if (!data || len == 0) return 0u;
    return crc32_update(0xFFFFFFFFu, data, len) ^ 0xFFFFFFFFu;
}

static uint64_t fnv1a_update(uint64_t h, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint64_t)p[i];
        h *= 0x100000001B3ULL;
    }
    return h;
}

uint64_t prog_cache_fnv1a(const void *data, size_t len) {
    uint64_t h = 0xCBF29CE484222325ULL;
    if (!data || len == 0) return h;
    return fnv1a_update(h, data, len);
}

static void put_u32_le(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static uint32_t get_u32_le(const uint8_t *src) {
    return ((uint32_t)src[0]) |
           ((uint32_t)src[1] << 8) |
           ((uint32_t)src[2] << 16) |
           ((uint32_t)src[3] << 24);
}

static void put_u64_le(uint8_t *dst, uint64_t v) {
    put_u32_le(dst, (uint32_t)(v & 0xFFFFFFFFULL));
    put_u32_le(dst + 4, (uint32_t)(v >> 32));
}

static uint64_t get_u64_le(const uint8_t *src) {
    return (uint64_t)get_u32_le(src) | ((uint64_t)get_u32_le(src + 4) << 32);
}

static int bytes_equal(const uint8_t *a, const uint8_t *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}

uint64_t prog_cache_env_hash(const char *vendor, const char *renderer,
                             const char *version, uint64_t shader_template_hash) {
    uint64_t h = 0xCBF29CE484222325ULL;
    const char *v = vendor ? vendor : "";
    const char *r = renderer ? renderer : "";
    const char *ver = version ? version : "";
    uint8_t tmpl_le[8];

    h = fnv1a_update(h, PROG_CACHE_MAGIC, 8u);
    h = fnv1a_update(h, v, strlen(v) + 1u);
    h = fnv1a_update(h, r, strlen(r) + 1u);
    h = fnv1a_update(h, ver, strlen(ver) + 1u);
    put_u64_le(tmpl_le, shader_template_hash);
    h = fnv1a_update(h, tmpl_le, sizeof(tmpl_le));
    return h;
}

static uint32_t compute_record_crc32(uint64_t env_hash,
                                     const uint8_t rec_hdr12[12],
                                     const void *key, uint32_t key_len,
                                     const void *bin, uint32_t bin_len) {
    uint8_t env_le[8];
    put_u64_le(env_le, env_hash);
    uint32_t crc = 0xFFFFFFFFu;
    crc = crc32_update(crc, env_le, sizeof(env_le));
    crc = crc32_update(crc, rec_hdr12, 12u);
    crc = crc32_update(crc, key, (size_t)key_len);
    crc = crc32_update(crc, bin, (size_t)bin_len);
    return crc ^ 0xFFFFFFFFu;
}

static void encode_file_header(uint8_t out[PROG_CACHE_HEADER_SIZE], uint64_t env_hash) {
    memcpy(out, PROG_CACHE_MAGIC, 8u);
    put_u64_le(out + 8, env_hash);
    put_u32_le(out + 16, PROG_CACHE_VERSION);
    put_u32_le(out + 20, 0u);
}

static int file_header_matches(const uint8_t hdr[PROG_CACHE_HEADER_SIZE], uint64_t env_hash) {
    if (!bytes_equal(hdr, (const uint8_t *)PROG_CACHE_MAGIC, 8u)) return 0;
    if (get_u64_le(hdr + 8) != env_hash) return 0;
    if (get_u32_le(hdr + 16) != PROG_CACHE_VERSION) return 0;
    if (get_u32_le(hdr + 20) != 0u) return 0;
    return 1;
}

static int ensure_bytes(uint8_t **buf, size_t *cap, size_t cur_len, size_t add_len) {
    if (add_len > SIZE_MAX - cur_len) return 0;
    size_t need = cur_len + add_len;
    if (need <= *cap) return 1;

    size_t new_cap = *cap ? *cap : 4096u;
    while (new_cap < need) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = need;
            break;
        }
        new_cap *= 2u;
    }

    uint8_t *p = (uint8_t *)realloc(*buf, new_cap);
    if (!p) return 0;
    *buf = p;
    *cap = new_cap;
    return 1;
}

static int ensure_entries(ProgCache *pc, size_t need) {
    if (need <= pc->entry_cap) return 1;

    size_t new_cap = pc->entry_cap ? pc->entry_cap : 64u;
    while (new_cap < need) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = need;
            break;
        }
        new_cap *= 2u;
    }
    if (new_cap > SIZE_MAX / sizeof(ProgCacheEntry)) return 0;

    ProgCacheEntry *p = (ProgCacheEntry *)realloc(pc->entries, new_cap * sizeof(ProgCacheEntry));
    if (!p) return 0;
    pc->entries = p;
    pc->entry_cap = new_cap;
    return 1;
}

static int ensure_buckets(ProgCache *pc, size_t next_count) {
    if (next_count > SIZE_MAX / 2u) return 0;
    if (pc->bucket_cap != 0 && next_count * 2u <= pc->bucket_cap) return 1;

    size_t new_cap = pc->bucket_cap ? pc->bucket_cap * 2u : 128u;
    while (new_cap < next_count * 2u) {
        if (new_cap > SIZE_MAX / 2u) return 0;
        new_cap *= 2u;
    }
    if (new_cap > SIZE_MAX / sizeof(uint32_t)) return 0;

    uint32_t *nb = (uint32_t *)calloc(new_cap, sizeof(uint32_t));
    if (!nb) return 0;

    size_t mask = new_cap - 1u;
    for (size_t i = 0; i < pc->entry_count; i++) {
        size_t slot = (size_t)(pc->entries[i].hash & (uint64_t)mask);
        while (nb[slot] != 0u) {
            slot = (slot + 1u) & mask;
        }
        nb[slot] = (uint32_t)(i + 1u);
    }

    free(pc->buckets);
    pc->buckets = nb;
    pc->bucket_cap = new_cap;
    return 1;
}

static size_t find_entry_index(const ProgCache *pc, const void *key,
                               uint32_t key_len, uint64_t hash) {
    if (pc->bucket_cap == 0 || pc->entry_count == 0) return (size_t)-1;

    size_t mask = pc->bucket_cap - 1u;
    size_t slot = (size_t)(hash & (uint64_t)mask);
    for (;;) {
        uint32_t v = pc->buckets[slot];
        if (v == 0u) return (size_t)-1;
        size_t idx = (size_t)(v - 1u);
        const ProgCacheEntry *e = &pc->entries[idx];
        if (e->hash == hash && e->key_len == key_len &&
            bytes_equal(pc->key_data + e->key_off, (const uint8_t *)key, (size_t)key_len)) {
            return idx;
        }
        slot = (slot + 1u) & mask;
    }
}

static void insert_bucket_index(ProgCache *pc, size_t idx) {
    size_t mask = pc->bucket_cap - 1u;
    size_t slot = (size_t)(pc->entries[idx].hash & (uint64_t)mask);
    while (pc->buckets[slot] != 0u) {
        slot = (slot + 1u) & mask;
    }
    pc->buckets[slot] = (uint32_t)(idx + 1u);
}

static int write_record_to_fp(FILE *fp, const uint8_t *key, uint32_t key_len,
                              uint32_t binary_format, const uint8_t *bin,
                              uint32_t bin_len, uint32_t crc32) {
    size_t total = (size_t)PROG_CACHE_REC_HEADER_SIZE + (size_t)key_len + (size_t)bin_len;
    uint8_t stack_buf[4096];
    uint8_t *buf = stack_buf;
    if (total > sizeof(stack_buf)) {
        buf = (uint8_t *)malloc(total);
        if (!buf) return 0;
    }

    put_u32_le(buf + 0, key_len);
    put_u32_le(buf + 4, binary_format);
    put_u32_le(buf + 8, bin_len);
    put_u32_le(buf + 12, crc32);
    memcpy(buf + PROG_CACHE_REC_HEADER_SIZE, key, (size_t)key_len);
    memcpy(buf + PROG_CACHE_REC_HEADER_SIZE + (size_t)key_len, bin, (size_t)bin_len);

    int ok = (fwrite(buf, 1u, total, fp) == total);
    if (buf != stack_buf) free(buf);
    return ok;
}

static char *make_tmp_path(const char *path) {
    size_t plen = strlen(path);
    if (plen > SIZE_MAX - 32u) return NULL;
    size_t cap = plen + 32u;
    char *tmp_path = (char *)malloc(cap);
    if (!tmp_path) return NULL;
    int n = snprintf(tmp_path, cap, "%s.%lu.tmp", path, prog_cache_pid());
    if (n < 0 || (size_t)n >= cap) {
        free(tmp_path);
        return NULL;
    }
    return tmp_path;
}

static int write_all_valid_entries(FILE *fp, const ProgCache *pc, uint64_t *out_bytes) {
    uint8_t hdr[PROG_CACHE_HEADER_SIZE];
    encode_file_header(hdr, pc->env_hash);
    if (fwrite(hdr, 1u, sizeof(hdr), fp) != sizeof(hdr)) return 0;

    uint64_t total = PROG_CACHE_HEADER_SIZE;
    for (size_t i = 0; i < pc->entry_count; i++) {
        const ProgCacheEntry *e = &pc->entries[i];
        if (!e->valid || e->bin_len == 0u) continue;
        if (!write_record_to_fp(fp,
                                pc->key_data + e->key_off, e->key_len,
                                e->binary_format,
                                pc->blob_data + e->blob_off, e->bin_len,
                                e->crc32)) {
            return 0;
        }
        total += (uint64_t)PROG_CACHE_REC_HEADER_SIZE + (uint64_t)e->key_len + (uint64_t)e->bin_len;
    }
    if (fflush(fp) != 0 || ferror(fp)) return 0;
    *out_bytes = total;
    return 1;
}

static void repair_file_on_disk(ProgCache *pc, const char *path) {
    int repaired = 0;
    uint64_t written_bytes = 0;

    char *tmp_path = make_tmp_path(path);
    if (tmp_path) {
        FILE *tfp = fopen(tmp_path, "wb");
        if (tfp) {
            int ok = write_all_valid_entries(tfp, pc, &written_bytes);
            if (fclose(tfp) != 0) ok = 0;
            if (ok && rename(tmp_path, path) == 0) {
                repaired = 1;
            } else {
                (void)remove(tmp_path);
            }
        }
        free(tmp_path);
    }

    if (repaired) {
        pc->file_bytes = written_bytes;
        pc->fp = fopen(path, "ab");
    } else {
        /* Read-only or unwritable filesystem: keep valid prefix entries in RAM without
         * truncating the existing file in place. */
        pc->fp = NULL;
    }
}

static void create_fresh_file(ProgCache *pc, const char *path) {
    pc->fp = NULL;
    pc->file_bytes = 0u;

    char *tmp_path = make_tmp_path(path);
    if (!tmp_path) return;

    FILE *tfp = fopen(tmp_path, "wb");
    if (!tfp) {
        free(tmp_path);
        return;
    }

    uint8_t hdr[PROG_CACHE_HEADER_SIZE];
    encode_file_header(hdr, pc->env_hash);
    int ok = (fwrite(hdr, 1u, sizeof(hdr), tfp) == sizeof(hdr) &&
              fflush(tfp) == 0 && !ferror(tfp));
    if (fclose(tfp) != 0) ok = 0;

    if (!ok || rename(tmp_path, path) != 0) {
        (void)remove(tmp_path);
        free(tmp_path);
        return;
    }
    free(tmp_path);

    pc->fp = fopen(path, "ab");
    if (pc->fp) {
        pc->file_bytes = PROG_CACHE_HEADER_SIZE;
    }
}

ProgCache *prog_cache_open(const char *path, uint64_t env_hash,
                           size_t max_bytes, int *out_reset) {
    if (out_reset) *out_reset = 0;
    if (!path || !path[0]) return NULL;

    ProgCache *pc = (ProgCache *)calloc(1u, sizeof(ProgCache));
    if (!pc) return NULL;

    pc->env_hash = env_hash;
    pc->max_bytes = max_bytes ? (uint64_t)max_bytes : (uint64_t)PROG_CACHE_DEFAULT_MAX_BYTES;

    FILE *rfp = fopen(path, "rb");
    if (!rfp) {
        create_fresh_file(pc, path);
        return pc;
    }

    int header_ok = 0;
    uint64_t file_size = 0u;
    if (fseek(rfp, 0, SEEK_END) == 0) {
        long fsz = ftell(rfp);
        if (fsz >= 0 && fseek(rfp, 0, SEEK_SET) == 0) {
            file_size = (uint64_t)fsz;
            if (file_size >= PROG_CACHE_HEADER_SIZE) {
                uint8_t hdr[PROG_CACHE_HEADER_SIZE];
                if (fread(hdr, 1u, sizeof(hdr), rfp) == sizeof(hdr) &&
                    file_header_matches(hdr, env_hash)) {
                    header_ok = 1;
                }
            }
        }
    }

    if (!header_ok) {
        fclose(rfp);
        if (out_reset) *out_reset = 1;
        create_fresh_file(pc, path);
        return pc;
    }

    uint64_t off = PROG_CACHE_HEADER_SIZE;
    int need_repair = 0;
    int saw_duplicates = 0;
    int oom = 0;
    uint8_t key_tmp[PROG_CACHE_MAX_KEY_LEN];

    while (off < file_size) {
        if (off >= pc->max_bytes || file_size - off < PROG_CACHE_REC_HEADER_SIZE) {
            need_repair = 1;
            break;
        }

        uint8_t rhdr[PROG_CACHE_REC_HEADER_SIZE];
        if (fread(rhdr, 1u, sizeof(rhdr), rfp) != sizeof(rhdr)) {
            need_repair = 1;
            break;
        }

        uint32_t key_len = get_u32_le(rhdr + 0);
        uint32_t binary_format = get_u32_le(rhdr + 4);
        uint32_t bin_len = get_u32_le(rhdr + 8);
        uint32_t stored_crc = get_u32_le(rhdr + 12);

        if (key_len == 0u || key_len > PROG_CACHE_MAX_KEY_LEN ||
            bin_len == 0u || bin_len > PROG_CACHE_MAX_BIN_LEN) {
            need_repair = 1;
            break;
        }

        uint64_t payload = (uint64_t)key_len + (uint64_t)bin_len;
        uint64_t rec_size = (uint64_t)PROG_CACHE_REC_HEADER_SIZE + payload;
        if (rec_size > pc->max_bytes || off > pc->max_bytes - rec_size ||
            (uint64_t)bin_len > pc->max_bytes || (uint64_t)pc->blob_len > pc->max_bytes - (uint64_t)bin_len) {
            need_repair = 1;
            break;
        }
        if (file_size - (off + (uint64_t)PROG_CACHE_REC_HEADER_SIZE) < payload) {
            need_repair = 1;
            break;
        }

        if (!ensure_bytes(&pc->blob_data, &pc->blob_cap, pc->blob_len, (size_t)bin_len)) {
            oom = 1;
            break;
        }

        if (fread(key_tmp, 1u, (size_t)key_len, rfp) != (size_t)key_len ||
            fread(pc->blob_data + pc->blob_len, 1u, (size_t)bin_len, rfp) != (size_t)bin_len) {
            need_repair = 1;
            break;
        }

        uint32_t got_crc = compute_record_crc32(pc->env_hash, rhdr, key_tmp, key_len,
                                                pc->blob_data + pc->blob_len, bin_len);
        if (got_crc != stored_crc) {
            need_repair = 1;
            break;
        }

        uint64_t h = prog_cache_fnv1a(key_tmp, (size_t)key_len);
        size_t existing = find_entry_index(pc, key_tmp, key_len, h);
        if (existing != (size_t)-1) {
            saw_duplicates = 1;
            ProgCacheEntry *e = &pc->entries[existing];
            e->binary_format = binary_format;
            e->blob_off = pc->blob_len;
            e->bin_len = bin_len;
            e->crc32 = stored_crc;
            if (!e->valid) {
                e->valid = 1u;
                pc->valid_count++;
            }
            pc->blob_len += (size_t)bin_len;
        } else {
            if (pc->entry_count >= (size_t)INT_MAX ||
                !ensure_entries(pc, pc->entry_count + 1u) ||
                !ensure_buckets(pc, pc->entry_count + 1u) ||
                !ensure_bytes(&pc->key_data, &pc->key_cap, pc->key_len, (size_t)key_len)) {
                oom = 1;
                break;
            }

            size_t idx = pc->entry_count;
            ProgCacheEntry *e = &pc->entries[idx];
            e->hash = h;
            e->key_off = pc->key_len;
            e->key_len = key_len;
            e->binary_format = binary_format;
            e->blob_off = pc->blob_len;
            e->bin_len = bin_len;
            e->crc32 = stored_crc;
            e->valid = 1u;

            memcpy(pc->key_data + pc->key_len, key_tmp, (size_t)key_len);
            pc->key_len += (size_t)key_len;
            pc->blob_len += (size_t)bin_len;
            pc->entry_count++;
            pc->valid_count++;
            insert_bucket_index(pc, idx);
        }

        off += rec_size;
    }

    fclose(rfp);
    pc->file_bytes = off;

    if (oom) {
        pc->fp = NULL;
    } else if (need_repair || saw_duplicates) {
        repair_file_on_disk(pc, path);
    } else {
        pc->fp = fopen(path, "ab");
    }

    return pc;
}

void prog_cache_free_blobs(ProgCache *pc) {
    if (!pc) return;
    free(pc->blob_data);
    pc->blob_data = NULL;
    pc->blob_len = 0u;
    pc->blob_cap = 0u;
    pc->blobs_freed = 1;
}

void prog_cache_close(ProgCache *pc) {
    if (!pc) return;
    if (pc->fp) {
        (void)fflush(pc->fp);
        (void)fclose(pc->fp);
        pc->fp = NULL;
    }
    free(pc->entries);
    free(pc->buckets);
    free(pc->key_data);
    free(pc->blob_data);
    free(pc);
}

const uint8_t *prog_cache_find(const ProgCache *pc, const void *key,
                               uint32_t key_len, uint32_t *out_format,
                               uint32_t *out_bin_len) {
    if (out_format) *out_format = 0u;
    if (out_bin_len) *out_bin_len = 0u;
    if (!pc || pc->blobs_freed || !key || key_len == 0u || key_len > PROG_CACHE_MAX_KEY_LEN) {
        return NULL;
    }

    uint64_t h = prog_cache_fnv1a(key, (size_t)key_len);
    size_t idx = find_entry_index(pc, key, key_len, h);
    if (idx == (size_t)-1) return NULL;

    const ProgCacheEntry *e = &pc->entries[idx];
    if (!e->valid || e->bin_len == 0u) return NULL;
    if (out_format) *out_format = e->binary_format;
    if (out_bin_len) *out_bin_len = e->bin_len;
    return pc->blob_data + e->blob_off;
}

void prog_cache_invalidate(ProgCache *pc, const void *key, uint32_t key_len) {
    if (!pc || !key || key_len == 0u || key_len > PROG_CACHE_MAX_KEY_LEN) return;
    uint64_t h = prog_cache_fnv1a(key, (size_t)key_len);
    size_t idx = find_entry_index(pc, key, key_len, h);
    if (idx == (size_t)-1) return;
    ProgCacheEntry *e = &pc->entries[idx];
    if (e->valid) {
        e->valid = 0u;
        e->bin_len = 0u;
        if (pc->valid_count > 0u) pc->valid_count--;
    }
}

int prog_cache_add(ProgCache *pc, const void *key, uint32_t key_len,
                   uint32_t binary_format, const void *bin, uint32_t bin_len) {
    if (!pc || !key || !bin) return 0;
    if (key_len == 0u || key_len > PROG_CACHE_MAX_KEY_LEN) return 0;
    if (bin_len == 0u || bin_len > PROG_CACHE_MAX_BIN_LEN) return 0;
    if (!pc->fp) return 0;

    uint64_t h = prog_cache_fnv1a(key, (size_t)key_len);
    size_t existing = find_entry_index(pc, key, key_len, h);
    if (existing != (size_t)-1 && pc->entries[existing].valid) {
        return 0;
    }

    uint64_t rec_size = (uint64_t)PROG_CACHE_REC_HEADER_SIZE + (uint64_t)key_len + (uint64_t)bin_len;
    if (rec_size > pc->max_bytes || pc->file_bytes > pc->max_bytes - rec_size) {
        return 0;
    }

    if (existing == (size_t)-1) {
        if (pc->entry_count >= (size_t)INT_MAX) return 0;
        if (!ensure_entries(pc, pc->entry_count + 1u)) return 0;
        if (!ensure_buckets(pc, pc->entry_count + 1u)) return 0;
        if (!ensure_bytes(&pc->key_data, &pc->key_cap, pc->key_len, (size_t)key_len)) return 0;
    }
    if (!pc->blobs_freed) {
        if (!ensure_bytes(&pc->blob_data, &pc->blob_cap, pc->blob_len, (size_t)bin_len)) return 0;
    }

    uint8_t rhdr12[12];
    put_u32_le(rhdr12 + 0, key_len);
    put_u32_le(rhdr12 + 4, binary_format);
    put_u32_le(rhdr12 + 8, bin_len);
    uint32_t crc = compute_record_crc32(pc->env_hash, rhdr12, key, key_len, bin, bin_len);

    if (!write_record_to_fp(pc->fp, (const uint8_t *)key, key_len, binary_format,
                            (const uint8_t *)bin, bin_len, crc) ||
        fflush(pc->fp) != 0 || ferror(pc->fp)) {
        (void)fclose(pc->fp);
        pc->fp = NULL;
        return 0;
    }

    pc->file_bytes += rec_size;

    ProgCacheEntry *e;
    if (existing != (size_t)-1) {
        e = &pc->entries[existing];
        e->binary_format = binary_format;
        e->bin_len = bin_len;
        e->crc32 = crc;
        e->valid = 1u;
    } else {
        size_t idx = pc->entry_count;
        e = &pc->entries[idx];
        e->hash = h;
        e->key_off = pc->key_len;
        e->key_len = key_len;
        e->binary_format = binary_format;
        e->bin_len = bin_len;
        e->crc32 = crc;
        e->valid = 1u;

        memcpy(pc->key_data + pc->key_len, key, (size_t)key_len);
        pc->key_len += (size_t)key_len;
        pc->entry_count++;
        insert_bucket_index(pc, idx);
    }

    if (!pc->blobs_freed) {
        e->blob_off = pc->blob_len;
        memcpy(pc->blob_data + pc->blob_len, bin, (size_t)bin_len);
        pc->blob_len += (size_t)bin_len;
    } else {
        e->blob_off = 0u;
    }

    pc->valid_count++;
    return 1;
}

int prog_cache_count(const ProgCache *pc) {
    if (!pc) return 0;
    return (int)pc->valid_count;
}
