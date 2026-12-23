/* Update notifier (GitHub issue 38; docs/specs/SPEC-update-flow.md).
 *
 * The game never touches the network. A launcher looks for a newer release in the background and
 * leaves what it found in <config dir>/update.cache; the game only reads that file:
 *   - Windows: ALBW.exe (windows/update_check.h, WinHTTP loaded at run time) on a thread of its own,
 *   - Linux AppImage: AppRun (curl or wget) in a detached background job.
 * <config dir> is $XDG_CONFIG_HOME/albw-port, else $HOME/.config/albw-port (portable mode sets
 * XDG_CONFIG_HOME to <data dir>/config, so the cache moves with it).
 *
 * update.cache (text, one key=value per line, LF or CRLF, '#' starts a comment line, at most
 * ALBW_UPD_CACHE_MAX bytes; a longer file is ignored as a whole, a line longer than
 * ALBW_UPD_LINE_MAX is skipped, a value that fails its check is dropped):
 *   last_check_epoch=1764806400   when a launcher last got an answer (seconds since 1970)
 *   etag=W/"0123abcd"             the answer's ETag, sent back as If-None-Match (304: nothing new)
 *   latest_ver=v0.2.29            tag of the newest release (pre-releases and drafts are skipped)
 *   release_url=https://github.com/spacestate1/albw-native/releases/tag/v0.2.29
 *   checked_ver=0.2.28            the version that asked; a different running version asks at once
 *   retry_after_epoch=1764810000  after an error answer (403 / 429 / 5xx): no new request before this
 * A launcher asks on every launch (albw_upd_due: at most once per ALBW_UPD_MIN_INTERVAL, and not during
 * a back-off). It is off with ALBW_NO_UPDATE_CHECK=1 or "update_check 0" (or "off") in layout.cfg
 * (Esc > Support > Auto check for updates). Nothing is sent but the request itself (User-Agent
 * "albw-native/<version>", If-None-Match).
 *
 * update.prefs (written by the game only, same line format, at most ALBW_UPD_PREFS_MAX bytes): the
 * player's dismissal of the title notice, per version:
 *   skip_ver=v0.6.0               Skip this version: no notice while the latest release is <= v0.6.0
 *   later_ver=v0.6.0              Remind me later: no notice for that version ...
 *   later_until=1765086400        ... until then (at most ALBW_UPD_LATER_SECONDS ahead)
 * update.release.json (Linux AppImage only): the last 200 answer's body, written by AppRun, read by the
 * game for the AppImage asset's URL / digest / size (albw_upd_parse_github_json).
 *
 * The first part of this header (ALBW_UPD_*, albw_upd_*) is the shared schema: pure functions with
 * no I/O and no C library calls beyond the basics, `static inline` so a file that includes this
 * header and uses only some of them gets no unused-function warning. windows/update_check.h includes
 * this header for them, so the launcher and the game can never disagree about the file.
 * The second part is the game side (native/platform/update_ui.c). */
#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================ shared schema */

#define ALBW_UPD_MIN_INTERVAL 60               /* seconds: every launch, but not twice a minute (launch loops) */
#define ALBW_UPD_BACKOFF_RATE 3600             /* seconds without a request after 403 / 429 (rate limit) */
#define ALBW_UPD_BACKOFF_ERR 600               /* ... after another error status (5xx, 404, ...) */
#define ALBW_UPD_LATER_SECONDS 86400           /* Remind me later */
#define ALBW_UPD_PREFS_MAX 1024                /* bytes: a bigger update.prefs is ignored */
#define ALBW_UPD_AI_MAX_BYTES (256u * 1024u * 1024u)
#define ALBW_UPD_CACHE_MAX 4096                /* bytes: a bigger update.cache is ignored */
#define ALBW_UPD_LINE_MAX 512                  /* bytes per line, the newline included */
#define ALBW_UPD_VER_MAX 64                    /* version / tag, the terminating 0 included */
#define ALBW_UPD_ETAG_MAX 200
#define ALBW_UPD_URL_MAX 300
#define ALBW_UPD_BODY_MAX (512 * 1024)         /* bytes of the API answer a launcher reads at most */
#define ALBW_UPD_API_HOST "api.github.com"
#define ALBW_UPD_API_PATH "/repos/spacestate1/albw-native/releases/latest"
#define ALBW_UPD_REPO_URL "https://github.com/spacestate1/albw-native/"
#define ALBW_UPD_RELEASES_PREFIX "https://github.com/spacestate1/albw-native/releases/"
#define ALBW_UPD_DOWNLOAD_PREFIX "https://github.com/spacestate1/albw-native/releases/download/"
#define ALBW_UPD_RELEASES_LATEST "https://github.com/spacestate1/albw-native/releases/latest"
#define ALBW_UPD_EXIT_INSTALL 42
#define ALBW_UPD_CAN_INSTALL_ENV "ALBW_CAN_SELF_UPDATE"
#define ALBW_UPD_STATUS_ENV "ALBW_UPDATE_STATUS"
#define ALBW_UPD_BOOT_TOKEN_ENV "ALBW_UPD_BOOT_TOKEN"
#define ALBW_UPD_BOOT_MARKER_ENV "ALBW_UPD_BOOT_MARKER"
#define ALBW_UPD_REQ_TOKEN_ENV "ALBW_UPD_REQ_TOKEN"
#define ALBW_UPD_REQ_FILE_ENV "ALBW_UPD_REQ_FILE"
#define ALBW_UPD_ZIP_MAX_BYTES (256u * 1024u * 1024u)
#define ALBW_UPD_SHA256_LEN 64

typedef struct {
    long long last_check_epoch;               /* 0 = never */
    char etag[ALBW_UPD_ETAG_MAX];
    char latest_ver[ALBW_UPD_VER_MAX];
    char release_url[ALBW_UPD_URL_MAX];
    char checked_ver[ALBW_UPD_VER_MAX];
    char win_zip_url[ALBW_UPD_URL_MAX];
    char win_zip_sha256[ALBW_UPD_SHA256_LEN + 1]; /* 64 lowercase hex digits + NUL */
    unsigned long long win_zip_size;          /* bytes; valid when > 0 && <= ALBW_UPD_ZIP_MAX_BYTES */
    long long retry_after_epoch;              /* 0 = no back-off */
} AlbwUpdCache;

typedef struct {
    char tag[ALBW_UPD_VER_MAX];
    char release_url[ALBW_UPD_URL_MAX];
    int prerelease;
    int draft;
    char win_zip_url[ALBW_UPD_URL_MAX];
    char win_zip_sha256[ALBW_UPD_SHA256_LEN + 1];
    unsigned long long win_zip_size;
    char ai_url[ALBW_UPD_URL_MAX];            /* Linux AppImage asset: ALBW-native-<tag>-x86_64.AppImage */
    char ai_sha256[ALBW_UPD_SHA256_LEN + 1];
    unsigned long long ai_size;
} AlbwUpdRelease;

