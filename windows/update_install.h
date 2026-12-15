/* Opt-in Windows one-click updater (GitHub issue 38, phase 2).
 *
 * Cleanly split into two layers:
 *   1. Pure-C core (compilable on Linux -m32/-m64 with -DALBW_UPD_HOST_TEST as well as MinGW):
 *      - Strict HTTPS URL & redirect resolver
 *      - FIPS 180-4 SHA-256 incremental hash context
 *      - Central-directory ZIP extractor using zlib (STORED / DEFLATED, CRC32 verification,
 *        zip-slip / symlink / duplicate / zip-bomb budget defenses, protected user-path refusal)
 *      - Required extracted payload validator (ALBW.exe MZ, albw ELF, albw.ssmap, SDL3.dll, VERSION)
 *      - Backup rotation & rollback transaction engine (backup-<oldver>/, ALBW.exe -> ALBW.exe.old)
 *   2. Win32 parent supervisor (albw_win_update_run_install, #ifndef ALBW_UPD_HOST_TEST):
 *      - Runs in windows/loader.c's outer launch_reserved() process when the game exits with
 *        ALBW_UPD_EXIT_INSTALL (42), after the game child has completely exited.
 *      - Pre-flight write & VirtualStore check, cache re-validation, single-instance mutex,
 *        WinHTTP HTTPS download with manual allowlisted redirects (<= 3 hops), a 30 s stall timeout and a
 *        15 min overall cap,
 *        minimal Win32 progress window, same-handle SHA-256 verification + ZIP extraction,
 *        swap + backup, and a 60 s positive first-frame boot-ok handshake with automatic rollback. */
#pragma once
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "../native/platform/update_ui.h"

#ifdef ALBW_UPD_HOST_TEST
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#else
#include "update_check.h"
#endif

/* ================================================================ 1. Pure-C Core */

/* ---- strict HTTPS URL & manual redirect parsing */

/* Parse a strict https:// URL (no http://, no userinfo, no non-443 port, no control/space chars)
 * into host and path (including query, excluding fragment). Returns 0 on success, -1 on reject. */
static int albw_upd_parse_https_url(const char *url, char *host, size_t hn, char *path, size_t pn) {
    if (!url || !host || !hn || !path || !pn) return -1;
    host[0] = path[0] = 0;
    if (!albw_upd_starts(url, "https://")) return -1;
    const char *p = url + 8;
    for (const char *q = url; *q; q++) {
        unsigned char c = (unsigned char)*q;
        if (c < 0x21 || c > 0x7E || c == '\\' || c == '"' || c == '<' || c == '>') return -1;
    }
    const char *as = p;
    while (*p && *p != '/' && *p != '?' && *p != '#') {
        if (*p == '@') return -1;   /* reject userinfo */
        p++;
    }
    const char *ae = p;
    if (ae == as) return -1;
    const char *colon = NULL;
    for (const char *q = as; q < ae; q++) {
        if (*q == ':') {
            if (colon) return -1;
            colon = q;
        }
    }
    const char *he = ae;
    if (colon) {
        if (ae - colon != 4 || colon[1] != '4' || colon[2] != '4' || colon[3] != '3') return -1;
        he = colon;
    }
    size_t hl = (size_t)(he - as);
    if (hl == 0 || hl >= hn) return -1;
    memcpy(host, as, hl);
    host[hl] = 0;

    if (*p == '/') {
        size_t o = 0;
        while (*p && *p != '#') {
            if (o + 1 >= pn) return -1;
            path[o++] = *p++;
        }
        path[o] = 0;
    } else if (*p == '?') {
        size_t o = 0;
        if (o + 2 >= pn) return -1;
        path[o++] = '/';
        while (*p && *p != '#') {
            if (o + 1 >= pn) return -1;
            path[o++] = *p++;
        }
        path[o] = 0;
    } else {
        if (pn < 2) return -1;
        path[0] = '/';
        path[1] = 0;
    }
    return 0;
}

/* Resolve a redirect Location header against cur_host and enforce HTTPS + albw_upd_cdn_host_ok().
 * Returns 0 and writes the validated next URL into next_url, or -1 on rejection. */
static int albw_upd_resolve_redirect(const char *cur_host, const char *loc, char *next_url, size_t nn) {
    if (!cur_host || !*cur_host || !loc || !*loc || !next_url || !nn) return -1;
    next_url[0] = 0;
    if (loc[0] == '/' && loc[1] != '/') {
        int r = snprintf(next_url, nn, "https://%s%s", cur_host, loc);
        if (r < 0 || (size_t)r >= nn) { next_url[0] = 0; return -1; }
    } else if (albw_upd_starts(loc, "https://")) {
        size_t len = strlen(loc);
        if (len >= nn) return -1;
        memcpy(next_url, loc, len + 1);
    } else {
        return -1;   /* reject http://, protocol-relative //, relative non-root paths, etc. */
    }
    char nhost[256], npath[4096];
    if (albw_upd_parse_https_url(next_url, nhost, sizeof nhost, npath, sizeof npath) != 0 ||
        !albw_upd_cdn_host_ok(nhost)) {
        next_url[0] = 0;
        return -1;
    }
    return 0;
}

/* ---- FIPS 180-4 SHA-256 incremental context */

typedef struct {
    uint32_t h[8];
    uint64_t total_bytes;
    uint8_t buf[64];
    size_t buflen;
} AlbwSha256;

static inline uint32_t albw_sha_rotr(uint32_t x, unsigned n) { return (x >> n) | (x << (32u - n)); }

static void albw_sha256_init(AlbwSha256 *ctx) {
    ctx->h[0] = 0x6a09e667u; ctx->h[1] = 0xbb67ae85u; ctx->h[2] = 0x3c6ef372u; ctx->h[3] = 0xa54ff53au;
    ctx->h[4] = 0x510e527fu; ctx->h[5] = 0x9b05688cu; ctx->h[6] = 0x1f83d9abu; ctx->h[7] = 0x5be0cd19u;
    ctx->total_bytes = 0;
    ctx->buflen = 0;
}

static void albw_sha256_transform(AlbwSha256 *ctx, const uint8_t block[64]) {
    static const uint32_t K[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
    };
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) | (uint32_t)block[i * 4 + 3];
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = albw_sha_rotr(w[i - 15], 7) ^ albw_sha_rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = albw_sha_rotr(w[i - 2], 17) ^ albw_sha_rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = ctx->h[0], b = ctx->h[1], c = ctx->h[2], d = ctx->h[3];
    uint32_t e = ctx->h[4], f = ctx->h[5], g = ctx->h[6], h = ctx->h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = albw_sha_rotr(e, 6) ^ albw_sha_rotr(e, 11) ^ albw_sha_rotr(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + K[i] + w[i];
        uint32_t S0 = albw_sha_rotr(a, 2) ^ albw_sha_rotr(a, 13) ^ albw_sha_rotr(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx->h[0] += a; ctx->h[1] += b; ctx->h[2] += c; ctx->h[3] += d;
    ctx->h[4] += e; ctx->h[5] += f; ctx->h[6] += g; ctx->h[7] += h;
}

static void albw_sha256_update(AlbwSha256 *ctx, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    ctx->total_bytes += (uint64_t)len;
    if (ctx->buflen > 0) {
        size_t take = 64 - ctx->buflen;
        if (take > len) take = len;
        memcpy(ctx->buf + ctx->buflen, p, take);
        ctx->buflen += take;
        p += take;
        len -= take;
        if (ctx->buflen == 64) {
            albw_sha256_transform(ctx, ctx->buf);
            ctx->buflen = 0;
        }
    }
    while (len >= 64) {
        albw_sha256_transform(ctx, p);
        p += 64;
        len -= 64;
    }
    if (len > 0) {
        memcpy(ctx->buf, p, len);
        ctx->buflen = len;
    }
}

static void albw_sha256_final(AlbwSha256 *ctx, uint8_t out[32]) {
    uint64_t bits = ctx->total_bytes * 8u;
    ctx->buf[ctx->buflen++] = 0x80u;
    if (ctx->buflen > 56) {
        while (ctx->buflen < 64) ctx->buf[ctx->buflen++] = 0;
        albw_sha256_transform(ctx, ctx->buf);
        ctx->buflen = 0;
    }
    while (ctx->buflen < 56) ctx->buf[ctx->buflen++] = 0;
    for (int i = 0; i < 8; i++)
        ctx->buf[56 + i] = (uint8_t)(bits >> (56 - i * 8));
    albw_sha256_transform(ctx, ctx->buf);
    for (int i = 0; i < 8; i++) {
        out[i * 4]     = (uint8_t)(ctx->h[i] >> 24);
        out[i * 4 + 1] = (uint8_t)(ctx->h[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(ctx->h[i] >> 8);
        out[i * 4 + 3] = (uint8_t)(ctx->h[i]);
    }
}

static void albw_sha256_hex(const uint8_t digest[32], char hex[65]) {
    static const char H[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        hex[i * 2]     = H[digest[i] >> 4];
        hex[i * 2 + 1] = H[digest[i] & 0x0Fu];
    }
    hex[64] = 0;
}

/* ---- single-instance mutex name (FNV-1a 64-bit over lowercased exe_dir) & token file check */

static uint64_t albw_upd_fnv1a64_dir(const char *exe_dir) {
    uint64_t h = 14695981039346656037ull;
    if (!exe_dir) return h;
    size_t len = albw_upd_strlen(exe_dir);
    while (len > 0 && (exe_dir[len - 1] == '/' || exe_dir[len - 1] == '\\')) {
        if (len == 3 && exe_dir[1] == ':') break;   /* keep drive root "C:/" */
        len--;
    }
    for (size_t i = 0; i < len; i++) {
        char c = exe_dir[i] == '\\' ? '/' : albw_upd_ascii_lower(exe_dir[i]);
        h ^= (uint64_t)(unsigned char)c;
        h *= 1099511628211ull;
    }
    return h;
}

static void albw_upd_mutex_name(const char *exe_dir, char *out, size_t n) {
    uint64_t h = albw_upd_fnv1a64_dir(exe_dir);
    snprintf(out, n, "Local\\albw-native-update-%08x%08x",
             (unsigned)(h >> 32), (unsigned)(h & 0xFFFFFFFFu));
}

static int albw_upd_token_file_matches(const char *path, const char *expected) {
    if (!path || !*path || !expected || !*expected) return 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char buf[128];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == ' ' || buf[n - 1] == '\t'))
        buf[--n] = 0;
    return albw_upd_streq(buf, expected);
}

/* ---- minimal portable filesystem helpers (POSIX host test / Win32) */

static int albw_upd_fs_exists(const char *path) {
#ifdef ALBW_UPD_HOST_TEST
    struct stat st;
    return stat(path, &st) == 0;
#else
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
#endif
}

static int albw_upd_fs_is_dir(const char *path) {
#ifdef ALBW_UPD_HOST_TEST
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#else
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
#endif
}

static int albw_upd_fs_file_size(const char *path, unsigned long long *sz) {
#ifdef ALBW_UPD_HOST_TEST
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return -1;
    if (sz) *sz = (unsigned long long)st.st_size;
    return 0;
#else
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &fad)) return -1;
    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return -1;
    if (sz) *sz = ((unsigned long long)fad.nFileSizeHigh << 32) | (unsigned long long)fad.nFileSizeLow;
    return 0;
#endif
}

static int albw_upd_fs_mkdir_one(const char *path) {
#ifdef ALBW_UPD_HOST_TEST
    if (mkdir(path, 0755) == 0) return 0;
    return errno == EEXIST && albw_upd_fs_is_dir(path) ? 0 : -1;
#else
    if (CreateDirectoryA(path, NULL)) return 0;
    return GetLastError() == ERROR_ALREADY_EXISTS && albw_upd_fs_is_dir(path) ? 0 : -1;
#endif
}

static int albw_upd_fs_mkdirs(const char *path, int is_file) {
    char d[1024];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof d) return -1;
    memcpy(d, path, len + 1);
    for (size_t i = 1; i <= len; i++) {
        if (d[i] != '/' && d[i] != '\\' && d[i] != 0) continue;
        if (d[i] == 0 && is_file) break;
        if (i == 2 && d[1] == ':') continue;   /* Windows drive prefix "C:" */
        char c = d[i];
        d[i] = 0;
        if (albw_upd_fs_mkdir_one(d) != 0) return -1;
        d[i] = c;
    }
    return 0;
}

