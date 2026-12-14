/* Background update check of ALBW.exe (GitHub issue 38, phase 1 & 2). #included by windows/loader.c.
 *
 * On every launch (at most once a minute, longer after an error answer: albw_upd_due) a low-priority thread
 * asks GitHub for the latest release and writes what it learns (tag, release URL, ETag, and Windows
 * zip asset URL / SHA-256 digest / byte size) to <config dir>/update.cache; the game
 * (native/platform/update_ui.c) reads that file, shows a short notice at the title and the update rows in
 * Esc > Support ("Update to vX now" when ALBW_CAN_SELF_UPDATE=1). The game program
 * itself has no network code.
 *
 *   - WinHTTP is loaded at run time from the system folder (LoadLibrary + GetProcAddress): ALBW.exe
 *     keeps no import of it, and a system without it simply never checks.
 *   - HTTPS GET https://api.github.com/repos/spacestate1/albw-native/releases/latest, User-Agent
 *     "albw-native/<version>", If-None-Match with the stored ETag (304: only the time is refreshed),
 *     short timeouts (3 s resolve / connect / send, 4 s receive), at most ALBW_UPD_BODY_MAX bytes.
 *   - Off with ALBW_NO_UPDATE_CHECK=1 or "update_check 0" / "off" in layout.cfg (Esc > Support >
 *     Auto check for updates).
 *   - Every failure is silent (offline, timeout, proxy, odd answer): the game starts as before.
 *   - update.cache is written as update.cache.tmp and moved over the old one (MoveFileEx), so the game
 *     never reads half a file. Its format, the JSON reading and the URL checks are shared with the
 *     game: native/platform/update_ui.h (the albw_upd_* functions).
 *
 * Call it once, in the process that runs the game: after reserve_fixed() (WinHTTP's DLLs must load
 * around the fixed ranges, and a relaunch never reaches it) and after HOME / ALBW_VERSION are set:
 *     albw_win_update_check_start(NULL, vb);   // NULL: the config dir the game will use
 * It returns at once; the thread waits ALBW_WIN_UPDATE_DELAY_MS first so it does not compete with the
 * game's start. The process may end while it runs (ExitProcess ends the thread). */
#pragma once
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../native/platform/update_ui.h"

#ifndef ALBW_WIN_UPDATE_DELAY_MS
#define ALBW_WIN_UPDATE_DELAY_MS 3000
#endif

/* ---- files (forward slashes are fine for every call used here) */

/* the whole file when it has at most max bytes: malloc'd and 0-terminated, *n its size; NULL otherwise */
static char *albw_win_upd_read(const char *path, size_t max, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *buf = (char *)malloc(max + 2);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, max + 1, f);
    fclose(f);
    if (got > max) { free(buf); return NULL; }
    buf[got] = 0;
    *n = got;
    return buf;
}

/* every folder of path (not the last part when it is a file name: is_file) */
static void albw_win_upd_mkdirs(const char *path, int is_file) {
    char d[MAX_PATH * 2];
    size_t len = strlen(path);
    if (len >= sizeof d) return;
    memcpy(d, path, len + 1);
    for (size_t i = 1; i <= len; i++) {
        if (d[i] != '/' && d[i] != '\\' && d[i] != 0) continue;
        if (d[i] == 0 && is_file) break;
        if (i == 2 && d[1] == ':') continue;   /* "C:" */
        char c = d[i];
        d[i] = 0;
        CreateDirectoryA(d, NULL);   /* ERROR_ALREADY_EXISTS is fine */
        d[i] = c;
    }
}

/* the config folder the game will use (native/runtime/entry.c albw_portable_dirs, layout.c):
 * ALBW_DATA_DIR/config, else an "albw-data" folder next to ALBW.exe, else XDG_CONFIG_HOME, else
 * HOME/.config (HOME: set by loader.c from USERPROFILE); + "/albw-port" */
