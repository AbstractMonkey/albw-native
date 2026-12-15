/* Host unit tests for Windows one-click updater core (windows/update_install.h):
 * FIPS 180-4 SHA-256, strict HTTPS/redirect parsing, Central-Directory ZIP extraction (STORED &
 * DEFLATED, CRC32, zip-slip, symlinks, duplicates, zip-bomb cap), payload verification, backup
 * rotation (including a folder crowded with unrelated files), protected user-path preservation, full rollback,
 * and the download stall / overall deadlines.
 *
 *   clang -m32 -std=gnu11 -O2 -Wall -Wextra -Werror native/platform/test/update_install_test.c -lz -o /tmp/upd_inst32 && /tmp/upd_inst32
 *   clang -m64 -std=gnu11 -O2 -Wall -Wextra -Werror native/platform/test/update_install_test.c -lz -o /tmp/upd_inst64 && /tmp/upd_inst64
 */
#define ALBW_UPD_HOST_TEST 1
#include "../../../windows/update_install.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int g_pass, g_fail;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(a, b) do { const char *a_ = (a), *b_ = (b); if (!strcmp(a_, b_)) g_pass++; else { g_fail++; \
    fprintf(stderr, "FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, a_, b_); } } while (0)

static char g_root[256];

/* ---- synthetic ZIP writer for unit tests */

typedef struct {
    const char *name;
    const uint8_t *data;
    size_t len;
    uint16_t method;        /* 0 = STORED, 8 = DEFLATED */
    int corrupt_crc;        /* flip 1 bit in stored CRC32 */
    int lie_uncomp_size;    /* if > 0, record this smaller uncomp_size in headers (zip-bomb test) */
    int unix_symlink;       /* set Unix symlink external attributes */
} SynthEntry;

static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v & 0xFFu); p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu); p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu); p[3] = (uint8_t)(v >> 24);
}

static int build_zip(const char *path, const SynthEntry *ents, int nents) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    uint32_t *offs = (uint32_t *)calloc((size_t)nents, sizeof *offs);
    uint32_t *cszs = (uint32_t *)calloc((size_t)nents, sizeof *cszs);
    uint32_t *crcs = (uint32_t *)calloc((size_t)nents, sizeof *crcs);
    if (!offs || !cszs || !crcs) { free(offs); free(cszs); free(crcs); fclose(f); return -1; }

    for (int i = 0; i < nents; i++) {
        const SynthEntry *e = &ents[i];
        uint32_t crc = (uint32_t)crc32(0L, e->data, (uInt)e->len);
        if (e->corrupt_crc) crc ^= 1u;
        crcs[i] = crc;

        uint8_t *comp = NULL;
        uint32_t csz = (uint32_t)e->len;
        if (e->method == 8) {
            size_t cap = e->len + 128 + e->len / 100;
            comp = (uint8_t *)malloc(cap);
            z_stream zs;
            memset(&zs, 0, sizeof zs);
            if (!comp || deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
                free(comp); free(offs); free(cszs); free(crcs); fclose(f); return -1;
            }
            zs.next_in = (Bytef *)e->data;
            zs.avail_in = (uInt)e->len;
            zs.next_out = comp;
            zs.avail_out = (uInt)cap;
            int zr = deflate(&zs, Z_FINISH);
            deflateEnd(&zs);
            if (zr != Z_STREAM_END) {
                free(comp); free(offs); free(cszs); free(crcs); fclose(f); return -1;
            }
            csz = (uint32_t)zs.total_out;
        }
        cszs[i] = csz;
        offs[i] = (uint32_t)ftell(f);

        uint16_t nlen = (uint16_t)strlen(e->name);
        uint32_t usz = e->lie_uncomp_size > 0 ? (uint32_t)e->lie_uncomp_size : (uint32_t)e->len;
        uint8_t lfh[30];
        memset(lfh, 0, sizeof lfh);
        wr32(lfh + 0, 0x04034b50u);
        wr16(lfh + 4, 20);
        wr16(lfh + 8, e->method);
        wr32(lfh + 14, crc);
        wr32(lfh + 18, csz);
        wr32(lfh + 22, usz);
        wr16(lfh + 26, nlen);
        fwrite(lfh, 1, sizeof lfh, f);
        fwrite(e->name, 1, nlen, f);
        if (csz > 0) fwrite(e->method == 8 ? comp : e->data, 1, csz, f);
        free(comp);
    }

    uint32_t cd_off = (uint32_t)ftell(f);
    for (int i = 0; i < nents; i++) {
        const SynthEntry *e = &ents[i];
        uint16_t nlen = (uint16_t)strlen(e->name);
        uint32_t usz = e->lie_uncomp_size > 0 ? (uint32_t)e->lie_uncomp_size : (uint32_t)e->len;
        uint8_t cd[46];
        memset(cd, 0, sizeof cd);
        wr32(cd + 0, 0x02014b50u);
        wr16(cd + 4, e->unix_symlink ? (3u << 8) | 20u : 20u);
        wr16(cd + 6, 20);
        wr16(cd + 10, e->method);
        wr32(cd + 16, crcs[i]);
        wr32(cd + 20, cszs[i]);
        wr32(cd + 24, usz);
        wr16(cd + 28, nlen);
        if (e->unix_symlink) wr32(cd + 38, (uint32_t)(0120777u << 16));
        wr32(cd + 42, offs[i]);
        fwrite(cd, 1, sizeof cd, f);
        fwrite(e->name, 1, nlen, f);
    }
    uint32_t cd_sz = (uint32_t)ftell(f) - cd_off;
    uint8_t eocd[22];
    memset(eocd, 0, sizeof eocd);
    wr32(eocd + 0, 0x06054b50u);
    wr16(eocd + 8, (uint16_t)nents);
    wr16(eocd + 10, (uint16_t)nents);
    wr32(eocd + 12, cd_sz);
    wr32(eocd + 16, cd_off);
    fwrite(eocd, 1, sizeof eocd, f);

    free(offs); free(cszs); free(crcs);
    return fclose(f) == 0 ? 0 : -1;
}

static void write_bytes(const char *path, const void *data, size_t len) {
    CHECK(albw_upd_fs_mkdirs(path, 1) == 0);
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (!f) return;
    if (len > 0) CHECK(fwrite(data, 1, len, f) == len);
    CHECK(fclose(f) == 0);
}

