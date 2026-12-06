/* Update notifier, game side (see update_ui.h): reads <config dir>/update.cache that a launcher
 * (windows/update_check.h, packaging/appimage/AppRun) writes, and says when a newer release exists.
 * No network code here, by design.
 *
 * Compiled into the SDL backend through menu.c (#include, guarded, so platform.c may also include it
 * itself before menu.c); a build that compiles it separately defines PLAT_UPDATE_UI_SEPARATE for
 * menu.c. Plain C; on Windows the game program's C library calls go through windows/loader.c's
 * import table, so only functions listed there are used (fopen / fread / stat / time / getenv /
 * snprintf). UPDATE_UI_NO_SDL (tests) leaves SDL out: set an opener with update_ui_set_url_opener. */
#ifndef ALBW_UPDATE_UI_C
#define ALBW_UPDATE_UI_C
#include "update_ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#ifndef UPDATE_UI_NO_SDL
#include <SDL3/SDL.h>
#endif

static struct {
    int inited, enabled, boot_confirmed;
    char cfg_dir[1024];
    char cur_ver[ALBW_UPD_VER_MAX];
    AlbwUpdCache cache;
    int have_cache;
    long long last_poll;                /* time() of the last stat, 0 = never */
    long long last_read;                /* time() of the last read (a re-read every 30 s catches a same-size, same-second rewrite) */
    long long mtime, size;              /* of the cache file when it was read; -1 = none */
    char err[160];
    char status[160];
    int (*open_url)(const char *url);
} g_upd = { .enabled = 1, .mtime = -1, .size = -1 };

#ifndef UPDATE_UI_NO_SDL
static int update_ui_sdl_open(const char *url) { return SDL_OpenURL(url) ? 1 : 0; }
#endif

void update_ui_set_url_opener(int (*fn)(const char *url)) { g_upd.open_url = fn; }
const char *update_ui_last_error(void) { return g_upd.err; }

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