static void albw_win_update_cfg_dir(char *out, size_t n) {
    const char *dd = getenv("ALBW_DATA_DIR"), *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    char exe[MAX_PATH] = "", portable[MAX_PATH * 2] = "";
    if (GetModuleFileNameA(NULL, exe, sizeof exe)) {
        char *sl = strrchr(exe, '\\');
        if (!sl) sl = strrchr(exe, '/');
        if (sl) *sl = 0;
        snprintf(portable, sizeof portable, "%s/albw-data", exe);
    }
    DWORD pa = portable[0] ? GetFileAttributesA(portable) : INVALID_FILE_ATTRIBUTES;
    if (dd && *dd) snprintf(out, n, "%s/config/albw-port", dd);
    else if (pa != INVALID_FILE_ATTRIBUTES && (pa & FILE_ATTRIBUTE_DIRECTORY)) snprintf(out, n, "%s/config/albw-port", portable);
    else if (x && *x) snprintf(out, n, "%s/albw-port", x);
    else if (h && *h) snprintf(out, n, "%s/.config/albw-port", h);
    else if (getenv("USERPROFILE")) snprintf(out, n, "%s/.config/albw-port", getenv("USERPROFILE"));
    else snprintf(out, n, "%s/.config/albw-port", exe[0] ? exe : ".");
    for (char *p = out; *p; p++) if (*p == '\\') *p = '/';
}

/* layout.cfg says update_check 0 / off? (ALBW_LAYOUT_CFG, as layout.c, else <cfg_dir>/layout.cfg) */
static int albw_win_update_cfg_enabled(const char *cfg_dir) {
    char path[MAX_PATH * 2];
    const char *e = getenv("ALBW_LAYOUT_CFG");
    if (e && *e) snprintf(path, sizeof path, "%s", e);
    else snprintf(path, sizeof path, "%s/layout.cfg", cfg_dir);
    size_t n = 0;
    char *buf = albw_win_upd_read(path, 64 * 1024, &n);
    if (!buf) return 1;   /* no layout.cfg yet: the default (on) */
    int on = albw_upd_cfg_enabled(buf, n);
    free(buf);
    return on;
}

static void albw_win_update_cache_load(const char *cfg_dir, AlbwUpdCache *c) {
    char path[MAX_PATH * 2];
    size_t n = 0;
    snprintf(path, sizeof path, "%s/update.cache", cfg_dir);
    char *buf = albw_win_upd_read(path, ALBW_UPD_CACHE_MAX, &n);
    albw_upd_cache_clear(c);
    if (buf) { albw_upd_cache_parse(buf, n, c); free(buf); }
}

/* 0 = written (exclusive temp file, then moved over update.cache) */
static int albw_win_update_cache_save(const char *cfg_dir, const AlbwUpdCache *c) {
    char path[MAX_PATH * 2], tmp[MAX_PATH * 2 + 48], text[ALBW_UPD_CACHE_MAX];
    int len = albw_upd_cache_format(c, text, sizeof text);
    if (len < 0) return -1;
    snprintf(path, sizeof path, "%s/update.cache", cfg_dir);
    albw_win_upd_mkdirs(path, 1);
    static LONG seq;
    DWORD pid = GetCurrentProcessId(), tid = GetCurrentThreadId();
    HANDLE h = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 8; attempt++) {
        LONG s = InterlockedIncrement(&seq);
        snprintf(tmp, sizeof tmp, "%s.%lu.%lu.%ld.tmp", path, (unsigned long)pid, (unsigned long)tid, (long)s);
        h = CreateFileA(tmp, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, NULL);
        if (h != INVALID_HANDLE_VALUE) break;
        if (GetLastError() != ERROR_FILE_EXISTS) return -1;
    }
    if (h == INVALID_HANDLE_VALUE) return -1;
    DWORD written = 0;
    int ok = WriteFile(h, text, (DWORD)len, &written, NULL) && written == (DWORD)len;
    ok = CloseHandle(h) && ok;
    if (!ok || !MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileA(tmp);
        return -1;
    }
    return 0;
}

