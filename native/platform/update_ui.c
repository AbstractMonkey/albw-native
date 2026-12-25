/* Update notifier, game side (see update_ui.h, docs/specs/SPEC-update-flow.md): reads
 * <config dir>/update.cache that a launcher (windows/update_check.h, packaging/appimage/albw-update.sh)
 * writes, says when a newer release exists, runs the title toast and keeps the player's dismissal in
 * update.prefs. No network code here, by design.
 *
 * Compiled into the SDL backend through menu.c (#include, guarded, so platform.c may also include it
 * itself before menu.c); a build that compiles it separately defines PLAT_UPDATE_UI_SEPARATE for
 * menu.c. Plain C; on Windows the game program's C library calls go through windows/loader.c's
 * import table, so only functions listed there are used (fopen / fread / fwrite / rename / stat /
 * time / getenv / setenv / malloc / snprintf). UPDATE_UI_NO_SDL (tests) leaves SDL out: set an opener
 * with update_ui_set_url_opener. */
#ifndef ALBW_UPDATE_UI_C
#define ALBW_UPDATE_UI_C
#include "update_ui.h"
#include "menu_lang.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifndef UPDATE_UI_NO_SDL
#include <SDL3/SDL.h>
#endif

/* the installer the launcher of this build has (SPEC-update-flow 5.3 / 5.4); it still needs
 * ALBW_CAN_SELF_UPDATE=1 from that launcher at run time */
#if defined(ALBW_WINDOWS)
#define UPDATE_UI_DEFAULT_PLAT ALBW_UPD_PLAT_WINDOWS
#elif defined(__linux__) && !defined(ALBW_ANDROID) && !defined(__ANDROID__)
#define UPDATE_UI_DEFAULT_PLAT ALBW_UPD_PLAT_APPIMAGE
#else
#define UPDATE_UI_DEFAULT_PLAT ALBW_UPD_PLAT_NONE
#endif

/* bytes for the config folder: as long as the Windows loader allows (ALBW_PATH_MAX, windows/update_check.h: 1040,
 * a long UTF-8 path under ALBW.exe's UTF-8 code page) and a little more; a file path in it gets 64 more */
#define UPD_UI_DIR_MAX 1280
static struct {
    int inited, enabled, boot_confirmed, platform;
    char cfg_dir[UPD_UI_DIR_MAX];
    char cur_ver[ALBW_UPD_VER_MAX];
    AlbwUpdCache cache;
    int have_cache;
    long long last_poll;                /* clock of the last stat, 0 = never */
    long long last_read;                /* clock of the last read (a re-read every 30 s catches a same-size, same-second rewrite) */
    long long mtime, size;              /* of the cache file when it was read; -1 = none */
    AlbwUpdPrefs prefs;                 /* update.prefs */
    AlbwUpdRelease ai;                  /* AppImage asset from update.release.json, for the cached tag */
    int have_ai;
    char toast_ver[ALBW_UPD_VER_MAX];   /* the version the toast ran for this launch */
    int toast_frames;                   /* frames the toast was drawn for (0 = not shown yet) */
    int toast_done;
    int err;                            /* 0 or what update_ui_open_releases returned: update_ui_last_error */
    char status[160];
    int (*open_url)(const char *url);
    long long (*now)(void);
} g_upd = { .enabled = 1, .platform = UPDATE_UI_DEFAULT_PLAT, .mtime = -1, .size = -1 };

#ifndef UPDATE_UI_NO_SDL
static int update_ui_sdl_open(const char *url) { return SDL_OpenURL(url) ? 1 : 0; }
#endif

void update_ui_set_url_opener(int (*fn)(const char *url)) { g_upd.open_url = fn; }
void update_ui_set_platform(int plat) { g_upd.platform = plat; }
void update_ui_set_clock(long long (*now)(void)) { g_upd.now = now; }
const char *update_ui_last_error(void) {
    return !g_upd.err ? "" : g_upd.err == -1 ? TR(NOTE, "Refused to open an unexpected address")
                                             : TR(NOTE, "Cannot open the browser: github.com/spacestate1/albw-native/releases");
}
static long long update_ui_now(void) { return g_upd.now ? g_upd.now() : (long long)time(NULL); }

