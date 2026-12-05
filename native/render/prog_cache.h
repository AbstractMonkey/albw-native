#ifndef ALBW_PROG_CACHE_H
#define ALBW_PROG_CACHE_H

#include <stddef.h>
#include <stdint.h>

/* Verified Khronos OpenGL / OpenGL ES hex constants (glext.h / glcorearb.h).
 * Exported here without including any GL/SDL headers so headless builds and
 * unit tests remain pure standard C11. */
#define ALBW_GL_PROGRAM_BINARY_RETRIEVABLE_HINT 0x8257
#define ALBW_GL_PROGRAM_BINARY_LENGTH           0x8741
#define ALBW_GL_NUM_PROGRAM_BINARY_FORMATS      0x87FE
#define ALBW_GL_PROGRAM_BINARY_FORMATS          0x87FF
#define ALBW_GL_COMPLETION_STATUS_KHR           0x91B1

#define PROG_CACHE_MAGIC             "ALBWBIN1"
#define PROG_CACHE_VERSION           2u
#define PROG_CACHE_HEADER_SIZE       24u
#define PROG_CACHE_REC_HEADER_SIZE   16u
#define PROG_CACHE_MAX_KEY_LEN       1024u
#define PROG_CACHE_MAX_BIN_LEN       (16u << 20)
#define PROG_CACHE_DEFAULT_MAX_BYTES (64u << 20)

typedef struct ProgCache ProgCache;

/* Standard IEEE 802.3 CRC-32 (reflected polynomial 0xEDB88320). */
uint32_t prog_cache_crc32(const void *data, size_t len);

/* 64-bit FNV-1a hash. */
uint64_t prog_cache_fnv1a(const void *data, size_t len);

/* Combine GL vendor/renderer/version strings and a shader template hash into
 * the 64-bit environment fingerprint stored in the programs.bin header.
 * NULL strings are treated as empty strings. */
uint64_t prog_cache_env_hash(const char *vendor, const char *renderer,
                             const char *version, uint64_t shader_template_hash);

/* Open (or create/reset) a program binary disk cache at `path`.
 * - `max_bytes`: maximum file size cap in bytes (0 defaults to 64 MiB).
 * - `out_reset`: optional; set to 1 if an existing file had a mismatched
 *   magic/version/env_hash and was reset, 0 otherwise.
 * - Valid prefix records before a truncated or corrupt tail are preserved and
 *   the file is repaired cleanly.
 * - Read-only filesystems are handled gracefully (loaded entries remain
 *   readable; subsequent adds return 0 without crashing).
 * Returns NULL only on invalid path or out-of-memory. */
ProgCache *prog_cache_open(const char *path, uint64_t env_hash,
                           size_t max_bytes, int *out_reset);

/* Release all cached binary payload bytes from RAM (e.g. after startup prewarm
 * finishes) while retaining the key hash index and append file handle.
 * Subsequent prog_cache_find() calls return NULL; prog_cache_add() continues
 * skipping duplicates and appending newly compiled binaries to disk. */
void prog_cache_free_blobs(ProgCache *pc);

/* Flush and close the file handle and free all memory owned by `pc`. */
void prog_cache_close(ProgCache *pc);

/* Look up `key` (length `key_len`) in the loaded cache.
 * Returns a pointer to the binary payload and writes `*out_format` and
 * `*out_bin_len` on hit; returns NULL on miss, invalid arguments, or after
 * prog_cache_free_blobs(). The returned pointer remains valid until the next
 * prog_cache_add(), prog_cache_free_blobs(), or prog_cache_close(). */
const uint8_t *prog_cache_find(const ProgCache *pc, const void *key,
                               uint32_t key_len, uint32_t *out_format,
                               uint32_t *out_bin_len);

/* Append a new program binary record to the cache if `key` is not already
 * present and the `max_bytes` file cap would not be exceeded.
 * Flushes appended bytes immediately.
 * Returns 1 if added and persisted, 0 if skipped (duplicate, cap reached,
 * read-only, invalid arguments, or I/O/memory error). */
int prog_cache_add(ProgCache *pc, const void *key, uint32_t key_len,
                   uint32_t binary_format, const void *bin, uint32_t bin_len);

/* Invalidate a cached entry in memory (e.g. after driver rejection of a loaded
 * binary). Subsequent prog_cache_find() calls for `key` return NULL, and a later
 * prog_cache_add() for `key` is permitted to append a replacement record. */
void prog_cache_invalidate(ProgCache *pc, const void *key, uint32_t key_len);

/* Return the number of unique cached entries currently indexed in `pc`. */
int prog_cache_count(const ProgCache *pc);

#endif /* ALBW_PROG_CACHE_H */