/* the player's dismissal of the title notice (update.prefs) */
typedef struct {
    char skip_ver[ALBW_UPD_VER_MAX];
    char later_ver[ALBW_UPD_VER_MAX];
    long long later_until;
} AlbwUpdPrefs;

enum { ALBW_UPD_NOTICE_NONE, ALBW_UPD_NOTICE_SHOW, ALBW_UPD_NOTICE_SKIPPED, ALBW_UPD_NOTICE_LATER };
enum { ALBW_UPD_PLAT_NONE, ALBW_UPD_PLAT_WINDOWS, ALBW_UPD_PLAT_APPIMAGE };

/* A parsed version: v?N[.N[.N[.N]]][-prerelease][+build], numbers up to 9 digits. */
typedef struct {
    unsigned long num[4];
    int ncomp;
    char pre[ALBW_UPD_VER_MAX];               /* "" = a release */
} AlbwUpdVer;

static inline size_t albw_upd_strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
static inline int albw_upd_streq(const char *a, const char *b) {
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}
static inline int albw_upd_starts(const char *s, const char *prefix) {
    while (*prefix) if (*s++ != *prefix++) return 0;
    return 1;
}
static inline void albw_upd_copy(char *dst, size_t n, const char *src) {
    size_t k = 0;
    if (!n) return;
    for (; src && src[k] && k + 1 < n; k++) dst[k] = src[k];
    dst[k] = 0;
}
static inline int albw_upd_is_digit(char c) { return c >= '0' && c <= '9'; }
static inline int albw_upd_is_alnum(char c) {
    return albw_upd_is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
/* printable ASCII only (no control characters, no newline, nothing above 0x7E) */
static inline int albw_upd_printable(const char *s, size_t max) {
    size_t n = 0;
    for (; s[n]; n++)
        if ((unsigned char)s[n] < 0x20 || (unsigned char)s[n] > 0x7E || n + 1 >= max) return 0;
    return 1;
}

/* 0 = parsed, -1 = not a version */
static inline int albw_upd_parse_ver(const char *s, AlbwUpdVer *v) {
    size_t len = s ? albw_upd_strlen(s) : 0;
    if (!len || len >= ALBW_UPD_VER_MAX) return -1;
    v->num[0] = v->num[1] = v->num[2] = v->num[3] = 0;
    v->ncomp = 0;
    v->pre[0] = 0;
    if (*s == 'v' || *s == 'V') s++;
    for (;;) {
        int digits = 0;
        unsigned long n = 0;
        if (!albw_upd_is_digit(*s)) return -1;
        if (*s == '0' && albw_upd_is_digit(s[1])) return -1;   /* no leading zeros */
        while (albw_upd_is_digit(*s)) {
            if (++digits > 9) return -1;
            n = n * 10 + (unsigned long)(*s++ - '0');
        }
        if (v->ncomp >= 4) return -1;
        v->num[v->ncomp++] = n;
        if (*s != '.') break;
        s++;
    }
    if (*s == '-') {   /* pre-release: dot-separated identifiers of [0-9A-Za-z-] */
        size_t k = 0;
        s++;
        if (!*s || *s == '.' || *s == '+') return -1;
        while (*s && *s != '+') {
            if (!(albw_upd_is_alnum(*s) || *s == '-' || *s == '.')) return -1;
            if (*s == '.' && (s[1] == '.' || s[1] == 0 || s[1] == '+')) return -1;
            v->pre[k++] = *s++;
        }
        v->pre[k] = 0;
    }
    if (*s == '+') {   /* build metadata: checked, then ignored */
        s++;
        if (!*s) return -1;
        for (; *s; s++) if (!(albw_upd_is_alnum(*s) || *s == '-' || *s == '.')) return -1;
    }
    return *s ? -1 : 0;
}

/* semver precedence of two pre-release strings (both non-empty) */
static inline int albw_upd_cmp_pre(const char *a, const char *b) {
    while (*a || *b) {
        if (!*a) return -1;   /* fewer identifiers: lower */
        if (!*b) return 1;
        const char *ea = a, *eb = b;
        int na = 1, nb = 1;
        while (*ea && *ea != '.') { if (!albw_upd_is_digit(*ea)) na = 0; ea++; }
        while (*eb && *eb != '.') { if (!albw_upd_is_digit(*eb)) nb = 0; eb++; }
        size_t la = (size_t)(ea - a), lb = (size_t)(eb - b);
        int c = 0;
        if (na && nb) {   /* numeric: by value (no leading zeros needed: longer = bigger after zeros) */
            while (la > 1 && *a == '0') a++, la--;
            while (lb > 1 && *b == '0') b++, lb--;
            if (la != lb) c = la < lb ? -1 : 1;
            else for (size_t k = 0; k < la && !c; k++) if (a[k] != b[k]) c = a[k] < b[k] ? -1 : 1;
        } else if (na != nb) {
            c = na ? -1 : 1;   /* numeric identifiers sort below alphanumeric ones */
        } else {
            size_t m = la < lb ? la : lb;
            for (size_t k = 0; k < m && !c; k++) if (a[k] != b[k]) c = (unsigned char)a[k] < (unsigned char)b[k] ? -1 : 1;
            if (!c && la != lb) c = la < lb ? -1 : 1;
        }
        if (c) return c;
        a = *ea ? ea + 1 : ea;
        b = *eb ? eb + 1 : eb;
    }
    return 0;
}

/* -1 a < b, 0 equal, 1 a > b (missing components count as 0; a release is above its pre-releases) */
static inline int albw_upd_cmp_ver(const AlbwUpdVer *a, const AlbwUpdVer *b) {
    for (int i = 0; i < 4; i++)
        if (a->num[i] != b->num[i]) return a->num[i] < b->num[i] ? -1 : 1;
    if (!a->pre[0] || !b->pre[0]) return a->pre[0] ? -1 : b->pre[0] ? 1 : 0;
    return albw_upd_cmp_pre(a->pre, b->pre);
}

/* compare two version strings: 0 and *res = -1 / 0 / 1, or -1 if either does not parse */
static inline int albw_upd_compare(const char *a, const char *b, int *res) {
    AlbwUpdVer va, vb;
    if (albw_upd_parse_ver(a, &va) || albw_upd_parse_ver(b, &vb)) return -1;
    *res = albw_upd_cmp_ver(&va, &vb);
    return 0;
}

/* A URL that may be opened / stored: starts with `prefix` (an https://github.com/... prefix), at most
 * ALBW_UPD_URL_MAX - 1 bytes, and holds only characters that need no quoting in a URL path or
 * query (no spaces, quotes, angle brackets, backslashes, control characters or "..") */
static inline int albw_upd_url_ok(const char *url, const char *prefix) {
    if (!url || !albw_upd_starts(url, prefix)) return 0;
    size_t n = 0;
    for (const char *p = url; *p; p++, n++) {
        char c = *p;
        if (n + 1 >= ALBW_UPD_URL_MAX) return 0;
        if (!(albw_upd_is_alnum(c) || c == '-' || c == '.' || c == '_' || c == '~' || c == '/' || c == '%' ||
              c == '?' || c == '=' || c == '&' || c == '+' || c == '#' || c == ':'))
            return 0;
        if (c == '.' && p[1] == '.') return 0;
    }
    return 1;
}
static inline char albw_upd_ascii_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}
static inline int albw_upd_strieq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b)
        if (albw_upd_ascii_lower(*a++) != albw_upd_ascii_lower(*b++)) return 0;
    return *a == *b;
}
static inline int albw_upd_ends(const char *s, const char *suffix) {
    if (!s || !suffix) return 0;
    size_t ls = albw_upd_strlen(s), lf = albw_upd_strlen(suffix);
    if (ls < lf) return 0;
    return albw_upd_streq(s + ls - lf, suffix);
}
static inline int albw_upd_ends_ci(const char *s, const char *suffix) {
    if (!s || !suffix) return 0;
    size_t ls = albw_upd_strlen(s), lf = albw_upd_strlen(suffix);
    if (ls < lf) return 0;
    return albw_upd_strieq(s + ls - lf, suffix);
}
static inline int albw_upd_release_url_ok(const char *url) { return albw_upd_url_ok(url, ALBW_UPD_RELEASES_PREFIX); }

