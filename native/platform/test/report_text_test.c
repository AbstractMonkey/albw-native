/* The bug report's report.txt (qol_plat.c qol_report_text) is English whatever the menu's language: the function itself,
 * on made-up rows and the French table of tools/tests/menu_lang_fixture. tools/run_host_tests.sh cuts the block out and
 * compiles menu_lang.c with -DMENU_LANG_DATA="<the fixture's header>". */
#include "ui_layout.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- what platform.c and menu.c give it */
#define GL_VENDOR 1
#define GL_RENDERER 2
#define GL_VERSION 3
static const unsigned char *glGetString(int what) { return what == GL_VERSION ? NULL : (const unsigned char *)"made up"; }
#define SDL_VERSIONNUM_MAJOR(v) ((v) / 1000000)
#define SDL_VERSIONNUM_MINOR(v) ((v) / 1000 % 1000)
#define SDL_VERSIONNUM_MICRO(v) ((v) % 1000)
static int SDL_GetVersion(void) { return 3004020; }
static const char *SDL_GetPlatform(void) { return "Test"; }
static int *win;
static void SDL_GetWindowSizeInPixels(int *w, int *x, int *y) { (void)w; *x = *y = 0; }
static struct { int preset, render_scale; } g_layout_cfg = {0, 2};
static const char *layout_preset_key(int p) { (void)p; return "default"; }
static long g_plat_frames = 77;
static const struct { const char *name; } dbg_courses[] = {{"FieldLight"}};
static int dbg_in_game(void) { return 1; }
static int dbg_area(int *c, int *r) { *c = 0; *r = 3; return 1; }
static const float *route_player_pos(void) { return NULL; }
static struct { int controllers; } in = {1};
static int menu_fullscreen(void) { return 0; }
enum { MI_FILTER, MI_REPORT, MI_SAME, MI_COUNT, MI_BIND_BASE = 10, IN_ACTION_COUNT = 1 };
static int g_bind_pad;
static const char *g_menu_lang_why = "auto: game language";

static int menu_item_modified(int i, char *def, size_t n) {
    def[0] = 0;
    if (i == MI_FILTER) ui_fmt(def, n, "Default: %s", TR(VALUE, "Off"));
    return i != MI_SAME && !(i == MI_BIND_BASE && !g_bind_pad);
}
static void menu_describe_row(int i, char *lbl, size_t ln, char *val, size_t vn, UiRowSpec *sp) {
    (void)sp;
    ui_fmt(lbl, ln, "%s", i == MI_FILTER ? TR(LABEL, "Save state (F6)") : TRV("Display"));
    if (i == MI_REPORT) ui_fmt(val, vn, "%s", TRC(VALUE, "bug report", "Save"));
    else ui_fmt(val, vn, TRF(VALUE, "Slot %d"), i);
}

#include "report_block.inc"

static int failures;
static void has(const char *text, const char *line) {
    if (strstr(text, line)) return;
    fprintf(stderr, "report_text_test: no \"%s\" in:\n%s\n", line, text);
    failures++;
}

int main(void) {
    static char en[64 * 1024], fr[64 * 1024];
    unsetenv("ALBW_VERSION");
    unsetenv("ALBW_GIT_REV");
    (void)win;
    qol_report_text(en, sizeof en);
    has(en, "\nmenu language: en (auto: game language)\n");
    has(en, "\n  Save state (F6): Slot 0 (Default: Off)\n  Display: Save\n  controller Display: Slot 10\n");

    menu_lang_set(ML_FR);
    if (!strcmp(TR(VALUE, "Off"), "Off")) { fprintf(stderr, "report_text_test: no French table\n"); return 1; }
    g_menu_lang_why = "set";
    size_t n = qol_report_text(fr, sizeof fr);
    has(fr, "\nmenu language: fr (set)\n");
    const char *a = strstr(en, "\nchanged settings"), *b = strstr(fr, "\nchanged settings");
    if (!a || !b || strcmp(a, b)) { fprintf(stderr, "report_text_test: the rows are not English:\n%s\n", fr); failures++; }
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)fr[i] >= 0x80) { fprintf(stderr, "report_text_test: not ASCII at %zu\n", i); failures++; break; }
    if (strcmp(TR(VALUE, "Off"), "Non") || g_bind_pad) { fprintf(stderr, "report_text_test: the menu is not French after it\n"); failures++; }

    static const size_t small[] = {1, 2, 100, 600};   /* a buffer too short: cut, and ended */
    for (size_t i = 0; i < sizeof small / sizeof *small; i++) {
        memset(fr, 'x', sizeof fr);
        qol_report_text(fr, small[i]);
        if (strlen(fr) >= small[i]) { fprintf(stderr, "report_text_test: %zu bytes overrun\n", small[i]); failures++; }
    }
    if (failures) return 1;
    printf("report_text_test: ok\n");
    return 0;
}