/* ---- WinHTTP, loaded at run time */

#ifndef LOAD_LIBRARY_SEARCH_SYSTEM32
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800
#endif
#ifndef WINHTTP_OPTION_REDIRECT_POLICY
#define WINHTTP_OPTION_REDIRECT_POLICY 88
#endif
#ifndef WINHTTP_OPTION_REDIRECT_POLICY_NEVER
#define WINHTTP_OPTION_REDIRECT_POLICY_NEVER 0
#endif

typedef HINTERNET(WINAPI *albw_WinHttpOpen_t)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD);
typedef HINTERNET(WINAPI *albw_WinHttpConnect_t)(HINTERNET, LPCWSTR, INTERNET_PORT, DWORD);
typedef HINTERNET(WINAPI *albw_WinHttpOpenRequest_t)(HINTERNET, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR *, DWORD);
typedef BOOL(WINAPI *albw_WinHttpSetOption_t)(HINTERNET, DWORD, LPVOID, DWORD);
typedef BOOL(WINAPI *albw_WinHttpSetTimeouts_t)(HINTERNET, int, int, int, int);
typedef BOOL(WINAPI *albw_WinHttpSendRequest_t)(HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR);
typedef BOOL(WINAPI *albw_WinHttpReceiveResponse_t)(HINTERNET, LPVOID);
typedef BOOL(WINAPI *albw_WinHttpQueryHeaders_t)(HINTERNET, DWORD, LPCWSTR, LPVOID, LPDWORD, LPDWORD);
typedef BOOL(WINAPI *albw_WinHttpQueryDataAvailable_t)(HINTERNET, LPDWORD);
typedef BOOL(WINAPI *albw_WinHttpReadData_t)(HINTERNET, LPVOID, DWORD, LPDWORD);
typedef BOOL(WINAPI *albw_WinHttpCloseHandle_t)(HINTERNET);

typedef struct {
    albw_WinHttpOpen_t Open;
    albw_WinHttpConnect_t Connect;
    albw_WinHttpOpenRequest_t OpenRequest;
    albw_WinHttpSetOption_t SetOption;
    albw_WinHttpSetTimeouts_t SetTimeouts;
    albw_WinHttpSendRequest_t SendRequest;
    albw_WinHttpReceiveResponse_t ReceiveResponse;
    albw_WinHttpQueryHeaders_t QueryHeaders;
    albw_WinHttpQueryDataAvailable_t QueryDataAvailable;
    albw_WinHttpReadData_t ReadData;
    albw_WinHttpCloseHandle_t CloseHandle;
} AlbwWinHttp;

/* winhttp.dll from System32 only (never from ALBW.exe's directory or PATH) */
static int albw_win_http_load(AlbwWinHttp *w) {
    HMODULE m = LoadLibraryExA("winhttp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m && GetLastError() == ERROR_INVALID_PARAMETER) {
        char path[MAX_PATH + 16];
        UINT k = GetSystemDirectoryA(path, MAX_PATH);
        if (k && k < MAX_PATH) {
            snprintf(path + k, sizeof path - k, "\\winhttp.dll");
            m = LoadLibraryExA(path, NULL, 0);
        }
    }
    if (!m) return -1;
#define ALBW_WH(field, name) (w->field = (__typeof__(w->field))(void (*)(void))GetProcAddress(m, name)) != NULL
    if (ALBW_WH(Open, "WinHttpOpen") && ALBW_WH(Connect, "WinHttpConnect") && ALBW_WH(OpenRequest, "WinHttpOpenRequest") &&
        ALBW_WH(SetOption, "WinHttpSetOption") && ALBW_WH(SetTimeouts, "WinHttpSetTimeouts") &&
        ALBW_WH(SendRequest, "WinHttpSendRequest") && ALBW_WH(ReceiveResponse, "WinHttpReceiveResponse") &&
        ALBW_WH(QueryHeaders, "WinHttpQueryHeaders") && ALBW_WH(QueryDataAvailable, "WinHttpQueryDataAvailable") &&
        ALBW_WH(ReadData, "WinHttpReadData") && ALBW_WH(CloseHandle, "WinHttpCloseHandle"))
        return 0;
#undef ALBW_WH
    FreeLibrary(m);
    return -1;
}