/* 1 when s is exactly 64 hex digits; when out != NULL (at least 65 bytes), writes lowercase hex + NUL */
static inline int albw_upd_sha256_ok(const char *s, char *out) {
    if (!s) return 0;
    char tmp[ALBW_UPD_SHA256_LEN + 1];
    for (int i = 0; i < ALBW_UPD_SHA256_LEN; i++) {
        char c = s[i];
        if (c >= '0' && c <= '9') tmp[i] = c;
        else if (c >= 'a' && c <= 'f') tmp[i] = c;
        else if (c >= 'A' && c <= 'F') tmp[i] = (char)(c - 'A' + 'a');
        else return 0;
    }
    if (s[ALBW_UPD_SHA256_LEN] != 0) return 0;
    tmp[ALBW_UPD_SHA256_LEN] = 0;
    if (out) for (int i = 0; i <= ALBW_UPD_SHA256_LEN; i++) out[i] = tmp[i];
    return 1;
}

/* strict release asset download URL: https://github.com/spacestate1/albw-native/releases/download/<...> */
static inline int albw_upd_asset_url_ok(const char *url) {
    if (!albw_upd_url_ok(url, ALBW_UPD_DOWNLOAD_PREFIX)) return 0;
    return url[sizeof(ALBW_UPD_DOWNLOAD_PREFIX) - 1] != 0;
}

/* strict release asset URL bound to exact tag segment: .../releases/download/<tag>/<asset> */
static inline int albw_upd_asset_url_for_tag_ok(const char *url, const char *tag) {
    if (!tag || !tag[0] || !albw_upd_asset_url_ok(url)) return 0;
    const char *r = url + sizeof(ALBW_UPD_DOWNLOAD_PREFIX) - 1;
    if (!albw_upd_starts(r, tag)) return 0;
    r += albw_upd_strlen(tag);
    return *r == '/' && r[1] != 0;
}

/* exact Windows release asset filename for <tag>: ALBW-windows-<tag>-experimental.zip or ALBW-windows-<tag>.zip */
static inline int albw_upd_win_asset_name_ok(const char *aname, const char *tag) {
    if (!aname || !tag || !tag[0]) return 0;
    static const char pfx[] = "ALBW-windows-";
    if (!albw_upd_starts(aname, pfx)) return 0;
    const char *r = aname + sizeof(pfx) - 1;
    if (!albw_upd_starts(r, tag)) return 0;
    r += albw_upd_strlen(tag);
    return albw_upd_streq(r, "-experimental.zip") || albw_upd_streq(r, ".zip");
}

/* exact Linux release asset filename for <tag>: ALBW-native-<tag>-x86_64.AppImage (tools/release.sh) */
static inline int albw_upd_appimage_asset_name_ok(const char *aname, const char *tag) {
    if (!aname || !tag || !tag[0]) return 0;
    static const char pfx[] = "ALBW-native-";
    if (!albw_upd_starts(aname, pfx)) return 0;
    const char *r = aname + sizeof(pfx) - 1;
    if (!albw_upd_starts(r, tag)) return 0;
    r += albw_upd_strlen(tag);
    return albw_upd_streq(r, "-x86_64.AppImage");
}

/* strict allowlist for manual HTTPS redirect hops during Windows release zip download */
static inline int albw_upd_cdn_host_ok(const char *host) {
    if (!host || !*host) return 0;
    return albw_upd_strieq(host, "github.com") ||
           albw_upd_strieq(host, "objects.githubusercontent.com") ||
           albw_upd_strieq(host, "release-assets.githubusercontent.com") ||
           albw_upd_strieq(host, "github-releases.githubusercontent.com");
}

/* Windows reserved DOS device names (CON, PRN, AUX, NUL, COM1..COM9, LPT1..LPT9) */
static inline int albw_upd_win_reserved_seg(const char *seg, size_t len) {
    size_t base = 0;
    while (base < len && seg[base] != '.') base++;
    if (base == 3) {
        char a = albw_upd_ascii_lower(seg[0]), b = albw_upd_ascii_lower(seg[1]), c = albw_upd_ascii_lower(seg[2]);
        if ((a == 'c' && b == 'o' && c == 'n') || (a == 'p' && b == 'r' && c == 'n') ||
            (a == 'a' && b == 'u' && c == 'x') || (a == 'n' && b == 'u' && c == 'l'))
            return 1;
    } else if (base == 4) {
        char a = albw_upd_ascii_lower(seg[0]), b = albw_upd_ascii_lower(seg[1]),
             c = albw_upd_ascii_lower(seg[2]), d = seg[3];
        if (d >= '1' && d <= '9' &&
            ((a == 'c' && b == 'o' && c == 'm') || (a == 'l' && b == 'p' && c == 't')))
            return 1;
    }
    return 0;
}

/* strict normalized relative path inside a release ZIP (no leading/trailing '/', no '//', no '\\',
 * no ':' drive letters, no '.' or '..' segments, no control/high-risk chars, no Windows device names) */
static inline int albw_upd_zip_relpath_ok(const char *path) {
    if (!path || !*path) return 0;
    size_t len = albw_upd_strlen(path);
    if (len == 0 || len >= 240) return 0;
    if (path[0] == '/' || path[0] == '\\' || path[len - 1] == '/') return 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)path[i];
        if (c < 0x20 || c > 0x7E) return 0;
        if (c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|' || c == '~') return 0;
    }
    size_t i = 0;
    while (i < len) {
        size_t s = i;
        while (i < len && path[i] != '/') i++;
        size_t sl = i - s;
        if (sl == 0) return 0;                                         /* empty segment ('//') */
        if (sl == 1 && path[s] == '.') return 0;                       /* '.' */
        if (sl == 2 && path[s] == '.' && path[s + 1] == '.') return 0; /* '..' */
        if (path[s + sl - 1] == ' ' || path[s + sl - 1] == '.') return 0; /* Win32 trailing dot/space hazard */
        if (albw_upd_win_reserved_seg(path + s, sl)) return 0;
        if (i < len) i++;   /* skip '/' */
    }
    return 1;
}