/* albw_upd_rm_race_hook for the GitHub #135 race test: the first time the delete is about to open a folder
 * named "sub", move that folder away and put a link to an outside folder at its name */
static const char *g_race_outside, *g_race_moved;
static int g_race_fired;
static void race_swap_hook(int parent_fd, const char *name) {
    if (g_race_fired || strcmp(name, "sub")) return;
    g_race_fired = 1;
    CHECK(renameat(parent_fd, name, AT_FDCWD, g_race_moved) == 0);
    CHECK(symlinkat(g_race_outside, parent_fd, name) == 0);
}

static int file_equals(const char *path, const void *data, size_t len) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    uint8_t *buf = (uint8_t *)malloc(len + 16);
    if (!buf) { fclose(f); return 0; }
    size_t got = fread(buf, 1, len + 16, f);
    fclose(f);
    int eq = (got == len && (len == 0 || memcmp(buf, data, len) == 0));
    free(buf);
    return eq;
}

/* ---- 1. FIPS 180-4 SHA-256 test vectors */

static void sha256_str(const char *s, size_t step, char out[65]) {
    AlbwSha256 ctx;
    uint8_t dig[32];
    albw_sha256_init(&ctx);
    size_t len = strlen(s), pos = 0;
    if (step == 0) {
        albw_sha256_update(&ctx, s, len);
    } else {
        while (pos < len) {
            size_t n = len - pos < step ? len - pos : step;
            albw_sha256_update(&ctx, s + pos, n);
            pos += n;
        }
    }
    albw_sha256_final(&ctx, dig);
    albw_sha256_hex(dig, out);
}