void update_ui_init(const char *cfg_dir, const char *cur_ver) {
    if (cfg_dir && *cfg_dir) {
        snprintf(g_upd.cfg_dir, sizeof g_upd.cfg_dir, "%s", cfg_dir);
    } else {
        const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
        if (x && *x) snprintf(g_upd.cfg_dir, sizeof g_upd.cfg_dir, "%s/albw-port", x);
        else snprintf(g_upd.cfg_dir, sizeof g_upd.cfg_dir, "%s/.config/albw-port", h && *h ? h : ".");
    }
    if (!cur_ver) cur_ver = getenv("ALBW_VERSION");
    albw_upd_copy(g_upd.cur_ver, sizeof g_upd.cur_ver,
                  cur_ver && albw_upd_printable(cur_ver, ALBW_UPD_VER_MAX) ? cur_ver : "");
    if (albw_upd_env_off(getenv("ALBW_NO_UPDATE_CHECK"))) g_upd.enabled = 0;
    albw_upd_cache_clear(&g_upd.cache);
    g_upd.have_cache = 0;
    g_upd.boot_confirmed = 0;
    g_upd.last_poll = g_upd.last_read = 0;
    g_upd.mtime = g_upd.size = -1;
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

/* read the cache file now; 1 if what it says changed */
static int update_ui_reload(long long mtime, long long size) {
    char path[1100], buf[ALBW_UPD_CACHE_MAX + 1];
    AlbwUpdCache c;
    int have = 0;
    snprintf(path, sizeof path, "%s/update.cache", g_upd.cfg_dir);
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
    return changed;
}

int update_ui_poll(void) {
    update_ui_ensure();
    long long now = (long long)time(NULL);
    if (g_upd.last_poll && now >= g_upd.last_poll && now - g_upd.last_poll < UPDATE_UI_POLL_SECONDS) return 0;
    g_upd.last_poll = now ? now : 1;
    char path[1100];
    struct stat st;
    snprintf(path, sizeof path, "%s/update.cache", g_upd.cfg_dir);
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

int update_ui_can_install(void) {
#if defined(ALBW_WINDOWS) || defined(ALBW_UPD_HOST_TEST) || defined(UPDATE_UI_NO_SDL)
    update_ui_ensure();
    if (!g_upd.enabled) return 0;
    const char *can = getenv(ALBW_UPD_CAN_INSTALL_ENV);
    if (!can || can[0] != '1' || can[1] != 0) return 0;
    if (!update_ui_available(NULL, 0)) return 0;
    if (!albw_upd_asset_url_for_tag_ok(g_upd.cache.win_zip_url, g_upd.cache.latest_ver)) return 0;
    if (!albw_upd_sha256_ok(g_upd.cache.win_zip_sha256, NULL)) return 0;
    if (g_upd.cache.win_zip_size == 0 || g_upd.cache.win_zip_size > ALBW_UPD_ZIP_MAX_BYTES) return 0;
    return 1;
#else
    return 0;
#endif
}

/* write "<token>\n" using only already-imported libc (fopen/fwrite/fclose) */
static int update_ui_write_token_file(const char *path, const char *tok) {
    if (!path || !path[0] || !tok || !tok[0] || !albw_upd_printable(tok, 64)) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t len = albw_upd_strlen(tok);
    char line[66];
    for (size_t i = 0; i < len; i++) line[i] = tok[i];
    line[len] = '\n';
    int ok = fwrite(line, 1, len + 1, f) == len + 1;
    if (fclose(f) != 0) ok = 0;
    return ok ? 0 : -1;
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

int update_ui_write_install_request(void) {
    const char *tok = getenv(ALBW_UPD_REQ_TOKEN_ENV);
    const char *path = getenv(ALBW_UPD_REQ_FILE_ENV);
    int rc = update_ui_write_token_file(path, tok);
    if (tok && tok[0]) setenv(ALBW_UPD_REQ_TOKEN_ENV, "", 1);
    if (path && path[0]) setenv(ALBW_UPD_REQ_FILE_ENV, "", 1);
    return rc;
}

const char *update_ui_startup_status(void) {
    update_ui_ensure();
    return g_upd.status;
}

void update_ui_status_text(char *buf, size_t n) {
    char v[ALBW_UPD_VER_MAX + 2];
    update_ui_ensure();
    if (!n) return;
    if (!g_upd.enabled) { snprintf(buf, n, "Updates: not checked (off)"); return; }
    if (update_ui_available(v, sizeof v)) {
        if (update_ui_can_install()) snprintf(buf, n, "Open releases page (%s)", v);
        else snprintf(buf, n, "Update available: %s (Enter: open)", v);
        return;
    }
    if (!g_upd.have_cache || !g_upd.cache.latest_ver[0]) { snprintf(buf, n, "Updates: not checked yet (Enter: releases)"); return; }
    AlbwUpdVer cur;
    if (albw_upd_parse_ver(g_upd.cur_ver, &cur)) {   /* a dev build without a version: just name the latest */
        snprintf(buf, n, "Latest release: %s (Enter: open)", g_upd.cache.latest_ver);
        return;
    }
    snprintf(buf, n, "Up to date (latest %s)", g_upd.cache.latest_ver);
}

int update_ui_banner_text(char *buf, size_t n) {
    char v[ALBW_UPD_VER_MAX + 2];
    if (buf && n) buf[0] = 0;
    if (!update_ui_available(v, sizeof v)) return 0;
    if (buf && n) snprintf(buf, n, "Update available: %s  (Esc > About)", v);
    return 1;
}

int update_ui_open_releases(void) {
    update_ui_ensure();
    g_upd.err[0] = 0;
    const char *url = g_upd.have_cache && g_upd.cache.release_url[0] ? g_upd.cache.release_url : ALBW_UPD_RELEASES_LATEST;
    if (!albw_upd_url_ok(url, ALBW_UPD_REPO_URL)) {
        snprintf(g_upd.err, sizeof g_upd.err, "Refused to open an unexpected address");
        return -1;
    }
    if (!g_upd.open_url || !g_upd.open_url(url)) {
        snprintf(g_upd.err, sizeof g_upd.err, "Cannot open the browser: github.com/spacestate1/albw-native/releases");
        return -2;
    }
    return 0;
}
#endif /* ALBW_UPDATE_UI_C */
