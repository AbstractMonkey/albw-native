/* What the Esc menu's rows say (menu.c ALBW_MENU_ROWS_BLOCK: label, value, the green of a toggle, the "Default" pill,
 * the search) and what the toasts say (ui_draw.c ALBW_TOAST_BLOCK), cut out by tools/run_host_tests.sh, on a made-up
 * input.cfg and controller. The English texts are the ones players know; the second language is the French table of
 * tools/tests/menu_lang_fixture. With -DNO_SAVE_STATES: a program without savestate.c (the asset viewer), which has only
 * platform.c's own bodies of the save-state functions (ALBW_SS_HOOKS_BLOCK). */
#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <strings.h>

#include "input.h"
#include "layout.h"
#include "pacing.h"
#include "qol.h"
#include "ui_layout.h"
#include "update_ui.h"
#include "../../runtime/savestate.h"

#define MENU_NOINLINE __attribute__((noinline))
#define UI_DRAW_NOINLINE __attribute__((noinline))
enum { SCREEN_TOP, SCREEN_BOTTOM };

static int line, fails;
#define FAIL(...) do { fprintf(stderr, "menu_rows_test.c:%d: ", line); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fails++; } while (0)

/* ---- what platform.c gives the menu */
static LayoutConfig g_layout_cfg;
static int g_separate, g_gamescope, g_dbg_eft_off, g_dbg_fog_off, g_dbg_speed = 100, g_ss_slot, g_sub_force;
int g_fps_env, g_menu_cur, g_menu_sel;   /* (set here, read by the menu's other parts) */
static PaceSub g_sub;
static int g_sub_reason;
static uint64_t ticks = 1000000000ull;
uint64_t plat_ticks_ns(void) { return ticks; }
static int fullscreen, render_scale = 1;
static int menu_fullscreen(void) { return fullscreen; }
static int render_get_scale(void) { return render_scale; }
static int plat_widescreen_effective(void) { return g_layout_cfg.widescreen; }
static int plat_frame_rate(void) { return g_layout_cfg.frame_rate; }
static void plat_frame_rate_apply(int again) { (void)again; }
static void plat_layout_changed(void) {}
static int rom_usa;
int albw_rom_usa(void) { return rom_usa; }
static const char *log_file(void) { return NULL; }
static const struct { const char *label; int rooms; } dbg_courses[] = {{"Lorule", 3}};
static int in_game;
static int dbg_in_game(void) { return in_game; }
static void warp_init(void) {}
static int warp_course(void) { return 0; }
static const char *spawn_choice(int *k, int *n) { (void)k; if (n) *n = 0; return NULL; }
static void set_scan_once(void);

/* ---- save states */
#ifdef NO_SAVE_STATES
#include "ss_hooks_block.inc"
#else
static int note_kind, note_slot = 2;
static uint32_t note_seq;
static const char *note_why = "";
__attribute__((weak)) void albw_ss_request(int op, int slot);   /* as platform.c declares it */
void albw_ss_request(int op, int slot) { (void)op, (void)slot; }
static int slot_has, slot_older;   /* what albw_ss_slot_when answers, of a state of 2026-12-22 */
int albw_ss_slot_when(int slot, int64_t *when, int *older) { (void)slot; *when = 1797948300, *older = slot_older; return slot_has; }
uint32_t albw_ss_note_seq(void) { return note_seq; }
int albw_ss_note_kind(int *slot, const char **why) { *slot = note_slot, *why = note_why; return note_kind; }
#endif

/* ---- the update */
static const char *upd_version;   /* NULL: none */
int update_ui_available(char *v, size_t n) { if (upd_version && v) snprintf(v, n, "%s", upd_version); return upd_version != NULL; }
static int upd_notice = ALBW_UPD_NOTICE_NONE, upd_install;
static const char *upd_status = "-";
int update_ui_notice_state(void) { return upd_notice; }
int update_ui_can_install(void) { return upd_install; }
void update_ui_status_text(char *buf, size_t n) { ui_fmt(buf, n, "%s", upd_status); }