static int albw_upd_fs_unlink(const char *path) {
#ifdef ALBW_UPD_HOST_TEST
    if (unlink(path) == 0 || errno == ENOENT) return 0;
    return -1;
#else
    DWORD a = GetFileAttributesA(path);
    if (a == INVALID_FILE_ATTRIBUTES) return 0;
    if (a & FILE_ATTRIBUTE_READONLY) SetFileAttributesA(path, a & ~FILE_ATTRIBUTE_READONLY);
    for (int tries = 0; tries < 8; tries++) {
        if (DeleteFileA(path)) return 0;
        DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return 0;
        if (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED) return -1;
        Sleep(50);
    }
    return -1;
#endif
}

static int albw_upd_fs_rmdir(const char *path) {
#ifdef ALBW_UPD_HOST_TEST
    if (rmdir(path) == 0 || errno == ENOENT) return 0;
    return -1;
#else
    for (int tries = 0; tries < 8; tries++) {
        if (RemoveDirectoryA(path)) return 0;
        DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return 0;
        if (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED) return -1;
        Sleep(50);
    }
    return -1;
#endif
}

static int albw_upd_fs_rename(const char *src, const char *dst) {
#ifdef ALBW_UPD_HOST_TEST
    return rename(src, dst) == 0 ? 0 : -1;
#else
    for (int tries = 0; tries < 8; tries++) {
        if (MoveFileExA(src, dst, MOVEFILE_REPLACE_EXISTING)) return 0;
        DWORD e = GetLastError();
        if (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED) return -1;
        Sleep(50);
    }
    return -1;
#endif
}

/* Recursive delete anchored to open handles, not to a path checked and then reused (GitHub #135; the
 * texture-pack SPEC's finding F2 and section 6.4): a folder swapped for a link between the parent's
 * enumeration and the descent is removed as the link itself, and the link's target is never entered.
 * A link or junction (also at the top) is removed itself. Missing: 0. */
#define ALBW_UPD_RM_MAX_DEPTH 64
#ifdef ALBW_UPD_HOST_TEST
/* test hook: called with the parent folder's descriptor right before a child folder is opened */
static void (*albw_upd_rm_race_hook)(int parent_fd, const char *name);

static int albw_upd_rm_at(int pfd, const char *name, int depth) {
    struct stat st;
    if (fstatat(pfd, name, &st, AT_SYMLINK_NOFOLLOW) != 0) return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(st.st_mode)) return unlinkat(pfd, name, 0) == 0 || errno == ENOENT ? 0 : -1;
    if (depth >= ALBW_UPD_RM_MAX_DEPTH) return -1;
    if (albw_upd_rm_race_hook) albw_upd_rm_race_hook(pfd, name);
    int fd = openat(pfd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        if (errno == ENOENT) return 0;
        /* no longer a folder (a link or a file took its place): remove that entry itself */
        if (errno == ELOOP || errno == ENOTDIR) return unlinkat(pfd, name, 0) == 0 || errno == ENOENT ? 0 : -1;
        return -1;
    }
    struct stat ds;
    if (fstat(fd, &ds) != 0 || !S_ISDIR(ds.st_mode)) { close(fd); return -1; }
    DIR *dp = fdopendir(fd);
    if (!dp) { close(fd); return -1; }
    int rc = 0;
    struct dirent *de;
    while ((de = readdir(dp)) != NULL) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        if (albw_upd_rm_at(dirfd(dp), de->d_name, depth + 1) != 0) rc = -1;
    }
    closedir(dp);
    if (unlinkat(pfd, name, AT_REMOVEDIR) != 0 && errno != ENOENT) rc = -1;
    return rc;
}
#else
static HANDLE albw_upd_win_open_nofollow(const char *path, DWORD access) {
    for (int tries = 0; tries < 8; tries++) {
        /* no FILE_SHARE_DELETE: while the handle is open, nobody can rename this entry or (for a folder)
           any of its ancestors, so the paths built under it keep naming what was checked */
        HANDLE h = CreateFileA(path, access, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (h != INVALID_HANDLE_VALUE) return h;
        DWORD e = GetLastError();
        if (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED) break;
        Sleep(50);
    }
    return INVALID_HANDLE_VALUE;
}

/* delete on close through the handle (classic FileDispositionInfo: every Windows 10 build, FAT32 / exFAT) */
static int albw_upd_win_dispose(HANDLE h, DWORD attrs) {
    if (attrs & FILE_ATTRIBUTE_READONLY) {
        FILE_BASIC_INFO bi;
        memset(&bi, 0, sizeof bi);   /* zero times: unchanged */
        bi.FileAttributes = attrs & ~(DWORD)(FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT);
        if (!bi.FileAttributes) bi.FileAttributes = FILE_ATTRIBUTE_NORMAL;
        SetFileInformationByHandle(h, FileBasicInfo, &bi, sizeof bi);
    }
    FILE_DISPOSITION_INFO di;
    di.DeleteFile = TRUE;
    for (int tries = 0; tries < 8; tries++) {
        if (SetFileInformationByHandle(h, FileDispositionInfo, &di, sizeof di)) return 0;
        DWORD e = GetLastError();
        /* a child another process still holds open is deleted only when it closes it */
        if (e != ERROR_DIR_NOT_EMPTY && e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED) return -1;
        Sleep(50);
    }
    return -1;
}

static int albw_upd_win_rm(const char *path, int depth) {
    HANDLE h = albw_upd_win_open_nofollow(path, DELETE | FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES |
                                                FILE_WRITE_ATTRIBUTES | SYNCHRONIZE);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? 0 : -1;
    }
    FILE_ATTRIBUTE_TAG_INFO ti;
    if (!GetFileInformationByHandleEx(h, FileAttributeTagInfo, &ti, sizeof ti)) { CloseHandle(h); return -1; }
    int rc = 0;
    /* checked on the handle: a junction or symlink is disposed of as the link itself, never entered */
    if ((ti.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(ti.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        if (depth >= ALBW_UPD_RM_MAX_DEPTH) { CloseHandle(h); return -1; }
        /* enumerate through the held handle (malloc: FILE_ID_BOTH_DIR_INFO records are 8-byte aligned) */
        enum { RM_BUF = 16384 };
        unsigned char *buf = malloc(RM_BUF);
        if (!buf) { CloseHandle(h); return -1; }
        FILE_INFO_BY_HANDLE_CLASS cls = FileIdBothDirectoryRestartInfo;
        for (;;) {
            if (!GetFileInformationByHandleEx(h, cls, buf, RM_BUF)) {
                if (GetLastError() != ERROR_NO_MORE_FILES) rc = -1;
                break;
            }
            cls = FileIdBothDirectoryInfo;
            for (size_t off = 0;;) {
                const FILE_ID_BOTH_DIR_INFO *e = (const FILE_ID_BOTH_DIR_INFO *)(buf + off);
                char name[MAX_PATH * 3];
                BOOL lossy = FALSE;
                int nl = WideCharToMultiByte(CP_ACP, 0, e->FileName, (int)(e->FileNameLength / sizeof(WCHAR)),
                                             name, (int)sizeof name - 1, NULL, &lossy);
                /* a name the ANSI code page cannot spell would open as "not found" (counted as deleted): a failure */
                if (nl <= 0 || lossy) rc = -1;
                else {
                    name[nl] = 0;
                    if (strcmp(name, ".") && strcmp(name, "..")) {
                        char sub[1024];
                        int r = snprintf(sub, sizeof sub, "%s/%s", path, name);
                        if (r < 0 || (size_t)r >= sizeof sub || albw_upd_win_rm(sub, depth + 1) != 0) rc = -1;
                    }
                }
                if (!e->NextEntryOffset) break;
                off += e->NextEntryOffset;
            }
        }
        free(buf);
    }
    if (albw_upd_win_dispose(h, ti.FileAttributes) != 0) rc = -1;
    CloseHandle(h);   /* the delete happens here; every child handle is already closed */
    return rc;
}
#endif

static int albw_upd_fs_rm_rf(const char *path) {
#ifdef ALBW_UPD_HOST_TEST
    /* anchor at the parent folder: the caller's own path up to it is trusted, the last entry is not */
    char parent[1024];
    size_t n = strlen(path);
    while (n > 1 && path[n - 1] == '/') n--;
    if (!n || n >= sizeof parent) return -1;
    memcpy(parent, path, n);
    parent[n] = 0;
    char *slash = strrchr(parent, '/');
    const char *base;
    if (!slash) { base = parent; } else { *slash = 0; base = slash + 1; }
    if (!*base || !strcmp(base, ".") || !strcmp(base, "..")) return -1;
    char name[256];
    if (strlen(base) >= sizeof name) return -1;
    strcpy(name, base);
    const char *dir = !slash ? "." : (slash == parent ? "/" : parent);
    int pfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (pfd < 0) return errno == ENOENT ? 0 : -1;
    int rc = albw_upd_rm_at(pfd, name, 0);
    close(pfd);
    return rc;
#else
    return albw_upd_win_rm(path, 0);
#endif
}

static int albw_upd_fs_mtime_ns(const char *path, uint64_t *out_ns) {
#ifdef ALBW_UPD_HOST_TEST
    struct stat st;
    if (lstat(path, &st) != 0) return -1;
    *out_ns = (uint64_t)st.st_mtime * 1000000000ull + (uint64_t)st.st_mtim.tv_nsec;
    return 0;
#else
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &fad)) return -1;
    *out_ns = ((uint64_t)fad.ftLastWriteTime.dwHighDateTime << 32) | (uint64_t)fad.ftLastWriteTime.dwLowDateTime;
    return 0;
#endif
}

static int albw_upd_fs_list_top(const char *dir, char (*names)[128], int max_n) {
    int count = 0;
#ifdef ALBW_UPD_HOST_TEST
    DIR *dp = opendir(dir);
    if (!dp) return -1;
    struct dirent *de;
    while ((de = readdir(dp)) != NULL) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        if (count >= max_n || strlen(de->d_name) >= 128) { closedir(dp); return -1; }
        albw_upd_copy(names[count++], 128, de->d_name);
    }
    closedir(dp);
    return count;
#else
    char pat[1024];
    int r = snprintf(pat, sizeof pat, "%s/*", dir);
    if (r < 0 || (size_t)r >= sizeof pat) return -1;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND ? 0 : -1;
    do {
        if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
        if (count >= max_n || strlen(fd.cFileName) >= 128) { FindClose(h); return -1; }
        albw_upd_copy(names[count++], 128, fd.cFileName);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return count;
#endif
}

static int albw_upd_fs_copy_file(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb");
    if (!in) return -1;
    FILE *out = fopen(dst, "wb");
    if (!out) { fclose(in); return -1; }
    uint8_t buf[16384];
    size_t n;
    int rc = 0;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) { rc = -1; break; }
    }
    if (ferror(in)) rc = -1;
    fclose(in);
    if (fclose(out) != 0) rc = -1;
    if (rc != 0) albw_upd_fs_unlink(dst);
    return rc;
}

/* ---- Central-Directory ZIP extractor (zlib, STORED=0 / DEFLATED=8) */

typedef enum {
    ALBW_ZIP_OK = 0,
    ALBW_ZIP_ERR_IO = -1,
    ALBW_ZIP_ERR_FORMAT = -2,
    ALBW_ZIP_ERR_PATH = -3,
    ALBW_ZIP_ERR_METHOD = -4,
    ALBW_ZIP_ERR_LIMIT = -5,
    ALBW_ZIP_ERR_CRC = -6,
    ALBW_ZIP_ERR_SYMLINK = -7,
    ALBW_ZIP_ERR_HASH = -8
} AlbwZipErr;

typedef struct {
    char relpath[240];
    int is_dir;
    int skip;
    uint16_t method;
    uint32_t crc;
    uint32_t comp_size;
    uint32_t uncomp_size;
    uint32_t local_hdr_off;
} AlbwZipEntry;

static inline uint16_t albw_zip_rd16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
static inline uint32_t albw_zip_rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static int albw_zip_seek(FILE *f, unsigned long long off) {
    if (off > 0x7FFFFFFFull) return -1;
    return fseek(f, (long)off, SEEK_SET) == 0 ? 0 : -1;
}

