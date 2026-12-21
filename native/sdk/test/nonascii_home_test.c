/* Folders with names outside ASCII (a user called Zoë, a Japanese データ folder): every file the port keeps lands under
 * the folder it should, with its name byte for byte. Run by tools/run_host_tests.sh in a child with a fresh
 * environment (env -i), HOME = <T>/Zoë/データ, so the folders it names are this child's only:
 *   nonascii_home_test installed <T>   the user's folders under HOME
 *   nonascii_home_test portable <T>    an albw-data folder next to the program (<T>/ゲーム Zoë/albw-data); HOME is
 *                                      left exactly as it was
 * Covers runtime/entry.c albw_portable_dirs (cut out of entry.c, as for state_dir_test), the save folder, a
 * format, the saves' backup at start and at a commit (sdk/fs.c, sdk/save_guard.h), the save-state folder
 * (runtime/state_dir.h) and layout.cfg (platform/layout.c). No ROM needed. It formats and writes saves: unless HOME
 * is <T>/Zoë/データ, no APPIMAGE, ALBW_DATA_DIR, ALBW_SAVE_DIR or XDG folder is set, and the save folder and
 * layout.cfg are under <T>, it ends (1) before writing anything. */
#define _GNU_SOURCE
#include <assert.h>
#include <dirent.h>
#include <ftw.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdlib.h>
#include "../../runtime/runtime.h"
#include "../../runtime/state_dir.h"
#include "../../platform/layout.h"
#include "../save_guard.h"