static void update_ui_capture_status(void) {
    const char *s = getenv(ALBW_UPD_STATUS_ENV);
    size_t k = 0;
    if (s) {
        while (s[k] && k + 1 < sizeof g_upd.status) {
            unsigned char c = (unsigned char)s[k];
            if (c < 0x20 || c > 0x7E) break;
            g_upd.status[k++] = (char)c;
        }
    }
    g_upd.status[k] = 0;
    if (s && s[0]) setenv(ALBW_UPD_STATUS_ENV, "", 1);
}

/* <cfg_dir>/name, at most max bytes: malloc'd and 0-terminated (*n its size), NULL otherwise */
static char *update_ui_read_file(const char *name, size_t max, size_t *n) {
    char path[UPD_UI_DIR_MAX + 64];
    int pl = snprintf(path, sizeof path, "%s/%s", g_upd.cfg_dir, name);
    if (!g_upd.cfg_dir[0] || pl < 0 || (size_t)pl >= sizeof path) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *buf = (char *)malloc(max + 2);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, max + 1, f);   /* one byte more than allowed: a file that grew is refused */
    fclose(f);
    if (got > max) { free(buf); return NULL; }
    buf[got] = 0;
    *n = got;
    return buf;
}

static void update_ui_load_prefs(void) {
    size_t n = 0;
    char *buf = update_ui_read_file("update.prefs", ALBW_UPD_PREFS_MAX, &n);
    albw_upd_prefs_clear(&g_upd.prefs);
    if (buf) { albw_upd_prefs_parse(buf, n, &g_upd.prefs); free(buf); }
}

/* update.prefs from g_upd.prefs (a temporary file, then renamed over it); 0 = written */
static int update_ui_save_prefs(void) {
    char path[UPD_UI_DIR_MAX + 64], tmp[UPD_UI_DIR_MAX + 96], text[ALBW_UPD_PREFS_MAX];
    int len = albw_upd_prefs_format(&g_upd.prefs, text, sizeof text);
    if (len < 0) return -1;
    int pl = snprintf(path, sizeof path, "%s/update.prefs", g_upd.cfg_dir);
    if (!g_upd.cfg_dir[0] || pl < 0 || (size_t)pl >= sizeof path) return -1;
    /* a temp name of this process's own, created with O_EXCL: a file or link already at the name is never
       opened (the layout.c pattern; review C4) */
    static unsigned seq;
    FILE *f = NULL;
    for (int tries = 0; tries < 64 && !f; tries++) {
        if (snprintf(tmp, sizeof tmp, "%s.tmp.%u.%u", path, (unsigned)getpid(), ++seq) >= (int)sizeof tmp) return -1;
        int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL, 0666);
        if (fd < 0) {
            if (errno != EEXIST) return -1;
            continue;
        }
        f = fdopen(fd, "wb");
        if (!f) { close(fd); remove(tmp); return -1; }
    }
    if (!f) return -1;
    int ok = fwrite(text, 1, (size_t)len, f) == (size_t)len;
    if (fclose(f) != 0) ok = 0;
    if (!ok || rename(tmp, path) != 0) { remove(tmp); return -1; }
    return 0;
}

void update_ui_init(const char *cfg_dir, const char *cur_ver) {
    int dl;
    if (cfg_dir && *cfg_dir) {
        dl = snprintf(g_upd.cfg_dir, sizeof g_upd.cfg_dir, "%s", cfg_dir);
    } else {
        const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
        if (x && *x) dl = snprintf(g_upd.cfg_dir, sizeof g_upd.cfg_dir, "%s/albw-port", x);
        else dl = snprintf(g_upd.cfg_dir, sizeof g_upd.cfg_dir, "%s/.config/albw-port", h && *h ? h : ".");
    }
    if (dl < 0 || (size_t)dl >= sizeof g_upd.cfg_dir) g_upd.cfg_dir[0] = 0;   /* too long: no files (not a cut folder) */
    if (!cur_ver) cur_ver = getenv("ALBW_VERSION");
    albw_upd_copy(g_upd.cur_ver, sizeof g_upd.cur_ver,
                  cur_ver && albw_upd_printable(cur_ver, ALBW_UPD_VER_MAX) ? cur_ver : "");
    g_upd.enabled = !albw_upd_env_off(getenv("ALBW_NO_UPDATE_CHECK"));
    albw_upd_cache_clear(&g_upd.cache);
    g_upd.have_cache = g_upd.have_ai = 0;
    g_upd.boot_confirmed = 0;
    g_upd.last_poll = g_upd.last_read = 0;
    g_upd.mtime = g_upd.size = -1;
    g_upd.toast_ver[0] = 0;
    g_upd.toast_frames = 0;
    g_upd.toast_done = 0;
    update_ui_load_prefs();
    update_ui_capture_status();
#ifndef UPDATE_UI_NO_SDL
    if (!g_upd.open_url) g_upd.open_url = update_ui_sdl_open;
#endif
    g_upd.inited = 1;
}
static void update_ui_ensure(void) { if (!g_upd.inited) update_ui_init(NULL, NULL); }