/* Extract zip_path into dest_dir using Central Directory headers only.
 * F12: when expected_sha256 != NULL, hashes the exact opened FILE* from start to EOF BEFORE
 * parsing EOCD/Central Directory on that same open FILE* handle (closing hash-to-extract TOCTOU).
 * Enforces max_total_bytes uncompressed budget (anti-zip-bomb), CRC32, path safety, no symlinks,
 * no duplicate paths, optional uniform wrapper dir strip, and skips protected user paths. */
static AlbwZipErr albw_upd_zip_extract_ex(const char *zip_path, const char *dest_dir,
                                          unsigned long long max_total_bytes,
                                          const char *expected_sha256,
                                          void (*pump_cb)(void *), void *pump_ctx,
                                          char *err, size_t err_n) {
    if (err && err_n) err[0] = 0;
    if (max_total_bytes == 0 || max_total_bytes > ALBW_UPD_ZIP_MAX_BYTES) max_total_bytes = ALBW_UPD_ZIP_MAX_BYTES;
    FILE *f = fopen(zip_path, "rb");
    if (!f) {
        if (err) snprintf(err, err_n, "Cannot open zip archive");
        return ALBW_ZIP_ERR_IO;
    }

    unsigned long long fsz = 0;
    if (expected_sha256 != NULL) {
        char exp_norm[65], got_hex[65];
        if (!albw_upd_sha256_ok(expected_sha256, exp_norm)) {
            fclose(f);
            if (err) snprintf(err, err_n, "Invalid expected SHA-256 digest");
            return ALBW_ZIP_ERR_HASH;
        }
        uint8_t *hbuf = (uint8_t *)malloc(32768);
        if (!hbuf) { fclose(f); return ALBW_ZIP_ERR_IO; }
        AlbwSha256 sha;
        albw_sha256_init(&sha);
        size_t got = 0;
        int io_err = 0, lim_err = 0;
        while ((got = fread(hbuf, 1, 32768, f)) > 0) {
            if (got > ALBW_UPD_ZIP_MAX_BYTES - fsz) { lim_err = 1; break; }
            albw_sha256_update(&sha, hbuf, got);
            fsz += got;
            if (pump_cb) pump_cb(pump_ctx);
        }
        if (ferror(f)) io_err = 1;
        free(hbuf);
        if (lim_err) {
            fclose(f);
            if (err) snprintf(err, err_n, "Zip archive size out of bounds");
            return ALBW_ZIP_ERR_FORMAT;
        }
        if (io_err) {
            fclose(f);
            if (err) snprintf(err, err_n, "Cannot read zip archive for SHA-256 check");
            return ALBW_ZIP_ERR_IO;
        }
        uint8_t dig[32];
        albw_sha256_final(&sha, dig);
        albw_sha256_hex(dig, got_hex);
        if (!albw_upd_streq(got_hex, exp_norm)) {
            fclose(f);
            if (err) snprintf(err, err_n, "ZIP SHA-256 mismatch before extraction");
            return ALBW_ZIP_ERR_HASH;
        }
    } else {
        if (fseek(f, 0, SEEK_END) != 0) {
            fclose(f);
            if (err) snprintf(err, err_n, "Cannot determine zip archive size");
            return ALBW_ZIP_ERR_IO;
        }
        long end_pos = ftell(f);
        if (end_pos < 0) {
            fclose(f);
            if (err) snprintf(err, err_n, "Cannot determine zip archive size");
            return ALBW_ZIP_ERR_IO;
        }
        fsz = (unsigned long long)end_pos;
    }
    if (fsz < 22 || fsz > ALBW_UPD_ZIP_MAX_BYTES) {
        fclose(f);
        if (err) snprintf(err, err_n, "Zip archive size out of bounds");
        return ALBW_ZIP_ERR_FORMAT;
    }

    /* 1. Locate End of Central Directory (EOCD) */
    size_t tail_len = fsz < (22u + 65535u) ? (size_t)fsz : (22u + 65535u);
    uint8_t *tail = (uint8_t *)malloc(tail_len);
    if (!tail) { fclose(f); return ALBW_ZIP_ERR_IO; }
    if (albw_zip_seek(f, fsz - tail_len) != 0 || fread(tail, 1, tail_len, f) != tail_len) {
        free(tail); fclose(f);
        if (err) snprintf(err, err_n, "Cannot read zip trailer");
        return ALBW_ZIP_ERR_IO;
    }
    size_t eocd_pos = (size_t)-1;
    for (size_t pos = tail_len - 22; ; pos--) {
        if (albw_zip_rd32(tail + pos) == 0x06054b50u) {
            uint16_t clen = albw_zip_rd16(tail + pos + 20);
            if (pos + 22u + clen == tail_len) { eocd_pos = pos; break; }
        }
        if (pos == 0) break;
    }
    if (eocd_pos == (size_t)-1) {
        free(tail); fclose(f);
        if (err) snprintf(err, err_n, "Missing ZIP End of Central Directory");
        return ALBW_ZIP_ERR_FORMAT;
    }
    uint16_t disk_no = albw_zip_rd16(tail + eocd_pos + 4);
    uint16_t cd_disk = albw_zip_rd16(tail + eocd_pos + 6);
    uint16_t entries_disk = albw_zip_rd16(tail + eocd_pos + 8);
    uint16_t entries_total = albw_zip_rd16(tail + eocd_pos + 10);
    uint32_t cd_size = albw_zip_rd32(tail + eocd_pos + 12);
    uint32_t cd_off = albw_zip_rd32(tail + eocd_pos + 16);
    free(tail);

    if (disk_no != 0 || cd_disk != 0 || entries_disk != entries_total ||
        entries_total == 0 || entries_total == 0xFFFFu || entries_total > 4096 ||
        cd_size == 0xFFFFFFFFu || cd_off == 0xFFFFFFFFu ||
        cd_size > 8u * 1024u * 1024u || (unsigned long long)cd_off > fsz ||
        (unsigned long long)cd_size > fsz - (unsigned long long)cd_off) {
        fclose(f);
        if (err) snprintf(err, err_n, "Invalid or unsupported ZIP Central Directory");
        return ALBW_ZIP_ERR_FORMAT;
    }

    /* 2. Read and validate all Central Directory entries */
    uint8_t *cd = (uint8_t *)malloc(cd_size);
    AlbwZipEntry *ents = (AlbwZipEntry *)calloc(entries_total, sizeof *ents);
    if (!cd || !ents) { free(cd); free(ents); fclose(f); return ALBW_ZIP_ERR_IO; }
    if (albw_zip_seek(f, cd_off) != 0 || fread(cd, 1, cd_size, f) != cd_size) {
        free(cd); free(ents); fclose(f);
        if (err) snprintf(err, err_n, "Cannot read ZIP Central Directory");
        return ALBW_ZIP_ERR_IO;
    }

    AlbwZipErr rc = ALBW_ZIP_OK;
    size_t pos = 0;
    unsigned long long declared_total = 0;
    for (uint16_t i = 0; i < entries_total; i++) {
        if (cd_size - pos < 46) { rc = ALBW_ZIP_ERR_FORMAT; break; }
        const uint8_t *h = cd + pos;
        if (albw_zip_rd32(h) != 0x02014b50u) { rc = ALBW_ZIP_ERR_FORMAT; break; }
        uint16_t ver_made = albw_zip_rd16(h + 4);
        uint16_t flags = albw_zip_rd16(h + 8);
        uint16_t method = albw_zip_rd16(h + 10);
        uint32_t crc = albw_zip_rd32(h + 16);
        uint32_t comp_sz = albw_zip_rd32(h + 20);
        uint32_t uncomp_sz = albw_zip_rd32(h + 24);
        uint16_t name_len = albw_zip_rd16(h + 28);
        uint16_t extra_len = albw_zip_rd16(h + 30);
        uint16_t comment_len = albw_zip_rd16(h + 32);
        uint32_t ext_attr = albw_zip_rd32(h + 38);
        uint32_t lfh_off = albw_zip_rd32(h + 42);

        size_t rec_len = 46u + (size_t)name_len + (size_t)extra_len + (size_t)comment_len;
        if (rec_len > cd_size - pos) { rc = ALBW_ZIP_ERR_FORMAT; break; }
        if (flags & 0x0001u) { rc = ALBW_ZIP_ERR_FORMAT; break; }   /* encrypted */
        if (comp_sz == 0xFFFFFFFFu || uncomp_sz == 0xFFFFFFFFu || lfh_off == 0xFFFFFFFFu) {
            rc = ALBW_ZIP_ERR_FORMAT; break;   /* ZIP64 sentinel */
        }
        if ((ver_made >> 8) == 3u && (((ext_attr >> 16) & 0170000u) == 0120000u)) {
            if (err) snprintf(err, err_n, "ZIP contains a symlink entry");
            rc = ALBW_ZIP_ERR_SYMLINK; break;
        }
        if (name_len == 0 || name_len >= sizeof ents[i].relpath) {
            if (err) snprintf(err, err_n, "ZIP entry name length invalid");
            rc = ALBW_ZIP_ERR_PATH; break;
        }
        const uint8_t *raw_name = h + 46;
        if (memchr(raw_name, 0, name_len) != NULL) {
            if (err) snprintf(err, err_n, "ZIP entry name contains NUL");
            rc = ALBW_ZIP_ERR_PATH; break;
        }
        memcpy(ents[i].relpath, raw_name, name_len);
        ents[i].relpath[name_len] = 0;

        int is_dir = (ents[i].relpath[name_len - 1] == '/');
        if (is_dir) {
            ents[i].relpath[name_len - 1] = 0;
            if (!albw_upd_zip_relpath_ok(ents[i].relpath) || uncomp_sz != 0) {
                if (err) snprintf(err, err_n, "Unsafe ZIP directory path");
                rc = ALBW_ZIP_ERR_PATH; break;
            }
        } else {
            if (!albw_upd_zip_relpath_ok(ents[i].relpath)) {
                if (err) snprintf(err, err_n, "Unsafe ZIP file path");
                rc = ALBW_ZIP_ERR_PATH; break;
            }
            if (method != 0 && method != 8) {
                if (err) snprintf(err, err_n, "Unsupported ZIP compression method %u", (unsigned)method);
                rc = ALBW_ZIP_ERR_METHOD; break;
            }
            if (method == 0 && comp_sz != uncomp_sz) {
                rc = ALBW_ZIP_ERR_FORMAT; break;
            }
            if ((unsigned long long)uncomp_sz > max_total_bytes ||
                declared_total > max_total_bytes - (unsigned long long)uncomp_sz) {
                if (err) snprintf(err, err_n, "ZIP uncompressed size exceeds safety limit");
                rc = ALBW_ZIP_ERR_LIMIT; break;
            }
            declared_total += (unsigned long long)uncomp_sz;
        }
        ents[i].is_dir = is_dir;
        ents[i].method = method;
        ents[i].crc = crc;
        ents[i].comp_size = comp_sz;
        ents[i].uncomp_size = uncomp_sz;
        ents[i].local_hdr_off = lfh_off;
        pos += rec_len;
    }
    free(cd);

    /* 3. Optional uniform single wrapper directory stripping (only if every file shares <top>/ and <top>/ALBW.exe exists) */
    if (rc == ALBW_ZIP_OK) {
        char wrap[128] = "";
        int uniform = 1, has_file = 0, has_exe = 0;
        for (uint16_t i = 0; i < entries_total; i++) {
            const char *p = ents[i].relpath;
            const char *sl = strchr(p, '/');
            if (!sl) {
                if (!ents[i].is_dir) { uniform = 0; break; }
                if (!wrap[0]) albw_upd_copy(wrap, sizeof wrap, p);
                else if (!albw_upd_streq(wrap, p)) { uniform = 0; break; }
            } else {
                size_t wl = (size_t)(sl - p);
                if (wl == 0 || wl >= sizeof wrap) { uniform = 0; break; }
                char seg[128];
                memcpy(seg, p, wl); seg[wl] = 0;
                if (!wrap[0]) albw_upd_copy(wrap, sizeof wrap, seg);
                else if (!albw_upd_streq(wrap, seg)) { uniform = 0; break; }
                if (!ents[i].is_dir) {
                    has_file = 1;
                    if (albw_upd_strieq(sl + 1, "ALBW.exe")) has_exe = 1;
                }
            }
        }
        if (uniform && has_file && has_exe && wrap[0] &&
            !albw_upd_is_protected_user_path(wrap) && !albw_upd_strieq(wrap, "mesa")) {
            size_t wl = strlen(wrap);
            for (uint16_t i = 0; i < entries_total; i++) {
                if (ents[i].is_dir && albw_upd_streq(ents[i].relpath, wrap)) {
                    ents[i].skip = 1;
                    continue;
                }
                if (albw_upd_starts(ents[i].relpath, wrap) && ents[i].relpath[wl] == '/') {
                    size_t rest = strlen(ents[i].relpath + wl + 1);
                    memmove(ents[i].relpath, ents[i].relpath + wl + 1, rest + 1);
                    if (!albw_upd_zip_relpath_ok(ents[i].relpath)) { rc = ALBW_ZIP_ERR_PATH; break; }
                }
            }
        }
    }

    /* 4. Reject case-insensitive duplicate file entries */
    if (rc == ALBW_ZIP_OK) {
        for (uint16_t i = 0; i < entries_total && rc == ALBW_ZIP_OK; i++) {
            if (ents[i].is_dir || ents[i].skip) continue;
            for (uint16_t j = (uint16_t)(i + 1); j < entries_total; j++) {
                if (ents[j].is_dir || ents[j].skip) continue;
                if (albw_upd_strieq(ents[i].relpath, ents[j].relpath)) {
                    if (err) snprintf(err, err_n, "ZIP contains duplicate entry %s", ents[i].relpath);
                    rc = ALBW_ZIP_ERR_FORMAT;
                    break;
                }
            }
        }
    }

    /* 5. Extract all non-protected file entries with streaming budget & CRC32 checks */
    unsigned long long global_written = 0;
    uint8_t *inbuf = NULL, *outbuf = NULL;
    if (rc == ALBW_ZIP_OK) {
        inbuf = (uint8_t *)malloc(16384);
        outbuf = (uint8_t *)malloc(32768);
        if (!inbuf || !outbuf) rc = ALBW_ZIP_ERR_IO;
    }
    if (rc == ALBW_ZIP_OK && albw_upd_fs_mkdirs(dest_dir, 0) != 0) rc = ALBW_ZIP_ERR_IO;

    for (uint16_t i = 0; i < entries_total && rc == ALBW_ZIP_OK; i++) {
        if (pump_cb) pump_cb(pump_ctx);
        const AlbwZipEntry *e = &ents[i];
        if (e->is_dir || e->skip) continue;
        if (albw_upd_is_protected_user_path(e->relpath)) continue;   /* never extract/overwrite user paths */

        if ((unsigned long long)e->local_hdr_off > fsz || fsz - (unsigned long long)e->local_hdr_off < 30) {
            rc = ALBW_ZIP_ERR_FORMAT; break;
        }
        uint8_t lfh[30];
        if (albw_zip_seek(f, e->local_hdr_off) != 0 || fread(lfh, 1, 30, f) != 30) {
            rc = ALBW_ZIP_ERR_IO; break;
        }
        if (albw_zip_rd32(lfh) != 0x04034b50u) { rc = ALBW_ZIP_ERR_FORMAT; break; }
        unsigned long long data_off = (unsigned long long)e->local_hdr_off + 30u +
                                      (unsigned long long)albw_zip_rd16(lfh + 26) +
                                      (unsigned long long)albw_zip_rd16(lfh + 28);
        if (data_off > fsz || (unsigned long long)e->comp_size > fsz - data_off) {
            rc = ALBW_ZIP_ERR_FORMAT; break;
        }
        if (albw_zip_seek(f, data_off) != 0) { rc = ALBW_ZIP_ERR_IO; break; }

        char outpath[1024];
        int pr = snprintf(outpath, sizeof outpath, "%s/%s", dest_dir, e->relpath);
        if (pr < 0 || (size_t)pr >= sizeof outpath) { rc = ALBW_ZIP_ERR_PATH; break; }
        if (albw_upd_fs_mkdirs(outpath, 1) != 0) { rc = ALBW_ZIP_ERR_IO; break; }
        FILE *of = fopen(outpath, "wb");
        if (!of) { rc = ALBW_ZIP_ERR_IO; break; }

        uLong crc = crc32(0L, Z_NULL, 0);
        unsigned long long entry_written = 0;

        if (e->method == 0) {   /* STORED */
            uint32_t rem = e->comp_size;
            while (rem > 0) {
                size_t chunk = rem < 16384u ? (size_t)rem : 16384u;
                if (fread(inbuf, 1, chunk, f) != chunk) { rc = ALBW_ZIP_ERR_IO; break; }
                if (chunk > max_total_bytes - global_written || chunk > (unsigned long long)e->uncomp_size - entry_written) {
                    rc = ALBW_ZIP_ERR_LIMIT; break;
                }
                if (fwrite(inbuf, 1, chunk, of) != chunk) { rc = ALBW_ZIP_ERR_IO; break; }
                crc = crc32(crc, inbuf, (uInt)chunk);
                entry_written += chunk;
                global_written += chunk;
                rem -= (uint32_t)chunk;
            }
        } else {   /* DEFLATED (raw deflate: -MAX_WBITS) */
            z_stream zs;
            memset(&zs, 0, sizeof zs);
            if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
                rc = ALBW_ZIP_ERR_CRC;
            } else {
                uint32_t rem = e->comp_size;
                int zret = Z_OK;
                while (zret != Z_STREAM_END) {
                    if (zs.avail_in == 0) {
                        if (rem == 0) { rc = ALBW_ZIP_ERR_CRC; break; }
                        size_t chunk = rem < 16384u ? (size_t)rem : 16384u;
                        if (fread(inbuf, 1, chunk, f) != chunk) { rc = ALBW_ZIP_ERR_IO; break; }
                        zs.next_in = inbuf;
                        zs.avail_in = (uInt)chunk;
                        rem -= (uint32_t)chunk;
                    }
                    zs.next_out = outbuf;
                    zs.avail_out = 32768u;
                    zret = inflate(&zs, Z_NO_FLUSH);
                    if (zret != Z_OK && zret != Z_STREAM_END) { rc = ALBW_ZIP_ERR_CRC; break; }
                    size_t have = 32768u - (size_t)zs.avail_out;
                    if (have > 0) {
                        if (have > max_total_bytes - global_written ||
                            have > (unsigned long long)e->uncomp_size - entry_written) {
                            if (err) snprintf(err, err_n, "ZIP entry exceeded uncompressed budget");
                            rc = ALBW_ZIP_ERR_LIMIT;
                            break;
                        }
                        if (fwrite(outbuf, 1, have, of) != have) { rc = ALBW_ZIP_ERR_IO; break; }
                        crc = crc32(crc, outbuf, (uInt)have);
                        entry_written += have;
                        global_written += have;
                    }
                }
                inflateEnd(&zs);
            }
        }

        if (fclose(of) != 0 && rc == ALBW_ZIP_OK) rc = ALBW_ZIP_ERR_IO;
        if (rc == ALBW_ZIP_OK && (entry_written != (unsigned long long)e->uncomp_size || (uint32_t)crc != e->crc)) {
            if (err) snprintf(err, err_n, "CRC32 or size mismatch for %s", e->relpath);
            rc = ALBW_ZIP_ERR_CRC;
        }
        if (rc != ALBW_ZIP_OK) albw_upd_fs_unlink(outpath);
    }

    free(inbuf);
    free(outbuf);
    free(ents);
    fclose(f);
    return rc;
}