/* ---- the controls: one binding per action, and one controller, "pad", with a name */
static InputConfig input;
static const char *pad_name = "Xbox Controller";   /* "": SDL knows none; NULL: no controller */
void input_get_config(InputConfig *c) { *c = input; }
void input_defaults(InputConfig *c) {
    memset(c, 0, sizeof *c);
    for (int a = 0; a < IN_ACTION_COUNT; a++) {
        snprintf(c->key[a], IN_BIND_LEN, "key %d", a);
        snprintf(c->pad.bind[a], IN_BIND_LEN, "pad %d", a);
    }
}
int input_walk_speed(void) { return IN_WALK_DEFAULT; }
uint32_t input_active_pad(char *name, size_t n) { if (name && n) snprintf(name, n, "%s", pad_name ? pad_name : ""); return pad_name != NULL; }
int input_active_pad_guid(char *guid, size_t n) { snprintf(guid, n, "pad"); return 0; }
int input_effective_binding(uint32_t id, InAction a, char *out, size_t n) { (void)id, (void)a, (void)out, (void)n; return -1; }
InputPadProfile *input_edit_profile(InputConfig *c, const char *guid, int field, int *own) {
    *own = c->n_overrides && !strcmp(guid, "pad") && field >= 0 && c->overrides[0].bind[field][0];
    return *own ? &c->overrides[0] : &c->pad;
}
void input_pad_reset_arm(InputPadReset *r) { r->own = input.n_overrides; }
int input_set_config(const InputConfig *c) { input = *c; return 0; }
int input_save(const char *path) { (void)path; return 0; }
const char *input_last_error(void) { return "line 3: unknown action \"JUMP\""; }
const char *input_config_path(void) { return "/cfg/input.cfg"; }
/* a controller whose buttons are not A, B, X, Y */
void input_menu_labels(uint32_t id, InputMenuLabels *l) { (void)id; *l = (InputMenuLabels){"Cross", "Circle", "Square", "Triangle"}; }

static int set_armed(void);
static UiWorkspaceLayout g_menu_wl;
static int g_menu_ensured_sec, g_menu_ensured_sel;
static float g_menu_scroll_y;
static char g_menu_note[UI_NOTE_BYTES], g_menu_note_live[UI_NOTE_BYTES];
static void ui_osd_toast(const char *name, const char *value, int kind, int duration_ms);
#include "menu_rows_block.inc"
static void set_scan_once(void) { set_scanned = 1; }
static int set_armed(void) { return g_confirm_mi == MI_SET_LOAD; }
static void menu_sync_scroll(void) {}

#include "toast_block.inc"

/* ---- rows */
static void reset(void) {
    layout_defaults(&g_layout_cfg);
    g_layout_cfg.separate = 0;
    input_defaults(&input);
    g_separate = g_dbg_eft_off = g_dbg_fog_off = fullscreen = g_bind_pad = 0;
    g_dbg_speed = 100;
    render_scale = g_layout_cfg.render_scale;
    menu_disarm_confirm();
    (void)g_menu_wl_valid;   /* (menu_place_rows sets it for the menu's other parts) */
    menu_lang_set(ML_EN);
}
static UiRowSpec row(int mi, const char *want_label, const char *want_value) {
    char lbl[UI_LABEL_BYTES], val[UI_VALUE_BYTES];
    UiRowSpec sp;
    menu_describe_row(mi, lbl, sizeof lbl, val, sizeof val, &sp);
    if (want_label && strcmp(lbl, want_label)) FAIL("label \"%s\", not \"%s\"", lbl, want_label);
    if (want_value && strcmp(val, want_value)) FAIL("%s: \"%s\", not \"%s\"", lbl, val, want_value);
    /* a toggle is green when it says so, and only then */
    int green = sp.kind == UI_ROW_TOGGLE && (!strcmp(val, "On") || !strcmp(val, "Smooth"));
    if (menu_lang_get() == ML_EN && !sp.on != !green) FAIL("%s: \"%s\" %s green", lbl, val, sp.on ? "is" : "is not");
    return sp;
}
static void pill(int mi, const char *want) {   /* "" : the default itself */
    char def[UI_LABEL_BYTES] = "";
    int mod = menu_item_modified(mi, def, sizeof def);
    if (strcmp(def, want) || mod != (want[0] != 0)) FAIL("item %d: pill \"%s\" (%d), not \"%s\"", mi, def, mod, want);
}
#define ROW line = __LINE__, row
#define PILL line = __LINE__, pill