void update_ui_set_enabled(int on) {
    update_ui_ensure();
    g_upd.enabled = on && !albw_upd_env_off(getenv("ALBW_NO_UPDATE_CHECK"));
}
int update_ui_enabled(void) { update_ui_ensure(); return g_upd.enabled; }

/* the AppImage asset of the cached latest release, from update.release.json (SPEC 5.4.2) */
static void update_ui_load_release_json(void) {
    g_upd.have_ai = 0;
    if (g_upd.platform != ALBW_UPD_PLAT_APPIMAGE || !g_upd.have_cache || !g_upd.cache.latest_ver[0]) return;
    size_t n = 0;
    char *buf = update_ui_read_file("update.release.json", ALBW_UPD_BODY_MAX, &n);
    if (!buf) return;
    AlbwUpdRelease r;
    if (albw_upd_parse_github_json(buf, n, &r) == 0 && !r.prerelease && !r.draft &&
        albw_upd_streq(r.tag, g_upd.cache.latest_ver) && albw_upd_asset_url_for_tag_ok(r.ai_url, r.tag) &&
        albw_upd_appimage_asset_name_ok(r.ai_url + albw_upd_strlen(ALBW_UPD_DOWNLOAD_PREFIX) + albw_upd_strlen(r.tag) + 1, r.tag) &&
        albw_upd_sha256_ok(r.ai_sha256, NULL) && r.ai_size > 0 && r.ai_size <= ALBW_UPD_AI_MAX_BYTES) {
        g_upd.ai = r;
        g_upd.have_ai = 1;
    }
    free(buf);
}

/* read the cache file now; 1 if what it says changed */
static int update_ui_reload(long long mtime, long long size) {
    char path[UPD_UI_DIR_MAX + 64], buf[ALBW_UPD_CACHE_MAX + 1];
    AlbwUpdCache c;
    int have = 0;
    snprintf(path, sizeof path, "%s/update.cache", g_upd.cfg_dir);
    if (!g_upd.cfg_dir[0]) path[0] = 0;   /* no folder: no file */
    albw_upd_cache_clear(&c);
    if (size >= 0 && size <= ALBW_UPD_CACHE_MAX) {
        FILE *f = fopen(path, "rb");
        if (f) {
            size_t n = fread(buf, 1, sizeof buf, f);   /* one byte more than allowed: a file that grew is refused */
            fclose(f);
            have = albw_upd_cache_parse(buf, n, &c) > 0;
        }
    }
    g_upd.mtime = mtime;
    g_upd.size = size;
    int changed = have != g_upd.have_cache || !albw_upd_streq(c.latest_ver, g_upd.cache.latest_ver) ||
                  !albw_upd_streq(c.release_url, g_upd.cache.release_url) || c.last_check_epoch != g_upd.cache.last_check_epoch ||
                  !albw_upd_streq(c.win_zip_url, g_upd.cache.win_zip_url) ||
                  !albw_upd_streq(c.win_zip_sha256, g_upd.cache.win_zip_sha256) || c.win_zip_size != g_upd.cache.win_zip_size;
    g_upd.cache = c;
    g_upd.have_cache = have;
    if (changed) update_ui_load_release_json();
    return changed;
}