static AlbwZipErr albw_upd_zip_extract(const char *zip_path, const char *dest_dir,
                                       unsigned long long max_total_bytes,
                                       const char *expected_sha256,
                                       char *err, size_t err_n) {
    return albw_upd_zip_extract_ex(zip_path, dest_dir, max_total_bytes, expected_sha256, NULL, NULL, err, err_n);
}

/* ---- Required extracted payload validation */

static int albw_upd_check_magic(const char *path, const void *magic, size_t mlen, unsigned long long min_sz) {
    unsigned long long sz = 0;
    if (albw_upd_fs_file_size(path, &sz) != 0 || sz < min_sz) return -1;
    if (!mlen) return 0;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    uint8_t buf[16];
    size_t got = fread(buf, 1, mlen, f);
    fclose(f);
    return got == mlen && memcmp(buf, magic, mlen) == 0 ? 0 : -1;
}

static int albw_upd_verify_extracted(const char *extract_dir, const char *expected_ver,
                                     char *err, size_t err_n) {
    char p[1024];
    snprintf(p, sizeof p, "%s/ALBW.exe", extract_dir);
    if (albw_upd_check_magic(p, "MZ", 2, 64) != 0) {
        if (err) snprintf(err, err_n, "Extracted package missing valid ALBW.exe");
        return -1;
    }
    snprintf(p, sizeof p, "%s/albw", extract_dir);
    if (albw_upd_check_magic(p, "\x7f" "ELF", 4, 52) != 0) {
        if (err) snprintf(err, err_n, "Extracted package missing valid albw ELF");
        return -1;
    }
    snprintf(p, sizeof p, "%s/albw.ssmap", extract_dir);
    if (albw_upd_check_magic(p, NULL, 0, 1) != 0) {
        if (err) snprintf(err, err_n, "Extracted package missing albw.ssmap");
        return -1;
    }
    snprintf(p, sizeof p, "%s/SDL3.dll", extract_dir);
    if (albw_upd_check_magic(p, "MZ", 2, 64) != 0) {
        if (err) snprintf(err, err_n, "Extracted package missing valid SDL3.dll");
        return -1;
    }
    snprintf(p, sizeof p, "%s/VERSION", extract_dir);
    unsigned long long vsz = 0;
    if (albw_upd_fs_file_size(p, &vsz) != 0 || vsz == 0 || vsz >= ALBW_UPD_VER_MAX) {
        if (err) snprintf(err, err_n, "Extracted package missing valid VERSION");
        return -1;
    }
    FILE *vf = fopen(p, "rb");
    if (!vf) {
        if (err) snprintf(err, err_n, "Cannot read extracted VERSION");
        return -1;
    }
    char vb[ALBW_UPD_VER_MAX];
    size_t vn = fread(vb, 1, sizeof vb - 1, vf);
    fclose(vf);
    vb[vn] = 0;
    while (vn > 0 && (vb[vn - 1] == '\n' || vb[vn - 1] == '\r' || vb[vn - 1] == ' ' || vb[vn - 1] == '\t'))
        vb[--vn] = 0;
    if (!albw_upd_tag_ok(vb)) {
        if (err) snprintf(err, err_n, "Extracted VERSION is invalid");
        return -1;
    }
    /* F10: bind extracted VERSION strictly to the advertised release tag */
    if (expected_ver && expected_ver[0]) {
        int cmp = 0;
        if (albw_upd_compare(vb, expected_ver, &cmp) != 0 || cmp != 0) {
            if (err) snprintf(err, err_n, "Extracted VERSION (%s) does not match expected %s", vb, expected_ver);
            return -1;
        }
    }
    return 0;
}

/* ---- Backup rotation, pruning & rollback transaction engine */

#define ALBW_UPD_TXN_MAX 128

typedef struct {
    char exe_dir[512];
    char backup_dir[512];
    char backup_name[96];
    char old_exe_path[512];
    int moved_exe_to_old;
    int rollback_failed;
    char installed[ALBW_UPD_TXN_MAX][128];
    int n_installed;
    char backed_up[ALBW_UPD_TXN_MAX][128];
    int n_backed_up;
} AlbwUpdTxn;

static int albw_upd_is_backup_name(const char *name) {
    if (!name || strlen(name) < 8) return 0;
    char pfx[8];
    for (int i = 0; i < 7; i++) pfx[i] = albw_upd_ascii_lower(name[i]);
    pfx[7] = 0;
    return albw_upd_streq(pfx, "backup-");
}

/* F14: list only the backup-* entries of dir. Unlike albw_upd_fs_list_top, unrelated entries are skipped before
 * they are counted (an ALBW folder inside Downloads may hold thousands of files), names of 128 chars or more are
 * skipped, and a full table stops the listing cleanly instead of failing. Returns the count, or -1 when dir
 * cannot be read. */