static void test_values(void) {
    /* a setting of layout.cfg, each value as its row shows it and the pill beside it */
    static const struct { int mi; int *field; const char *value[4], *pill[4]; } T[] = {
#define OFF_ON {"Off", "On"}
        {MI_INTEGER, &g_layout_cfg.integer_scale, OFF_ON, {"", "Default: Off"}},
        {MI_FILTER, &g_layout_cfg.linear_filter, {"Crisp", "Smooth"}, {"Default: Smooth", ""}},
        {MI_FULLSCREEN, &fullscreen, OFF_ON, {"", "Default: Off"}},
        {MI_WIDE, &g_layout_cfg.widescreen, OFF_ON, {"", "Default: Off"}},
        {MI_SINGLE, &g_layout_cfg.single_screen, OFF_ON, {"", "Default: Off"}},
        {MI_SS_ITEMS, &g_layout_cfg.ss_items, OFF_ON, {"Default: On", ""}},
        {MI_RUMBLE_LOW_HP, &g_layout_cfg.rumble_low_hp, OFF_ON, {"", "Default: Off"}},
        {MI_BG_PAUSE, &g_layout_cfg.bg_pause, OFF_ON, {"", "Default: Off"}},
        {MI_BG_MUTE, &g_layout_cfg.bg_mute, OFF_ON, {"", "Default: Off"}},
        {MI_BG_INPUT, &g_layout_cfg.bg_input, OFF_ON, {"", "Default: Off"}},
        {MI_DBG_EFT, &g_dbg_eft_off, {"On", "Off (Hidden)"}, {"", "Default: On"}},
        {MI_DBG_FOG, &g_dbg_fog_off, {"On", "Off (Hidden)"}, {"", "Default: On"}},
        {MI_SHADERS, &g_layout_cfg.shader_startup, {"In game", "At startup"}, {"Default: At startup", ""}},
        {MI_UPD_CHECK, &g_layout_cfg.update_check, {"Off", "Every launch"}, {"Default: Every launch", ""}},
        {MI_SWAP, &g_layout_cfg.swap, {"Default", "Swapped"}, {"", "Default: Not swapped"}},
        {MI_RUMBLE, &g_layout_cfg.rumble, {"Off", "Low", "Medium", "High"}, {"Default: High", "Default: High", "Default: High", ""}},
        {MI_DBG_FPS, &g_layout_cfg.fps_mode, {"Off", "Overlay", "Title"}, {"", "Default: Off", "Default: Off"}},
        {MI_CVD, &g_layout_cfg.cvd, {"Off", "Protanopia", "Deuteranopia", "Tritanopia"}, {"", "Default: Off", "Default: Off", "Default: Off"}},
        {MI_PRESET, &g_layout_cfg.preset, {"Default (top above bottom)", "Side by side"}, {"", "Default: Default (top above bottom)"}},
    };
    for (size_t i = 0; i < sizeof T / sizeof *T; i++)
        for (int v = 0; v < 4 && T[i].value[v]; v++) {
            reset();
            *T[i].field = v;
            ROW(T[i].mi, NULL, T[i].value[v]);
            PILL(T[i].mi, T[i].pill[v]);
        }
    /* a new switch belongs in T: a forgotten spec->on takes its green away without a word */
    reset();
    for (int mi = 0; mi < MI_COUNT; mi++) {
        char lbl[UI_LABEL_BYTES], val[UI_VALUE_BYTES];
        UiRowSpec sp;
        int known = mi == MI_LED;   /* below */
        for (size_t i = 0; i < sizeof T / sizeof *T; i++) known |= T[i].mi == mi;
        menu_describe_row(mi, lbl, sizeof lbl, val, sizeof val, &sp);
        if (sp.kind == UI_ROW_TOGGLE && !known && (!strcmp(val, "On") || !strncmp(val, "Off", 3))) FAIL("%s is not in T", lbl);
    }
    for (int v = 0; v < 2; v++) {   /* two shorts */
        reset();
        g_layout_cfg.gamepad_led = g_layout_cfg.ss_start = (short)v;
        ROW(MI_LED, NULL, v ? "On" : "Off");
        PILL(MI_LED, v ? "Default: Off" : "");
        ROW(MI_SS_START, NULL, v ? "Start" : "Tab / right stick");
        PILL(MI_SS_START, v ? "" : "Default: Start");
    }
    /* the screen in front has a default of its own, whatever the swap's is */
    for (int v = 0; v < 2; v++) {
        reset();
        g_layout_cfg.preset = LAYOUT_CUSTOM;
        g_layout_cfg.custom_front = v;
        g_layout_cfg.swap = !v;
        ROW(MI_SWAP, "Front screen (F4)", v == SCREEN_TOP ? "Top" : "Bottom");
        PILL(MI_SWAP, v == SCREEN_TOP ? "Default: Bottom" : "");
    }
    /* percentages: the pill has the default, not the value */
    reset();
    g_layout_cfg.zoom = 150, g_layout_cfg.volume = 5, g_dbg_speed = 50;
    ROW(MI_ZOOM, "Camera zoom out", "150%");
    PILL(MI_ZOOM, "Default: 100%");
    PILL(MI_VOLUME, "Default: 100%");
    PILL(MI_DBG_SPEED, "Default: 100%");
    PILL(MI_BRIGHT, "");
    ROW(MI_ABOUT_BUILD, "Built", NULL);
    /* the result of the last update check is drawn: a row of the kind UI_ROW_ACTION has no box for its value */
    line = __LINE__;
    if (row(MI_UPD_STATUS, "Update status", "-").kind == UI_ROW_ACTION) FAIL("the update status is not shown");
}