int update_ui_poll(void) {
    update_ui_ensure();
    long long now = update_ui_now();
    if (g_upd.last_poll && now >= g_upd.last_poll && now - g_upd.last_poll < UPDATE_UI_POLL_SECONDS) return 0;
    g_upd.last_poll = now ? now : 1;
    char path[UPD_UI_DIR_MAX + 64];
    struct stat st;
    snprintf(path, sizeof path, "%s/update.cache", g_upd.cfg_dir);
    if (!g_upd.cfg_dir[0]) path[0] = 0;   /* no folder: no file */
    long long mtime = -1, size = -1;
    if (stat(path, &st) == 0) { mtime = (long long)st.st_mtime; size = (long long)st.st_size; }
    if (mtime == g_upd.mtime && size == g_upd.size && g_upd.last_read && now >= g_upd.last_read && now - g_upd.last_read < 30) return 0;
    g_upd.last_read = g_upd.last_poll;
    return update_ui_reload(mtime, size);
}

int update_ui_available(char *ver_buf, size_t n) {
    update_ui_ensure();
    if (ver_buf && n) ver_buf[0] = 0;
    if (!g_upd.enabled || !g_upd.have_cache || !g_upd.cache.latest_ver[0]) return 0;
    int cmp;
    if (albw_upd_compare(g_upd.cache.latest_ver, g_upd.cur_ver, &cmp) || cmp <= 0) return 0;
    if (ver_buf && n) {
        const char *v = g_upd.cache.latest_ver;
        snprintf(ver_buf, n, "%s%s", v[0] == 'v' || v[0] == 'V' ? "" : "v", v);
    }
    return 1;
}

int update_ui_notice_state(void) {
    update_ui_ensure();
    if (!g_upd.enabled || !g_upd.have_cache) return ALBW_UPD_NOTICE_NONE;
    return albw_upd_notice_state(g_upd.cache.latest_ver, g_upd.cur_ver, &g_upd.prefs, update_ui_now());
}

int update_ui_later(void) {
    update_ui_ensure();
    if (update_ui_notice_state() == ALBW_UPD_NOTICE_NONE) return -1;
    AlbwUpdPrefs old = g_upd.prefs;
    albw_upd_copy(g_upd.prefs.later_ver, sizeof g_upd.prefs.later_ver, g_upd.cache.latest_ver);
    g_upd.prefs.later_until = update_ui_now() + ALBW_UPD_LATER_SECONDS;
    if (update_ui_save_prefs()) { g_upd.prefs = old; return -1; }
    return 0;
}

int update_ui_skip(int on) {
    update_ui_ensure();
    AlbwUpdPrefs old = g_upd.prefs;
    if (on) {
        if (update_ui_notice_state() == ALBW_UPD_NOTICE_NONE) return -1;
        albw_upd_copy(g_upd.prefs.skip_ver, sizeof g_upd.prefs.skip_ver, g_upd.cache.latest_ver);
    } else {
        g_upd.prefs.skip_ver[0] = 0;
    }
    if (update_ui_save_prefs()) { g_upd.prefs = old; return -1; }
    return 0;
}

void update_ui_toast_end(void) {
    update_ui_ensure();
    if (g_upd.toast_frames) g_upd.toast_done = 1;
}

int update_ui_can_install(void) {
    update_ui_ensure();
    if (!g_upd.enabled || g_upd.platform == ALBW_UPD_PLAT_NONE) return 0;
    const char *can = getenv(ALBW_UPD_CAN_INSTALL_ENV);
    if (!can || can[0] != '1' || can[1] != 0) return 0;
    if (!update_ui_available(NULL, 0)) return 0;
    if (g_upd.platform == ALBW_UPD_PLAT_APPIMAGE)
        return g_upd.have_ai && albw_upd_streq(g_upd.ai.tag, g_upd.cache.latest_ver);
    if (!albw_upd_asset_url_for_tag_ok(g_upd.cache.win_zip_url, g_upd.cache.latest_ver)) return 0;
    if (!albw_upd_sha256_ok(g_upd.cache.win_zip_sha256, NULL)) return 0;
    if (g_upd.cache.win_zip_size == 0 || g_upd.cache.win_zip_size > ALBW_UPD_ZIP_MAX_BYTES) return 0;
    return 1;
}

