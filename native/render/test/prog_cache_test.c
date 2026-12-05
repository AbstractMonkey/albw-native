#define _POSIX_C_SOURCE 200809L
#include "../prog_cache.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int g_pass = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            exit(1);                                                             \
        }                                                                        \
    } while (0)

static long file_size_of(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    CHECK(fseek(fp, 0, SEEK_END) == 0);
    long sz = ftell(fp);
    fclose(fp);
    return sz;
}

static void make_payload(uint8_t *buf, size_t len, uint32_t seed) {
    uint32_t x = seed ^ 0x9E3779B9u;
    for (size_t i = 0; i < len; i++) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        buf[i] = (uint8_t)(x & 0xFFu);
    }
}

static uint32_t ref_crc32_bitwise(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint32_t)data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

static void test_constants_and_hashes(void) {
    /* Verified Khronos GL hex constants */
    CHECK(ALBW_GL_PROGRAM_BINARY_RETRIEVABLE_HINT == 0x8257);
    CHECK(ALBW_GL_PROGRAM_BINARY_LENGTH == 0x8741);
    CHECK(ALBW_GL_NUM_PROGRAM_BINARY_FORMATS == 0x87FE);
    CHECK(ALBW_GL_PROGRAM_BINARY_FORMATS == 0x87FF);
    CHECK(ALBW_GL_COMPLETION_STATUS_KHR == 0x91B1);

    /* Standard IEEE 802.3 CRC-32 check value */
    CHECK(prog_cache_crc32("123456789", 9u) == 0xCBF43926u);
    CHECK(prog_cache_crc32("", 0u) == 0u);
    CHECK(prog_cache_crc32(NULL, 10u) == 0u);

    uint8_t sample[513];
    make_payload(sample, sizeof(sample), 0x12345678u);
    CHECK(prog_cache_crc32(sample, sizeof(sample)) == ref_crc32_bitwise(sample, sizeof(sample)));

    /* Standard FNV-1a 64-bit check values */
    CHECK(prog_cache_fnv1a("", 0u) == 0xCBF29CE484222325ULL);
    CHECK(prog_cache_fnv1a("foobar", 6u) == 0x85944171F73967E8ULL);

    /* Environment hash sensitivity and delimiter separation */
    uint64_t h1 = prog_cache_env_hash("NVIDIA", "RTX 3090", "3.3.0 NVIDIA 621.24", 0x1111ULL);
    uint64_t h2 = prog_cache_env_hash("NVIDIA", "RTX 3090", "3.3.0 NVIDIA 622.00", 0x1111ULL);
    uint64_t h3 = prog_cache_env_hash("NVIDIA", "RTX 3090", "3.3.0 NVIDIA 621.24", 0x2222ULL);
    uint64_t h4 = prog_cache_env_hash("AB", "C", "D", 42ULL);
    uint64_t h5 = prog_cache_env_hash("A", "BC", "D", 42ULL);
    uint64_t h6 = prog_cache_env_hash(NULL, NULL, NULL, 0ULL);
    uint64_t h7 = prog_cache_env_hash("", "", "", 0ULL);
    CHECK(h1 != h2);
    CHECK(h1 != h3);
    CHECK(h4 != h5);
    CHECK(h6 == h7);

    g_pass++;
}

