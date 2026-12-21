/* windows/loader.c win_data_paths (the ALBW_DATAPATHS_BLOCK, extracted by tools/run_host_tests.sh): where ALBW.exe
 * keeps its own files. In portable mode (ALBW_DATA_DIR, or an albw-data folder next to ALBW.exe, as the game's
 * native/runtime/entry.c albw_portable_dirs decides it) the remembered game file (rom_path) and albw.log are inside
 * that folder, and the XDG variables the loader sets are the ones the game sets; otherwise rom_path is where
 * native/sdk/fs.c reads and forgets it (XDG_CONFIG_HOME, else HOME/.config). */
#include <stdio.h>
#include <string.h>

#define ALBW_PATH_MAX 1040
static int fails;
#include "loader_datapaths_block.inc"

static const char *g_dir;   /* the one folder fake_is_dir knows */
static int fake_is_dir(const char *p) { return g_dir && !strcmp(p, g_dir); }
static void expect(const char *what, const char *got, const char *want) {
    if (strcmp(got, want)) { printf("FAIL %s: \"%s\", want \"%s\"\n", what, got, want); fails++; }
}
static void inside(const char *what, const char *path, const char *base) {
    size_t n = strlen(base);
    if (!*path || strncmp(path, base, n) || path[n] != '/') { printf("FAIL %s: \"%s\" is not inside \"%s\"\n", what, path, base); fails++; }
}
/* portable mode with base: every file inside it, and the game's own XDG values (entry.c albw_portable_dirs) */
static void portable(const char *what, const WinDataPaths *p, const char *base) {
    char want[3][ALBW_PATH_MAX + 32], w[ALBW_PATH_MAX + 64];
    snprintf(want[0], sizeof want[0], "XDG_DATA_HOME=%s/share", base);
    snprintf(want[1], sizeof want[1], "XDG_CONFIG_HOME=%s/config", base);
    snprintf(want[2], sizeof want[2], "XDG_STATE_HOME=%s/state", base);
    if (!p->portable) { printf("FAIL %s: not portable\n", what); fails++; }
    expect(what, p->base, base);
    for (int i = 0; i < 3; i++) expect(what, p->env[i], want[i]);
    snprintf(w, sizeof w, "%s/config/albw-port/rom_path", base);   /* fs.c: XDG_CONFIG_HOME/albw-port/rom_path */
    expect(what, p->rom_cfg, w);
    snprintf(w, sizeof w, "%s/state/albw-port", base);              /* as the AppImage's portable log */
    expect(what, p->log_dir, w);
    inside(what, p->rom_cfg, base);
    inside(what, p->log_dir, base);
}

int main(void) {
    WinDataPaths p;
    const char *exe = "C:/Games/Zo\xc3\xab/ALBW", *home = "C:/Users/\xe3\x83\x87\xe3\x83\xbc\xe3\x82\xbf";

    /* ALBW_DATA_DIR (a launcher such as RecompLauncher): the folder named, made if missing; wins over XDG_CONFIG_HOME */
    g_dir = NULL;
    if (win_data_paths(&p, "D:/Saves/\xe3\x83\x87\xe3\x83\xbc\xe3\x82\xbf", exe, fake_is_dir, "C:/xdg", home)) { printf("FAIL ALBW_DATA_DIR: -1\n"); fails++; }
    portable("ALBW_DATA_DIR", &p, "D:/Saves/\xe3\x83\x87\xe3\x83\xbc\xe3\x82\xbf");

    /* an albw-data folder next to ALBW.exe */
    g_dir = "C:/Games/Zo\xc3\xab/ALBW/albw-data";
    if (win_data_paths(&p, "", exe, fake_is_dir, NULL, home)) { printf("FAIL albw-data: -1\n"); fails++; }
    portable("albw-data folder", &p, g_dir);
    if (win_data_paths(&p, NULL, exe, fake_is_dir, "C:/xdg", home)) { printf("FAIL albw-data, XDG_CONFIG_HOME: -1\n"); fails++; }
    portable("albw-data folder, XDG_CONFIG_HOME set", &p, g_dir);

    /* no folder: the user's folders, rom_path where fs.c reads it, the log next to ALBW.exe (log_dir empty) */
    g_dir = NULL;
    if (win_data_paths(&p, NULL, exe, fake_is_dir, NULL, home)) { printf("FAIL installed: -1\n"); fails++; }
    if (p.portable) { printf("FAIL installed: portable\n"); fails++; }
    expect("installed, rom_path", p.rom_cfg, "C:/Users/\xe3\x83\x87\xe3\x83\xbc\xe3\x82\xbf/.config/albw-port/rom_path");
    expect("installed, log folder", p.log_dir, "");
    expect("installed, no older rom_path", p.rom_legacy, "");
    win_data_paths(&p, NULL, exe, fake_is_dir, "C:/xdg", home);
    expect("installed, XDG_CONFIG_HOME rom_path", p.rom_cfg, "C:/xdg/albw-port/rom_path");
    /* the file v0.7.0 and older kept under HOME whatever XDG_CONFIG_HOME was: moved on upgrade (Codex review F4) */
    expect("installed, XDG_CONFIG_HOME: older rom_path", p.rom_legacy, "C:/Users/\xe3\x83\x87\xe3\x83\xbc\xe3\x82\xbf/.config/albw-port/rom_path");
    win_data_paths(&p, NULL, exe, fake_is_dir, "C:/Users/\xe3\x83\x87\xe3\x83\xbc\xe3\x82\xbf/.config", home);
    expect("installed, XDG_CONFIG_HOME = HOME/.config: no older rom_path", p.rom_legacy, "");
    g_dir = "C:/Games/Zo\xc3\xab/ALBW/albw-data";
    win_data_paths(&p, NULL, exe, fake_is_dir, "C:/xdg", home);
    expect("portable: no older rom_path", p.rom_legacy, "");
    g_dir = NULL;

    /* a data folder whose files' names do not fit: -1, never a cut path */
    char big[ALBW_PATH_MAX];
    memset(big, 'a', sizeof big - 20);
    big[sizeof big - 20] = 0;
    if (!win_data_paths(&p, big, exe, fake_is_dir, NULL, home)) { printf("FAIL long ALBW_DATA_DIR: accepted\n"); fails++; }
    if (!p.portable) { printf("FAIL long ALBW_DATA_DIR: not portable (main would not stop)\n"); fails++; }
    /* an ALBW_DATA_DIR that does not fit at all: -1 and still portable, so main stops instead of using the user's
       folders (Codex review F5) */
    char huge[ALBW_PATH_MAX + 10];
    memset(huge, 'a', sizeof huge - 1);
    huge[sizeof huge - 1] = 0;
    if (!win_data_paths(&p, huge, exe, fake_is_dir, NULL, home)) { printf("FAIL huge ALBW_DATA_DIR: accepted\n"); fails++; }
    if (!p.portable) { printf("FAIL huge ALBW_DATA_DIR: not portable (main would not stop)\n"); fails++; }

    if (fails) return 1;
    printf("loader_datapaths_test: ok\n");
    return 0;
}