/* write text (printable lines) using only already-imported libc (fopen/fwrite/fclose) */
static int update_ui_write_text_file(const char *path, const char *text) {
    if (!path || !path[0] || !text || !text[0]) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t len = albw_upd_strlen(text);
    int ok = fwrite(text, 1, len, f) == len;
    if (fclose(f) != 0) ok = 0;
    return ok ? 0 : -1;
}
/* write "<token>\n" */
static int update_ui_write_token_file(const char *path, const char *tok) {
    if (!tok || !tok[0] || !albw_upd_printable(tok, 64)) return -1;
    char line[66];
    snprintf(line, sizeof line, "%s\n", tok);
    return update_ui_write_text_file(path, line);
}

void update_ui_confirm_boot(void) {
    if (g_upd.boot_confirmed) return;
    g_upd.boot_confirmed = 1;
    const char *tok = getenv(ALBW_UPD_BOOT_TOKEN_ENV);
    const char *path = getenv(ALBW_UPD_BOOT_MARKER_ENV);
    if (tok && tok[0] && path && path[0])
        (void)update_ui_write_token_file(path, tok);
    if (tok && tok[0]) setenv(ALBW_UPD_BOOT_TOKEN_ENV, "", 1);
    if (path && path[0]) setenv(ALBW_UPD_BOOT_MARKER_ENV, "", 1);
}

/* the request for the launcher. Windows: "<token>\n" (loader.c compares the whole file). AppImage: the
 * token line, then ver= / sha256= / size= of the asset the player confirmed (AppRun checks them, builds
 * the download URL itself, and installs only a strictly newer version: SPEC 5.4.4) */
int update_ui_write_install_request(void) {
    const char *tok = getenv(ALBW_UPD_REQ_TOKEN_ENV);
    const char *path = getenv(ALBW_UPD_REQ_FILE_ENV);
    int rc;
    if (g_upd.platform == ALBW_UPD_PLAT_APPIMAGE) {
        char text[256];
        rc = -1;
        if (tok && tok[0] && albw_upd_printable(tok, 64) && g_upd.have_ai) {
            snprintf(text, sizeof text, "%s\nver=%s\nsha256=%s\nsize=%llu\n", tok, g_upd.ai.tag, g_upd.ai.ai_sha256,
                     g_upd.ai.ai_size);
            rc = update_ui_write_text_file(path, text);
        }
    } else {
        rc = update_ui_write_token_file(path, tok);
    }
    if (tok && tok[0]) setenv(ALBW_UPD_REQ_TOKEN_ENV, "", 1);
    if (path && path[0]) setenv(ALBW_UPD_REQ_FILE_ENV, "", 1);
    return rc;
}

const char *update_ui_startup_status(void) {
    update_ui_ensure();
    return g_upd.status;
}
int update_ui_startup_status_kind(void) {
    update_ui_ensure();
    const char *s = g_upd.status;
    if (!s[0]) return 0;
    return albw_upd_starts(s, "Updated to ") ? 1 : 2;
}

/* s written with fmt: each %s stands for one word (no space, no closing bracket), copied to v */
static int update_ui_match(const char *s, const char *fmt, char v[2][80]) {
    for (int k = 0; *fmt; fmt++) {
        if (fmt[0] != '%' || fmt[1] != 's') {
            if (*s++ != *fmt) return 0;
            continue;
        }
        size_t n = 0;
        while (*s && *s != ' ' && *s != ')' && n + 1 < sizeof v[0]) v[k][n++] = *s++;
        v[k++][n] = 0;
        if (!n) return 0;
        fmt++;
    }
    return !*s;
}

void update_ui_startup_text(char *buf, size_t n) {
    /* as windows/update_install.h, packaging/appimage/albw-update.sh and AppRun write them */
    static const char *const STARTUP_TEXTS[] = {
        /* TR: the game was updated; %s is the new version, e.g. "v0.8.0", the second %s the folder with the old one,
         * e.g. "backup-0.7.0/" */
        NF_(TOAST, "Updated to %s (backup in %s)"),
        /* TR: the game was updated; %s is the new version, e.g. "v0.8.0" */
        NF_(TOAST, "Updated to %s"),
        /* TR: the update did not work and the old version is back; %s is that version, e.g. "v0.7.0" */
        NF_(TOAST, "Rolled back to %s"),
        /* TR: %s is the new version, which did not start, e.g. "v0.8.0"; the second %s the old one, which runs now,
         * e.g. "v0.7.0" */
        NF_(TOAST, "Update to %s failed to start - went back to %s"),
    };
    const char *s = update_ui_startup_status();
    char v[2][80];
    for (size_t i = 0; i < sizeof STARTUP_TEXTS / sizeof *STARTUP_TEXTS; i++) {
        v[1][0] = 0;
        if (!update_ui_match(s, STARTUP_TEXTS[i], v)) continue;
        ui_fmt(buf, n, TRFV(STARTUP_TEXTS[i]), v[0], v[1]);
        return;
    }
    ui_fmt(buf, n, "%s", s);
}