static void test_roundtrip_and_scaling(const char *path) {
    (void)remove(path);
    uint64_t env = prog_cache_env_hash("NVIDIA", "RTX 3090", "3.3.0", 0xABCD1234ULL);
    int reset = -1;

    ProgCache *pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL);
    CHECK(reset == 0);
    CHECK(prog_cache_count(pc) == 0);

    /* Add 160 varied entries (triggers hash table growth & arena growth) */
    enum { N = 160 };
    uint8_t key_buf[PROG_CACHE_MAX_KEY_LEN];
    uint8_t bin_buf[4096];

    for (uint32_t i = 0; i < N; i++) {
        uint32_t klen = (i == 0) ? 1u : (i == 1) ? PROG_CACHE_MAX_KEY_LEN : (8u + (i * 13u) % 264u);
        uint32_t blen = (i == 0) ? 1u : (32u + (i * 97u) % 4000u);
        uint32_t fmt = 0x8E20u + (i % 7u);
        make_payload(key_buf, klen, 1000u + i);
        make_payload(bin_buf, blen, 5000u + i);

        CHECK(prog_cache_add(pc, key_buf, klen, fmt, bin_buf, blen) == 1);

        /* Immediate lookup before close */
        uint32_t got_fmt = 0, got_len = 0;
        const uint8_t *got = prog_cache_find(pc, key_buf, klen, &got_fmt, &got_len);
        CHECK(got != NULL);
        CHECK(got_fmt == fmt);
        CHECK(got_len == blen);
        CHECK(memcmp(got, bin_buf, blen) == 0);
    }
    CHECK(prog_cache_count(pc) == N);
    prog_cache_close(pc);

    /* Verify exact 24-byte header on disk (ALBWBIN1 v2) */
    FILE *fp = fopen(path, "rb");
    CHECK(fp != NULL);
    uint8_t hdr[PROG_CACHE_HEADER_SIZE];
    CHECK(fread(hdr, 1u, sizeof(hdr), fp) == sizeof(hdr));
    fclose(fp);
    CHECK(memcmp(hdr, "ALBWBIN1", 8u) == 0);
    CHECK(PROG_CACHE_VERSION == 2u);
    CHECK(hdr[16] == 2u && hdr[17] == 0u && hdr[18] == 0u && hdr[19] == 0u);

    /* Reopen and verify every single entry */
    reset = -1;
    pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL);
    CHECK(reset == 0);
    CHECK(prog_cache_count(pc) == N);

    for (uint32_t i = 0; i < N; i++) {
        uint32_t klen = (i == 0) ? 1u : (i == 1) ? PROG_CACHE_MAX_KEY_LEN : (8u + (i * 13u) % 264u);
        uint32_t blen = (i == 0) ? 1u : (32u + (i * 97u) % 4000u);
        uint32_t fmt = 0x8E20u + (i % 7u);
        make_payload(key_buf, klen, 1000u + i);
        make_payload(bin_buf, blen, 5000u + i);

        uint32_t got_fmt = 0xDEADBEEFu, got_len = 0xDEADBEEFu;
        const uint8_t *got = prog_cache_find(pc, key_buf, klen, &got_fmt, &got_len);
        CHECK(got != NULL);
        CHECK(got_fmt == fmt);
        CHECK(got_len == blen);
        CHECK(memcmp(got, bin_buf, blen) == 0);
    }

    /* Missing key check */
    uint32_t got_fmt = 99u, got_len = 99u;
    CHECK(prog_cache_find(pc, "not-present-key", 15u, &got_fmt, &got_len) == NULL);
    CHECK(got_fmt == 0u && got_len == 0u);

    prog_cache_close(pc);
    g_pass++;
}

static void test_env_hash_reset_and_bad_header(const char *path) {
    (void)remove(path);
    uint64_t env1 = prog_cache_env_hash("NVIDIA", "RTX 3090", "3.3.0 driver 1", 1ULL);
    uint64_t env2 = prog_cache_env_hash("NVIDIA", "RTX 3090", "3.3.0 driver 2", 1ULL);
    int reset = -1;

    ProgCache *pc = prog_cache_open(path, env1, 0u, &reset);
    CHECK(pc != NULL && reset == 0);
    CHECK(prog_cache_add(pc, "keyA", 4u, 0x8E21u, "binaryA", 7u) == 1);
    CHECK(prog_cache_add(pc, "keyB", 4u, 0x8E22u, "binaryB", 7u) == 1);
    prog_cache_close(pc);

    /* Driver change -> reset */
    reset = -1;
    pc = prog_cache_open(path, env2, 0u, &reset);
    CHECK(pc != NULL);
    CHECK(reset == 1);
    CHECK(prog_cache_count(pc) == 0);
    CHECK(prog_cache_find(pc, "keyA", 4u, NULL, NULL) == NULL);
    CHECK(file_size_of(path) == (long)PROG_CACHE_HEADER_SIZE);

    CHECK(prog_cache_add(pc, "keyC", 4u, 0x8E23u, "binaryC!", 8u) == 1);
    prog_cache_close(pc);

    /* Reopen with env2 -> clean hit, no reset */
    reset = -1;
    pc = prog_cache_open(path, env2, 0u, &reset);
    CHECK(pc != NULL && reset == 0 && prog_cache_count(pc) == 1);
    uint32_t fmt = 0, len = 0;
    const uint8_t *b = prog_cache_find(pc, "keyC", 4u, &fmt, &len);
    CHECK(b != NULL && fmt == 0x8E23u && len == 8u && memcmp(b, "binaryC!", 8u) == 0);
    prog_cache_close(pc);

    /* Corrupt magic -> reset */
    FILE *fp = fopen(path, "r+b");
    CHECK(fp != NULL);
    CHECK(fwrite("BADMAGIC", 1u, 8u, fp) == 8u);
    fclose(fp);

    reset = -1;
    pc = prog_cache_open(path, env2, 0u, &reset);
    CHECK(pc != NULL && reset == 1 && prog_cache_count(pc) == 0);
    prog_cache_close(pc);

    /* Truncated header (< 24 bytes) -> reset */
    fp = fopen(path, "wb");
    CHECK(fp != NULL);
    CHECK(fwrite("ALBW", 1u, 4u, fp) == 4u);
    fclose(fp);

    reset = -1;
    pc = prog_cache_open(path, env2, 0u, &reset);
    CHECK(pc != NULL && reset == 1 && prog_cache_count(pc) == 0);
    CHECK(file_size_of(path) == (long)PROG_CACHE_HEADER_SIZE);
    prog_cache_close(pc);

    g_pass++;
}