/* 1 when a relative path belongs to user data (roms/, albw-data/, albw.log, *.3ds, *.cci, *.state, *.cfg;
 * ASCII case-insensitive) that the updater must NEVER overwrite, extract over, or move into backups */
static inline int albw_upd_is_protected_user_path(const char *path) {
    if (!path || !*path) return 0;
    /* first path segment */
    size_t f = 0;
    while (path[f] && path[f] != '/' && path[f] != '\\') f++;
    if (f > 0 && f < 32) {
        char first[32];
        for (size_t k = 0; k < f; k++) first[k] = path[k];
        first[f] = 0;
        if (albw_upd_strieq(first, "roms") || albw_upd_strieq(first, "albw-data") ||
            albw_upd_strieq(first, "albw.log"))
            return 1;
    }
    /* basename (after last '/' or '\\') */
    const char *base = path;
    for (const char *p = path; *p; p++)
        if (*p == '/' || *p == '\\') base = p + 1;
    if (*base) {
        if (albw_upd_strieq(base, "albw.log")) return 1;
        if (albw_upd_ends_ci(base, ".3ds") || albw_upd_ends_ci(base, ".cci") ||
            albw_upd_ends_ci(base, ".state") || albw_upd_ends_ci(base, ".cfg"))
            return 1;
    }
    return 0;
}

/* a release tag that may be stored and shown: a version string of [0-9A-Za-z.+-] */
static inline int albw_upd_tag_ok(const char *tag) {
    AlbwUpdVer v;
    return tag && albw_upd_printable(tag, ALBW_UPD_VER_MAX) && albw_upd_parse_ver(tag, &v) == 0;
}

static inline void albw_upd_cache_clear(AlbwUpdCache *c) {
    c->last_check_epoch = 0;
    c->etag[0] = c->latest_ver[0] = c->release_url[0] = c->checked_ver[0] = 0;
    c->win_zip_url[0] = c->win_zip_sha256[0] = 0;
    c->win_zip_size = 0;
    c->retry_after_epoch = 0;
}

/* "0".."999999999999" (at most 12 digits) into *t; 0 = ok */
static inline int albw_upd_epoch_parse(const char *val, size_t m, long long *t) {
    long long v = 0;
    if (!m || m > 12) return -1;
    for (size_t j = 0; j < m; j++) {
        if (!albw_upd_is_digit(val[j])) return -1;
        v = v * 10 + (val[j] - '0');
    }
    *t = v;
    return 0;
}
/* a non-negative number as decimal text into out (at least 24 bytes) */
static inline void albw_upd_epoch_text(long long t, char *out) {
    char rev[24];
    int k = 0;
    if (t < 0) t = 0;
    do { rev[k++] = (char)('0' + t % 10); t /= 10; } while (t && k < 20);
    for (int j = 0; j < k; j++) out[j] = rev[k - 1 - j];
    out[k] = 0;
}

/* one "key=value" line (no newline) into the cache; 1 = a known key with a valid value */
static inline int albw_upd_cache_line(AlbwUpdCache *c, const char *line, size_t n) {
    char key[24], val[ALBW_UPD_LINE_MAX];
    size_t k = 0, i = 0;
    while (i < n && (line[i] == ' ' || line[i] == '\t')) i++;
    if (i >= n || line[i] == '#') return 0;
    while (i < n && line[i] != '=' && k + 1 < sizeof key) key[k++] = line[i++];
    key[k] = 0;
    if (i >= n || line[i] != '=') return 0;
    i++;
    size_t m = 0;
    while (i < n && m + 1 < sizeof val) val[m++] = line[i++];
    while (m && (val[m - 1] == ' ' || val[m - 1] == '\t' || val[m - 1] == '\r')) m--;
    val[m] = 0;
    if (!albw_upd_printable(val, sizeof val)) return 0;
    if (albw_upd_streq(key, "last_check_epoch")) {
        long long t = 0;
        if (!m || m > 12) return 0;
        for (size_t j = 0; j < m; j++) {
            if (!albw_upd_is_digit(val[j])) return 0;
            t = t * 10 + (val[j] - '0');
        }
        c->last_check_epoch = t;
        return 1;
    }
    if (albw_upd_streq(key, "retry_after_epoch")) {
        long long t = 0;
        if (albw_upd_epoch_parse(val, m, &t)) return 0;
        c->retry_after_epoch = t;
        return 1;
    }
    if (albw_upd_streq(key, "etag")) {
        if (m >= ALBW_UPD_ETAG_MAX) return 0;
        albw_upd_copy(c->etag, sizeof c->etag, val);
        return 1;
    }
    if (albw_upd_streq(key, "latest_ver")) {
        if (!albw_upd_tag_ok(val)) return 0;
        albw_upd_copy(c->latest_ver, sizeof c->latest_ver, val);
        return 1;
    }
    if (albw_upd_streq(key, "release_url")) {
        if (!albw_upd_release_url_ok(val)) return 0;
        albw_upd_copy(c->release_url, sizeof c->release_url, val);
        return 1;
    }
    if (albw_upd_streq(key, "checked_ver")) {
        if (m >= ALBW_UPD_VER_MAX) return 0;
        albw_upd_copy(c->checked_ver, sizeof c->checked_ver, val);
        return 1;
    }
    if (albw_upd_streq(key, "win_zip_url")) {
        if (!albw_upd_asset_url_ok(val)) return 0;
        albw_upd_copy(c->win_zip_url, sizeof c->win_zip_url, val);
        return 1;
    }
    if (albw_upd_streq(key, "win_zip_sha256")) {
        if (!albw_upd_sha256_ok(val, c->win_zip_sha256)) return 0;
        return 1;
    }
    if (albw_upd_streq(key, "win_zip_size")) {
        unsigned long long sz = 0;
        if (!m || m > 12) return 0;
        for (size_t j = 0; j < m; j++) {
            if (!albw_upd_is_digit(val[j])) return 0;
            sz = sz * 10 + (unsigned long long)(val[j] - '0');
        }
        if (sz == 0 || sz > ALBW_UPD_ZIP_MAX_BYTES) return 0;
        c->win_zip_size = sz;
        return 1;
    }
    return 0;
}

/* the whole file (buf, n bytes) into c (cleared first); returns the number of valid keys, or -1 when
 * the file is too big (c stays cleared) */
static inline int albw_upd_cache_parse(const char *buf, size_t n, AlbwUpdCache *c) {
    albw_upd_cache_clear(c);
    if (n > ALBW_UPD_CACHE_MAX) return -1;
    int good = 0;
    size_t i = 0;
    while (i < n) {
        size_t s = i;
        while (i < n && buf[i] != '\n' && buf[i] != 0) i++;
        size_t len = i - s;
        if (len + 1 <= ALBW_UPD_LINE_MAX) good += albw_upd_cache_line(c, buf + s, len);
        if (i < n) i++;   /* the newline (or a stray NUL) */
    }
    return good;
}