/* ---- the questions that wait for Confirm */
static void test_questions(void) {
    char buf[UI_LEGEND_BYTES];
    reset();
    ROW(MI_SET_LOAD, "Switch save folder", "Apply");
    int asked = 0;
    for (int mi = 0; mi < MI_COUNT; mi++) {
        menu_disarm_confirm();
        line = __LINE__;
        if (menu_loss_question() != -1) FAIL("a loss with no question");
        menu_arm_confirm(mi);
        UiRowSpec sp = row(mi, NULL, NULL);
        int loses = sp.armed && mi != MI_BIND_RESET;   /* a new question that loses nothing belongs here */
        if (menu_loss_question() != (loses ? mi : -1)) FAIL("item %d: %s about unsaved progress", mi, loses ? "no word" : "a word");
        asked += loses;
    }
    line = __LINE__;
    if (asked != 5) FAIL("%d questions about unsaved progress, not 5: language, restart, quit, saves, update", asked);
    /* they say what happens and leave the loss to the footer */
    menu_arm_confirm(MI_SET_LOAD);
    ROW(MI_SET_LOAD, "Replace saves & restart?", "Apply");
    menu_arm_confirm(MI_QUIT);
    ROW(MI_QUIT, "Quit ALBW now?", "Quit");
    menu_arm_confirm(MI_RESET);
    ROW(MI_RESET, "Restart from boot now?", "Restart");
    menu_arm_confirm(MI_UPD_INSTALL);
    ROW(MI_UPD_INSTALL, "Quit & update now?", "Install");
    upd_version = "v0.8.0";
    ROW(MI_UPD_INSTALL, "Quit & update to v0.8.0?", "Install");
    upd_version = NULL;
    /* the footer's keys, as the row's buttons are called; a finger has those */
    static const char *const keys[3][2] = { { "Enter Confirm   |   Esc Cancel", "Enter Restart   |   Esc Cancel" },
                                            { "Cross Confirm   |   Circle Cancel", "Cross Restart   |   Circle Cancel" },
                                            { "", "" } };
    for (int kind = 0; kind < 3; kind++)
        for (int lang = 0; lang < 2; lang++) {
            g_input_hint_kind = kind;
            menu_loss_keys(buf, sizeof buf, lang ? MI_LANG : MI_QUIT);
            if (strcmp(buf, keys[kind][lang])) FAIL("keys \"%s\", not \"%s\"", buf, keys[kind][lang]);
        }
    g_input_hint_kind = 0;
    menu_disarm_confirm();
}

/* ---- help and hints name the buttons of the player's controller */
static void help(int mi, const char *want, const char *not_this) {
    char buf[UI_HELP_BYTES];
    const char *s = menu_help(mi, buf, sizeof buf);
    if (!s || !strstr(s, want)) FAIL("help of %d: \"%s\" without \"%s\"", mi, s ? s : "-", want);
    else if (not_this && strstr(s, not_this)) FAIL("help of %d: \"%s\" with \"%s\"", mi, s, not_this);
}
#define HELP_HAS line = __LINE__, help
static void hint(int kind, int at, int has, const char *want) {
    char buf[UI_LEGEND_BYTES];
    g_input_hint_kind = kind;
    menu_slot_hint(buf, sizeof buf, at, has);
    if (strcmp(buf, want)) FAIL("hint \"%s\", not \"%s\"", buf, want);
}
#define HINT line = __LINE__, hint
static void test_help(void) {
    reset();
    HELP_HAS(MI_BIND_BASE + IN_WALK, "Enter / Cross binds", "/ A");
    HELP_HAS(MI_BIND_BASE + IN_L, "Backspace / Square restores", "/ X");
    HELP_HAS(MI_BIND_BASE + IN_L, "Enter / Cross binds", "/ A");
    HELP_HAS(MI_BIND_BASE + IN_MENU, "Enter / Cross or click", "/ A");
    HELP_HAS(MI_BIND_BASE + IN_MENU, "Backspace / Square restores", "/ X");
    /* F4 swaps the screens; in the custom layout it chooses the one in front */
    HELP_HAS(MI_SWAP, "Swap positions", NULL);
    g_layout_cfg.preset = LAYOUT_CUSTOM;
    HELP_HAS(MI_SWAP, "in front", "Swap");
    HELP_HAS(MI_QUIT, "Unsaved game progress is lost", "safely");
    /* the line under the picture of a save state; what is lost comes first */
    HINT(0, 0, 1, "Left / Right: change slot");
    HINT(1, 0, 1, "D-pad Left / Right: change slot");
    HINT(2, 0, 1, "Tap: change slot");
    HINT(0, 1, 0, "Enter: save here");
    HINT(1, 1, 0, "Cross: save here");
    HINT(1, 1, 1, "Cross: replace this state");
    HINT(2, 1, -1, "Tap: replace this state");
    HINT(1, 2, 1, "Cross: load this state");
    HINT(1, 2, 0, "Nothing to load");
    HINT(1, 2, -1, "Nothing to load");
    g_search_on = 1;
    HINT(1, 1, 1, "Cross: show in File");
    g_search_on = 0;
    g_input_hint_kind = 0;
}