static void test_truncated_tail_recovery(const char *path) {
    (void)remove(path);
    uint64_t env = prog_cache_env_hash("AMD", "RX", "4.6", 99ULL);
    int reset = -1;

    ProgCache *pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL && reset == 0);
    CHECK(prog_cache_add(pc, "k1", 2u, 11u, "payload_one", 11u) == 1);
    long after_r1 = file_size_of(path);
    CHECK(prog_cache_add(pc, "k2", 2u, 22u, "payload_two_123", 15u) == 1);
    long after_r2 = file_size_of(path);
    CHECK(prog_cache_add(pc, "k3", 2u, 33u, "payload_three_to_be_truncated", 29u) == 1);
    long full_size = file_size_of(path);
    prog_cache_close(pc);

    CHECK(after_r2 > after_r1 && full_size > after_r2);

    /* Truncate in the middle of record 3 payload */
    CHECK(truncate(path, (off_t)(after_r2 + 20)) == 0);

    reset = -1;
    pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL && reset == 0);
    CHECK(prog_cache_count(pc) == 2);
    CHECK(file_size_of(path) == after_r2);

    uint32_t fmt = 0, len = 0;
    const uint8_t *b1 = prog_cache_find(pc, "k1", 2u, &fmt, &len);
    CHECK(b1 && fmt == 11u && len == 11u && memcmp(b1, "payload_one", 11u) == 0);
    const uint8_t *b2 = prog_cache_find(pc, "k2", 2u, &fmt, &len);
    CHECK(b2 && fmt == 22u && len == 15u && memcmp(b2, "payload_two_123", 15u) == 0);
    CHECK(prog_cache_find(pc, "k3", 2u, NULL, NULL) == NULL);

    /* Subsequent add appends cleanly after repaired tail */
    CHECK(prog_cache_add(pc, "k4", 2u, 44u, "payload_four", 12u) == 1);
    prog_cache_close(pc);

    /* Reopen and verify k1, k2, k4 */
    reset = -1;
    pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL && reset == 0 && prog_cache_count(pc) == 3);
    const uint8_t *b4 = prog_cache_find(pc, "k4", 2u, &fmt, &len);
    CHECK(b4 && fmt == 44u && len == 12u && memcmp(b4, "payload_four", 12u) == 0);
    prog_cache_close(pc);

    /* Also test trailing partial record header (7 garbage bytes) */
    long valid_end = file_size_of(path);
    FILE *fp = fopen(path, "ab");
    CHECK(fp != NULL);
    CHECK(fwrite("1234567", 1u, 7u, fp) == 7u);
    fclose(fp);

    pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL && reset == 0 && prog_cache_count(pc) == 3);
    CHECK(file_size_of(path) == valid_end);
    CHECK(prog_cache_add(pc, "k5", 2u, 55u, "fifth", 5u) == 1);
    prog_cache_close(pc);

    pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL && reset == 0 && prog_cache_count(pc) == 4);
    prog_cache_close(pc);

    g_pass++;
}