/* what fs.c's ROM side needs, never reached here */
int albw_arabic, albw_files_lang;
uint8_t *region_archive(const uint8_t *f, size_t n, const uint8_t *r, size_t m, size_t *o) { (void)f; (void)n; (void)r; (void)m; (void)o; return NULL; }
const char *region_archive_check(const uint8_t *f, size_t n) { (void)f; (void)n; return NULL; }
int cfg_language(void) { return 1; }
size_t arabic_archive_count(void) { return 0; }
size_t arabic_archive_size(const char *path) { (void)path; return 0; }
uint8_t *arabic_archive(const char *path, const uint8_t *src, size_t *size) { (void)path; (void)src; (void)size; return NULL; }
bool SDL_ShowSimpleMessageBox(uint32_t flags, const char *title, const char *text, void *window) { (void)flags; (void)title; (void)text; (void)window; return false; }
_Noreturn void runtime_fatal(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    printf("nonascii_home_test: fatal: ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
    exit(1);
}
int32_t func_003C9764(const uint32_t *, uint32_t *, uint32_t, uint32_t, const void *, uint32_t);
int32_t func_003C98E4(const uint32_t *, uint32_t, uint32_t, uint32_t, uint32_t, const void *, uint32_t, void *, uint32_t);
int32_t func_003C9950(const uint32_t *, uint32_t, uint32_t, const void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
const char *albw_save_root(void);

static char g_exe[4096];
const char *albw_exe_path(void) { return g_exe; }
#include "portable_dirs_block.inc"

#define ZOE "Zo\xc3\xab"                                   /* Zoë */
#define DATA "\xe3\x83\x87\xe3\x83\xbc\xe3\x82\xbf"           /* データ */
#define GAME "\xe3\x82\xb2\xe3\x83\xbc\xe3\x83\xa0 " ZOE      /* ゲーム Zoë */

static int fails;
static void expect(const char *what, const char *got, const char *want) {
    if (strcmp(got, want)) { printf("nonascii_home_test: %s: \"%s\", expected \"%s\"\n", what, got, want); fails++; }
}
/* the folder dir holds an entry named exactly name (the bytes readdir gives back) */
static void listed(const char *dir, const char *name) {
    DIR *d = opendir(dir);
    struct dirent *e;
    int found = 0;
    while (d && (e = readdir(d))) found |= strlen(e->d_name) == strlen(name) && !memcmp(e->d_name, name, strlen(name));
    if (d) closedir(d);
    if (!found) { printf("nonascii_home_test: no entry \"%s\" in %s\n", name, dir); fails++; }
}
static void make(SgFile *s, int f, uint8_t seed) {
    memset(s, 0, sizeof *s);
    s->n = f == SG_COMMON ? SG_COMMON_SIZE : SG_SLOT_SIZE;
    memset(s->b, seed, s->n);
    uint32_t sum = f == SG_COMMON ? 0x1FC : 0xDFC;
    if (f == SG_COMMON) { uint32_t v = 4; memcpy(s->b, &v, 4); }
    uint32_t c = sg_crc(s->b, sum);
    memcpy(s->b + sum, &c, 4);
}
/* path is under the folder T (a run by hand with the user's own HOME must never get as far as a write) */
static int under(const char *path, const char *T) {
    size_t n = strlen(T);
    return !strncmp(path, T, n) && path[n] == '/';
}
static int same(const char *dir, int f, uint8_t seed) { SgFile a, b; make(&a, f, seed); sg_read(dir, f, &b); return b.st == SG_GOOD && !memcmp(a.b, b.b, a.n); }

/* every file under T must be under one of the allowed folders */
static const char *g_allow[3];
static int g_files;
static int walk_cb(const char *p, const struct stat *st, int type, struct FTW *f) {
    (void)st; (void)f;
    if (type != FTW_F && type != FTW_SL) return 0;
    g_files++;
    for (int i = 0; i < 3 && g_allow[i]; i++) {
        size_t n = strlen(g_allow[i]);
        if (!strncmp(p, g_allow[i], n) && p[n] == '/') return 0;
    }
    printf("nonascii_home_test: %s is outside the folders it belongs in\n", p);
    fails++;
    return 0;
}
static int count_entries(const char *dir) {
    DIR *d = opendir(dir);
    struct dirent *e;
    int n = 0;
    while (d && (e = readdir(d))) n += strcmp(e->d_name, ".") && strcmp(e->d_name, "..");
    if (d) closedir(d);
    return n;
}

int main(int argc, char **argv) {
    if (argc != 3 || (strcmp(argv[1], "installed") && strcmp(argv[1], "portable"))) {
        fprintf(stderr, "usage: nonascii_home_test installed|portable <T>\n");
        return 2;
    }
    int portable = !strcmp(argv[1], "portable");
    const char *T = argv[2];
    char home[1024], base[1200], want[1400], p[1400];
    snprintf(home, sizeof home, "%s/" ZOE "/" DATA, T);
    /* a mismatch ends the test before anything is written: run by hand with the user's HOME, the format and the
       saves below would replace the user's own saves and layout.cfg (Codex review F1) */
    if (!getenv("HOME") || strcmp(getenv("HOME"), home)) {
        printf("nonascii_home_test: HOME is \"%s\", expected \"%s\": run it as tools/run_host_tests.sh does (env -i)\n",
               getenv("HOME") ? getenv("HOME") : "(unset)", home);
        return 1;
    }
    /* nor anything that moves the folders elsewhere: APPIMAGE (set inside an AppImage's environment) makes portable
       setup take the albw-data folder next to that AppImage, a folder of the user's, and albw_save_root makes its
       folders and writes its test file there before the check below (Codex review R4) */
    if (getenv("XDG_DATA_HOME") || getenv("XDG_CONFIG_HOME") || getenv("XDG_STATE_HOME") || getenv("ALBW_SAVE_DIR") ||
        getenv("ALBW_DATA_DIR") || getenv("APPIMAGE")) {
        printf("nonascii_home_test: run with a fresh environment (env -i)\n");
        return 1;
    }
    listed(T, ZOE);
    snprintf(p, sizeof p, "%s/" ZOE, T);
    listed(p, DATA);
    int home_before = count_entries(home);

    if (portable) {
        snprintf(p, sizeof p, "%s/" GAME, T);
        mkdir(p, 0755);
        snprintf(g_exe, sizeof g_exe, "%s/albw", p);
        snprintf(base, sizeof base, "%s/albw-data", p);
        mkdir(base, 0755);
        albw_portable_dirs();
        snprintf(want, sizeof want, "%s/share", base);
        expect("XDG_DATA_HOME", getenv("XDG_DATA_HOME") ? getenv("XDG_DATA_HOME") : "(unset)", want);
        snprintf(want, sizeof want, "%s/config", base);
        expect("XDG_CONFIG_HOME", getenv("XDG_CONFIG_HOME") ? getenv("XDG_CONFIG_HOME") : "(unset)", want);
        snprintf(want, sizeof want, "%s/share/albw-port/save", base);
    } else {
        snprintf(base, sizeof base, "%s", home);
        snprintf(want, sizeof want, "%s/.local/share/albw-port/save", home);
    }

    /* the save folder: a format, the saves, the backup at start (mount) and at a commit */
    const char *root = albw_save_root();
    if (strcmp(root, want) || !under(root, T)) {   /* the format below must only ever touch the test's own folder */
        printf("nonascii_home_test: save folder \"%s\", expected \"%s\": nothing written\n", root, want);
        return 1;
    }
    uint32_t h[2];
    assert(!func_003C9950(0, 4, 1, "", 1, 512, 1, 4, 3, 5, 1));
    char data[1500];
    snprintf(data, sizeof data, "%s/savedata", root);
    for (int f = 0; f < SG_FILES; f++) { SgFile s; make(&s, f, (uint8_t)(3 + f)); assert(!sg_write(data, f, &s)); }
    assert(!func_003C9764(0, h, 4, 1, "", 1));
    assert(!func_003C98E4(0, 0, h[0], h[1], 0, 0, 0, 0, 0));
    snprintf(p, sizeof p, "%s/backup/latest", root);
    for (int f = 0; f < SG_FILES; f++)
        if (!same(data, f, (uint8_t)(3 + f)) || !same(p, f, (uint8_t)(3 + f))) { printf("nonascii_home_test: save %d not read back from %s\n", f, root); fails++; }

    /* the save-state folder (made at the first save: mkdir here) */
    char sd[1400];
    assert(!ss_state_dir_for(sd, sizeof sd, 0));
    snprintf(want, sizeof want, portable ? "%s/share/albw-port/states" : "%s/.local/share/albw-port/states", base);
    expect("save-state folder", sd, want);

    /* layout.cfg: written (layout_save makes its folder) and read back */
    snprintf(want, sizeof want, portable ? "%s/config/albw-port/layout.cfg" : "%s/.config/albw-port/layout.cfg", base);
    if (strcmp(layout_default_path(), want) || !under(layout_default_path(), base)) {
        printf("nonascii_home_test: layout.cfg \"%s\", expected \"%s\": not written\n", layout_default_path(), want);
        return 1;
    }
    LayoutConfig c, back;
    layout_defaults(&c);
    if (layout_save(&c, layout_default_path()) || layout_load(&back, layout_default_path())) {
        printf("nonascii_home_test: layout.cfg not written and read back at %s\n", layout_default_path());
        fails++;
    }

    /* every file is in the folder it belongs in; in portable mode HOME is as it was (nothing made in it) */
    g_allow[0] = portable ? base : home;
    nftw(T, walk_cb, 16, FTW_PHYS);
    if (g_files < 2 * SG_FILES + 2) { printf("nonascii_home_test: only %d files written\n", g_files); fails++; }
    if (portable && count_entries(home) != home_before) {
        printf("nonascii_home_test: portable mode wrote into HOME (%s)\n", home);
        fails++;
    }
    printf("nonascii_home_test %s: %s (%d files)\n", argv[1], fails ? "FAILED" : "ok", g_files);
    return fails != 0;
}