/* ---- the two language rows: each language by its own name; the English one while English is forced (the bug report) and
 * where its letters cannot be drawn */
static int no_chinese(int atlas) { return atlas != UI_ATLAS_ZH; }
static void test_languages(void) {
    reset();
    ROW(MI_LANG, "Game language", "System");
    PILL(MI_LANG, "");
    g_layout_cfg.language = ML_FR;
    ROW(MI_LANG, "Game language", "Français");
    PILL(MI_LANG, "Default: System");
    g_menu_lang_auto = ML_PT;
    if (ROW(MI_MENU_LANG, "Menu language", "Auto: Português (Brasil)").kind != UI_ROW_PICK) FAIL("the menu's language opens no list");
    PILL(MI_MENU_LANG, "");
    g_layout_cfg.menu_language = ML_ZH;
    ROW(MI_MENU_LANG, "Menu language", "简体中文");
    PILL(MI_MENU_LANG, "Default: Auto");
    g_layout_cfg.language = ML_AR;
    int was = menu_lang_force_english(1);
    ROW(MI_MENU_LANG, "Menu language", "Chinese");
    ROW(MI_LANG, "Game language", "Arabic");
    menu_lang_force_english(was);
    ui_atlas_ready = no_chinese;
    ROW(MI_MENU_LANG, "Menu language", "Chinese");
    ROW(MI_LANG, "Game language", "العربية");
    ui_atlas_ready = NULL;
    g_menu_lang_env = ML_EN;   /* ALBW_MENU_LANGUAGE */
    ROW(MI_MENU_LANG, "Menu language", "English");
    g_menu_lang_env = -1;
    /* in an Arabic menu a name with brackets keeps them: it stands between two marks (UI_NAME) */
    menu_lang_set(ML_AR);
    g_layout_cfg.menu_language = ML_PT;
    ROW(MI_MENU_LANG, NULL, "\u2066Português (Brasil)\u2069");
    menu_lang_set(ML_EN);
}

/* ---- what the reset of the controls and the reload say */
static void said(const char *note, const char *name, const char *value) {
    if (strcmp(g_menu_note, note)) FAIL("note \"%s\", not \"%s\"", g_menu_note, note);
    if (name && (g_osd_count != 1 || strcmp(g_osd_toasts[0].label, name) || strcmp(g_osd_toasts[0].value, value)))
        FAIL("%d toast(s), \"%s\" \"%s\", not \"%s\" \"%s\"", g_osd_count, g_osd_toasts[0].label, g_osd_toasts[0].value, name, value);
    g_osd_count = 0;
    g_menu_note[0] = 0;
}
#define SAID line = __LINE__, said
static void test_notes(void) {
    reset();
    menu_say_bindings_reset(1);
    SAID("Own bindings removed; shared ones apply (saved)", "Controls", "Own bindings removed");
    menu_say_bindings_reset(0);
    SAID("Shared bindings reset; controllers' own ones stay (saved)", "Controls", "Shared bindings reset");
    menu_say_bindings_reset(-2);
    SAID("Keyboard bindings restored to defaults (saved)", "Controls", "Defaults restored");
    /* one binding of a controller's own: the shared one applies again, which the player may have changed too */
    g_bind_pad = 1;
    input.n_overrides = 1;
    snprintf(input.overrides[0].guid, sizeof input.overrides[0].guid, "pad");
    snprintf(input.overrides[0].bind[IN_WALK], IN_BIND_LEN, "own");
    snprintf(input.pad.bind[IN_WALK], IN_BIND_LEN, "shared");
    bind_set_ex(IN_WALK, "pad 25", 1);
    SAID("Walk uses the shared binding again (saved)", "Walk", "shared");
    bind_set_ex(IN_WALK, "pad 25", 1);
    SAID("Walk reset (saved (all controllers))", "Walk", "pad 25");
    /* input.cfg: read; not there; read but for some lines; not readable, so what was set stays */
    menu_say_reloaded(0);
    SAID("Reloaded /cfg/input.cfg", NULL, NULL);
    menu_say_reloaded(1);
    SAID("File not found, defaults used: /cfg/input.cfg", NULL, NULL);
    menu_say_reloaded(2);
    SAID("Reloaded; skipped: line 3: unknown action \"JUMP\"", NULL, NULL);
    menu_say_reloaded(-1);
    SAID("Cannot read, nothing changed: /cfg/input.cfg", NULL, NULL);
    /* a note goes when another row is selected, also one that an action itself has moved the selection to */
    line = __LINE__;
    for (int moved = 0; moved < 3; moved++) {   /* 2: to the language button, which no row's number tells */
        g_menu_cur = 0, g_menu_sel = 3;
        menu_say_reloaded(0);
        g_menu_sel += moved == 1;
        for (int i = 0; i < 3; i++) menu_note_drawn();
        if (!g_menu_note_live[0]) FAIL("the note went by itself");
        if (moved == 2) g_menu_lang_focus = 1;
        else if (moved) g_menu_cur = 1;
        else g_menu_sel = 4;
        menu_note_drawn();
        if (g_menu_note_live[0]) FAIL("the note is still there beside another row");
        g_menu_note[0] = 0;
    }
    g_menu_cur = g_menu_sel = g_menu_lang_focus = 0;
}