static void test_crc_and_bounds_corruption(const char *path) {
    (void)remove(path);
    uint64_t env = prog_cache_env_hash("Intel", "UHD", "4.6", 777ULL);
    int reset = -1;

    ProgCache *pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL && reset == 0);
    CHECK(prog_cache_add(pc, "a1", 2u, 1u, "alpha_payload", 13u) == 1);
    CHECK(prog_cache_add(pc, "a2", 2u, 2u, "bravo_payload", 13u) == 1);
    long after_r2 = file_size_of(path);
    CHECK(prog_cache_add(pc, "a3", 2u, 3u, "charlie_payload", 15u) == 1);
    CHECK(prog_cache_add(pc, "a4", 2u, 4u, "delta_payload", 13u) == 1);
    prog_cache_close(pc);

    /* Flip 1 bit inside record 3's payload */
    FILE *fp = fopen(path, "r+b");
    CHECK(fp != NULL);
    CHECK(fseek(fp, after_r2 + (long)PROG_CACHE_REC_HEADER_SIZE + 5L, SEEK_SET) == 0);
    int ch = fgetc(fp);
    CHECK(ch != EOF);
    CHECK(fseek(fp, after_r2 + (long)PROG_CACHE_REC_HEADER_SIZE + 5L, SEEK_SET) == 0);
    CHECK(fputc(ch ^ 0x04, fp) != EOF);
    fclose(fp);

    /* Open must stop cleanly at record 3, preserving a1 & a2 and discarding a3 & a4 */
    reset = -1;
    pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL && reset == 0);
    CHECK(prog_cache_count(pc) == 2);
    CHECK(file_size_of(path) == after_r2);
    CHECK(prog_cache_find(pc, "a1", 2u, NULL, NULL) != NULL);
    CHECK(prog_cache_find(pc, "a2", 2u, NULL, NULL) != NULL);
    CHECK(prog_cache_find(pc, "a3", 2u, NULL, NULL) == NULL);
    CHECK(prog_cache_find(pc, "a4", 2u, NULL, NULL) == NULL);
    prog_cache_close(pc);

    /* Append a maliciously forged record header with 0xFFFFFFFF lengths (32-bit overflow guard) */
    fp = fopen(path, "ab");
    CHECK(fp != NULL);
    uint8_t evil[16];
    memset(evil, 0xFF, sizeof(evil));
    CHECK(fwrite(evil, 1u, sizeof(evil), fp) == sizeof(evil));
    fclose(fp);

    pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL && reset == 0);
    CHECK(prog_cache_count(pc) == 2);
    CHECK(file_size_of(path) == after_r2);
    prog_cache_close(pc);

    g_pass++;
}

static void test_duplicates_and_free_blobs(const char *path) {
    (void)remove(path);
    uint64_t env = prog_cache_env_hash("Mesa", "llvmpipe", "3.3", 555ULL);
    int reset = -1;

    ProgCache *pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL && reset == 0);
    CHECK(prog_cache_add(pc, "dup1", 4u, 100u, "first_bytes", 11u) == 1);
    long sz1 = file_size_of(path);

    /* Duplicate key is ignored and does not grow file */
    CHECK(prog_cache_add(pc, "dup1", 4u, 200u, "different_bytes", 15u) == 0);
    CHECK(prog_cache_count(pc) == 1);
    CHECK(file_size_of(path) == sz1);

    uint32_t fmt = 0, len = 0;
    const uint8_t *b = prog_cache_find(pc, "dup1", 4u, &fmt, &len);
    CHECK(b && fmt == 100u && len == 11u && memcmp(b, "first_bytes", 11u) == 0);

    CHECK(prog_cache_add(pc, "dup2", 4u, 101u, "second_bytes", 12u) == 1);
    prog_cache_close(pc);

    /* Reopen, verify hits, then free blobs */
    pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL && reset == 0 && prog_cache_count(pc) == 2);
    CHECK(prog_cache_find(pc, "dup1", 4u, NULL, NULL) != NULL);
    CHECK(prog_cache_find(pc, "dup2", 4u, NULL, NULL) != NULL);

    prog_cache_free_blobs(pc);
    prog_cache_free_blobs(pc); /* idempotent */

    /* After free_blobs: find returns NULL, count stays intact */
    fmt = 999u;
    len = 999u;
    CHECK(prog_cache_find(pc, "dup1", 4u, &fmt, &len) == NULL);
    CHECK(fmt == 0u && len == 0u);
    CHECK(prog_cache_count(pc) == 2);

    /* Duplicate tracking still skips dup1/dup2 without growing file */
    long sz_before = file_size_of(path);
    CHECK(prog_cache_add(pc, "dup1", 4u, 100u, "first_bytes", 11u) == 0);
    CHECK(prog_cache_add(pc, "dup2", 4u, 101u, "second_bytes", 12u) == 0);
    CHECK(file_size_of(path) == sz_before);
    CHECK(prog_cache_count(pc) == 2);

    /* New key appends cleanly after free_blobs, and duplicate of new key is also skipped */
    CHECK(prog_cache_add(pc, "dup3", 4u, 102u, "third_bytes_post_free", 21u) == 1);
    CHECK(prog_cache_count(pc) == 3);
    CHECK(prog_cache_find(pc, "dup3", 4u, NULL, NULL) == NULL);
    long sz_after = file_size_of(path);
    CHECK(sz_after == sz_before + (long)(PROG_CACHE_REC_HEADER_SIZE + 4u + 21u));
    CHECK(prog_cache_add(pc, "dup3", 4u, 102u, "third_bytes_post_free", 21u) == 0);
    CHECK(file_size_of(path) == sz_after);
    prog_cache_close(pc);

    /* Reopen -> all 3 entries load with exact payloads */
    pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL && reset == 0 && prog_cache_count(pc) == 3);
    b = prog_cache_find(pc, "dup3", 4u, &fmt, &len);
    CHECK(b && fmt == 102u && len == 21u && memcmp(b, "third_bytes_post_free", 21u) == 0);
    prog_cache_close(pc);

    g_pass++;
}