static void test_sha256(void) {
    char hex[65];
    sha256_str("", 0, hex);
    CHECK_STR(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    sha256_str("abc", 0, hex);
    CHECK_STR(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    sha256_str("abc", 1, hex);
    CHECK_STR(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    const char *mb = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    sha256_str(mb, 0, hex);
    CHECK_STR(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    sha256_str(mb, 7, hex);
    CHECK_STR(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    /* 1,000,000 'a' bytes (FIPS 180-4 long vector) */
    AlbwSha256 ctx;
    uint8_t dig[32], chunk[1000];
    memset(chunk, 'a', sizeof chunk);
    albw_sha256_init(&ctx);
    for (int i = 0; i < 1000; i++) albw_sha256_update(&ctx, chunk, sizeof chunk);
    albw_sha256_final(&ctx, dig);
    albw_sha256_hex(dig, hex);
    CHECK_STR(hex, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

/* ---- 2. HTTPS URL & redirect validation */

static void test_https_redirects(void) {
    char host[256], path[1024], next[1024];
    CHECK(albw_upd_parse_https_url("https://github.com/spacestate1/albw-native/releases/download/v0.2.32/ALBW-windows-v0.2.32.zip",
                                   host, sizeof host, path, sizeof path) == 0);
    CHECK_STR(host, "github.com");
    CHECK_STR(path, "/spacestate1/albw-native/releases/download/v0.2.32/ALBW-windows-v0.2.32.zip");

    CHECK(albw_upd_parse_https_url("https://objects.githubusercontent.com:443/path?sig=abc#frag",
                                   host, sizeof host, path, sizeof path) == 0);
    CHECK_STR(host, "objects.githubusercontent.com");
    CHECK_STR(path, "/path?sig=abc");

    /* rejected URLs */
    CHECK(albw_upd_parse_https_url("http://github.com/a", host, sizeof host, path, sizeof path) != 0);
    CHECK(albw_upd_parse_https_url("https://github.com:8443/a", host, sizeof host, path, sizeof path) != 0);
    CHECK(albw_upd_parse_https_url("https://user@github.com/a", host, sizeof host, path, sizeof path) != 0);
    CHECK(albw_upd_parse_https_url("https://github.com/a b", host, sizeof host, path, sizeof path) != 0);

    /* redirect resolution */
    CHECK(albw_upd_resolve_redirect("github.com",
                                    "https://release-assets.githubusercontent.com/dl?token=xyz",
                                    next, sizeof next) == 0);
    CHECK_STR(next, "https://release-assets.githubusercontent.com/dl?token=xyz");
    CHECK(albw_upd_resolve_redirect("github.com", "/relative/path.zip", next, sizeof next) == 0);
    CHECK_STR(next, "https://github.com/relative/path.zip");
    CHECK(albw_upd_resolve_redirect("github.com", "http://objects.githubusercontent.com/x", next, sizeof next) != 0);
    CHECK(albw_upd_resolve_redirect("github.com", "//evil.com/x", next, sizeof next) != 0);
    CHECK(albw_upd_resolve_redirect("github.com", "https://evil.com/x", next, sizeof next) != 0);
}

/* ---- 3. ZIP extraction & security tests */

static void make_fake_pe(uint8_t *buf, size_t len, const char *tag) {
    memset(buf, 0x41, len);
    buf[0] = 'M'; buf[1] = 'Z';
    memcpy(buf + 4, tag, strlen(tag));
}

static void make_fake_elf(uint8_t *buf, size_t len, const char *tag) {
    memset(buf, 0x90, len);
    buf[0] = 0x7F; buf[1] = 'E'; buf[2] = 'L'; buf[3] = 'F';
    memcpy(buf + 8, tag, strlen(tag));
}

static int sha256_file(const char *path, char out[65]) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    AlbwSha256 ctx;
    uint8_t buf[8192], dig[32];
    albw_sha256_init(&ctx);
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) albw_sha256_update(&ctx, buf, n);
    fclose(f);
    albw_sha256_final(&ctx, dig);
    albw_sha256_hex(dig, out);
    return 0;
}

static void test_zip_extract_and_defenses(void) {
    uint8_t exe_b[128], elf_b[128], sdl_b[128], mesa_b[64];
    const uint8_t ssmap_b[] = "SSMAP-v0.2.32-data";
    const uint8_t ver_b[] = "0.2.32\n";
    const uint8_t rom_note[] = "Put your rom here\r\n";
    const uint8_t cfg_evil[] = "update_check 0\n";
    make_fake_pe(exe_b, sizeof exe_b, "EXE-NEW");
    make_fake_elf(elf_b, sizeof elf_b, "ELF-NEW");
    make_fake_pe(sdl_b, sizeof sdl_b, "SDL-NEW");
    memset(mesa_b, 0x55, sizeof mesa_b);

    char zpath[512], outdir[512], err[256], zsha[65];

    /* 3a. Valid STORED + DEFLATED zip, same-handle SHA-256 verification (F12),
     * plus protected user files that MUST NOT be extracted */
    SynthEntry good[] = {
        {"ALBW.exe", exe_b, sizeof exe_b, 8, 0, 0, 0},
        {"albw", elf_b, sizeof elf_b, 0, 0, 0, 0},
        {"albw.ssmap", ssmap_b, sizeof ssmap_b - 1, 8, 0, 0, 0},
        {"SDL3.dll", sdl_b, sizeof sdl_b, 8, 0, 0, 0},
        {"VERSION", ver_b, sizeof ver_b - 1, 0, 0, 0, 0},
        {"mesa/opengl32.dll", mesa_b, sizeof mesa_b, 8, 0, 0, 0},
        {"roms/PUT YOUR 3DS FILE HERE.txt", rom_note, sizeof rom_note - 1, 0, 0, 0, 0},
        {"albw-data/save.bin", mesa_b, 16, 0, 0, 0, 0},
        {"layout.cfg", cfg_evil, sizeof cfg_evil - 1, 0, 0, 0, 0},
    };
    snprintf(zpath, sizeof zpath, "%s/good.zip", g_root);
    snprintf(outdir, sizeof outdir, "%s/ext_good", g_root);
    CHECK(build_zip(zpath, good, (int)(sizeof good / sizeof *good)) == 0);
    CHECK(sha256_file(zpath, zsha) == 0);

    /* F12: wrong SHA-256 fails on the opened handle before extracting anything */
    char bad_sha[65];
    memcpy(bad_sha, zsha, 65);
    bad_sha[0] = (bad_sha[0] == 'a') ? 'b' : 'a';
    char bad_sha_dir[512];
    snprintf(bad_sha_dir, sizeof bad_sha_dir, "%s/ext_bad_sha", g_root);
    CHECK(albw_upd_zip_extract(zpath, bad_sha_dir, ALBW_UPD_ZIP_MAX_BYTES, bad_sha, err, sizeof err) == ALBW_ZIP_ERR_HASH);
    CHECK(!albw_upd_fs_exists(bad_sha_dir));

    /* F12: matching SHA-256 succeeds on the same open FILE* handle */
    CHECK(albw_upd_zip_extract(zpath, outdir, ALBW_UPD_ZIP_MAX_BYTES, zsha, err, sizeof err) == ALBW_ZIP_OK);
    CHECK(albw_upd_verify_extracted(outdir, "v0.2.32", err, sizeof err) == 0);
    /* F10: VERSION mismatch against expected_ver is rejected */
    CHECK(albw_upd_verify_extracted(outdir, "v0.2.33", err, sizeof err) != 0);

    char p[1024];
    snprintf(p, sizeof p, "%s/ALBW.exe", outdir); CHECK(file_equals(p, exe_b, sizeof exe_b));
    snprintf(p, sizeof p, "%s/albw", outdir); CHECK(file_equals(p, elf_b, sizeof elf_b));
    snprintf(p, sizeof p, "%s/mesa/opengl32.dll", outdir); CHECK(file_equals(p, mesa_b, sizeof mesa_b));
    /* protected user paths must NEVER have been created */
    snprintf(p, sizeof p, "%s/roms", outdir); CHECK(!albw_upd_fs_exists(p));
    snprintf(p, sizeof p, "%s/albw-data", outdir); CHECK(!albw_upd_fs_exists(p));
    snprintf(p, sizeof p, "%s/layout.cfg", outdir); CHECK(!albw_upd_fs_exists(p));

    /* 3b. Uniform single wrapper directory stripped cleanly */
    SynthEntry wrapped[] = {
        {"ALBW-windows-v0.2.32/ALBW.exe", exe_b, sizeof exe_b, 8, 0, 0, 0},
        {"ALBW-windows-v0.2.32/albw", elf_b, sizeof elf_b, 8, 0, 0, 0},
        {"ALBW-windows-v0.2.32/albw.ssmap", ssmap_b, sizeof ssmap_b - 1, 0, 0, 0, 0},
        {"ALBW-windows-v0.2.32/SDL3.dll", sdl_b, sizeof sdl_b, 0, 0, 0, 0},
        {"ALBW-windows-v0.2.32/VERSION", ver_b, sizeof ver_b - 1, 0, 0, 0, 0},
    };
    snprintf(zpath, sizeof zpath, "%s/wrapped.zip", g_root);
    snprintf(outdir, sizeof outdir, "%s/ext_wrapped", g_root);
    CHECK(build_zip(zpath, wrapped, (int)(sizeof wrapped / sizeof *wrapped)) == 0);
    CHECK(sha256_file(zpath, zsha) == 0);
    CHECK(albw_upd_zip_extract(zpath, outdir, ALBW_UPD_ZIP_MAX_BYTES, zsha, err, sizeof err) == ALBW_ZIP_OK);
    CHECK(albw_upd_verify_extracted(outdir, "v0.2.32", err, sizeof err) == 0);

    /* 3c. CRC32 failure rejection */
    SynthEntry bad_crc[] = {{"ALBW.exe", exe_b, sizeof exe_b, 8, 1, 0, 0}};
    snprintf(zpath, sizeof zpath, "%s/bad_crc.zip", g_root);
    snprintf(outdir, sizeof outdir, "%s/ext_bad_crc", g_root);
    CHECK(build_zip(zpath, bad_crc, 1) == 0);
    CHECK(albw_upd_zip_extract(zpath, outdir, ALBW_UPD_ZIP_MAX_BYTES, NULL, err, sizeof err) == ALBW_ZIP_ERR_CRC);
    snprintf(p, sizeof p, "%s/ALBW.exe", outdir); CHECK(!albw_upd_fs_exists(p));

    /* 3d. Zip-slip & F9 8.3 short-name (~) path rejection */
    static const char *const slip_names[] = {
        "../x", "/etc/passwd", "C:\\x", "a\\..\\b", "sub/../../escape", "ALBW-D~1/save.bin", "ROMS~1/x.txt"
    };
    for (size_t i = 0; i < sizeof slip_names / sizeof *slip_names; i++) {
        SynthEntry slip[] = {{slip_names[i], ver_b, 4, 0, 0, 0, 0}};
        snprintf(zpath, sizeof zpath, "%s/slip_%zu.zip", g_root, i);
        snprintf(outdir, sizeof outdir, "%s/ext_slip_%zu", g_root, i);
        CHECK(build_zip(zpath, slip, 1) == 0);
        CHECK(albw_upd_zip_extract(zpath, outdir, ALBW_UPD_ZIP_MAX_BYTES, NULL, err, sizeof err) == ALBW_ZIP_ERR_PATH);
    }

    /* 3e. Symlink rejection */
    SynthEntry sym[] = {{"link_file", ver_b, 4, 0, 0, 0, 1}};
    snprintf(zpath, sizeof zpath, "%s/sym.zip", g_root);
    snprintf(outdir, sizeof outdir, "%s/ext_sym", g_root);
    CHECK(build_zip(zpath, sym, 1) == 0);
    CHECK(albw_upd_zip_extract(zpath, outdir, ALBW_UPD_ZIP_MAX_BYTES, NULL, err, sizeof err) == ALBW_ZIP_ERR_SYMLINK);

    /* 3f. Duplicate entry (case-insensitive) rejection */
    SynthEntry dup[] = {{"ALBW.exe", exe_b, sizeof exe_b, 0, 0, 0, 0}, {"albw.exe", exe_b, sizeof exe_b, 0, 0, 0, 0}};
    snprintf(zpath, sizeof zpath, "%s/dup.zip", g_root);
    snprintf(outdir, sizeof outdir, "%s/ext_dup", g_root);
    CHECK(build_zip(zpath, dup, 2) == 0);
    CHECK(albw_upd_zip_extract(zpath, outdir, ALBW_UPD_ZIP_MAX_BYTES, NULL, err, sizeof err) == ALBW_ZIP_ERR_FORMAT);

    /* 3g. Zip-bomb cap rejection (both declared oversized & lying header stream) */
    uint8_t *big = (uint8_t *)calloc(1, 65536);
    CHECK(big != NULL);
    SynthEntry bomb_declared[] = {{"payload.bin", big, 65536, 8, 0, 0, 0}};
    snprintf(zpath, sizeof zpath, "%s/bomb1.zip", g_root);
    snprintf(outdir, sizeof outdir, "%s/ext_bomb1", g_root);
    CHECK(build_zip(zpath, bomb_declared, 1) == 0);
    CHECK(albw_upd_zip_extract(zpath, outdir, 4096, NULL, err, sizeof err) == ALBW_ZIP_ERR_LIMIT);

    SynthEntry bomb_lying[] = {{"payload.bin", big, 65536, 8, 0, 1024, 0}};
    snprintf(zpath, sizeof zpath, "%s/bomb2.zip", g_root);
    snprintf(outdir, sizeof outdir, "%s/ext_bomb2", g_root);
    CHECK(build_zip(zpath, bomb_lying, 1) == 0);
    CHECK(albw_upd_zip_extract(zpath, outdir, 4096, NULL, err, sizeof err) == ALBW_ZIP_ERR_LIMIT);
    free(big);

    /* 3h. Payload verification failures (bad MZ, bad ELF, missing ssmap, bad VERSION) */
    uint8_t bad_exe[128];
    memset(bad_exe, 0x00, sizeof bad_exe);   /* missing "MZ" */
    SynthEntry bad_mz[] = {
        {"ALBW.exe", bad_exe, sizeof bad_exe, 0, 0, 0, 0},
        {"albw", elf_b, sizeof elf_b, 0, 0, 0, 0},
        {"albw.ssmap", ssmap_b, sizeof ssmap_b - 1, 0, 0, 0, 0},
        {"SDL3.dll", sdl_b, sizeof sdl_b, 0, 0, 0, 0},
        {"VERSION", ver_b, sizeof ver_b - 1, 0, 0, 0, 0},
    };
    snprintf(zpath, sizeof zpath, "%s/bad_mz.zip", g_root);
    snprintf(outdir, sizeof outdir, "%s/ext_bad_mz", g_root);
    CHECK(build_zip(zpath, bad_mz, 5) == 0);
    CHECK(albw_upd_zip_extract(zpath, outdir, ALBW_UPD_ZIP_MAX_BYTES, NULL, err, sizeof err) == ALBW_ZIP_OK);
    CHECK(albw_upd_verify_extracted(outdir, "v0.2.32", err, sizeof err) != 0);

    SynthEntry bad_elf[] = {
        {"ALBW.exe", exe_b, sizeof exe_b, 0, 0, 0, 0},
        {"albw", bad_exe, sizeof bad_exe, 0, 0, 0, 0},
        {"albw.ssmap", ssmap_b, sizeof ssmap_b - 1, 0, 0, 0, 0},
        {"SDL3.dll", sdl_b, sizeof sdl_b, 0, 0, 0, 0},
        {"VERSION", ver_b, sizeof ver_b - 1, 0, 0, 0, 0},
    };
    snprintf(zpath, sizeof zpath, "%s/bad_elf.zip", g_root);
    snprintf(outdir, sizeof outdir, "%s/ext_bad_elf", g_root);
    CHECK(build_zip(zpath, bad_elf, 5) == 0);
    CHECK(albw_upd_zip_extract(zpath, outdir, ALBW_UPD_ZIP_MAX_BYTES, NULL, err, sizeof err) == ALBW_ZIP_OK);
    CHECK(albw_upd_verify_extracted(outdir, "v0.2.32", err, sizeof err) != 0);
}

/* ---- 4. Full install cycle, backup preservation, and boot-failure rollback */

static void test_full_install_and_rollback(void) {
    char exe_dir[512], stage_zip[512], extract_dir[512], p[1024], err[256];
    snprintf(exe_dir, sizeof exe_dir, "%s/game_dir", g_root);
    snprintf(stage_zip, sizeof stage_zip, "%s/game_dir/.update-stage/download.zip", g_root);
    snprintf(extract_dir, sizeof extract_dir, "%s/game_dir/.update-stage/extract", g_root);

    /* Original v0.2.31 managed files */
    uint8_t old_exe[128], old_elf[128], old_sdl[128], old_mesa[64];
    const char *old_ssmap = "SSMAP-0.2.31";
    const char *old_ver = "0.2.31\n";
    make_fake_pe(old_exe, sizeof old_exe, "EXE-OLD-0.2.31");
    make_fake_elf(old_elf, sizeof old_elf, "ELF-OLD-0.2.31");
    make_fake_pe(old_sdl, sizeof old_sdl, "SDL-OLD-0.2.31");
    memset(old_mesa, 0x31, sizeof old_mesa);

    snprintf(p, sizeof p, "%s/ALBW.exe", exe_dir); write_bytes(p, old_exe, sizeof old_exe);
    snprintf(p, sizeof p, "%s/albw", exe_dir); write_bytes(p, old_elf, sizeof old_elf);
    snprintf(p, sizeof p, "%s/albw.ssmap", exe_dir); write_bytes(p, old_ssmap, strlen(old_ssmap));
    snprintf(p, sizeof p, "%s/SDL3.dll", exe_dir); write_bytes(p, old_sdl, sizeof old_sdl);
    snprintf(p, sizeof p, "%s/VERSION", exe_dir); write_bytes(p, old_ver, strlen(old_ver));
    snprintf(p, sizeof p, "%s/mesa/opengl32.dll", exe_dir); write_bytes(p, old_mesa, sizeof old_mesa);

    /* Protected user files that MUST NEVER be moved, overwritten, or deleted */
    const char *rom_data = "USER-3DS-ROM-BYTES";
    const char *save_data = "USER-SAVE-DATA-BYTES";
    const char *log_data = "albw: log line 1\n";
    const char *state_data = "USER-SAVESTATE-BYTES";
    const char *cfg_data = "update_check 1\n";
    snprintf(p, sizeof p, "%s/roms/game.3ds", exe_dir); write_bytes(p, rom_data, strlen(rom_data));
    snprintf(p, sizeof p, "%s/albw-data/save.bin", exe_dir); write_bytes(p, save_data, strlen(save_data));
    snprintf(p, sizeof p, "%s/albw.log", exe_dir); write_bytes(p, log_data, strlen(log_data));
    snprintf(p, sizeof p, "%s/custom.state", exe_dir); write_bytes(p, state_data, strlen(state_data));
    snprintf(p, sizeof p, "%s/layout.cfg", exe_dir); write_bytes(p, cfg_data, strlen(cfg_data));

    /* New v0.2.32 release archive */
    uint8_t new_exe[128], new_elf[128], new_sdl[128], new_mesa[64];
    const uint8_t new_ssmap[] = "SSMAP-0.2.32";
    const uint8_t new_ver[] = "0.2.32\n";
    const uint8_t extra_doc[] = "New release notes\n";
    const uint8_t rom_clobber[] = "EVIL-OVERWRITE";
    make_fake_pe(new_exe, sizeof new_exe, "EXE-NEW-0.2.32");
    make_fake_elf(new_elf, sizeof new_elf, "ELF-NEW-0.2.32");
    make_fake_pe(new_sdl, sizeof new_sdl, "SDL-NEW-0.2.32");
    memset(new_mesa, 0x32, sizeof new_mesa);

    SynthEntry rel[] = {
        {"ALBW.exe", new_exe, sizeof new_exe, 8, 0, 0, 0},
        {"albw", new_elf, sizeof new_elf, 8, 0, 0, 0},
        {"albw.ssmap", new_ssmap, sizeof new_ssmap - 1, 8, 0, 0, 0},
        {"SDL3.dll", new_sdl, sizeof new_sdl, 8, 0, 0, 0},
        {"VERSION", new_ver, sizeof new_ver - 1, 0, 0, 0, 0},
        {"mesa/opengl32.dll", new_mesa, sizeof new_mesa, 8, 0, 0, 0},
        {"RELEASE_EXTRA.txt", extra_doc, sizeof extra_doc - 1, 0, 0, 0, 0},
        {"roms/game.3ds", rom_clobber, sizeof rom_clobber - 1, 0, 0, 0, 0},
        {"albw-data/save.bin", rom_clobber, sizeof rom_clobber - 1, 0, 0, 0, 0},
        {"albw.log", rom_clobber, sizeof rom_clobber - 1, 0, 0, 0, 0},
        {"custom.state", rom_clobber, sizeof rom_clobber - 1, 0, 0, 0, 0},
    };
    CHECK(albw_upd_fs_mkdirs(stage_zip, 1) == 0);
    CHECK(build_zip(stage_zip, rel, (int)(sizeof rel / sizeof *rel)) == 0);
    char rel_sha[65];
    CHECK(sha256_file(stage_zip, rel_sha) == 0);
    CHECK(albw_upd_zip_extract(stage_zip, extract_dir, ALBW_UPD_ZIP_MAX_BYTES, rel_sha, err, sizeof err) == ALBW_ZIP_OK);
    CHECK(albw_upd_verify_extracted(extract_dir, "v0.2.32", err, sizeof err) == 0);

    /* Apply transaction */
    AlbwUpdTxn txn;
    CHECK(albw_upd_txn_apply(&txn, exe_dir, extract_dir, "0.2.31", err, sizeof err) == 0);
    CHECK_STR(txn.backup_name, "backup-0.2.31");

    /* Verify new files installed */
    snprintf(p, sizeof p, "%s/ALBW.exe", exe_dir); CHECK(file_equals(p, new_exe, sizeof new_exe));
    snprintf(p, sizeof p, "%s/albw", exe_dir); CHECK(file_equals(p, new_elf, sizeof new_elf));
    snprintf(p, sizeof p, "%s/VERSION", exe_dir); CHECK(file_equals(p, new_ver, sizeof new_ver - 1));
    snprintf(p, sizeof p, "%s/mesa/opengl32.dll", exe_dir); CHECK(file_equals(p, new_mesa, sizeof new_mesa));
    snprintf(p, sizeof p, "%s/RELEASE_EXTRA.txt", exe_dir); CHECK(file_equals(p, extra_doc, sizeof extra_doc - 1));

    /* Verify backup-0.2.31/ and ALBW.exe.old */
    snprintf(p, sizeof p, "%s/ALBW.exe.old", exe_dir); CHECK(file_equals(p, old_exe, sizeof old_exe));
    snprintf(p, sizeof p, "%s/backup-0.2.31/ALBW.exe", exe_dir); CHECK(file_equals(p, old_exe, sizeof old_exe));
    snprintf(p, sizeof p, "%s/backup-0.2.31/albw", exe_dir); CHECK(file_equals(p, old_elf, sizeof old_elf));
    snprintf(p, sizeof p, "%s/backup-0.2.31/VERSION", exe_dir); CHECK(file_equals(p, old_ver, strlen(old_ver)));
    snprintf(p, sizeof p, "%s/backup-0.2.31/mesa/opengl32.dll", exe_dir); CHECK(file_equals(p, old_mesa, sizeof old_mesa));

    /* Verify protected user files completely untouched and NOT moved to backup */
    snprintf(p, sizeof p, "%s/roms/game.3ds", exe_dir); CHECK(file_equals(p, rom_data, strlen(rom_data)));
    snprintf(p, sizeof p, "%s/albw-data/save.bin", exe_dir); CHECK(file_equals(p, save_data, strlen(save_data)));
    snprintf(p, sizeof p, "%s/albw.log", exe_dir); CHECK(file_equals(p, log_data, strlen(log_data)));
    snprintf(p, sizeof p, "%s/custom.state", exe_dir); CHECK(file_equals(p, state_data, strlen(state_data)));
    snprintf(p, sizeof p, "%s/layout.cfg", exe_dir); CHECK(file_equals(p, cfg_data, strlen(cfg_data)));
    snprintf(p, sizeof p, "%s/backup-0.2.31/roms", exe_dir); CHECK(!albw_upd_fs_exists(p));
    snprintf(p, sizeof p, "%s/backup-0.2.31/albw-data", exe_dir); CHECK(!albw_upd_fs_exists(p));
    snprintf(p, sizeof p, "%s/backup-0.2.31/albw.log", exe_dir); CHECK(!albw_upd_fs_exists(p));

    /* F1: Simulate boot handshake failure -> rollback moves installed entries into trash_dir BEFORE restoring */
    char trash_dir[512];
    snprintf(trash_dir, sizeof trash_dir, "%s/.update-stage/rollback-trash", exe_dir);
    CHECK(albw_upd_txn_rollback(&txn, trash_dir) == 0);
    /* Verify installed new files were renamed aside into trash_dir before cleanup */
    snprintf(p, sizeof p, "%s/ALBW.exe", trash_dir); CHECK(file_equals(p, new_exe, sizeof new_exe));
    snprintf(p, sizeof p, "%s/RELEASE_EXTRA.txt", trash_dir); CHECK(file_equals(p, extra_doc, sizeof extra_doc - 1));
    snprintf(p, sizeof p, "%s/.update-stage", exe_dir);
    CHECK(albw_upd_fs_rm_rf(p) == 0);

    /* Original v0.2.31 files restored byte-for-byte */
    snprintf(p, sizeof p, "%s/ALBW.exe", exe_dir); CHECK(file_equals(p, old_exe, sizeof old_exe));
    snprintf(p, sizeof p, "%s/albw", exe_dir); CHECK(file_equals(p, old_elf, sizeof old_elf));
    snprintf(p, sizeof p, "%s/albw.ssmap", exe_dir); CHECK(file_equals(p, old_ssmap, strlen(old_ssmap)));
    snprintf(p, sizeof p, "%s/SDL3.dll", exe_dir); CHECK(file_equals(p, old_sdl, sizeof old_sdl));
    snprintf(p, sizeof p, "%s/VERSION", exe_dir); CHECK(file_equals(p, old_ver, strlen(old_ver)));
    snprintf(p, sizeof p, "%s/mesa/opengl32.dll", exe_dir); CHECK(file_equals(p, old_mesa, sizeof old_mesa));

    /* New-only files, staging, ALBW.exe.old, and backup dir cleanly removed */
    snprintf(p, sizeof p, "%s/RELEASE_EXTRA.txt", exe_dir); CHECK(!albw_upd_fs_exists(p));
    snprintf(p, sizeof p, "%s/ALBW.exe.old", exe_dir); CHECK(!albw_upd_fs_exists(p));
    snprintf(p, sizeof p, "%s/backup-0.2.31", exe_dir); CHECK(!albw_upd_fs_exists(p));
    snprintf(p, sizeof p, "%s/.update-stage", exe_dir); CHECK(!albw_upd_fs_exists(p));

    /* Protected user files STILL completely untouched */
    snprintf(p, sizeof p, "%s/roms/game.3ds", exe_dir); CHECK(file_equals(p, rom_data, strlen(rom_data)));
    snprintf(p, sizeof p, "%s/albw-data/save.bin", exe_dir); CHECK(file_equals(p, save_data, strlen(save_data)));
    snprintf(p, sizeof p, "%s/albw.log", exe_dir); CHECK(file_equals(p, log_data, strlen(log_data)));
    snprintf(p, sizeof p, "%s/custom.state", exe_dir); CHECK(file_equals(p, state_data, strlen(state_data)));
    snprintf(p, sizeof p, "%s/layout.cfg", exe_dir); CHECK(file_equals(p, cfg_data, strlen(cfg_data)));
}

/* ---- 5. F1 failed rollback detection, F2/F4 token file check, F3 mutex naming, F8 symlink rm_rf, F13a pruning */

static void test_hardening_helpers(void) {
    char p[1024], q[1024];

    /* F1: failed rollback returns non-zero and preserves backup_dir */
    {
        AlbwUpdTxn txn;
        memset(&txn, 0, sizeof txn);
        snprintf(txn.exe_dir, sizeof txn.exe_dir, "%s/rb_fail", g_root);
        snprintf(txn.backup_name, sizeof txn.backup_name, "backup-0.2.31");
        snprintf(txn.backup_dir, sizeof txn.backup_dir, "%s/rb_fail/backup-0.2.31", g_root);
        snprintf(txn.old_exe_path, sizeof txn.old_exe_path, "%s/rb_fail/ALBW.exe.old", g_root);
        CHECK(albw_upd_fs_mkdirs(txn.backup_dir, 0) == 0);
        snprintf(p, sizeof p, "%s/keep.txt", txn.backup_dir);
        write_bytes(p, "BACKUP", 6);
        txn.moved_exe_to_old = 1;   /* neither ALBW.exe.old nor backup/ALBW.exe exists -> rollback MUST fail */
        snprintf(q, sizeof q, "%s/rb_fail/.update-stage/trash", g_root);
        CHECK(albw_upd_txn_rollback(&txn, q) != 0);
        /* backup_dir and its contents MUST still exist after incomplete rollback */
        CHECK(albw_upd_fs_exists(txn.backup_dir));
        CHECK(file_equals(p, "BACKUP", 6));
    }

    /* F2/F4: token file matching (trims CR/LF/spaces, rejects mismatch/missing) */
    {
        snprintf(p, sizeof p, "%s/tok.txt", g_root);
        CHECK(!albw_upd_token_file_matches(p, "0123456789abcdef"));
        write_bytes(p, "0123456789abcdef\r\n", 18);
        CHECK(albw_upd_token_file_matches(p, "0123456789abcdef"));
        CHECK(!albw_upd_token_file_matches(p, "0123456789abcdee"));
        CHECK(!albw_upd_token_file_matches(p, ""));
    }

    /* F3: single-instance mutex name normalizes case, slashes, and trailing slashes */
    {
        char m1[96], m2[96], m3[96];
        albw_upd_mutex_name("C:\\Games\\ALBW\\", m1, sizeof m1);
        albw_upd_mutex_name("c:/games/albw", m2, sizeof m2);
        albw_upd_mutex_name("C:/Games/Other", m3, sizeof m3);
        CHECK(albw_upd_starts(m1, "Local\\albw-native-update-"));
        CHECK(strlen(m1) == strlen("Local\\albw-native-update-") + 16);
        CHECK_STR(m1, m2);
        CHECK(strcmp(m1, m3) != 0);
    }

    /* F8: albw_upd_fs_rm_rf unlinks symlink without recursing into its target directory */
    {
        char target_dir[512], target_file[1024], link_path[512];
        snprintf(target_dir, sizeof target_dir, "%s/sym_target_dir", g_root);
        snprintf(target_file, sizeof target_file, "%s/precious.bin", target_dir);
        snprintf(link_path, sizeof link_path, "%s/sym_link_dir", g_root);
        write_bytes(target_file, "KEEPME", 6);
        CHECK(symlink(target_dir, link_path) == 0);
        CHECK(albw_upd_fs_rm_rf(link_path) == 0);
        CHECK(!albw_upd_fs_exists(link_path));
        CHECK(file_equals(target_file, "KEEPME", 6));   /* target untouched! */
    }

    /* GitHub #135 (texture-pack SPEC F2): a folder swapped for a link to an outside folder between the
       parent's enumeration and the descent is removed as the link; the outside folder is never entered */
    {
        char victim[512], sub[600], keep[600], outside[512], outfile[600], moved[512];
        snprintf(victim, sizeof victim, "%s/race_victim", g_root);
        snprintf(sub, sizeof sub, "%s/sub", victim);
        snprintf(keep, sizeof keep, "%s/sub/inner.bin", victim);
        snprintf(outside, sizeof outside, "%s/race_outside", g_root);
        snprintf(outfile, sizeof outfile, "%s/precious.bin", outside);
        snprintf(moved, sizeof moved, "%s/race_moved", g_root);
        write_bytes(keep, "INNER", 5);
        write_bytes(outfile, "KEEPME", 6);
        g_race_outside = outside;
        g_race_moved = moved;
        g_race_fired = 0;
        albw_upd_rm_race_hook = race_swap_hook;
        CHECK(albw_upd_fs_rm_rf(victim) == 0);
        albw_upd_rm_race_hook = NULL;
        CHECK(g_race_fired == 1);
        CHECK(!albw_upd_fs_exists(victim));
        CHECK(file_equals(outfile, "KEEPME", 6));   /* the link's target survives */
        snprintf(p, sizeof p, "%s/inner.bin", moved);
        CHECK(file_equals(p, "INNER", 5));          /* the folder moved away before the swap is not ours to delete */
        CHECK(albw_upd_fs_rm_rf(moved) == 0 && albw_upd_fs_rm_rf(outside) == 0);
        /* missing path, trailing slash, nested tree */
        CHECK(albw_upd_fs_rm_rf(victim) == 0);
        snprintf(p, sizeof p, "%s/a/b/c/d.bin", victim);
        write_bytes(p, "D", 1);
        snprintf(p, sizeof p, "%s/", victim);
        CHECK(albw_upd_fs_rm_rf(p) == 0 && !albw_upd_fs_exists(victim));
    }

    /* F9: reserved name rejects 8.3 short-name '~' */
    CHECK(albw_upd_txn_is_reserved_name("ALBW-D~1"));
    CHECK(albw_upd_txn_is_reserved_name("foo~1.dll"));

    /* F13a: backup pruning keeps only the 2 newest backup-* folders, leaving other dirs alone */
    {
        char pdir[512];
        snprintf(pdir, sizeof pdir, "%s/prune_dir", g_root);
        CHECK(albw_upd_fs_mkdirs(pdir, 0) == 0);
        static const char *const bks[4] = {"backup-0.2.28", "backup-0.2.29", "backup-0.2.30", "backup-0.2.31"};
        for (int i = 0; i < 4; i++) {
            snprintf(p, sizeof p, "%s/%s/VERSION", pdir, bks[i]);
            write_bytes(p, "0.2.x\n", 6);
            /* sleep briefly or rely on name tie-breaker + nanosecond mtime */
            usleep(2000);
        }
        snprintf(p, sizeof p, "%s/roms/game.3ds", pdir);
        write_bytes(p, "ROM", 3);

        CHECK(albw_upd_prune_backups(pdir, 2) == 0);
        snprintf(p, sizeof p, "%s/backup-0.2.28", pdir); CHECK(!albw_upd_fs_exists(p));
        snprintf(p, sizeof p, "%s/backup-0.2.29", pdir); CHECK(!albw_upd_fs_exists(p));
        snprintf(p, sizeof p, "%s/backup-0.2.30", pdir); CHECK(albw_upd_fs_exists(p));
        snprintf(p, sizeof p, "%s/backup-0.2.31", pdir); CHECK(albw_upd_fs_exists(p));
        snprintf(p, sizeof p, "%s/roms/game.3ds", pdir); CHECK(file_equals(p, "ROM", 3));
    }
}

/* F9: the download deadline is a 30 s stall timeout plus a 15 min overall cap, not a fixed 180 s limit */
static void test_download_deadlines(void) {
    char err[128];
    const uint64_t t0 = 5000000ull;   /* an arbitrary GetTickCount64() start */

    /* slow but steady: 10 minutes in, last data 1 s ago -> still going (the old 180 s limit would have failed) */
    err[0] = 0;
    CHECK(!albw_upd_dl_timed_out(t0 + 600000ull, t0, t0 + 599000ull, err, sizeof err));
    CHECK(err[0] == 0);
    /* a steady download that progresses every 20 s runs well past 180 s without timing out */
    {
        int timed_out = 0;
        uint64_t last = t0;
        for (uint64_t now = t0; now <= t0 + 400000ull; now += 1000ull) {
            if (albw_upd_dl_timed_out(now, t0, last, err, sizeof err)) { timed_out = 1; break; }
            if ((now - t0) % 20000ull == 0) last = now;
        }
        CHECK(!timed_out);
    }
    /* just under the stall limit -> fine; at the stall limit -> stalled */
    CHECK(!albw_upd_dl_timed_out(t0 + 100000ull, t0, t0 + 100000ull - ALBW_UPD_DL_STALL_MS + 1ull, err, sizeof err));
    err[0] = 0;
    CHECK(albw_upd_dl_timed_out(t0 + 100000ull, t0, t0 + 100000ull - ALBW_UPD_DL_STALL_MS, err, sizeof err));
    CHECK(strstr(err, "stalled") != NULL);
    /* a stall straight after the start (no data at all for 30 s) */
    err[0] = 0;
    CHECK(albw_upd_dl_timed_out(t0 + ALBW_UPD_DL_STALL_MS, t0, t0, err, sizeof err));
    CHECK(strstr(err, "stalled") != NULL);
    /* the overall cap: progress a moment ago does not save a 15-minute download */
    CHECK(!albw_upd_dl_timed_out(t0 + ALBW_UPD_DL_MAX_MS - 1ull, t0, t0 + ALBW_UPD_DL_MAX_MS - 2ull, err, sizeof err));
    err[0] = 0;
    CHECK(albw_upd_dl_timed_out(t0 + ALBW_UPD_DL_MAX_MS, t0, t0 + ALBW_UPD_DL_MAX_MS - 1ull, err, sizeof err));
    CHECK(strstr(err, "timed out") != NULL);
    CHECK(ALBW_UPD_DL_STALL_MS == 30000ull);
    CHECK(ALBW_UPD_DL_MAX_MS == 900000ull);
    /* a clock reading before the marks counts as no time elapsed; a NULL err is allowed */
    CHECK(!albw_upd_dl_timed_out(t0 - 1ull, t0, t0, err, sizeof err));
    CHECK(albw_upd_dl_timed_out(t0 + ALBW_UPD_DL_MAX_MS, t0, t0, NULL, 0));
}

static void set_mtime_s(const char *path, time_t secs) {
    struct timespec ts[2];
    ts[0].tv_sec = ts[1].tv_sec = secs;
    ts[0].tv_nsec = ts[1].tv_nsec = 0;
    CHECK(utimensat(AT_FDCWD, path, ts, 0) == 0);
}

/* F14: pruning works in a folder with more unrelated entries than the listing table holds (e.g. Downloads) */
static void test_prune_backups_crowded_dir(void) {
    char pdir[512], p[1024];
    snprintf(pdir, sizeof pdir, "%s/prune_crowded", g_root);
    CHECK(albw_upd_fs_mkdirs(pdir, 0) == 0);
    for (int i = 0; i < 200; i++) {
        snprintf(p, sizeof p, "%s/unrelated-%03d.txt", pdir, i);
        write_bytes(p, "X", 1);
    }
    /* backup-v1 oldest ... backup-v5 newest, with explicit mtimes so the order does not depend on timing */
    for (int i = 1; i <= 5; i++) {
        snprintf(p, sizeof p, "%s/backup-v%d/VERSION", pdir, i);
        write_bytes(p, "v\n", 2);
        snprintf(p, sizeof p, "%s/backup-v%d", pdir, i);
        set_mtime_s(p, (time_t)(1700000000 + i * 100));
    }
    /* a file named backup-* is not a backup folder and is left alone */
    snprintf(p, sizeof p, "%s/backup-notes.txt", pdir);
    write_bytes(p, "N", 1);
    /* more regular backup-*.zip files than the table holds must not crowd out the real backup folders */
    for (int i = 0; i < ALBW_UPD_TXN_MAX + 8; i++) {
        snprintf(p, sizeof p, "%s/backup-junk-%03d.zip", pdir, i);
        write_bytes(p, "Z", 1);
    }

    char names[ALBW_UPD_TXN_MAX][128];
    int n = albw_upd_fs_list_backups(pdir, names, ALBW_UPD_TXN_MAX);
    CHECK(n == 5);   /* only the 5 folders: backup-notes.txt, the .zip files and the 200 unrelated are skipped */
    for (int i = 0; i < n; i++) {
        snprintf(p, sizeof p, "%s/%s", pdir, names[i]);
        CHECK(albw_upd_fs_is_dir(p));
    }
    CHECK(albw_upd_fs_list_backups(pdir, names, 2) == 2);   /* a full table stops cleanly, no -1 */
    CHECK(albw_upd_fs_list_backups("", names, ALBW_UPD_TXN_MAX) == -1);    /* empty dir is an error */
    CHECK(albw_upd_fs_list_backups(NULL, names, ALBW_UPD_TXN_MAX) == -1);
    CHECK(albw_upd_fs_list_backups(pdir, NULL, ALBW_UPD_TXN_MAX) == 0);
    CHECK(albw_upd_fs_list_backups(pdir, names, 0) == 0);

    CHECK(albw_upd_prune_backups(pdir, 2) == 0);
    for (int i = 1; i <= 5; i++) {
        snprintf(p, sizeof p, "%s/backup-v%d", pdir, i);
        if (i <= 3) CHECK(!albw_upd_fs_exists(p));
        else CHECK(albw_upd_fs_is_dir(p));
    }
    snprintf(p, sizeof p, "%s/backup-notes.txt", pdir);
    CHECK(file_equals(p, "N", 1));
    snprintf(p, sizeof p, "%s/backup-junk-000.zip", pdir);
    CHECK(file_equals(p, "Z", 1));
    int intact = 0;
    for (int i = 0; i < 200; i++) {
        snprintf(p, sizeof p, "%s/unrelated-%03d.txt", pdir, i);
        intact += file_equals(p, "X", 1);
    }
    CHECK(intact == 200);
}

int main(void) {
    snprintf(g_root, sizeof g_root, "/tmp/albw_upd_inst_test_XXXXXX");
    if (!mkdtemp(g_root)) { perror("mkdtemp"); return 2; }
    test_sha256();
    test_https_redirects();
    test_zip_extract_and_defenses();
    test_full_install_and_rollback();
    test_hardening_helpers();
    test_download_deadlines();
    test_prune_backups_crowded_dir();
    albw_upd_fs_rm_rf(g_root);
    printf("update_install_test (%zu-bit): %d passed, %d failed\n", sizeof(void *) * 8, g_pass, g_fail);
    return g_fail ? 1 : 0;
}