/* the cache as file text into out; returns its length, or -1 if out is too small */
static inline int albw_upd_cache_format(const AlbwUpdCache *c, char *out, size_t n) {
    static const char *const keys[9] = {"last_check_epoch", "etag", "latest_ver", "release_url", "checked_ver",
                                        "win_zip_url", "win_zip_sha256", "win_zip_size", "retry_after_epoch"};
    char num[24], zsz[24], retry[24];
    {
        long long t = c->last_check_epoch < 0 ? 0 : c->last_check_epoch;
        char rev[24];
        int k = 0;
        do { rev[k++] = (char)('0' + t % 10); t /= 10; } while (t && k < 20);
        for (int j = 0; j < k; j++) num[j] = rev[k - 1 - j];
        num[k] = 0;
    }
    zsz[0] = 0;
    if (c->win_zip_size > 0 && c->win_zip_size <= ALBW_UPD_ZIP_MAX_BYTES) {
        unsigned long long s = c->win_zip_size;
        char rev[24];
        int k = 0;
        do { rev[k++] = (char)('0' + s % 10); s /= 10; } while (s && k < 20);
        for (int j = 0; j < k; j++) zsz[j] = rev[k - 1 - j];
        zsz[k] = 0;
    }
    retry[0] = 0;
    if (c->retry_after_epoch > 0) albw_upd_epoch_text(c->retry_after_epoch, retry);
    const char *vals[9] = {num, c->etag, c->latest_ver, c->release_url, c->checked_ver,
                           c->win_zip_url, c->win_zip_sha256, zsz, retry};
    static const char head[] = "# albw-native update check (written by the launcher, read by the game)\n";
    size_t o = 0;
    for (const char *p = head; *p; p++) { if (o + 1 >= n) return -1; out[o++] = *p; }
    for (int i = 0; i < 9; i++) {
        if (i > 0 && !vals[i][0]) continue;   /* empty fields are left out */
        if (!albw_upd_printable(vals[i], ALBW_UPD_LINE_MAX)) continue;
        for (const char *p = keys[i]; *p; p++) { if (o + 1 >= n) return -1; out[o++] = *p; }
        if (o + 1 >= n) return -1;
        out[o++] = '=';
        for (const char *p = vals[i]; *p; p++) { if (o + 1 >= n) return -1; out[o++] = *p; }
        if (o + 1 >= n) return -1;
        out[o++] = '\n';
    }
    out[o] = 0;
    return (int)o;
}

/* should a launcher ask now? On every launch (SPEC-update-flow 5.1): yes when it never asked or
 * another version asked; no during a back-off after an error answer (one further away than the
 * longest back-off is a broken clock and ignored) or within ALBW_UPD_MIN_INTERVAL of the last answer
 * (launch loops); yes otherwise, also when the clock went back. */
static inline int albw_upd_due(const AlbwUpdCache *c, long long now, const char *cur_ver) {
    if (!c->last_check_epoch) return 1;
    if (!albw_upd_streq(c->checked_ver, cur_ver ? cur_ver : "")) return 1;
    if (c->retry_after_epoch > now && c->retry_after_epoch - now <= ALBW_UPD_BACKOFF_RATE) return 0;
    if (now >= c->last_check_epoch && now - c->last_check_epoch < ALBW_UPD_MIN_INTERVAL) return 0;
    return 1;
}
/* send If-None-Match? (only for the version that stored the ETag) */
static inline int albw_upd_use_etag(const AlbwUpdCache *c, const char *cur_ver) {
    return c->etag[0] && albw_upd_streq(c->checked_ver, cur_ver ? cur_ver : "");
}

/* layout.cfg text: 0 = "update_check 0/off", 1 = "update_check 1/on" or no such line (the last line wins;
 * an unrecognised value leaves the one before) */
static inline int albw_upd_cfg_enabled(const char *buf, size_t n) {
    int on = 1;
    size_t i = 0;
    while (i < n) {
        size_t s = i;
        while (i < n && buf[i] != '\n') i++;
        size_t e = i;
        if (i < n) i++;
        while (s < e && (buf[s] == ' ' || buf[s] == '\t')) s++;
        static const char key[] = "update_check";
        size_t k = 0;
        while (key[k] && s + k < e && buf[s + k] == key[k]) k++;
        if (key[k] || s + k >= e || (buf[s + k] != ' ' && buf[s + k] != '\t')) continue;
        s += k;
        while (s < e && (buf[s] == ' ' || buf[s] == '\t')) s++;
        size_t ve = s;
        while (ve < e && buf[ve] != ' ' && buf[ve] != '\t' && buf[ve] != '\r' && buf[ve] != '#') ve++;
        size_t vl = ve - s;
        if ((vl == 1 && buf[s] == '0') || (vl == 3 && buf[s] == 'o' && buf[s + 1] == 'f' && buf[s + 2] == 'f')) on = 0;
        else if ((vl == 1 && buf[s] == '1') || (vl == 2 && buf[s] == 'o' && buf[s + 1] == 'n')) on = 1;
    }
    return on;
}
/* ALBW_NO_UPDATE_CHECK: set, non-empty and not "0" turns the check off */
static inline int albw_upd_env_off(const char *v) { return v && v[0] && !(v[0] == '0' && !v[1]); }

/* ---- minimal JSON reading of the GitHub "latest release" answer: only the top-level object's
 * tag_name, html_url, prerelease and draft are taken (author / assets carry html_url of their own);
 * a string with escapes other than \" \\ \/ or with non-ASCII bytes counts as invalid. */
#define ALBW_UPD_JSON_DEPTH 64
static inline const char *albw_upd_json_ws(const char *p, const char *e) {
    while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
    return p;
}
static inline int albw_upd_hex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
/* p at '"': the string into out (when out), *clean = 0 if it holds anything a value may not;
 * returns the position after the closing quote, NULL on malformed input */