static void test_controls(void) {
    reset();
    ROW(MI_BIND_BASE + IN_WALK, "Walk", "key 25");
    input.toggle = 1u << IN_WALK;
    ROW(MI_BIND_BASE + IN_WALK, "Walk", "key 25 (toggle)");
    PILL(MI_BIND_BASE + IN_WALK, "Default: key 25, hold");
    input.key[IN_A][0] = 0;
    ROW(MI_BIND_BASE + IN_A, "A", "Unbound");
    PILL(MI_BIND_BASE + IN_A, "Default: key 0");
    /* a controller with a section of its own, which binds A and not B */
    g_bind_pad = 1;
    ROW(MI_BIND_BASE + IN_B, "B", "pad 1");
    input.n_overrides = 1;
    snprintf(input.overrides[0].guid, sizeof input.overrides[0].guid, "pad");
    snprintf(input.overrides[0].bind[IN_A], IN_BIND_LEN, "own");
    ROW(MI_BIND_BASE + IN_A, "A (this controller)", "own");
    ROW(MI_BIND_BASE + IN_B, "B (all controllers)", "pad 1");
    /* what the reset asks */
    ROW(MI_BIND_RESET, "Reset controls to default", "Reset");
    menu_arm_confirm(MI_BIND_RESET);
    ROW(MI_BIND_RESET, "Remove controller's own bindings?", "Reset");
    input.n_overrides = 0;
    menu_arm_confirm(MI_BIND_RESET);
    ROW(MI_BIND_RESET, "Reset shared controller bindings?", "Reset");
    g_bind_pad = 0;
    menu_arm_confirm(MI_BIND_RESET);
    ROW(MI_BIND_RESET, "Reset keyboard bindings?", "Reset");
    /* whose bindings: the controller's own name, which is never translated, our word for one without a name, none */
    ROW(MI_BIND_DEV, "Target device", "Keyboard");
    g_bind_pad = 1;
    ROW(MI_BIND_DEV, "Target device", "Xbox Controller");
    menu_lang_set(ML_FR);
    ROW(MI_BIND_DEV, NULL, "Xbox Controller");
    pad_name = "Display";
    ROW(MI_BIND_DEV, NULL, "Display");
    pad_name = "Controller";
    ROW(MI_BIND_DEV, NULL, "Controller");
    pad_name = "";
    ROW(MI_BIND_DEV, NULL, "Manette");
    pad_name = NULL;
    ROW(MI_BIND_DEV, NULL, "No controller");
    menu_lang_set(ML_EN);
    pad_name = "";
    ROW(MI_BIND_DEV, "Target device", "Controller");
    pad_name = "Xbox Controller";
    /* in an Arabic menu names from outside the translations stand between two marks (ui_layout.h UI_NAME); the search,
     * which also reads the row in English, finds them. (The table has no Arabic: the other words are English here.) */
    reset();
    menu_lang_set(ML_AR);
    snprintf(input.key[IN_A], IN_BIND_LEN, "Left Shift, [");
#define NAMED(s) "\xe2\x81\xa6" s "\xe2\x81\xa9"
    ROW(MI_BIND_BASE + IN_A, "A", NAMED("Left Shift, ["));
    PILL(MI_BIND_BASE + IN_A, "Default: " NAMED("key 0"));
    input.toggle = 1u << IN_A;
    ROW(MI_BIND_BASE + IN_A, "A", NAMED("Left Shift, [") " (toggle)");
    PILL(MI_BIND_BASE + IN_A, "Default: " NAMED("key 0") ", hold");
    line = __LINE__;
    bind_set_ex(IN_A, "[", 0);
    if (strcmp(input.key[IN_A], "[") || strcmp(g_menu_note, "A = " NAMED("[") " (saved)") || strcmp(g_osd_toasts[0].value, NAMED("[")))
        FAIL("bound to \"%s\", note \"%s\", toast \"%s\"", input.key[IN_A], g_menu_note, g_osd_toasts[0].value);
    g_osd_count = 0;
    /* a reason in English is one piece too, with its quotes and colons */
    menu_say_reloaded(2);
    SAID("Reloaded; skipped: " NAMED("line 3: unknown action \"JUMP\""), NULL, NULL);
    {
        char s[UI_TOAST_VALUE_BYTES];
        line = __LINE__;
        ui_state_note(s, sizeof s, SS_NOTE_SAVE_NOT_NOW, 0, "thread 3 is busy: file");
        if (strcmp(s, "Cannot save state 1 now: " NAMED("thread 3 is busy: file"))) FAIL("\"%s\"", s);
    }
    input.key[IN_B][0] = 0;
    ROW(MI_BIND_BASE + IN_B, "B", "Unbound");
    snprintf(g_layout_cfg.audio_device, sizeof g_layout_cfg.audio_device, "[USB] 1");
    ROW(MI_AUDIO_DEV, NULL, NAMED("[USB] 1"));
    g_bind_pad = 1;
    ROW(MI_BIND_DEV, NULL, NAMED("Xbox Controller"));
    menu_lang_force_english(1);
    ROW(MI_BIND_DEV, NULL, "Xbox Controller");
    menu_lang_force_english(0);
    reset();
}