static int albw_upd_fs_list_backups(const char *dir, char (*names)[128], int max_n) {
    int count = 0;
    if (!dir || !*dir) return -1;
    if (!names || max_n <= 0) return 0;
#ifdef ALBW_UPD_HOST_TEST
    DIR *dp = opendir(dir);
    if (!dp) return -1;
    struct dirent *de;
    while (count < max_n && (de = readdir(dp)) != NULL) {
        if (strlen(de->d_name) >= 128 || !albw_upd_is_backup_name(de->d_name)) continue;
        /* only real backup folders count: regular files named backup-* must not crowd them out */
        char full[1024];
        int fr = snprintf(full, sizeof full, "%s/%s", dir, de->d_name);
        if (fr < 0 || (size_t)fr >= sizeof full || !albw_upd_fs_is_dir(full)) continue;
        albw_upd_copy(names[count++], 128, de->d_name);
    }
    closedir(dp);
    return count;
#else
    char pat[1024];
    int r = snprintf(pat, sizeof pat, "%s/backup-*", dir);
    if (r < 0 || (size_t)r >= sizeof pat) return -1;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND ? 0 : -1;
    do {
        /* the pattern can also match an 8.3 short name: filter on the long name */
        if (strlen(fd.cFileName) >= 128 || !albw_upd_is_backup_name(fd.cFileName)) continue;
        /* only real backup folders count (no files, no reparse points): files named backup-* must not crowd
         * them out */
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        albw_upd_copy(names[count++], 128, fd.cFileName);
    } while (count < max_n && FindNextFileA(h, &fd));
    FindClose(h);
    return count;
#endif
}

static int albw_upd_txn_is_reserved_name(const char *name) {
    if (!name || !*name) return 1;
    if (strchr(name, '~') != NULL) return 1;   /* F9: reject 8.3 short-name aliases */
    if (albw_upd_is_protected_user_path(name)) return 1;
    if (albw_upd_strieq(name, ".update-stage")) return 1;
    if (albw_upd_strieq(name, "ALBW.exe.old")) return 1;
    if (albw_upd_is_backup_name(name)) return 1;
    return 0;
}

static int albw_upd_path_resolves_protected(const char *full_path) {
#ifndef ALBW_UPD_HOST_TEST
    char longp[MAX_PATH * 2];
    DWORD ln = GetLongPathNameA(full_path, longp, (DWORD)(sizeof longp));
    if (ln > 0 && ln < sizeof longp) {
        const char *leaf = longp;
        for (const char *q = longp; *q; q++)
            if (*q == '/' || *q == '\\') leaf = q + 1;
        if (albw_upd_is_protected_user_path(leaf) || albw_upd_txn_is_reserved_name(leaf))
            return 1;
    }
#else
    (void)full_path;
#endif
    return 0;
}

static void albw_upd_sanitize_ver_tag(const char *ver, char *out, size_t n) {
    size_t o = 0;
    if (ver) {
        for (const char *p = ver; *p && o + 1 < n; p++) {
            char c = *p;
            if (albw_upd_is_alnum(c) || c == '.' || c == '-' || c == '_') out[o++] = c;
        }
    }
    while (o > 0 && out[o - 1] == '.') o--;
    if (o == 0) albw_upd_copy(out, n, "prev");
    else out[o] = 0;
}

/* F1: Roll back every change made by albw_upd_txn_apply(), restoring original files in exe_dir.
 * Moves installed entries aside into trash_dir/<name> via rename (falling back to rm_rf only if
 * rename fails) BEFORE restoring backups and ALBW.exe.old. Preserves backup_dir on any error. */
static int albw_upd_txn_rollback(AlbwUpdTxn *txn, const char *trash_dir) {
    int rc = 0;
    int have_trash = 0;
    if (txn->n_installed > 0 && trash_dir && trash_dir[0]) {
        if (albw_upd_fs_mkdirs(trash_dir, 0) == 0) have_trash = 1;
    }
    for (int i = txn->n_installed - 1; i >= 0; i--) {
        char dst[1024];
        snprintf(dst, sizeof dst, "%s/%s", txn->exe_dir, txn->installed[i]);
        if (!albw_upd_fs_exists(dst)) continue;
        int moved = 0;
        if (have_trash) {
            char tdst[1024];
            snprintf(tdst, sizeof tdst, "%s/%s", trash_dir, txn->installed[i]);
            if (albw_upd_fs_exists(tdst)) (void)albw_upd_fs_rm_rf(tdst);
            if (albw_upd_fs_rename(dst, tdst) == 0) moved = 1;
        }
        if (!moved) {
            if (albw_upd_fs_rm_rf(dst) != 0) rc = -1;
        }
    }
    txn->n_installed = 0;
    for (int i = txn->n_backed_up - 1; i >= 0; i--) {
        char src[1024], dst[1024];
        snprintf(src, sizeof src, "%s/%s", txn->backup_dir, txn->backed_up[i]);
        snprintf(dst, sizeof dst, "%s/%s", txn->exe_dir, txn->backed_up[i]);
        if (albw_upd_fs_exists(src)) {
            if (albw_upd_fs_rename(src, dst) != 0) rc = -1;
        } else if (!albw_upd_fs_exists(dst)) {
            rc = -1;
        }
    }
    txn->n_backed_up = 0;
    if (txn->moved_exe_to_old) {
        char exe_dst[1024], bk_exe[1024];
        snprintf(exe_dst, sizeof exe_dst, "%s/ALBW.exe", txn->exe_dir);
        snprintf(bk_exe, sizeof bk_exe, "%s/ALBW.exe", txn->backup_dir);
        if (albw_upd_fs_exists(txn->old_exe_path)) {
            if (albw_upd_fs_rename(txn->old_exe_path, exe_dst) != 0) {
                rc = -1;
            } else if (rc == 0) {
                albw_upd_fs_unlink(bk_exe);
            }
        } else if (albw_upd_fs_exists(bk_exe)) {
            if (albw_upd_fs_rename(bk_exe, exe_dst) != 0) rc = -1;
        } else {
            rc = -1;
        }
        txn->moved_exe_to_old = 0;
    }
    if (rc == 0 && txn->backup_dir[0]) albw_upd_fs_rmdir(txn->backup_dir);
    return rc;
}

/* F13a: Prune oldest backup-* directories in exe_dir, keeping at most keep_max newest. */
static int albw_upd_prune_backups(const char *exe_dir, int keep_max) {
    if (!exe_dir || !*exe_dir || keep_max < 0) return -1;
    char names[ALBW_UPD_TXN_MAX][128];
    int n = albw_upd_fs_list_backups(exe_dir, names, ALBW_UPD_TXN_MAX);
    if (n <= 0) return 0;

    typedef struct {
        char name[128];
        uint64_t mtime_ns;
    } BkEntry;
    BkEntry bks[ALBW_UPD_TXN_MAX];
    int nb = 0;
    for (int i = 0; i < n; i++) {
        if (!albw_upd_is_backup_name(names[i])) continue;
        char full[1024];
        snprintf(full, sizeof full, "%s/%s", exe_dir, names[i]);
        if (!albw_upd_fs_is_dir(full)) continue;
        uint64_t ts = 0;
        (void)albw_upd_fs_mtime_ns(full, &ts);
        albw_upd_copy(bks[nb].name, sizeof bks[nb].name, names[i]);
        bks[nb].mtime_ns = ts;
        nb++;
    }
    if (nb <= keep_max) return 0;

    /* sort newest-first (descending mtime_ns, tie-break by name descending) */
    for (int i = 1; i < nb; i++) {
        BkEntry cur = bks[i];
        int j = i - 1;
        while (j >= 0 && (bks[j].mtime_ns < cur.mtime_ns ||
                          (bks[j].mtime_ns == cur.mtime_ns && strcmp(bks[j].name, cur.name) < 0))) {
            bks[j + 1] = bks[j];
            j--;
        }
        bks[j + 1] = cur;
    }

    int rc = 0;
    for (int i = keep_max; i < nb; i++) {
        char full[1024];
        snprintf(full, sizeof full, "%s/%s", exe_dir, bks[i].name);
        if (albw_upd_fs_rm_rf(full) != 0) rc = -1;
    }
    return rc;
}

/* Move replaced managed entries from exe_dir into backup-<oldver>/ (and ALBW.exe -> ALBW.exe.old),
 * then move all staged entries from stage_extract into exe_dir. Automatically rolls back on error. */
static int albw_upd_txn_apply(AlbwUpdTxn *txn, const char *exe_dir, const char *stage_extract,
                              const char *old_ver, char *err, size_t err_n) {
    memset(txn, 0, sizeof *txn);
    if (err && err_n) err[0] = 0;
    albw_upd_copy(txn->exe_dir, sizeof txn->exe_dir, exe_dir);
    snprintf(txn->old_exe_path, sizeof txn->old_exe_path, "%s/ALBW.exe.old", exe_dir);

    char trash_dir[1024];
    snprintf(trash_dir, sizeof trash_dir, "%s/.update-stage/rollback-trash", exe_dir);

    char staged[ALBW_UPD_TXN_MAX][128];
    int n_staged = albw_upd_fs_list_top(stage_extract, staged, ALBW_UPD_TXN_MAX);
    if (n_staged <= 0) {
        if (err) snprintf(err, err_n, "No staged files to install");
        return -1;
    }

    char vtag[64];
    albw_upd_sanitize_ver_tag(old_ver, vtag, sizeof vtag);
    snprintf(txn->backup_name, sizeof txn->backup_name, "backup-%s", vtag);
    snprintf(txn->backup_dir, sizeof txn->backup_dir, "%s/%s", exe_dir, txn->backup_name);
    for (int suffix = 2; albw_upd_fs_exists(txn->backup_dir) && suffix <= 99; suffix++) {
        snprintf(txn->backup_name, sizeof txn->backup_name, "backup-%s-%d", vtag, suffix);
        snprintf(txn->backup_dir, sizeof txn->backup_dir, "%s/%s", exe_dir, txn->backup_name);
    }
    if (albw_upd_fs_mkdir_one(txn->backup_dir) != 0) {
        if (err) snprintf(err, err_n, "Cannot create backup directory %s", txn->backup_name);
        return -1;
    }

    /* 1. Move running ALBW.exe -> ALBW.exe.old first (critical lock check on Windows) */
    albw_upd_fs_unlink(txn->old_exe_path);
    char cur_exe[1024];
    snprintf(cur_exe, sizeof cur_exe, "%s/ALBW.exe", exe_dir);
    if (albw_upd_fs_exists(cur_exe)) {
        if (albw_upd_fs_rename(cur_exe, txn->old_exe_path) != 0) {
            if (err) snprintf(err, err_n, "Cannot rename ALBW.exe to ALBW.exe.old");
            albw_upd_fs_rmdir(txn->backup_dir);
            return -1;
        }
        txn->moved_exe_to_old = 1;
        char bk_exe[1024];
        snprintf(bk_exe, sizeof bk_exe, "%s/ALBW.exe", txn->backup_dir);
        /* F13b: failed manual backup copy is fatal -> roll back cleanly */
        if (albw_upd_fs_copy_file(txn->old_exe_path, bk_exe) != 0) {
            if (err) snprintf(err, err_n, "Cannot copy ALBW.exe into %s", txn->backup_name);
            if (albw_upd_txn_rollback(txn, trash_dir) != 0) txn->rollback_failed = 1;
            return -1;
        }
    }

    /* 2. Move other replaced managed entries into backup-<oldver>/ */
    for (int i = 0; i < n_staged; i++) {
        if (albw_upd_txn_is_reserved_name(staged[i]) || albw_upd_strieq(staged[i], "ALBW.exe")) continue;
        char cur[1024], bk[1024];
        snprintf(cur, sizeof cur, "%s/%s", exe_dir, staged[i]);
        if (!albw_upd_fs_exists(cur)) continue;
        if (albw_upd_path_resolves_protected(cur)) continue;   /* F9: long-path check */
        snprintf(bk, sizeof bk, "%s/%s", txn->backup_dir, staged[i]);
        if (albw_upd_fs_rename(cur, bk) != 0) {
            if (err) snprintf(err, err_n, "Cannot back up %s", staged[i]);
            if (albw_upd_txn_rollback(txn, trash_dir) != 0) txn->rollback_failed = 1;
            return -1;
        }
        albw_upd_copy(txn->backed_up[txn->n_backed_up++], 128, staged[i]);
    }

    /* 3. Move all staged entries into exe_dir */
    for (int i = 0; i < n_staged; i++) {
        if (albw_upd_txn_is_reserved_name(staged[i])) continue;
        char src[1024], dst[1024];
        snprintf(src, sizeof src, "%s/%s", stage_extract, staged[i]);
        snprintf(dst, sizeof dst, "%s/%s", exe_dir, staged[i]);
        if (albw_upd_fs_exists(dst) && albw_upd_path_resolves_protected(dst)) continue;   /* F9 */
        if (albw_upd_fs_rename(src, dst) != 0) {
            if (err) snprintf(err, err_n, "Cannot install %s", staged[i]);
            if (albw_upd_txn_rollback(txn, trash_dir) != 0) txn->rollback_failed = 1;
            return -1;
        }
        albw_upd_copy(txn->installed[txn->n_installed++], 128, staged[i]);
    }
    return 0;
}