/* printable ASCII -> UTF-16 (anything else refused) */
static int albw_win_upd_widen(const char *s, WCHAR *out, size_t n) {
    size_t k = 0;
    for (; s[k]; k++) {
        if (k + 1 >= n || (unsigned char)s[k] < 0x20 || (unsigned char)s[k] > 0x7E) return -1;
        out[k] = (WCHAR)(unsigned char)s[k];
    }
    out[k] = 0;
    return 0;
}

/* One request. Returns the HTTP status (0: no answer); *etag (printable, may be ""), *body (malloc'd,
 * caller frees, only for 200) and *body_n. */
static int albw_win_update_fetch(const AlbwWinHttp *w, const char *cur_ver, const char *if_none_match,
                                 char *etag, size_t etag_n, char **body, size_t *body_n) {
    WCHAR ua[96], hdr[ALBW_UPD_ETAG_MAX + 160], buf_w[ALBW_UPD_ETAG_MAX];
    char ua_a[96], hdr_a[ALBW_UPD_ETAG_MAX + 160];
    int status = 0;
    HINTERNET s = NULL, c = NULL, r = NULL;
    etag[0] = 0;
    *body = NULL;
    *body_n = 0;
    snprintf(ua_a, sizeof ua_a, "albw-native/%s", cur_ver && *cur_ver ? cur_ver : "unknown");
    if (albw_win_upd_widen(ua_a, ua, sizeof ua / sizeof *ua)) albw_win_upd_widen("albw-native/unknown", ua, sizeof ua / sizeof *ua);
    snprintf(hdr_a, sizeof hdr_a, "Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n%s%s%s",
             if_none_match && *if_none_match ? "If-None-Match: " : "", if_none_match && *if_none_match ? if_none_match : "",
             if_none_match && *if_none_match ? "\r\n" : "");
    size_t hk = 0;   /* widen keeping CR LF (albw_win_upd_widen refuses control characters) */
    for (; hdr_a[hk] && hk + 1 < sizeof hdr / sizeof *hdr; hk++) hdr[hk] = (WCHAR)(unsigned char)hdr_a[hk];
    hdr[hk] = 0;
    /* WINHTTP_ACCESS_TYPE_DEFAULT_PROXY: the proxy set with netsh winhttp (no WPAD discovery service) */
    s = w->Open(ua, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) goto done;
    w->SetTimeouts(s, 3000, 3000, 3000, 4000);
    c = w->Connect(s, L"" ALBW_UPD_API_HOST, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!c) goto done;
    r = w->OpenRequest(c, L"GET", L"" ALBW_UPD_API_PATH, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!r) goto done;
    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!w->SetOption(r, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof redir)) goto done;
    if (!w->SendRequest(r, hdr, (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !w->ReceiveResponse(r, NULL)) goto done;
    DWORD code = 0, sz = sizeof code;
    if (!w->QueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz,
                         WINHTTP_NO_HEADER_INDEX))
        goto done;
    sz = sizeof buf_w;
    if (w->QueryHeaders(r, WINHTTP_QUERY_ETAG, WINHTTP_HEADER_NAME_BY_INDEX, buf_w, &sz, WINHTTP_NO_HEADER_INDEX)) {
        size_t k = 0, nw = sz / sizeof(WCHAR);
        int ok = 1;
        for (; k < nw && buf_w[k] && k + 1 < etag_n; k++) {
            if (buf_w[k] < 0x20 || buf_w[k] > 0x7E) ok = 0;
            etag[k] = (char)buf_w[k];
        }
        etag[k] = 0;
        if (!ok || (k < nw && buf_w[k])) etag[0] = 0;   /* odd characters or too long: not kept */
    }
    if (code == 200) {
        size_t cap = 16 * 1024, n = 0;
        char *b = (char *)malloc(cap + 1);
        for (;;) {
            DWORD avail = 0, got = 0;
            if (!b || !w->QueryDataAvailable(r, &avail)) { free(b); b = NULL; break; }
            if (!avail) break;
            if (avail > ALBW_UPD_BODY_MAX - n) { free(b); b = NULL; break; }   /* not a release answer */
            if (avail > cap - n) {
                while (avail > cap - n) cap *= 2;
                char *nb = (char *)realloc(b, cap + 1);
                if (!nb) { free(b); b = NULL; break; }
                b = nb;
            }
            if (!w->ReadData(r, b + n, avail, &got)) { free(b); b = NULL; break; }
            if (!got) break;
            n += got;
        }
        if (!b) goto done;   /* a cut-off answer counts as no answer */
        b[n] = 0;
        *body = b;
        *body_n = n;
    }
    status = (int)code;
done:
    if (r) w->CloseHandle(r);
    if (c) w->CloseHandle(c);
    if (s) w->CloseHandle(s);
    return status;
}