static void test_max_bytes_cap_and_edge_cases(const char *path) {
    (void)remove(path);
    uint64_t env = prog_cache_env_hash("GPU", "Model", "4.1", 1234ULL);
    int reset = -1;

    /* Exact room for header (24) + 2 records of (16 + 8 + 32 = 56) = 136 bytes */
    size_t cap = PROG_CACHE_HEADER_SIZE + 2u * (PROG_CACHE_REC_HEADER_SIZE + 8u + 32u);
    ProgCache *pc = prog_cache_open(path, env, cap, &reset);
    CHECK(pc != NULL && reset == 0);

    uint8_t bin[32];
    make_payload(bin, sizeof(bin), 77u);

    CHECK(prog_cache_add(pc, "key00001", 8u, 1u, bin, 32u) == 1);
    CHECK(prog_cache_add(pc, "key00002", 8u, 2u, bin, 32u) == 1);
    CHECK(file_size_of(path) == (long)cap);

    /* 3rd entry would exceed max_bytes -> rejected */
    CHECK(prog_cache_add(pc, "key00003", 8u, 3u, bin, 32u) == 0);
    CHECK(prog_cache_count(pc) == 2);
    CHECK(file_size_of(path) == (long)cap);

    /* Invalid argument checks */
    CHECK(prog_cache_add(pc, "k", 0u, 1u, bin, 32u) == 0);
    CHECK(prog_cache_add(pc, "k", PROG_CACHE_MAX_KEY_LEN + 1u, 1u, bin, 32u) == 0);
    CHECK(prog_cache_add(pc, "k", 1u, 1u, bin, 0u) == 0);
    CHECK(prog_cache_add(pc, "k", 1u, 1u, bin, PROG_CACHE_MAX_BIN_LEN + 1u) == 0);
    CHECK(prog_cache_add(pc, NULL, 1u, 1u, bin, 32u) == 0);
    CHECK(prog_cache_add(pc, "k", 1u, 1u, NULL, 32u) == 0);

    /* NULL ProgCache safety */
    CHECK(prog_cache_count(NULL) == 0);
    CHECK(prog_cache_find(NULL, "k", 1u, NULL, NULL) == NULL);
    CHECK(prog_cache_add(NULL, "k", 1u, 1u, bin, 32u) == 0);
    prog_cache_free_blobs(NULL);
    prog_cache_close(NULL);

    prog_cache_close(pc);

    /* Reopen and confirm only the 2 capped entries exist */
    pc = prog_cache_open(path, env, cap, &reset);
    CHECK(pc != NULL && reset == 0 && prog_cache_count(pc) == 2);
    CHECK(prog_cache_find(pc, "key00001", 8u, NULL, NULL) != NULL);
    CHECK(prog_cache_find(pc, "key00002", 8u, NULL, NULL) != NULL);
    CHECK(prog_cache_find(pc, "key00003", 8u, NULL, NULL) == NULL);
    prog_cache_close(pc);

    /* Unwritable path / read-only filesystem graceful handling */
    CHECK(prog_cache_open(NULL, env, 0u, NULL) == NULL);
    CHECK(prog_cache_open("", env, 0u, NULL) == NULL);

    pc = prog_cache_open("/tmp/prog_cache_nonexistent_dir_xyz/programs.bin", env, 0u, &reset);
    CHECK(pc != NULL && reset == 0 && prog_cache_count(pc) == 0);
    CHECK(prog_cache_add(pc, "rokey", 5u, 1u, bin, 32u) == 0);
    CHECK(prog_cache_find(pc, "rokey", 5u, NULL, NULL) == NULL);
    prog_cache_close(pc);

    /* Read-only existing file (only enforced by kernel when non-root) */
    if (geteuid() != 0) {
        CHECK(chmod(path, 0444) == 0);
        pc = prog_cache_open(path, env, 0u, &reset);
        CHECK(pc != NULL && reset == 0 && prog_cache_count(pc) == 2);
        CHECK(prog_cache_find(pc, "key00001", 8u, NULL, NULL) != NULL);
        CHECK(prog_cache_add(pc, "ro_add", 6u, 1u, bin, 32u) == 0);
        prog_cache_close(pc);
        CHECK(chmod(path, 0644) == 0);
    }

    g_pass++;
}