/* ---- F9: download deadlines (a stall timeout plus an overall cap, instead of one fixed wall-clock limit) */
#define ALBW_UPD_DL_STALL_MS 30000ull    /* no forward progress for 30 s */
#define ALBW_UPD_DL_MAX_MS 900000ull     /* 15 min overall, however steady the progress */

/* Non-zero (and a message in err) when a download started at start_ms whose last forward progress was at
 * last_progress_ms has stalled for ALBW_UPD_DL_STALL_MS or run for ALBW_UPD_DL_MAX_MS by now_ms. A clock that
 * reads before either mark counts as no time elapsed. A slow but steady connection therefore finishes. */
static int albw_upd_dl_timed_out(uint64_t now_ms, uint64_t start_ms, uint64_t last_progress_ms,
                                 char *err, size_t err_n) {
    uint64_t total = now_ms >= start_ms ? now_ms - start_ms : 0;
    uint64_t idle = now_ms >= last_progress_ms ? now_ms - last_progress_ms : 0;
    if (total >= ALBW_UPD_DL_MAX_MS) {
        if (err && err_n) snprintf(err, err_n, "Download timed out (exceeded %llu minutes)",
                                   (unsigned long long)(ALBW_UPD_DL_MAX_MS / 60000ull));
        return 1;
    }
    if (idle >= ALBW_UPD_DL_STALL_MS) {
        if (err && err_n) snprintf(err, err_n, "Download stalled (no data for %llu seconds)",
                                   (unsigned long long)(ALBW_UPD_DL_STALL_MS / 1000ull));
        return 1;
    }
    return 0;
}

/* ================================================================ 2. Win32 Supervisor */
#ifndef ALBW_UPD_HOST_TEST

#ifndef WINHTTP_QUERY_LOCATION
#define WINHTTP_QUERY_LOCATION 33
#endif
#ifndef ERROR_WINHTTP_TIMEOUT
#define ERROR_WINHTTP_TIMEOUT 12002
#endif

static void albw_win_upd_msg(UINT flags, const char *fmt, ...) {
    char msg[1536];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    MessageBoxA(NULL, msg, "A Link Between Worlds - Updater", flags);
}

static void albw_win_upd_gen_nonce(char out[17]) {
    static LONG seq;
    LARGE_INTEGER qpc;
    qpc.QuadPart = 0;
    QueryPerformanceCounter(&qpc);
    uint64_t x = (uint64_t)GetTickCount64() ^ ((uint64_t)qpc.QuadPart << 13) ^
                 ((uint64_t)GetCurrentProcessId() << 32) ^ (uint64_t)GetCurrentThreadId() ^
                 ((uint64_t)(unsigned long)InterlockedIncrement(&seq) * 0x9e3779b97f4a7c15ull);
    x ^= x >> 30; x *= 0xbf58476d1ce4e5b9ull;
    x ^= x >> 27; x *= 0x94d049bb133111ebull;
    x ^= x >> 31;
    snprintf(out, 17, "%08x%08x", (unsigned)(x >> 32), (unsigned)(x & 0xFFFFFFFFu));
}

static void albw_win_upd_clear_env(void) {
    _putenv("ALBW_LAUNCHED=");
    _putenv(ALBW_UPD_CAN_INSTALL_ENV "=");
    _putenv(ALBW_UPD_STATUS_ENV "=");
    _putenv(ALBW_UPD_BOOT_TOKEN_ENV "=");
    _putenv(ALBW_UPD_BOOT_MARKER_ENV "=");
    _putenv(ALBW_UPD_REQ_TOKEN_ENV "=");
    _putenv(ALBW_UPD_REQ_FILE_ENV "=");
}

static void albw_win_upd_release_mutex(HANDLE *mtx) {
    if (mtx && *mtx) {
        ReleaseMutex(*mtx);
        CloseHandle(*mtx);
        *mtx = NULL;
    }
}

/* ---- F3: minimal Win32 progress window (USER32 + GDI32 only, no COMCTL32) */

typedef struct {
    HWND hwnd;
    HWND label;
    ULONGLONG last_text_ms;
} AlbwWinUpdUi;

static LRESULT CALLBACK albw_win_upd_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CLOSE) return 0;   /* keep alive while file swap / watchdog runs */
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void albw_win_upd_ui_pump(AlbwWinUpdUi *ui) {
    if (!ui || !ui->hwnd) return;
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
}

static void albw_win_upd_ui_pump_cb(void *ctx) {
    albw_win_upd_ui_pump((AlbwWinUpdUi *)ctx);
}

static void albw_win_upd_ui_create(AlbwWinUpdUi *ui, const char *initial_text) {
    memset(ui, 0, sizeof *ui);
    HINSTANCE hi = GetModuleHandleA(NULL);
    static int cls_reg;
    if (!cls_reg) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = albw_win_upd_wndproc;
        wc.hInstance = hi;
        wc.hCursor = LoadCursorA(NULL, IDC_WAIT);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = "AlbwUpdaterStatusWnd";
        if (RegisterClassA(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) cls_reg = 1;
    }
    int w = 420, h = 96;
    int sx = GetSystemMetrics(SM_CXSCREEN), sy = GetSystemMetrics(SM_CYSCREEN);
    int x = sx > w ? (sx - w) / 2 : 40;
    int y = sy > h ? (sy - h) / 2 : 40;
    ui->hwnd = CreateWindowExA(WS_EX_TOPMOST, "AlbwUpdaterStatusWnd",
                               "A Link Between Worlds - Updater",
                               WS_OVERLAPPED | WS_CAPTION | WS_VISIBLE,
                               x, y, w, h, NULL, NULL, hi, NULL);
    if (!ui->hwnd) return;
    ui->label = CreateWindowExA(0, "STATIC", initial_text ? initial_text : "Updating...",
                                WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                                16, 18, w - 40, 36, ui->hwnd, NULL, hi, NULL);
    if (ui->label) {
        HFONT fnt = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        if (fnt) SendMessageA(ui->label, WM_SETFONT, (WPARAM)fnt, TRUE);
    }
    ShowWindow(ui->hwnd, SW_SHOWNORMAL);
    UpdateWindow(ui->hwnd);
    albw_win_upd_ui_pump(ui);
}

static void albw_win_upd_ui_set(AlbwWinUpdUi *ui, const char *text) {
    if (!ui || !ui->hwnd || !ui->label) return;
    SetWindowTextA(ui->label, text ? text : "");
    UpdateWindow(ui->hwnd);
    albw_win_upd_ui_pump(ui);
}

static void albw_win_upd_ui_destroy(AlbwWinUpdUi *ui) {
    if (!ui || !ui->hwnd) return;
    DestroyWindow(ui->hwnd);
    ui->hwnd = NULL;
    ui->label = NULL;
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
}