void update_ui_status_text(char *buf, size_t n) {
    char v[ALBW_UPD_VER_MAX + 2];
    update_ui_ensure();
    if (!n) return;
    if (!g_upd.enabled) {
        /* TR: beside "Update status": the game did not look for an update, because "Auto check for updates" is off */
        ui_fmt(buf, n, "%s", TR(VALUE, "Not checked (off)"));
        return;
    }
    if (update_ui_available(v, sizeof v)) {
        /* TR: beside "Update status": a new version can be had; %s is the version, e.g. "v0.8.0" */
        ui_fmt(buf, n, TRF(VALUE, "%s available"), v);
        return;
    }
    if (!g_upd.have_cache || !g_upd.cache.latest_ver[0]) {
        /* TR: beside "Update status": the game has not looked for an update yet */
        ui_fmt(buf, n, "%s", TR(VALUE, "Not checked yet"));
        return;
    }
    AlbwUpdVer cur;
    if (albw_upd_parse_ver(g_upd.cur_ver, &cur)) {   /* a dev build without a version: just name the latest */
        /* TR: beside "Update status": %s is the newest version there is, e.g. "v0.8.0" */
        ui_fmt(buf, n, TRF(VALUE, "Latest: %s"), g_upd.cache.latest_ver);
        return;
    }
    /* TR: beside "Update status": no newer version than the one that runs; %s is the newest one, e.g. "v0.8.0" */
    ui_fmt(buf, n, TRF(VALUE, "Up to date (%s)"), g_upd.cache.latest_ver);
}

int update_ui_banner_due(void) {
    if (update_ui_notice_state() != ALBW_UPD_NOTICE_SHOW || !update_ui_available(NULL, 0)) return 0;
    if (!albw_upd_streq(g_upd.toast_ver, g_upd.cache.latest_ver)) return 1;   /* a (newer) version: its own toast */
    return !g_upd.toast_done && g_upd.toast_frames < ALBW_UPD_TOAST_FRAMES;
}

int update_ui_banner_text(char *buf, size_t n) {
    char v[ALBW_UPD_VER_MAX + 2];
    if (buf && n) buf[0] = 0;
    if (update_ui_notice_state() != ALBW_UPD_NOTICE_SHOW || !update_ui_available(v, sizeof v)) return 0;
    if (!albw_upd_streq(g_upd.toast_ver, g_upd.cache.latest_ver)) {   /* a (newer) version: a toast of its own */
        albw_upd_copy(g_upd.toast_ver, sizeof g_upd.toast_ver, g_upd.cache.latest_ver);
        g_upd.toast_frames = 0;
        g_upd.toast_done = 0;
    }
    if (g_upd.toast_done) return 0;
    if (g_upd.toast_frames >= ALBW_UPD_TOAST_FRAMES) {
        g_upd.toast_done = 1;
        return 0;
    }
    g_upd.toast_frames++;
    /* TR: a new version can be had: open the menu, section Support. L3 is a press of the left stick; %s is the
     * version, e.g. "v0.8.0" */
    if (buf && n) ui_fmt(buf, n, TRF(CARD, "Update %s is out - open the menu (Esc / L3) > Support"), v);
    return 1;
}

int update_ui_open_releases(void) {
    update_ui_ensure();
    const char *url = g_upd.have_cache && g_upd.cache.release_url[0] ? g_upd.cache.release_url : ALBW_UPD_RELEASES_LATEST;
    if (!albw_upd_url_ok(url, ALBW_UPD_REPO_URL)) g_upd.err = -1;
    else g_upd.err = g_upd.open_url && g_upd.open_url(url) ? 0 : -2;
    return g_upd.err;
}
#endif /* ALBW_UPDATE_UI_C */