static void test_v2_env_crc_invalidate_readcap_and_atomic_ro(const char *path) {
    char other_path[300];
    char tmp_dir[300];
    snprintf(other_path, sizeof(other_path), "%s.other", path);
    snprintf(tmp_dir, sizeof(tmp_dir), "%s.%lu.tmp", path, (unsigned long)getpid());
    (void)rmdir(tmp_dir);
    (void)remove(path);
    (void)remove(other_path);

    uint64_t env1 = prog_cache_env_hash("NVIDIA", "RTX 3090", "3.3.0 v1", 0x1111ULL);
    uint64_t env2 = prog_cache_env_hash("NVIDIA", "RTX 3090", "3.3.0 v2", 0x2222ULL);
    int reset = -1;

    /* 1. env_hash-bound record CRC-32 rejects cross-env appended records */
    ProgCache *pc1 = prog_cache_open(path, env1, 0u, &reset);
    CHECK(pc1 != NULL && reset == 0);
    CHECK(prog_cache_add(pc1, "e1_k1", 5u, 0x8E21u, "env1_bin_one", 12u) == 1);
    long after_e1 = file_size_of(path);
    prog_cache_close(pc1);

    ProgCache *pc2 = prog_cache_open(other_path, env2, 0u, &reset);
    CHECK(pc2 != NULL && reset == 0);
    CHECK(prog_cache_add(pc2, "e2_k1", 5u, 0x8E22u, "env2_foreign_bin", 16u) == 1);
    prog_cache_close(pc2);

    /* Copy foreign record bytes from other_path onto tail of path */
    FILE *src = fopen(other_path, "rb");
    CHECK(src != NULL);
    CHECK(fseek(src, (long)PROG_CACHE_HEADER_SIZE, SEEK_SET) == 0);
    uint8_t foreign_rec[PROG_CACHE_REC_HEADER_SIZE + 5u + 16u];
    CHECK(fread(foreign_rec, 1u, sizeof(foreign_rec), src) == sizeof(foreign_rec));
    fclose(src);

    FILE *dst = fopen(path, "ab");
    CHECK(dst != NULL);
    CHECK(fwrite(foreign_rec, 1u, sizeof(foreign_rec), dst) == sizeof(foreign_rec));
    fclose(dst);
    CHECK(file_size_of(path) == after_e1 + (long)sizeof(foreign_rec));

    /* Reopen under env1: foreign record MUST fail CRC and be dropped & repaired! */
    reset = -1;
    pc1 = prog_cache_open(path, env1, 0u, &reset);
    CHECK(pc1 != NULL && reset == 0);
    CHECK(prog_cache_count(pc1) == 1);
    CHECK(prog_cache_find(pc1, "e1_k1", 5u, NULL, NULL) != NULL);
    CHECK(prog_cache_find(pc1, "e2_k1", 5u, NULL, NULL) == NULL);
    CHECK(file_size_of(path) == after_e1);
    prog_cache_close(pc1);

    /* 2. prog_cache_invalidate() + replacement round-trip across close/reopen */
    pc1 = prog_cache_open(path, env1, 0u, &reset);
    CHECK(pc1 != NULL && reset == 0 && prog_cache_count(pc1) == 1);
    CHECK(prog_cache_add(pc1, "e1_k2", 5u, 0x8E23u, "env1_bin_two", 12u) == 1);
    CHECK(prog_cache_count(pc1) == 2);

    /* Invalidating missing key or NULL is a safe no-op */
    prog_cache_invalidate(NULL, "e1_k1", 5u);
    prog_cache_invalidate(pc1, "missing", 7u);
    CHECK(prog_cache_count(pc1) == 2);

    /* Invalidate e1_k1: find returns NULL, count drops to 1, e1_k2 unaffected */
    prog_cache_invalidate(pc1, "e1_k1", 5u);
    prog_cache_invalidate(pc1, "e1_k1", 5u); /* idempotent */
    CHECK(prog_cache_count(pc1) == 1);
    uint32_t fmt = 99u, len = 99u;
    CHECK(prog_cache_find(pc1, "e1_k1", 5u, &fmt, &len) == NULL);
    CHECK(fmt == 0u && len == 0u);
    CHECK(prog_cache_find(pc1, "e1_k2", 5u, NULL, NULL) != NULL);

    /* Re-add e1_k1 with replacement binary */
    CHECK(prog_cache_add(pc1, "e1_k1", 5u, 0x8E99u, "env1_bin_one_REPLACED!", 22u) == 1);
    CHECK(prog_cache_count(pc1) == 2);
    const uint8_t *got = prog_cache_find(pc1, "e1_k1", 5u, &fmt, &len);
    CHECK(got != NULL && fmt == 0x8E99u && len == 22u && memcmp(got, "env1_bin_one_REPLACED!", 22u) == 0);
    /* Duplicate add of replaced entry is rejected again */
    CHECK(prog_cache_add(pc1, "e1_k1", 5u, 0x8E99u, "dup", 3u) == 0);
    prog_cache_close(pc1);

    /* Reopen: last-record-wins returns the replacement binary */
    pc1 = prog_cache_open(path, env1, 0u, &reset);
    CHECK(pc1 != NULL && reset == 0 && prog_cache_count(pc1) == 2);
    got = prog_cache_find(pc1, "e1_k1", 5u, &fmt, &len);
    CHECK(got != NULL && fmt == 0x8E99u && len == 22u && memcmp(got, "env1_bin_one_REPLACED!", 22u) == 0);
    got = prog_cache_find(pc1, "e1_k2", 5u, &fmt, &len);
    CHECK(got != NULL && fmt == 0x8E23u && len == 12u && memcmp(got, "env1_bin_two", 12u) == 0);
    prog_cache_close(pc1);

    /* 3. max_bytes enforcement during prog_cache_open() read */
    (void)remove(path);
    uint8_t b32[32];
    make_payload(b32, sizeof(b32), 0x5555u);
    pc1 = prog_cache_open(path, env1, 0u, &reset);
    CHECK(pc1 != NULL && reset == 0);
    CHECK(prog_cache_add(pc1, "rec00001", 8u, 1u, b32, 32u) == 1);
    CHECK(prog_cache_add(pc1, "rec00002", 8u, 2u, b32, 32u) == 1);
    CHECK(prog_cache_add(pc1, "rec00003", 8u, 3u, b32, 32u) == 1);
    CHECK(prog_cache_add(pc1, "rec00004", 8u, 4u, b32, 32u) == 1);
    prog_cache_close(pc1);

    size_t cap2 = PROG_CACHE_HEADER_SIZE + 2u * (PROG_CACHE_REC_HEADER_SIZE + 8u + 32u);
    CHECK(file_size_of(path) > (long)cap2);
    pc1 = prog_cache_open(path, env1, cap2, &reset);
    CHECK(pc1 != NULL && reset == 0);
    CHECK(prog_cache_count(pc1) == 2);
    CHECK(prog_cache_find(pc1, "rec00001", 8u, NULL, NULL) != NULL);
    CHECK(prog_cache_find(pc1, "rec00002", 8u, NULL, NULL) != NULL);
    CHECK(prog_cache_find(pc1, "rec00003", 8u, NULL, NULL) == NULL);
    CHECK(prog_cache_find(pc1, "rec00004", 8u, NULL, NULL) == NULL);
    CHECK(file_size_of(path) == (long)cap2);
    prog_cache_close(pc1);

    /* 4. Unwritable/atomic repair failure preserves valid prefix in RAM & leaves file untouched
     * (blocking path.tmp with a directory triggers atomic repair failure even when running as root) */
    FILE *corrupt = fopen(path, "ab");
    CHECK(corrupt != NULL);
    CHECK(fwrite("BADTAIL", 1u, 7u, corrupt) == 7u);
    fclose(corrupt);
    long corrupt_size = file_size_of(path);
    CHECK(corrupt_size == (long)cap2 + 7L);

    CHECK(mkdir(tmp_dir, 0755) == 0);
    pc1 = prog_cache_open(path, env1, 0u, &reset);
    CHECK(pc1 != NULL && reset == 0);
    CHECK(prog_cache_count(pc1) == 2);
    CHECK(prog_cache_find(pc1, "rec00001", 8u, NULL, NULL) != NULL);
    CHECK(prog_cache_find(pc1, "rec00002", 8u, NULL, NULL) != NULL);
    /* No unsafe fopen(path, "wb") fallback: file untouched on disk, appends disabled */
    CHECK(file_size_of(path) == corrupt_size);
    CHECK(prog_cache_add(pc1, "rec00005", 8u, 5u, b32, 32u) == 0);
    prog_cache_close(pc1);

    /* Also verify create_fresh_file() does not truncate in place when .tmp cannot be created */
    reset = -1;
    pc2 = prog_cache_open(path, env2, 0u, &reset);
    CHECK(pc2 != NULL && reset == 1 && prog_cache_count(pc2) == 0);
    CHECK(file_size_of(path) == corrupt_size);
    CHECK(prog_cache_add(pc2, "newkey", 6u, 1u, b32, 32u) == 0);
    prog_cache_close(pc2);

    CHECK(rmdir(tmp_dir) == 0);
    (void)remove(other_path);
    (void)remove(path);

    g_pass++;
}