static inline const char *albw_upd_json_str(const char *p, const char *e, char *out, size_t on, int *clean) {
    size_t o = 0;
    int ok = 1;
    if (p >= e || *p != '"') return NULL;
    for (p++; p < e; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '"') {
            if (out && on) out[o < on ? o : on - 1] = 0;
            if (clean) *clean = ok;
            return p + 1;
        }
        if (c < 0x20) return NULL;   /* raw control character: not JSON */
        if (c == '\\') {
            if (++p >= e) return NULL;
            c = (unsigned char)*p;
            if (c == 'u') {
                if (e - p < 5 || !albw_upd_hex(p[1]) || !albw_upd_hex(p[2]) || !albw_upd_hex(p[3]) || !albw_upd_hex(p[4])) return NULL;
                p += 4;
                ok = 0;
                continue;
            }
            if (c == 'b' || c == 'f' || c == 'n' || c == 'r' || c == 't') { ok = 0; continue; }
            if (c != '"' && c != '\\' && c != '/') return NULL;
        } else if (c > 0x7E) {
            ok = 0;
        }
        if (out) {
            if (o + 1 < on) out[o++] = (char)c;
            else ok = 0;   /* too long */
        }
    }
    return NULL;
}
/* skip one value; NULL on malformed input or nesting deeper than ALBW_UPD_JSON_DEPTH */
static inline const char *albw_upd_json_skip(const char *p, const char *e) {
    p = albw_upd_json_ws(p, e);
    if (p >= e) return NULL;
    if (*p == '"') return albw_upd_json_str(p, e, NULL, 0, NULL);
    if (*p == '{' || *p == '[') {
        int depth = 0;
        while (p < e) {
            char c = *p;
            if (c == '"') { p = albw_upd_json_str(p, e, NULL, 0, NULL); if (!p) return NULL; continue; }
            if (c == '{' || c == '[') { if (++depth > ALBW_UPD_JSON_DEPTH) return NULL; }
            else if (c == '}' || c == ']') { if (--depth == 0) return p + 1; }
            p++;
        }
        return NULL;
    }
    const char *s = p;
    while (p < e && (albw_upd_is_alnum(*p) || *p == '+' || *p == '-' || *p == '.')) p++;
    return p > s ? p : NULL;
}
/* inspect the top-level "assets" array in GitHub releases/latest JSON for the Windows zip asset
 * strictly bound to tag_name (name ALBW-windows-<tag>-experimental.zip or ALBW-windows-<tag>.zip,
 * browser_download_url under /releases/download/<tag>/); returns position after ']' or NULL */
static inline const char *albw_upd_json_assets(const char *p, const char *e, const char *tag, AlbwUpdRelease *out) {
    if (p >= e || *p != '[') return NULL;
    p = albw_upd_json_ws(p + 1, e);
    if (p < e && *p == ']') return p + 1;
    int have_match = 0;
    while (p < e) {
        if (*p == '{') {
            char aname[160], aurl[ALBW_UPD_URL_MAX], asha[ALBW_UPD_SHA256_LEN + 1];
            unsigned long long asize = 0;
            int name_ok = 0, url_ok = 0, sha_ok = 0, size_ok = 0;
            aname[0] = aurl[0] = asha[0] = 0;
            p = albw_upd_json_ws(p + 1, e);
            if (p < e && *p == '}') {
                p++;
            } else {
                while (p < e) {
                    char key[32];
                    int kclean = 0;
                    p = albw_upd_json_str(p, e, key, sizeof key, &kclean);
                    if (!p) return NULL;
                    if (!kclean) key[0] = 0;
                    p = albw_upd_json_ws(p, e);
                    if (p >= e || *p != ':') return NULL;
                    p = albw_upd_json_ws(p + 1, e);
                    if (albw_upd_streq(key, "name") && p < e && *p == '"') {
                        int clean = 0;
                        p = albw_upd_json_str(p, e, aname, sizeof aname, &clean);
                        if (!p) return NULL;
                        name_ok = clean;
                    } else if (albw_upd_streq(key, "browser_download_url") && p < e && *p == '"') {
                        int clean = 0;
                        p = albw_upd_json_str(p, e, aurl, sizeof aurl, &clean);
                        if (!p) return NULL;
                        url_ok = clean && albw_upd_asset_url_for_tag_ok(aurl, tag);
                    } else if (albw_upd_streq(key, "digest") && p < e && *p == '"') {
                        char dig[96];
                        int clean = 0;
                        p = albw_upd_json_str(p, e, dig, sizeof dig, &clean);
                        if (!p) return NULL;
                        sha_ok = clean && albw_upd_starts(dig, "sha256:") && albw_upd_sha256_ok(dig + 7, asha);
                    } else if (albw_upd_streq(key, "size") && p < e && albw_upd_is_digit(*p)) {
                        const char *s = p;
                        p = albw_upd_json_skip(p, e);
                        if (!p) return NULL;
                        size_t slen = (size_t)(p - s);
                        if (slen > 0 && slen <= 12) {
                            unsigned long long v = 0;
                            int all_d = 1;
                            for (size_t k = 0; k < slen; k++) {
                                if (!albw_upd_is_digit(s[k])) { all_d = 0; break; }
                                v = v * 10 + (unsigned long long)(s[k] - '0');
                            }
                            if (all_d && v > 0 && v <= ALBW_UPD_ZIP_MAX_BYTES) { asize = v; size_ok = 1; }
                        }
                    } else {
                        p = albw_upd_json_skip(p, e);
                        if (!p) return NULL;
                    }
                    p = albw_upd_json_ws(p, e);
                    if (p >= e) return NULL;
                    if (*p == '}') { p++; break; }
                    if (*p != ',') return NULL;
                    p = albw_upd_json_ws(p + 1, e);
                    if (p >= e || *p == '}') return NULL;   /* trailing comma */
                }
            }
            if (name_ok && albw_upd_appimage_asset_name_ok(aname, tag) && !out->ai_url[0]) {
                out->ai_url[0] = out->ai_sha256[0] = 0;
                out->ai_size = 0;
                if (url_ok) albw_upd_copy(out->ai_url, sizeof out->ai_url, aurl);
                if (sha_ok) albw_upd_copy(out->ai_sha256, sizeof out->ai_sha256, asha);
                if (size_ok && asize <= ALBW_UPD_AI_MAX_BYTES) out->ai_size = asize;
            }
            if (name_ok && albw_upd_win_asset_name_ok(aname, tag)) {
                int no_sep = 1;
                for (const char *q = aname; *q; q++) if (*q == '/' || *q == '\\') { no_sep = 0; break; }
                if (no_sep && (!have_match || (!out->win_zip_sha256[0] && sha_ok))) {
                    have_match = 1;
                    albw_upd_copy(out->win_zip_url, sizeof out->win_zip_url, url_ok ? aurl : "");
                    albw_upd_copy(out->win_zip_sha256, sizeof out->win_zip_sha256, sha_ok ? asha : "");
                    out->win_zip_size = size_ok ? asize : 0;
                }
            }
        } else {
            p = albw_upd_json_skip(p, e);
            if (!p) return NULL;
        }
        p = albw_upd_json_ws(p, e);
        if (p >= e) return NULL;
        if (*p == ']') return p + 1;
        if (*p != ',') return NULL;
        p = albw_upd_json_ws(p + 1, e);
        if (p >= e || *p == ']') return NULL;   /* trailing comma */
    }
    return NULL;
}

/* 0 and the fields when body is one JSON object with a usable tag_name; -1 otherwise.
 * Populates release_url (when valid), prerelease, draft, and Windows release zip metadata from assets[]. */