/* F6: pre-flight write check including UAC VirtualStore probe (DELETE access on existing ALBW.exe) */
static int albw_win_upd_check_writable(const char *exe_dir) {
    /* CREATE_NEW: a file (or link) already at the probe name is never opened, truncated or deleted; a
       taken name moves on to the next one (review C3) */
    char probe[MAX_PATH * 2];
    HANDLE h = INVALID_HANDLE_VALUE;
    for (unsigned n = 0; n < 64 && h == INVALID_HANDLE_VALUE; n++) {
        snprintf(probe, sizeof probe, "%s/.update-write-test-%lu-%u.tmp", exe_dir,
                 (unsigned long)GetCurrentProcessId(), n);
        h = CreateFileA(probe, GENERIC_WRITE, 0, NULL, CREATE_NEW,   /* a link at the name counts as taken */
                        FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (h == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_EXISTS) return -1;
    }
    if (h == INVALID_HANDLE_VALUE) return -1;
    CloseHandle(h);

    char exe_path[MAX_PATH * 2];
    snprintf(exe_path, sizeof exe_path, "%s/ALBW.exe", exe_dir);
    HANDLE eh = CreateFileA(exe_path, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (eh == INVALID_HANDLE_VALUE) {
        if (GetLastError() != ERROR_FILE_NOT_FOUND) return -1;
    } else {
        CloseHandle(eh);
    }
    return 0;
}

/* F9: pump the progress window without charging the pump to the stall clock. Holding the title bar (or any
 * other modal loop inside DispatchMessage) blocks here, and no network read runs meanwhile, so that time is
 * moved off the stall clock; the overall cap still counts it because dl_start is never moved. */
static void albw_win_upd_dl_pump(AlbwWinUpdUi *ui, ULONGLONG *last_progress_ms) {
    ULONGLONG t0 = GetTickCount64();
    albw_win_upd_ui_pump(ui);
    ULONGLONG t1 = GetTickCount64();
    if (t1 > t0) *last_progress_ms += t1 - t0;
}

/* F9: describe a failed WinHTTP call; a WinHTTP receive timeout is reported as the stall it is. */
static void albw_win_upd_dl_fail(char *err, size_t err_n, DWORD e, const char *what) {
    if (e == ERROR_WINHTTP_TIMEOUT) {
        snprintf(err, err_n, "Download stalled (no data for %llu seconds)",
                 (unsigned long long)(ALBW_UPD_DL_STALL_MS / 1000ull));
    } else {
        snprintf(err, err_n, "%s (error %lu)", what, (unsigned long)e);
    }
}

/* Download url -> out_zip via System32 WinHTTP over HTTPS with manual allowlisted redirects (<= 3 hops),
 * a 30 s stall timeout plus a 15 min overall cap (F9), immediate overshoot abort (F11), streaming SHA-256, and
 * UI updates. */
static int albw_win_upd_download(const AlbwWinHttp *w, const char *cur_ver, const char *target_ver,
                                 const char *initial_url, const char *out_zip,
                                 unsigned long long expected_size, AlbwWinUpdUi *ui,
                                 char actual_sha256[65], unsigned long long *actual_size,
                                 char *err, size_t err_n) {
    char cur_url[4096], host[256], path[4096], ua_a[96];
    WCHAR ua[96], host_w[256], path_w[4096];
    actual_sha256[0] = 0;
    *actual_size = 0;
    if (!albw_upd_asset_url_ok(initial_url)) {
        snprintf(err, err_n, "Refused invalid release download URL");
        return -1;
    }
    albw_upd_copy(cur_url, sizeof cur_url, initial_url);
    snprintf(ua_a, sizeof ua_a, "albw-native/%s", cur_ver && *cur_ver ? cur_ver : "unknown");
    if (albw_win_upd_widen(ua_a, ua, sizeof ua / sizeof *ua))
        albw_win_upd_widen("albw-native/unknown", ua, sizeof ua / sizeof *ua);

    HINTERNET sess = w->Open(ua, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!sess) {
        snprintf(err, err_n, "WinHTTP session failed (error %lu)", GetLastError());
        return -1;
    }
    w->SetTimeouts(sess, 10000, 10000, 15000, 30000);

    ULONGLONG dl_start = GetTickCount64();
    ULONGLONG last_progress_ms = dl_start;   /* F9: the stall clock restarts on every forward step */
    int rc = -1;
    for (int hop = 0; hop <= 3; hop++) {
        if (albw_upd_dl_timed_out(GetTickCount64(), dl_start, last_progress_ms, err, err_n)) break;
        albw_win_upd_dl_pump(ui, &last_progress_ms);
        if (albw_upd_parse_https_url(cur_url, host, sizeof host, path, sizeof path) != 0 ||
            !albw_upd_cdn_host_ok(host)) {
            snprintf(err, err_n, "Blocked redirect to untrusted host");
            break;
        }
        if (albw_win_upd_widen(host, host_w, sizeof host_w / sizeof *host_w) != 0 ||
            albw_win_upd_widen(path, path_w, sizeof path_w / sizeof *path_w) != 0) {
            snprintf(err, err_n, "Invalid URL characters");
            break;
        }
        HINTERNET conn = w->Connect(sess, host_w, INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (!conn) {
            snprintf(err, err_n, "Connection to %s failed (error %lu)", host, GetLastError());
            break;
        }
        HINTERNET req = w->OpenRequest(conn, L"GET", path_w, NULL, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!req) {
            w->CloseHandle(conn);
            snprintf(err, err_n, "Request open failed (error %lu)", GetLastError());
            break;
        }
        DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        if (!w->SetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof redir) ||
            !w->SendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !w->ReceiveResponse(req, NULL)) {
            DWORD e = GetLastError();
            w->CloseHandle(req); w->CloseHandle(conn);
            albw_win_upd_dl_fail(err, err_n, e, "HTTPS download request failed");
            break;
        }
        DWORD code = 0, sz = sizeof code;
        if (!w->QueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX)) {
            w->CloseHandle(req); w->CloseHandle(conn);
            snprintf(err, err_n, "Cannot read HTTP status code");
            break;
        }
        if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
            if (hop == 3) {
                w->CloseHandle(req); w->CloseHandle(conn);
                snprintf(err, err_n, "Too many HTTP redirects");
                break;
            }
            WCHAR loc_w[4096];
            DWORD lsz = sizeof loc_w;
            if (!w->QueryHeaders(req, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                                 loc_w, &lsz, WINHTTP_NO_HEADER_INDEX)) {
                w->CloseHandle(req); w->CloseHandle(conn);
                snprintf(err, err_n, "Redirect missing Location header");
                break;
            }
            w->CloseHandle(req); w->CloseHandle(conn);
            char loc_a[4096];
            size_t nw = lsz / sizeof(WCHAR), k = 0;
            int ascii_ok = 1;
            for (; k < nw && loc_w[k] && k + 1 < sizeof loc_a; k++) {
                if (loc_w[k] < 0x21 || loc_w[k] > 0x7E) { ascii_ok = 0; break; }
                loc_a[k] = (char)loc_w[k];
            }
            loc_a[k] = 0;
            if (!ascii_ok || (k < nw && loc_w[k])) {
                snprintf(err, err_n, "Invalid redirect Location header");
                break;
            }
            char next_url[4096];
            if (albw_upd_resolve_redirect(host, loc_a, next_url, sizeof next_url) != 0) {
                snprintf(err, err_n, "Blocked redirect to untrusted location");
                break;
            }
            albw_upd_copy(cur_url, sizeof cur_url, next_url);
            {
                ULONGLONG redir_ms = GetTickCount64();   /* a valid redirect is forward progress */
                if (redir_ms >= last_progress_ms) last_progress_ms = redir_ms;
            }
            continue;
        }
        if (code != 200) {
            w->CloseHandle(req); w->CloseHandle(conn);
            snprintf(err, err_n, "Server returned HTTP %lu", (unsigned long)code);
            break;
        }
        {
            ULONGLONG hdr_ms = GetTickCount64();   /* 200 headers received: forward progress */
            if (hdr_ms >= last_progress_ms) last_progress_ms = hdr_ms;
        }

        FILE *of = fopen(out_zip, "wb");
        if (!of) {
            w->CloseHandle(req); w->CloseHandle(conn);
            snprintf(err, err_n, "Cannot create staging download file");
            break;
        }
        uint8_t *buf = (uint8_t *)malloc(65536);
        AlbwSha256 sha;
        albw_sha256_init(&sha);
        unsigned long long total = 0;
        int dl_ok = buf != NULL;
        while (dl_ok) {
            if (albw_upd_dl_timed_out(GetTickCount64(), dl_start, last_progress_ms, err, err_n)) {
                dl_ok = 0;
                break;
            }
            albw_win_upd_dl_pump(ui, &last_progress_ms);
            DWORD avail = 0, got = 0;
            if (!w->QueryDataAvailable(req, &avail)) {
                dl_ok = 0;
                albw_win_upd_dl_fail(err, err_n, GetLastError(), "Download stream interrupted");
                break;
            }
            if (avail == 0) break;
            DWORD to_read = avail > 65536u ? 65536u : avail;
            if (!w->ReadData(req, buf, to_read, &got)) {
                dl_ok = 0;
                albw_win_upd_dl_fail(err, err_n, GetLastError(), "Download read failed");
                break;
            }
            if (got == 0) break;
            /* F9: QueryDataAvailable + ReadData can each wait just under WinHTTP's receive timeout, so judge the
             * stall across both before this read counts as forward progress */
            ULONGLONG got_ms = GetTickCount64();
            if (albw_upd_dl_timed_out(got_ms, dl_start, last_progress_ms, err, err_n)) {
                dl_ok = 0;
                break;
            }
            if (got_ms >= last_progress_ms) last_progress_ms = got_ms;
            if (got > ALBW_UPD_ZIP_MAX_BYTES - total) {
                dl_ok = 0;
                snprintf(err, err_n, "Download exceeded 256 MiB safety limit");
                break;
            }
            /* F11: abort immediately if stream overshoots expected_size */
            if (expected_size > 0 && got > expected_size - total) {
                dl_ok = 0;
                snprintf(err, err_n, "Download exceeded expected size (%llu bytes)", expected_size);
                break;
            }
            if (fwrite(buf, 1, got, of) != got) { dl_ok = 0; snprintf(err, err_n, "Disk write failed"); break; }
            albw_sha256_update(&sha, buf, got);
            total += got;
            if (ui && ui->hwnd && (got_ms - ui->last_text_ms >= 100ull || (expected_size > 0 && total == expected_size))) {
                ui->last_text_ms = got_ms;
                char ptxt[128];
                if (expected_size > 0) {
                    snprintf(ptxt, sizeof ptxt, "Downloading %s (%.1f / %.1f MB)",
                             target_ver && *target_ver ? target_ver : "update",
                             (double)total / (1024.0 * 1024.0), (double)expected_size / (1024.0 * 1024.0));
                } else {
                    snprintf(ptxt, sizeof ptxt, "Downloading %s (%.1f MB)",
                             target_ver && *target_ver ? target_ver : "update",
                             (double)total / (1024.0 * 1024.0));
                }
                ULONGLONG set_t0 = GetTickCount64();   /* ui_set pumps too: keep a held title bar off the stall clock */
                albw_win_upd_ui_set(ui, ptxt);
                ULONGLONG set_t1 = GetTickCount64();
                if (set_t1 > set_t0) last_progress_ms += set_t1 - set_t0;
            }
        }
        free(buf);
        if (fclose(of) != 0 && dl_ok) { dl_ok = 0; snprintf(err, err_n, "Failed to flush download file"); }
        w->CloseHandle(req);
        w->CloseHandle(conn);
        if (dl_ok) {
            uint8_t dig[32];
            albw_sha256_final(&sha, dig);
            albw_sha256_hex(dig, actual_sha256);
            *actual_size = total;
            if (expected_size > 0 && total != expected_size) {
                snprintf(err, err_n, "Downloaded size mismatch (%llu vs expected %llu bytes)", total, expected_size);
            } else {
                rc = 0;
            }
        }
        break;
    }

    w->CloseHandle(sess);
    return rc;
}

/* F1 & F13c: Unified rollback handler for CreateProcessA failure, early non-zero exit, or boot timeout */
static int albw_win_upd_handle_rollback(AlbwUpdTxn *txn, const char *exe_dir, const char *stage_dir,
                                        const char *trash_dir, const char *cur_ver, const char *orig_cmdline,
                                        HANDLE *mtx, const char *reason) {
    int rb = albw_upd_txn_rollback(txn, trash_dir);
    albw_win_upd_clear_env();
    albw_win_upd_release_mutex(mtx);

    const char *prev = (cur_ver && *cur_ver) ? cur_ver : "the previous version";
    if (rb != 0) {
        /* F1: keep .update-stage/ and backup-* intact on incomplete rollback */
        albw_win_upd_msg(MB_ICONERROR | MB_OK,
                         "%s\n\nRollback incomplete -- manually copy files from %s/ back into the game folder.",
                         reason, txn->backup_name[0] ? txn->backup_name : "backup-prev");
        return 1;
    }

    albw_upd_fs_rm_rf(stage_dir);
    char msg[1536];
    snprintf(msg, sizeof msg,
             "%s\n\nRolled back to %s. Your saves and ROMs were not touched.\n\n"
             "Would you like to relaunch %s now?",
             reason, prev, prev);
    if (MessageBoxA(NULL, msg, "A Link Between Worlds - Updater", MB_ICONWARNING | MB_YESNO) == IDYES) {
        char prev_exe[MAX_PATH * 2], cmd_copy[4096], st_env[256];
        snprintf(prev_exe, sizeof prev_exe, "%s/ALBW.exe", exe_dir);
        albw_upd_copy(cmd_copy, sizeof cmd_copy, orig_cmdline && *orig_cmdline ? orig_cmdline : prev_exe);
        snprintf(st_env, sizeof st_env, "%s=Rolled back to %s", ALBW_UPD_STATUS_ENV, prev);
        _putenv(st_env);
        STARTUPINFOA si = {sizeof si};
        PROCESS_INFORMATION pi;
        memset(&pi, 0, sizeof pi);
        BOOL ok = CreateProcessA(prev_exe, cmd_copy, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
        _putenv(ALBW_UPD_STATUS_ENV "=");
        if (ok) {
            CloseHandle(pi.hThread);
            DWORD code = 0;
            WaitForSingleObject(pi.hProcess, INFINITE);
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hProcess);
            return (int)code;
        }
    }
    return 1;
}

/* Main Windows opt-in installer entry point (called by launch_reserved() on authenticated child exit 42).
 * Returns the process exit code for the supervisor to pass to ExitProcess(). */