static void test_duplicate_compaction_and_large_record_pid_tmp(const char *path) {
    char legacy_tmp_dir[300];
    snprintf(legacy_tmp_dir, sizeof(legacy_tmp_dir), "%s.tmp", path);
    (void)rmdir(legacy_tmp_dir);
    (void)remove(path);

    uint64_t env = prog_cache_env_hash("Vendor", "Renderer", "4.5", 0xCAFEBABEULL);
    int reset = -1;

    /* 1. Duplicate reclamation on open (M3): invalidate + replace creates a dead record on disk;
     * reopening compacts it so file size shrinks back and space under max_bytes is reclaimed. */
    size_t rec_sz = PROG_CACHE_REC_HEADER_SIZE + 4u + 64u;
    size_t cap = PROG_CACHE_HEADER_SIZE + 3u * rec_sz;
    uint8_t b1[64], b2[64], b3[64], b4[64];
    make_payload(b1, sizeof(b1), 1u);
    make_payload(b2, sizeof(b2), 2u);
    make_payload(b3, sizeof(b3), 3u);
    make_payload(b4, sizeof(b4), 4u);

    ProgCache *pc = prog_cache_open(path, env, cap, &reset);
    CHECK(pc != NULL && reset == 0);
    CHECK(prog_cache_add(pc, "key1", 4u, 11u, b1, sizeof(b1)) == 1);
    CHECK(prog_cache_add(pc, "key2", 4u, 12u, b2, sizeof(b2)) == 1);
    prog_cache_invalidate(pc, "key1", 4u);
    CHECK(prog_cache_add(pc, "key1", 4u, 13u, b3, sizeof(b3)) == 1);
    /* File now holds 3 physical records (at cap), so a 3rd distinct key cannot fit yet. */
    CHECK(file_size_of(path) == (long)cap);
    CHECK(prog_cache_add(pc, "key3", 4u, 14u, b4, sizeof(b4)) == 0);
    prog_cache_close(pc);

    /* Reopen: duplicate key1 triggers compaction, reclaiming the superseded record! */
    /* Also verify a stale "<path>.tmp" directory does not block repair (PID-scoped tmp, M4). */
    CHECK(mkdir(legacy_tmp_dir, 0755) == 0);
    pc = prog_cache_open(path, env, cap, &reset);
    CHECK(pc != NULL && reset == 0 && prog_cache_count(pc) == 2);
    CHECK(file_size_of(path) == (long)(PROG_CACHE_HEADER_SIZE + 2u * rec_sz));
    uint32_t fmt = 0u, len = 0u;
    const uint8_t *got = prog_cache_find(pc, "key1", 4u, &fmt, &len);
    CHECK(got != NULL && fmt == 13u && len == sizeof(b3) && memcmp(got, b3, sizeof(b3)) == 0);
    /* Now key3 fits cleanly because the dead key1 record was reclaimed! */
    CHECK(prog_cache_add(pc, "key3", 4u, 14u, b4, sizeof(b4)) == 1);
    CHECK(prog_cache_count(pc) == 3);
    CHECK(file_size_of(path) == (long)cap);
    prog_cache_close(pc);
    CHECK(rmdir(legacy_tmp_dir) == 0);

    /* 2. Large record (> 4096 B heap-allocated single-buffer fwrite path, M4) round-trip */
    (void)remove(path);
    size_t big_len = 16384u;
    uint8_t *big = (uint8_t *)malloc(big_len);
    CHECK(big != NULL);
    make_payload(big, big_len, 0xBEEFu);
    pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL && reset == 0);
    CHECK(prog_cache_add(pc, "big_key", 7u, 0x9001u, big, (uint32_t)big_len) == 1);
    prog_cache_close(pc);

    pc = prog_cache_open(path, env, 0u, &reset);
    CHECK(pc != NULL && reset == 0 && prog_cache_count(pc) == 1);
    got = prog_cache_find(pc, "big_key", 7u, &fmt, &len);
    CHECK(got != NULL && fmt == 0x9001u && len == (uint32_t)big_len && memcmp(got, big, big_len) == 0);
    prog_cache_close(pc);
    free(big);
    (void)remove(path);

    g_pass++;
}

int main(void) {
    char path[256];
    snprintf(path, sizeof(path), "/tmp/prog_cache_test_%ld.bin", (long)getpid());

    test_constants_and_hashes();
    test_roundtrip_and_scaling(path);
    test_env_hash_reset_and_bad_header(path);
    test_truncated_tail_recovery(path);
    test_crc_and_bounds_corruption(path);
    test_duplicates_and_free_blobs(path);
    test_max_bytes_cap_and_edge_cases(path);
    test_v2_env_crc_invalidate_readcap_and_atomic_ro(path);
    test_duplicate_compaction_and_large_record_pid_tmp(path);

    (void)remove(path);
    printf("prog_cache_test: all %d test suites passed (sizeof(void*)=%zu)\n",
           g_pass, sizeof(void *));
    return 0;
}