static inline int albw_upd_parse_github_json(const char *body, size_t n, AlbwUpdRelease *out) {
    if (!body || !out) return -1;
    out->tag[0] = out->release_url[0] = out->win_zip_url[0] = out->win_zip_sha256[0] = 0;
    out->ai_url[0] = out->ai_sha256[0] = 0;
    out->prerelease = out->draft = 0;
    out->win_zip_size = out->ai_size = 0;
    const char *p = body, *e = body + n;
    const char *assets_p = NULL;
    int have_tag = 0;
    p = albw_upd_json_ws(p, e);
    if (p >= e || *p != '{') return -1;
    p = albw_upd_json_ws(p + 1, e);
    if (p < e && *p == '}') return -1;
    while (p < e) {
        char key[32];
        int kclean = 0;
        p = albw_upd_json_str(p, e, key, sizeof key, &kclean);
        if (!p) return -1;
        if (!kclean) key[0] = 0;
        p = albw_upd_json_ws(p, e);
        if (p >= e || *p != ':') return -1;
        p = albw_upd_json_ws(p + 1, e);
        int is_tag = albw_upd_streq(key, "tag_name"), is_url = albw_upd_streq(key, "html_url");
        if ((is_tag || is_url) && p < e && *p == '"') {
            char v[ALBW_UPD_URL_MAX];
            int clean = 0;
            p = albw_upd_json_str(p, e, v, sizeof v, &clean);
            if (!p) return -1;
            if (is_tag && clean && albw_upd_tag_ok(v)) { albw_upd_copy(out->tag, sizeof out->tag, v); have_tag = 1; }
            else if (is_tag) { out->tag[0] = 0; have_tag = 0; }
            if (is_url) albw_upd_copy(out->release_url, sizeof out->release_url, clean && albw_upd_release_url_ok(v) ? v : "");
        } else if (albw_upd_streq(key, "prerelease") || albw_upd_streq(key, "draft")) {
            const char *s = p;
            p = albw_upd_json_skip(p, e);
            if (!p) return -1;
            int t = p - s == 4 && s[0] == 't' && s[1] == 'r' && s[2] == 'u' && s[3] == 'e';
            if (key[0] == 'p') out->prerelease = t;
            else out->draft = t;
        } else if (albw_upd_streq(key, "assets") && p < e && *p == '[') {
            assets_p = p;
            p = albw_upd_json_skip(p, e);
            if (!p) return -1;
        } else {
            p = albw_upd_json_skip(p, e);
            if (!p) return -1;
        }
        p = albw_upd_json_ws(p, e);
        if (p >= e) return -1;
        if (*p == '}') {
            if (!have_tag || !out->tag[0]) return -1;
            if (assets_p && !albw_upd_json_assets(assets_p, e, out->tag, out)) return -1;
            return 0;
        }
        if (*p != ',') return -1;
        p = albw_upd_json_ws(p + 1, e);
    }
    return -1;
}

/* backward-compatible Phase 1 wrapper around albw_upd_parse_github_json */
static inline int albw_upd_json_release(const char *body, size_t n, char *tag, size_t tn, char *url, size_t un,
                                        int *prerelease, int *draft) {
    AlbwUpdRelease rel;
    tag[0] = url[0] = 0;
    *prerelease = *draft = 0;
    if (albw_upd_parse_github_json(body, n, &rel) != 0) return -1;
    albw_upd_copy(tag, tn, rel.tag);
    albw_upd_copy(url, un, rel.release_url);
    *prerelease = rel.prerelease;
    *draft = rel.draft;
    return 0;
}

/* A launcher's answer into the cache (status 0 = no answer: nothing to write, the next launch asks
 * again). Returns 1 if the cache changed and should be written.
 *   304            the release fields stay; the time (and the version that asked) is refreshed
 *   200 + release  latest_ver / release_url / etag / win_zip_* from it
 *   200 otherwise  (pre-release, draft, unreadable) the release fields stay, the ETag is dropped
 *   403 / 429      (rate limit) the fields stay; no request for ALBW_UPD_BACKOFF_RATE seconds
 *   other status   (404, 5xx) the fields stay; no request for ALBW_UPD_BACKOFF_ERR seconds */
static inline int albw_upd_apply_response(AlbwUpdCache *c, int status, const char *etag, const char *body, size_t n,
                                          long long now, const char *cur_ver) {
    if (status <= 0) return 0;
    c->last_check_epoch = now > 0 ? now : 1;
    albw_upd_copy(c->checked_ver, sizeof c->checked_ver,
                  cur_ver && albw_upd_printable(cur_ver, ALBW_UPD_VER_MAX) ? cur_ver : "");
    c->retry_after_epoch = 0;
    if (status == 304) return 1;
    if (status != 200) {
        c->retry_after_epoch = c->last_check_epoch + (status == 403 || status == 429 ? ALBW_UPD_BACKOFF_RATE : ALBW_UPD_BACKOFF_ERR);
        return 1;
    }
    AlbwUpdRelease rel;
    if (body && albw_upd_parse_github_json(body, n, &rel) == 0 && !rel.prerelease && !rel.draft) {
        albw_upd_copy(c->latest_ver, sizeof c->latest_ver, rel.tag);
        albw_upd_copy(c->release_url, sizeof c->release_url, rel.release_url[0] ? rel.release_url : ALBW_UPD_RELEASES_LATEST);
        albw_upd_copy(c->etag, sizeof c->etag,
                      etag && albw_upd_strlen(etag) < ALBW_UPD_ETAG_MAX && albw_upd_printable(etag, ALBW_UPD_ETAG_MAX) ? etag : "");
        albw_upd_copy(c->win_zip_url, sizeof c->win_zip_url, rel.win_zip_url);
        albw_upd_copy(c->win_zip_sha256, sizeof c->win_zip_sha256, rel.win_zip_sha256);
        c->win_zip_size = rel.win_zip_size;
    } else {
        c->etag[0] = 0;
    }
    return 1;
}