static int albw_win_update_run_install(const char *cur_ver, const char *orig_cmdline) {
    char exe_dir[MAX_PATH], cfg_dir[MAX_PATH * 2], stage_dir[MAX_PATH * 2];
    char zip_path[MAX_PATH * 2], extract_dir[MAX_PATH * 2], trash_dir[MAX_PATH * 2], boot_marker[MAX_PATH * 2];
    char err[256] = "";
    if (!GetModuleFileNameA(NULL, exe_dir, sizeof exe_dir)) return 1;
    for (char *p = exe_dir; *p; p++) if (*p == '\\') *p = '/';
    char *sl = strrchr(exe_dir, '/');
    if (sl) *sl = 0;

    albw_win_upd_clear_env();

    /* F3: Single-instance mutex keyed on lowercased exe_dir */
    char mtx_name[96];
    albw_upd_mutex_name(exe_dir, mtx_name, sizeof mtx_name);
    HANDLE mtx = CreateMutexA(NULL, TRUE, mtx_name);
    if (!mtx || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (mtx) CloseHandle(mtx);
        albw_win_upd_msg(MB_ICONINFORMATION | MB_OK,
                         "An update is already in progress in this folder. Please wait for it to finish.");
        return 0;
    }

    /* 1. Pre-flight write & VirtualStore permission check (F6) */
    if (albw_win_upd_check_writable(exe_dir) != 0) {
        albw_win_upd_release_mutex(&mtx);
        albw_win_upd_msg(MB_ICONERROR | MB_OK,
                         "Cannot update because the game folder is not writable:\n%s\n\n"
                         "Move the folder to a writable location or update manually from GitHub.",
                         exe_dir);
        return 1;
    }

    /* 2. Re-read & validate update.cache (F10: tag-bound download URL) */
    albw_win_update_cfg_dir(cfg_dir, sizeof cfg_dir);
    AlbwUpdCache cache;
    albw_win_update_cache_load(cfg_dir, &cache);
    int cmp = 0;
    char expected_sha[65];
    if (!cache.latest_ver[0] || albw_upd_compare(cache.latest_ver, cur_ver ? cur_ver : "", &cmp) != 0 || cmp <= 0 ||
        !albw_upd_asset_url_for_tag_ok(cache.win_zip_url, cache.latest_ver) ||
        !albw_upd_sha256_ok(cache.win_zip_sha256, expected_sha) ||
        cache.win_zip_size == 0 || cache.win_zip_size > ALBW_UPD_ZIP_MAX_BYTES) {
        albw_win_upd_release_mutex(&mtx);
        albw_win_upd_msg(MB_ICONERROR | MB_OK,
                         "Update metadata in update.cache is missing or invalid.\n"
                         "Please update manually from:\n%s", ALBW_UPD_RELEASES_LATEST);
        return 1;
    }

    /* 3. Prepare staging directory and download over HTTPS */
    snprintf(stage_dir, sizeof stage_dir, "%s/.update-stage", exe_dir);
    snprintf(zip_path, sizeof zip_path, "%s/download.zip", stage_dir);
    snprintf(extract_dir, sizeof extract_dir, "%s/extract", stage_dir);
    snprintf(trash_dir, sizeof trash_dir, "%s/rollback-trash", stage_dir);
    snprintf(boot_marker, sizeof boot_marker, "%s/boot-ok", stage_dir);
    albw_upd_fs_rm_rf(stage_dir);
    if (albw_upd_fs_mkdirs(extract_dir, 0) != 0) {
        albw_win_upd_release_mutex(&mtx);
        albw_win_upd_msg(MB_ICONERROR | MB_OK, "Cannot create staging folder:\n%s", stage_dir);
        return 1;
    }

    AlbwWinHttp wh;
    if (albw_win_http_load(&wh) != 0) {
        albw_upd_fs_rm_rf(stage_dir);
        albw_win_upd_release_mutex(&mtx);
        albw_win_upd_msg(MB_ICONERROR | MB_OK, "Cannot load Windows WinHTTP (winhttp.dll).\nUpdate manually from GitHub.");
        return 1;
    }

    AlbwWinUpdUi ui;
    char init_txt[128];
    snprintf(init_txt, sizeof init_txt, "Downloading %s...", cache.latest_ver);
    albw_win_upd_ui_create(&ui, init_txt);

    char actual_sha[65];
    unsigned long long actual_size = 0;
    if (albw_win_upd_download(&wh, cur_ver, cache.latest_ver, cache.win_zip_url, zip_path,
                              cache.win_zip_size, &ui, actual_sha, &actual_size, err, sizeof err) != 0) {
        albw_win_upd_ui_destroy(&ui);
        albw_upd_fs_rm_rf(stage_dir);
        albw_win_upd_release_mutex(&mtx);
        albw_win_upd_msg(MB_ICONERROR | MB_OK,
                         "Failed to download %s:\n%s\n\nNo game files were changed.",
                         cache.latest_ver, err[0] ? err : "Network error");
        return 1;
    }

    /* 4. Strict SHA-256 verification */
    albw_win_upd_ui_set(&ui, "Verifying SHA-256...");
    if (!albw_upd_streq(actual_sha, expected_sha)) {
        albw_win_upd_ui_destroy(&ui);
        albw_upd_fs_rm_rf(stage_dir);
        albw_win_upd_release_mutex(&mtx);
        albw_win_upd_msg(MB_ICONERROR | MB_OK,
                         "Downloaded archive failed SHA-256 verification.\n"
                         "Expected: %s\nActual:   %s\n\nNo game files were changed.",
                         expected_sha, actual_sha);
        return 1;
    }

    /* 5. Extract (F12: re-hashes exact open FILE* before EOCD/CD) and verify payloads + VERSION (F10) */
    albw_win_upd_ui_set(&ui, "Extracting...");
    if (albw_upd_zip_extract_ex(zip_path, extract_dir, ALBW_UPD_ZIP_MAX_BYTES, expected_sha,
                                albw_win_upd_ui_pump_cb, &ui, err, sizeof err) != ALBW_ZIP_OK ||
        albw_upd_verify_extracted(extract_dir, cache.latest_ver, err, sizeof err) != 0) {
        albw_win_upd_ui_destroy(&ui);
        albw_upd_fs_rm_rf(stage_dir);
        albw_win_upd_release_mutex(&mtx);
        albw_win_upd_msg(MB_ICONERROR | MB_OK,
                         "Failed to unpack or verify %s:\n%s\n\nNo game files were changed.",
                         cache.latest_ver, err[0] ? err : "Invalid archive");
        return 1;
    }

    /* 6. Swap files with backup-<oldver>/ and ALBW.exe -> ALBW.exe.old */
    albw_win_upd_ui_set(&ui, "Installing...");
    AlbwUpdTxn txn;
    if (albw_upd_txn_apply(&txn, exe_dir, extract_dir, cur_ver, err, sizeof err) != 0) {
        albw_win_upd_ui_destroy(&ui);
        albw_win_upd_release_mutex(&mtx);
        if (txn.rollback_failed) {
            /* F1: do NOT delete .update-stage/ or backup-* if rollback failed */
            albw_win_upd_msg(MB_ICONERROR | MB_OK,
                             "Failed to install %s:\n%s\n\n"
                             "Rollback incomplete -- manually copy files from %s/ back into the game folder.",
                             cache.latest_ver, err[0] ? err : "File move error",
                             txn.backup_name[0] ? txn.backup_name : "backup-prev");
        } else {
            albw_upd_fs_rm_rf(stage_dir);
            albw_win_upd_msg(MB_ICONERROR | MB_OK,
                             "Failed to install %s:\n%s\n\nYour previous version has been restored.",
                             cache.latest_ver, err[0] ? err : "File move error");
        }
        return 1;
    }

    /* 7. F2: Positive first-frame boot-ok handshake (60 s budget, 100 ms polling) */
    albw_win_upd_ui_set(&ui, "Starting updated build...");
    char new_exe[MAX_PATH * 2], cmd_copy[4096], status_env[256];
    char boot_token[17], tok_env[64], mrk_env[MAX_PATH * 2 + 32];
    albw_win_upd_gen_nonce(boot_token);
    albw_upd_fs_unlink(boot_marker);

    snprintf(new_exe, sizeof new_exe, "%s/ALBW.exe", exe_dir);
    albw_upd_copy(cmd_copy, sizeof cmd_copy, orig_cmdline && *orig_cmdline ? orig_cmdline : new_exe);
    snprintf(status_env, sizeof status_env, "%s=Updated to %s (backup in %s/)",
             ALBW_UPD_STATUS_ENV, cache.latest_ver, txn.backup_name);
    snprintf(tok_env, sizeof tok_env, "%s=%s", ALBW_UPD_BOOT_TOKEN_ENV, boot_token);
    snprintf(mrk_env, sizeof mrk_env, "%s=%s", ALBW_UPD_BOOT_MARKER_ENV, boot_marker);
    _putenv(status_env);
    _putenv(tok_env);
    _putenv(mrk_env);

    STARTUPINFOA si = {sizeof si};
    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof pi);
    /* F2: start the updated build suspended and put it in a job before it runs, so that on a failed or timed-out
     * boot the whole tree (its reserved-address relaunch and any further descendants, which inherit the job) is
     * ended and releases ALBW.exe / albw before the rollback moves them back. The job deliberately has no
     * JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE: after a good boot the first child may exit 0 through ALBW_RELAUNCH while
     * the relaunched game keeps running, and closing such a job would end the player's game. */
    BOOL launched = CreateProcessA(new_exe, cmd_copy, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &si, &pi);
    DWORD le = launched ? 0 : GetLastError();
    _putenv(ALBW_UPD_STATUS_ENV "=");
    _putenv(ALBW_UPD_BOOT_TOKEN_ENV "=");
    _putenv(ALBW_UPD_BOOT_MARKER_ENV "=");

    if (!launched) {
        albw_win_upd_ui_destroy(&ui);
        char reason[256];
        snprintf(reason, sizeof reason, "Updated ALBW.exe could not start (error %lu).", (unsigned long)le);
        return albw_win_upd_handle_rollback(&txn, exe_dir, stage_dir, trash_dir, cur_ver, orig_cmdline, &mtx, reason);
    }
    HANDLE job = CreateJobObjectA(NULL, NULL);
    if (job && !AssignProcessToJobObject(job, pi.hProcess)) {   /* e.g. a parent job that forbids nesting */
        CloseHandle(job);
        job = NULL;
    }
    if (ResumeThread(pi.hThread) == (DWORD)-1) {
        DWORD re = GetLastError();
        if (job) {
            TerminateJobObject(job, 1);
            CloseHandle(job);
            job = NULL;
        }
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 3000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        albw_win_upd_ui_destroy(&ui);
        char reason[256];
        snprintf(reason, sizeof reason, "Updated ALBW.exe could not start (resume error %lu).", (unsigned long)re);
        return albw_win_upd_handle_rollback(&txn, exe_dir, stage_dir, trash_dir, cur_ver, orig_cmdline, &mtx, reason);
    }
    CloseHandle(pi.hThread);

    ULONGLONG boot_start = GetTickCount64();
    int child_alive = 1, boot_ok = 0, boot_failed = 0;
    DWORD child_code = 0;
    while (GetTickCount64() - boot_start < 60000ull) {
        albw_win_upd_ui_pump(&ui);
        if (albw_upd_token_file_matches(boot_marker, boot_token)) {
            boot_ok = 1;
            break;
        }
        if (child_alive) {
            DWORD wres = WaitForSingleObject(pi.hProcess, 100);
            if (wres == WAIT_OBJECT_0) {
                child_code = 1;
                GetExitCodeProcess(pi.hProcess, &child_code);
                CloseHandle(pi.hProcess);
                pi.hProcess = NULL;
                child_alive = 0;
                if (albw_upd_token_file_matches(boot_marker, boot_token)) {
                    boot_ok = 1;
                    break;
                }
                if (child_code != 0) {
                    boot_failed = 1;
                    break;
                }
                /* child exited 0 without boot-ok (e.g. ALBW_RELAUNCH): keep polling remaining 60 s budget */
            }
        } else {
            /* F2: P2 exited 0 (ALBW_RELAUNCH hands off to a relaunched child inside the job). When the job is
             * already empty, nothing is left that could still write the boot marker: rule now instead of
             * waiting out the rest of the 60 s budget. */
            if (job) {
                JOBOBJECT_BASIC_ACCOUNTING_INFORMATION acct;
                memset(&acct, 0, sizeof acct);
                if (QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &acct, sizeof acct, NULL) &&
                    acct.ActiveProcesses == 0) {
                    if (albw_upd_token_file_matches(boot_marker, boot_token)) {
                        boot_ok = 1;
                    } else {
                        boot_failed = 1;
                        child_code = 1;
                    }
                    break;
                }
            }
            Sleep(100);
        }
    }
    if (!boot_ok && !boot_failed && albw_upd_token_file_matches(boot_marker, boot_token))
        boot_ok = 1;

    if (boot_ok) {
        if (job) {   /* no kill-on-close: closing the handle leaves the updated game running */
            CloseHandle(job);
            job = NULL;
        }
        albw_win_upd_ui_destroy(&ui);
        albw_upd_fs_rm_rf(stage_dir);
        albw_upd_prune_backups(exe_dir, 2);   /* F13a: keep at most 2 newest backup-* folders */
        albw_win_upd_release_mutex(&mtx);
        if (child_alive) {
            DWORD code = 0;
            WaitForSingleObject(pi.hProcess, INFINITE);
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hProcess);
            return (int)code;
        }
        return 0;
    }

    if (job) {
        /* end the whole tree, then wait (up to ~3 s) until no process of it is left holding the game files */
        TerminateJobObject(job, 1);
        if (child_alive) WaitForSingleObject(pi.hProcess, 3000);
        ULONGLONG kill_start = GetTickCount64();
        for (;;) {
            JOBOBJECT_BASIC_ACCOUNTING_INFORMATION acct;
            memset(&acct, 0, sizeof acct);
            if (!QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &acct, sizeof acct, NULL))
                break;
            if (acct.ActiveProcesses == 0 || GetTickCount64() - kill_start >= 3000ull) break;
            Sleep(20);
        }
        CloseHandle(job);
        job = NULL;
        if (child_alive) {
            CloseHandle(pi.hProcess);
            pi.hProcess = NULL;
        }
    } else if (child_alive) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 3000);
        CloseHandle(pi.hProcess);
        pi.hProcess = NULL;
    }
    albw_win_upd_ui_destroy(&ui);

    char reason[256];
    if (boot_failed) {
        snprintf(reason, sizeof reason, "Updated %s exited during startup (code %lu).",
                 cache.latest_ver, (unsigned long)child_code);
    } else {
        snprintf(reason, sizeof reason, "Updated %s did not confirm startup within 60 seconds.",
                 cache.latest_ver);
    }
    return albw_win_upd_handle_rollback(&txn, exe_dir, stage_dir, trash_dir, cur_ver, orig_cmdline, &mtx, reason);
}
#endif /* !ALBW_UPD_HOST_TEST */