/* ---- the thread */

static struct {
    char cfg_dir[MAX_PATH * 2];
    char ver[ALBW_UPD_VER_MAX];
} g_albw_win_upd;

static DWORD WINAPI albw_win_update_thread(LPVOID unused) {
    (void)unused;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    Sleep(ALBW_WIN_UPDATE_DELAY_MS);
    const char *dir = g_albw_win_upd.cfg_dir, *ver = g_albw_win_upd.ver;
    if (!albw_win_update_cfg_enabled(dir)) return 0;   /* switched off in the game since the start */
    AlbwUpdCache c;
    albw_win_update_cache_load(dir, &c);
    long long now = (long long)time(NULL);
    if (!albw_upd_due(&c, now, ver)) return 0;
    AlbwWinHttp w;
    if (albw_win_http_load(&w)) return 0;
    char etag[ALBW_UPD_ETAG_MAX], *body = NULL;
    size_t body_n = 0;
    int status = albw_win_update_fetch(&w, ver, albw_upd_use_etag(&c, ver) ? c.etag : NULL, etag, sizeof etag, &body, &body_n);
    albw_win_update_cache_load(dir, &c);   /* again: another copy of the game may have written it meanwhile */
    if (albw_upd_apply_response(&c, status, etag, body, body_n, (long long)time(NULL), ver))
        albw_win_update_cache_save(dir, &c);
    free(body);
    /* winhttp.dll stays loaded: unloading it while its worker threads wind down is not worth the risk */
    return 0;
}

/* Start the check (see the top of this file). cfg_dir NULL: albw_win_update_cfg_dir(). cur_ver: the
 * running version (VERSION next to ALBW.exe), may be "" or NULL. Returns 1 if a thread started. */
static int albw_win_update_check_start(const char *cfg_dir, const char *cur_ver) {
    static LONG started;
    if (InterlockedExchange(&started, 1)) return 0;
    if (albw_upd_env_off(getenv("ALBW_NO_UPDATE_CHECK"))) return 0;
    if (cfg_dir && *cfg_dir) snprintf(g_albw_win_upd.cfg_dir, sizeof g_albw_win_upd.cfg_dir, "%s", cfg_dir);
    else albw_win_update_cfg_dir(g_albw_win_upd.cfg_dir, sizeof g_albw_win_upd.cfg_dir);
    albw_upd_copy(g_albw_win_upd.ver, sizeof g_albw_win_upd.ver,
                  cur_ver && albw_upd_printable(cur_ver, ALBW_UPD_VER_MAX) ? cur_ver : "");
    if (!albw_win_update_cfg_enabled(g_albw_win_upd.cfg_dir)) return 0;
    HANDLE t = CreateThread(NULL, 256 << 10, albw_win_update_thread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t) return 0;
    CloseHandle(t);
    return 1;
}