/* ---- update.prefs: the player's dismissal of the title notice */
static inline void albw_upd_prefs_clear(AlbwUpdPrefs *p) {
    p->skip_ver[0] = p->later_ver[0] = 0;
    p->later_until = 0;
}
/* the whole file into p (cleared first): the number of valid keys, or -1 when it is too big */
static inline int albw_upd_prefs_parse(const char *buf, size_t n, AlbwUpdPrefs *p) {
    albw_upd_prefs_clear(p);
    if (n > ALBW_UPD_PREFS_MAX) return -1;
    int good = 0;
    size_t i = 0;
    while (i < n) {
        size_t s = i;
        while (i < n && buf[i] != '\n' && buf[i] != 0) i++;
        size_t e = i;
        if (i < n) i++;
        while (s < e && (buf[s] == ' ' || buf[s] == '\t')) s++;
        if (s >= e || buf[s] == '#' || e - s >= ALBW_UPD_LINE_MAX) continue;
        char key[24], val[ALBW_UPD_LINE_MAX];
        size_t k = 0, m = 0, j = s;
        while (j < e && buf[j] != '=' && k + 1 < sizeof key) key[k++] = buf[j++];
        key[k] = 0;
        if (j >= e || buf[j] != '=') continue;
        for (j++; j < e && m + 1 < sizeof val; j++) val[m++] = buf[j];
        while (m && (val[m - 1] == ' ' || val[m - 1] == '\t' || val[m - 1] == '\r')) m--;
        val[m] = 0;
        if (!albw_upd_printable(val, sizeof val)) continue;
        if ((albw_upd_streq(key, "skip_ver") || albw_upd_streq(key, "later_ver")) && albw_upd_tag_ok(val)) {
            albw_upd_copy(key[0] == 's' ? p->skip_ver : p->later_ver, ALBW_UPD_VER_MAX, val);
            good++;
        } else if (albw_upd_streq(key, "later_until") && albw_upd_epoch_parse(val, m, &p->later_until) == 0) {
            good++;
        }
    }
    return good;
}
/* p as file text; its length, or -1 when out is too small */
static inline int albw_upd_prefs_format(const AlbwUpdPrefs *p, char *out, size_t n) {
    static const char head[] = "# albw-native update notice choices (written by the game)\n";
    char until[24];
    until[0] = 0;
    if (p->later_ver[0] && p->later_until > 0) albw_upd_epoch_text(p->later_until, until);
    const char *keys[3] = {"skip_ver", "later_ver", "later_until"};
    const char *vals[3] = {p->skip_ver, until[0] ? p->later_ver : "", until};
    size_t o = 0;
    for (const char *q = head; *q; q++) { if (o + 1 >= n) return -1; out[o++] = *q; }
    for (int i = 0; i < 3; i++) {
        if (!vals[i][0] || !albw_upd_printable(vals[i], ALBW_UPD_VER_MAX)) continue;
        for (const char *q = keys[i]; *q; q++) { if (o + 1 >= n) return -1; out[o++] = *q; }
        if (o + 1 >= n) return -1;
        out[o++] = '=';
        for (const char *q = vals[i]; *q; q++) { if (o + 1 >= n) return -1; out[o++] = *q; }
        if (o + 1 >= n) return -1;
        out[o++] = '\n';
    }
    out[o] = 0;
    return (int)o;
}
/* the title notice for `latest` while `cur` runs (SPEC-update-flow 5.2): NONE (nothing newer, or a dev
 * build whose version does not parse), SKIPPED (latest <= skip_ver), LATER (latest <= later_ver and the
 * snooze has not run out; one further away than ALBW_UPD_LATER_SECONDS is a broken clock), else SHOW */
static inline int albw_upd_notice_state(const char *latest, const char *cur, const AlbwUpdPrefs *p, long long now) {
    int cmp;
    if (!latest || !latest[0] || !cur || albw_upd_compare(latest, cur, &cmp) || cmp <= 0) return ALBW_UPD_NOTICE_NONE;
    if (!p) return ALBW_UPD_NOTICE_SHOW;
    if (p->skip_ver[0] && albw_upd_compare(latest, p->skip_ver, &cmp) == 0 && cmp <= 0) return ALBW_UPD_NOTICE_SKIPPED;
    if (p->later_ver[0] && albw_upd_compare(latest, p->later_ver, &cmp) == 0 && cmp <= 0 && now < p->later_until &&
        p->later_until - now <= ALBW_UPD_LATER_SECONDS)
        return ALBW_UPD_NOTICE_LATER;
    return ALBW_UPD_NOTICE_SHOW;
}

/* ================================================================ game side (update_ui.c) */

/* All of these are cheap and never block on the network: they read update.cache at most every
 * UPDATE_UI_POLL_SECONDS (a stat, and a read when it changed). */
#define UPDATE_UI_POLL_SECONDS 2
/* the title toast's life per launch and version, in drawn frames: 12 s at the game's 60 Hz (SPEC D1). Frames,
 * not seconds, so a slow boot or a loading stall does not use it up before the title shows */
#define ALBW_UPD_TOAST_FRAMES 720

/* Where to look and which version is running. NULLs: the config dir from XDG_CONFIG_HOME / HOME,
 * the version from ALBW_VERSION. Optional: the first poll does it with the NULL defaults. */
void update_ui_init(const char *cfg_dir, const char *cur_ver);
/* the layout.cfg setting (update_check): 0 hides every notice (ALBW_NO_UPDATE_CHECK=1 does too) */
void update_ui_set_enabled(int on);
int update_ui_enabled(void);
/* re-read update.cache when it changed (rate limited); 1 if what update_ui_* report changed */
int update_ui_poll(void);
/* 1 and "v0.2.29" when the cached latest release is newer than the running version */
int update_ui_available(char *ver_buf, size_t n);
/* 1 when the in-app download & install is available: ALBW_CAN_SELF_UPDATE=1 from the launcher and
 * valid asset data for the cached latest release (Windows: win_zip_* in update.cache; AppImage: the
 * asset in update.release.json) */
int update_ui_can_install(void);
/* which installer the launcher has: ALBW_UPD_PLAT_* (default from the build; tests set it) */
void update_ui_set_platform(int plat);
/* tests: the clock (default time()) */
void update_ui_set_clock(long long (*now)(void));
/* ALBW_UPD_NOTICE_* for the cached latest release (0 = NONE when off) */
int update_ui_notice_state(void);
/* Remind me later (24 h) / Skip this version (on = 0: undo) for the cached latest release, written to
 * update.prefs: 0 ok, -1 nothing to dismiss or the file could not be written */
int update_ui_later(void);
int update_ui_skip(int on);
/* the menu opened while the toast was up: no more toast for this version this launch */
void update_ui_toast_end(void);
/* 0 none, 1 good news (green), 2 a failure or rollback (red) for update_ui_startup_status() */
int update_ui_startup_status_kind(void);
/* update_ui_startup_status() for the player: the messages the launchers send are shown in the menu's language, any
 * other as it came. The log keeps the English one. */
void update_ui_startup_text(char *buf, size_t n);
/* positive first-frame boot-ok handshake: writes ALBW_UPD_BOOT_TOKEN to ALBW_UPD_BOOT_MARKER once */
void update_ui_confirm_boot(void);
/* one-shot install request token: writes ALBW_UPD_REQ_TOKEN to ALBW_UPD_REQ_FILE before exit 42; 0 = ok */
int update_ui_write_install_request(void);
/* optional status message passed by the launcher in ALBW_UPDATE_STATUS (e.g. after update or rollback) */
const char *update_ui_startup_status(void);
/* the value of Esc > Support > Update status: "v0.2.29 available (Enter: release notes)",
 * "Up to date (latest 0.2.28)", "Not checked yet (Enter: releases)", ... */
void update_ui_status_text(char *buf, size_t n);
/* the title toast; call once per drawn frame, only while the title screen shows: 1 and "Update v0.2.29 is out
 * - open the menu (Esc / L3) > Support" for the first ALBW_UPD_TOAST_FRAMES calls per launch and version,
 * while the notice state is SHOW; 0 otherwise */
int update_ui_banner_text(char *buf, size_t n);
/* 1 while update_ui_banner_text would still show the toast, without using up a frame of it: the game holds
 * the toast until the top screen shows a picture, and looks at the screen only while this is 1 */
int update_ui_banner_due(void);
/* open the release page (the cached URL, else .../releases/latest) after checking it starts with
 * ALBW_UPD_REPO_URL: 0 opened, -1 refused (bad URL), -2 the system could not open it */
int update_ui_open_releases(void);
const char *update_ui_last_error(void);
/* tests: what opens URLs (default: SDL_OpenURL), 1 = opened */
void update_ui_set_url_opener(int (*fn)(const char *url));

#ifdef __cplusplus
}
#endif