static int found(const char *query, int mi) {
    int out[UI_MAX_VISIBLE_ROWS];
    snprintf(g_search_q, sizeof g_search_q, "%s", query);
    int n = menu_search_items(out, UI_MAX_VISIBLE_ROWS);
    for (int i = 0; i < n; i++)
        if (out[i] == mi) return 1;
    return 0;
}
static void search(const char *query, int mi, int want) {
    if (found(query, mi) != want) FAIL("search \"%s\" in %s: item %d is %sfound", query, menu_lang_get() == ML_FR ? "French" : "English", mi, want ? "not " : "");
}
#define SEARCH line = __LINE__, search
static void test_search(void) {
    reset();
    SEARCH("start", MI_BIND_BASE + IN_START, 1);
    SEARCH("start", MI_RESET, 1);
    SEARCH("start", MI_SHADERS, 1);
    for (int a = 0; a < IN_ACTION_COUNT; a++)   /* not every binding: only the Start button's */
        if (a != IN_START) SEARCH("start", MI_BIND_BASE + a, 0);
    SEARCH("default", MI_DBG_SPEED, 1);
    SEARCH("hold-to-toggle", MI_BIND_BASE + IN_WALK, 1);
    /* the menu's language and English; the result follows the language at once */
    SEARCH("sauvegarder", MI_SS_SAVE, 0);
    menu_lang_set(ML_FR);
    SEARCH("sauvegarder", MI_SS_SAVE, 1);
    SEARCH("save state", MI_SS_SAVE, 1);
    SEARCH("graphismes", MI_RES, 1);
    SEARCH("display", MI_RES, 1);
    if (menu_lang_get() != ML_FR || strcmp(TRV("Off"), "Non")) FAIL("the menu is not French after a search");
    menu_lang_set(ML_EN);
    SEARCH("save state", MI_SS_SAVE, 1);
    menu_lang_set(ML_FR);
    SEARCH("save state", MI_SS_SAVE, 1);
    /* a language, by the name that the row shows, its own, and by the English one; in the English menu too */
    for (int menu = ML_EN; menu <= ML_FR; menu++)
        for (int l = ML_EN; l < ML_COUNT; l++) {
            menu_lang_set(menu);
            g_layout_cfg.language = g_layout_cfg.menu_language = l;
            for (int own = 0; own < 2; own++)
                for (int k = 0; k < 2; k++) SEARCH(own ? menu_lang_own_name(l) : menu_lang_english_name(l), k ? MI_MENU_LANG : MI_LANG, 1);
        }
    reset();
}

/* ---- toasts */
static void toast(const char *label, const char *value, int kind) {
    if (g_osd_count != 1 || strcmp(g_osd_toasts[0].label, label) || strcmp(g_osd_toasts[0].value, value) || g_osd_toasts[0].kind != kind)
        FAIL("%d toast(s), \"%s\" \"%s\" %d, not \"%s\" \"%s\" %d", g_osd_count, g_osd_toasts[0].label, g_osd_toasts[0].value,
             g_osd_toasts[0].kind, label, value, kind);
    g_osd_count = 0;
}
#define TOAST_IS line = __LINE__, toast
static void test_toasts(void) {
    ui_osd_on_off(N_(TOAST, "Fullscreen"), 1);
    TOAST_IS("Fullscreen", "On", 1);
    ui_osd_on_off(N_(TOAST, "Fullscreen"), 0);
    TOAST_IS("Fullscreen", "Off", 0);
    /* a second toast of one name takes the first one's place; two names that are one word in French are two toasts */
    static const char *const names[] = { N_(TOAST, "Screenshot"), N_(TOAST, "Picture"), N_(TOAST, "Screenshot") };
    menu_lang_set(ML_FR);
    for (int i = 0; i < 3; i++) ui_osd_toast(names[i], i == 2 ? "c" : i ? "b" : "a", i, 1000);
    line = __LINE__;
    if (g_osd_count != 2 || strcmp(g_osd_toasts[0].label, "Image") || strcmp(g_osd_toasts[0].value, "c") || g_osd_toasts[0].kind != 2 ||
        strcmp(g_osd_toasts[1].label, "Image") || strcmp(g_osd_toasts[1].value, "b"))
        FAIL("%d toasts, \"%s\" \"%s\", \"%s\" \"%s\"", g_osd_count, g_osd_toasts[0].label, g_osd_toasts[0].value,
             g_osd_toasts[1].label, g_osd_toasts[1].value);
    menu_lang_set(ML_EN);
    /* a full queue lets the oldest go */
    g_osd_count = 0;
    static const char *const five[] = { "a", "b", "c", "d", "e" };
    for (int i = 0; i < 5; i++) ui_osd_toast(five[i], "", 0, 1000);
    if (g_osd_count != UI_OSD_MAX || strcmp(g_osd_toasts[0].label, "b") || strcmp(g_osd_toasts[UI_OSD_MAX - 1].label, "e"))
        FAIL("%d toasts, \"%s\" first", g_osd_count, g_osd_toasts[0].label);
    g_osd_count = 0;
#ifdef NO_SAVE_STATES
    ui_osd_state_toast();
    if (g_osd_count) FAIL("a toast about save states without save states");
    ROW(MI_SS_SLOT, "Save state slot", "Slot 1: Unavailable");
    ROW(MI_SS_LOAD, "Load state (F7)", "Empty");
    char when[8] = "x";
    if (menu_slot_state(0, when, sizeof when, 0) != -2 || when[0]) FAIL("a slot without save states");
    int64_t t = 1;
    int older = 1, slot = 9;
    const char *why = NULL;
    if (albw_ss_slot_when(0, &t, &older) != -2 || t || older) FAIL("the slot's answer is not initialised");
    if (albw_ss_note_kind(&slot, &why) != SS_NOTE_NONE || slot || !why || *why) FAIL("the outcome is not initialised");
#else
    /* a save-state request's outcome is said once */
    line = __LINE__;
    ui_osd_state_toast();
    if (g_osd_count) FAIL("a toast without a request");
    note_kind = SS_NOTE_LOAD_FAILED, note_why = "damaged file", note_seq++;
    ui_osd_state_toast();
    TOAST_IS("Save State", "Cannot load state 3: damaged file", 2);
    line = __LINE__;
    ui_osd_state_toast();
    if (g_osd_count) FAIL("the same outcome twice");
    note_kind = SS_NOTE_SAVED, note_why = "95 MB", note_seq++;
    ui_osd_state_toast();
    TOAST_IS("Save State", "Saved state 3 (95 MB)", 1);
#endif
}

int main(void) {
#ifdef NO_SAVE_STATES
    const char *ss = ", no save states";
#else
    const char *ss = "";
#endif
    unsetenv("ALBW_NO_UPDATE_CHECK");
    test_values();
    test_controls();
    test_questions();
    test_help();
    test_languages();
    test_notes();
    test_search();
    test_toasts();
    if (fails) { fprintf(stderr, "menu_rows_test: %d failed\n", fails); return 1; }
    printf("menu_rows_test: ok (%d-bit%s)\n", (int)(sizeof(void *) * 8), ss);
    return 0;
}
