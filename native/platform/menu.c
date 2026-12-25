/* Pause workspace & in-game Name Entry overlay (#included by platform.c after ui_draw.c).
 *
 * 6 grouped sections (File, Display, Screens, Controls, Support, Advanced), responsive
 * desktop / handheld / compact layouts, Sol double-framed live preview + Zoom in-game
 * preview, Fable Lorule-violet modified dots + inline Confirm/Cancel + universal Reset,
 * and MTSDF proportional typography via ui_layout.c & ui_draw.c.
 */
#include "../arabic/archive.h"
#include <ctype.h>
#include <pthread.h>
#include <sys/stat.h>

#ifndef PLAT_UPDATE_UI_SEPARATE
#include "update_ui.c"
#else
#include "update_ui.h"
#endif

#if defined(__GNUC__) || defined(__clang__)
#define MENU_NOINLINE __attribute__((noinline))
#else
#define MENU_NOINLINE
#endif

/* ALBW_MENU_ROWS_BLOCK_BEGIN: what the rows say, in pieces, each to ALBW_MENU_ROWS_BLOCK_END (platform/test/menu_rows_test.c) */
#define SET_MAX 48
static char set_names[SET_MAX][64];
static int set_n, set_sel, set_scanned;
static void set_scan_once(void);
static int set_armed(void);

#define MI_BIND_BASE 200
enum {
    MI_RESUME, MI_WINDOWS, MI_SINGLE, MI_PRESET, MI_SWAP, MI_FILTER, MI_INTEGER,
    MI_RES, MI_FULLSCREEN, MI_EDIT, MI_CONTROLS, MI_QUIT, MI_STYLE,
    MI_BIND_DEV, MI_BIND_RESET, MI_SS_SLOT, MI_SS_SAVE, MI_SS_LOAD,
    MI_DBG_EFT, MI_DBG_FOG, MI_DBG_FPS, MI_DBG_SPEED, MI_WIDE, MI_RESET,
    MI_LOG_COPY, MI_LOG_FOLDER, MI_LOG_PATH, MI_REPORT, MI_DBG_LOG,
    MI_ABOUT_VER, MI_ABOUT_BUILD, MI_ABOUT_SITE,
    MI_SET_SEL, MI_SET_LOAD, MI_LANG,
    MI_WARP_COURSE, MI_WARP_ROOM, MI_WARP_GO, MI_SPAWN_SEL, MI_SPAWN_GO,
    MI_ZOOM, MI_ZOOM_PREVIEW, MI_SS_ITEMS, MI_SS_START, MI_TOUCH, MI_SCREEN2, MI_BRIGHT, MI_CONTRAST,
    MI_VSYNC, MI_SHADERS, MI_UPD_INSTALL, MI_UPD_STATUS, MI_UPD_CHECK,
    MI_RUMBLE, MI_RUMBLE_SUSTAIN, MI_RUMBLE_LOW_HP, MI_UI_SCALE,
    MI_CVD, MI_VOLUME, MI_AUDIO_DEV, MI_WALK_SPEED, MI_LED,
    MI_BG_PAUSE, MI_BG_MUTE, MI_BG_INPUT,
    MI_UPD_GET, MI_UPD_LATER, MI_UPD_SKIP, MI_PAD_LAYOUT, MI_TEXTURE_FOLDER,
    MI_FRAME_RATE, MI_MENU_LANG,
    MI_COUNT
};

/* settings search (/, Ctrl+F, the header's Search pill; a controller's Back: Name Entry): while
 * active, the rows are every section's rows whose label, value or help text match the query */
static int g_search_on;
static char g_search_q[64];
static UiHeaderLayout g_menu_hdr;   /* the header's boxes, set by menu_draw: the search pill, the language button */
static int g_menu_walk_pct;    /* slider mirror of input.cfg walk_speed */
static int menu_find_item(int mi, int *sec, int *row);
static MENU_NOINLINE void menu_search_open(int on);
static MENU_NOINLINE void menu_sync_scroll(void);
/* the save-state slot card (qol_plat.c): shown in place of the live preview while a slot row is selected */
static int g_slot_preview_shown;
static void plat_qol_slot_preview(const UiWorkspaceLayout *wl, int slot, int row);
static void plat_qol_menu_drawn(int fb_w, int fb_h);
int plat_text_entry(const char *initial, char *out, size_t n, unsigned max_len);   /* below (Name Entry) */
int plat_name_entry(const char *initial, char *out, size_t n, unsigned max_len);   /* below (Name Entry) */

static int g_bind_pad;
static int g_bind_wait = -1;
static int g_bind_click;         /* the mouse button that went down while a binding waits */
static int g_confirm_mi = -1;
static uint32_t g_confirm_pad;   /* the active controller when g_confirm_mi was armed (0: none) */
/* F8: "Reset controls to default" as armed: the device, and for a controller its target and scope
 * (input_pad_reset_arm); confirm resets that, whichever controller is active by then */
static int g_bind_reset_pad;
static InputPadReset g_bind_reset;
static uint64_t g_confirm_shown_ns;   /* since when the question asked now is seen (menu_confirm_shown); 0: it is not */
static int g_confirm_drawn;           /* the last picture asks a question (it may be over since); 2: where it can be seen */
static int g_confirm_away;            /* the window has lost the focus or its place on the screen, and no press came since */
static int g_confirm_swaps;           /* a picture has reached the screen since the menu opened (as SDL says) */
static uint64_t g_poll_ns, g_poll_prev_ns;   /* when this poll for events began, and the one before */
static uint64_t g_input_ns;           /* when the event in hand was made (menu_confirm_event) */
static int g_input_other;             /* ... it is a key pressed in the window without the menu (separate windows) */
static int g_confirm_other;           /* such a key would have answered the question asked now (menu_exec_confirm) */
static int g_hover_row = -1;
static int g_hover_sec = -1;
static float g_menu_scroll_y;
static UiRect g_confirm_at;           /* the Confirm button of the question in the last picture that asked one */
static uint64_t g_confirm_placed_ns;  /* since when it is seen there (menu_confirm_moved); 0: it is not yet */
static int g_slider_drag_mi = -1;
static int g_scroll_drag;
static uint64_t g_menu_opened_ns;               /* menu_run_begin(): when the menu opened */
#define MENU_R3_GRACE_NS 250000000ull           /* R3 this soon after opening is ignored (see menu_event) */
#ifdef ALBW_ANDROID
static int g_input_hint_kind = 2; /* 0 = keyboard, 1 = gamepad, 2 = touch */
#else
static int g_input_hint_kind;     /* 0 = keyboard, 1 = gamepad, 2 = touch */
#endif
static UiWorkspaceLayout g_menu_wl;
static int g_menu_wl_items[UI_MAX_VISIBLE_ROWS];   /* whose its rows are */
static int g_menu_wl_valid;
static int g_menu_ensured_sec = -1;
static int g_menu_ensured_sel = -1;
static char g_menu_note_live[UI_NOTE_BYTES];

/* ALBW_MENU_EVENT_BLOCK_BEGIN (the menu's own language: SPEC-menu-language 3, 4) */
static int g_menu_lang_env = -1;       /* ALBW_MENU_LANGUAGE: in place of the saved setting until one is picked; -1: not set */
static int g_menu_lang_auto = ML_EN;   /* the language that Auto means */
static int g_menu_lang_focus;          /* the button in the header has the focus, and no row; g_menu_sel stays a row */
static int g_hover_lang;               /* the mouse is over it */
static int menu_lang_setting(void) { return g_menu_lang_env >= 0 ? g_menu_lang_env : g_layout_cfg.menu_language; }
static MENU_NOINLINE void menu_lang_choose(int setting);
static MENU_NOINLINE void menu_lang_open(int from_button);

/* what the picker's entry says, and the row in File */
static MENU_NOINLINE void menu_lang_entry(char *buf, size_t n, int setting) {
    if (setting) ui_fmt(buf, n, "%s", UI_NAME(ui_lang_name(setting)));
    /* TR: the first line of the list of languages: the program chooses the language itself; %s is the one it chose, in that
     * language, e.g. "Deutsch" */
    else ui_fmt(buf, n, TRF(ENTRY, "Auto: %s"), UI_NAME(ui_lang_name(g_menu_lang_auto)));
}
/* ALBW_MENU_EVENT_BLOCK_END */

/* the name of the picker's row, there and as the detail card's title: its English words too, for who cannot read this menu
 * (cmcrann, #201). The space between them breaks no line. */
static MENU_NOINLINE const char *menu_lang_label(char *buf, size_t n) {
    /* TR: the language of this menu, not of the game's own texts; the program adds "(Menu language)" behind it */
    ui_fmt(buf, n, menu_lang_english() ? "%s" : "%s (Menu\u00a0language)", TR(LABEL, "Menu language"));
    return buf;
}

static MENU_NOINLINE void menu_disarm_confirm(void) {
    if (g_confirm_mi >= 0) g_menu_wl_valid = 0;
    g_confirm_mi = -1;
    g_confirm_shown_ns = 0;
}

static void menu_arm_confirm(int i) {
    g_confirm_mi = i;
    g_confirm_pad = input_active_pad(NULL, 0);   /* whose buttons the prompt's legend names */
    if (i == MI_BIND_RESET) {
        g_bind_reset_pad = g_bind_pad;
        input_pad_reset_arm(&g_bind_reset);
    }
    g_confirm_shown_ns = 0;
    g_confirm_other = 0;
    g_menu_wl_valid = 0;
}

/* An answer (a key, a button, a click, a tap) counts if it was made when its question had been seen for 350 ms, and its buttons
 * where they are now: the second press of a double press is none, nor is one that was only found late (a slow picture, a slow
 * disk) */
static int menu_confirm_ready(void) {
    uint64_t since = g_confirm_shown_ns > g_confirm_placed_ns ? g_confirm_shown_ns : g_confirm_placed_ns;
    return g_confirm_shown_ns && g_confirm_placed_ns && g_input_ns >= since + 350000000ull;
}

static MENU_NOINLINE void menu_enter_zoom_preview(void);

static int g_warp_course = -1, g_warp_room = 1;
static int g_spawn_sel;
static const int menu_speeds[] = { 25, 50, 100, 200, 0 };

static const char *const UI_SEC_NAMES[UI_SEC_COUNT] = {
    /* TR: a section of this menu. The game itself: resume, save states, language, reset, quit; not a computer file */
    N_(TAB, "File"),
    /* TR: a section of this menu. The picture: scale, brightness, filters, menu size; must differ from "Screens" */
    N_(TAB, "Display"),
    /* TR: a section of this menu. The two screens of the 3DS, their windows and their arrangement */
    N_(TAB, "Screens"),
    /* TR: a section of this menu. Keys, buttons, vibration; the volume too */
    N_(TAB, "Controls"),
    /* TR: a section of this menu. Updates, logs, bug report, about */
    N_(TAB, "Support"),
    /* TR: a section of this menu. Settings most players never need */
    N_(TAB, "Advanced"),
};

/* in English, also for the log: TRV() where it is shown */
static const char *bind_action_label(int a) {
    static const char *const LABELS[IN_ACTION_COUNT] = {
        "A", "B", "X", "Y", "L", "R", "ZL", "ZR", "Start", "Select",
        N_(LABEL, "D-Pad Up"), N_(LABEL, "D-Pad Down"), N_(LABEL, "D-Pad Left"), N_(LABEL, "D-Pad Right"),
        /* TR: the 3DS's round pad, which moves Link */
        N_(LABEL, "Circle Pad Up"), N_(LABEL, "Circle Pad Down"), N_(LABEL, "Circle Pad Left"), N_(LABEL, "Circle Pad Right"),
        /* TR: the small second stick of the New 3DS */
        N_(LABEL, "C-Stick Up"), N_(LABEL, "C-Stick Down"), N_(LABEL, "C-Stick Left"), N_(LABEL, "C-Stick Right"),
        /* TR: the key or button that opens this menu (F1, a press of the left stick) */
        N_(LABEL, "Input Menu"),
        /* TR: the key that opens this menu too (Esc) */
        N_(LABEL, "Esc Menu"),
        /* TR: the key or button that brings up the bottom screen, the game's menu, in single-screen mode */
        N_(LABEL, "Bottom Menu"),
        /* TR: an action: Link walks slowly while its key is held */
        N_(LABEL, "Walk"),
    };
    return (unsigned)a < IN_ACTION_COUNT ? LABELS[a] : "?";
}

static int g_menu_note_new;
__attribute__((format(printf, 1, 2)))
static MENU_NOINLINE void menu_set_note(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_menu_note, sizeof g_menu_note, fmt, ap);
    va_end(ap);
    ui_utf8_trim(g_menu_note);
    snprintf(g_menu_note_live, sizeof g_menu_note_live, "%s", g_menu_note);
    g_menu_note_new = 1;
}
/* once a frame: a note stands there while its row is selected (the one selected when it is first drawn); then its place is
 * the help's and the footer's again */
static MENU_NOINLINE void menu_note_drawn(void) {
    static int cur, sel;
    int at = g_menu_lang_focus ? -1 : g_menu_sel;   /* -1: the language button */
    if (g_menu_note_new) cur = g_menu_cur, sel = at;
    else if (cur != g_menu_cur || sel != at) g_menu_note_live[0] = 0;
    g_menu_note_new = 0;
}

/* Display > Frame rate: 60 or 120 Hz (layout.cfg frame_rate; over ALBW_FPS from now on). Applies at once: frame
 * interpolation on / off for it and the swap interval (platform.c plat_frame_rate_apply) */
static MENU_NOINLINE void menu_frame_rate_set(int fr) {
    g_layout_cfg.frame_rate = fr == 120 ? 120 : 60;
    g_fps_env = 0;
    plat_frame_rate_apply(1);
    plat_layout_changed();   /* saved */
    fprintf(stderr, "platform: frame rate %d (Esc menu)\n", plat_frame_rate());
    if (plat_frame_rate() == 120 && !g_sub.active)
        /* TR: %s is the reason, e.g. "the display does not run at 120 Hz" */
        menu_set_note(TRF(NOTE, "Saved; 120 Hz is off here: %s"), TRV(pace_sub_reason_name(g_sub_reason)));
}

/* PR #152 D4: the profile a controller edit changes: the active controller's [gamepad <GUID>] override when
 * that sets the field (the menu labels such rows "this controller"), else the [gamepad] defaults (inherited
 * fields; with an override section, "all controllers"). field: an InAction, or IN_EDIT_LAYOUT. *scope: 1 this
 * controller, 2 all controllers while the active one has its own section, 0 the defaults otherwise. */
static MENU_NOINLINE InputPadProfile *menu_pad_profile(InputConfig *c, int field, int *scope) {
    char guid[33];
    int ov = 0, has = 0;
    if (!input_active_pad_guid(guid, sizeof guid))
        for (int k = 0; k < c->n_overrides; k++) has |= !strcasecmp(c->overrides[k].guid, guid);
    InputPadProfile *p = input_edit_profile(c, guid, field, &ov);
    if (scope) *scope = ov ? 1 : has ? 2 : 0;
    return p;
}
/* the label of a row that edits such a field, with its scope */
static void menu_scoped_label(char *buf, size_t n, const char *label, int scope) {
    /* TR: %s is an action or a setting, e.g. "D-Pad Up"; the change is for the controller in use only */
    if (scope == 1) ui_fmt(buf, n, TRF(LABEL, "%s (this controller)"), label);
    /* TR: %s is an action or a setting, e.g. "D-Pad Up"; the change is for every controller */
    else if (scope == 2) ui_fmt(buf, n, TRF(LABEL, "%s (all controllers)"), label);
    else ui_fmt(buf, n, "%s", label);
}

/* reset: back to the default (the defaults' value, or an override's field cleared: it inherits again) */
static MENU_NOINLINE void bind_set_ex(int a, const char *name, int reset) {
    InputConfig c;
    input_get_config(&c);
    int scope = 0;
    char *dst = g_bind_pad ? menu_pad_profile(&c, a, &scope)->bind[a] : c.key[a];
    /* an override's "" inherits: clearing a controller's own binding writes "none" (unbound) */
    snprintf(dst, IN_BIND_LEN, "%s", scope == 1 && reset ? "" : scope == 1 && !name[0] ? "none" : name);
    if (input_set_config(&c) == 0 && input_save(NULL) == 0) {
        const char *act = TRV(bind_action_label(a));
        if (reset)
            menu_set_note(scope == 1 ?
                              /* TR: %s is an action, e.g. "Walk". This controller had a button of its own for it; now the
                               * button that all controllers share does it again, which need not be the default one */
                              TRF(NOTE, "%s uses the shared binding again (saved)")
                          : scope == 2 ?
                              /* TR: %s is an action whose button is the default one again for all controllers without one of
                               * their own, e.g. "Walk" */
                              TRF(NOTE, "%s reset (saved (all controllers))") :
                              /* TR: %s is an action whose key or button is the default one again, e.g. "Walk" */
                              TRF(NOTE, "%s reset (saved)"), act);
        else if (name[0])
            menu_set_note(scope == 1 ?
                              /* TR: an action, e.g. "Walk", and its new key or button, e.g. "Left Shift" */
                              TRF(NOTE, "%s = %s (saved (this controller))")
                          : scope == 2 ?
                              /* TR: an action, e.g. "Walk", and its new key or button, e.g. "Left Shift" */
                              TRF(NOTE, "%s = %s (saved (all controllers))") :
                              /* TR: an action, e.g. "Walk", and its new key or button, e.g. "Left Shift" */
                              TRF(NOTE, "%s = %s (saved)"), act, UI_NAME(name));
        else
            menu_set_note(scope == 1 ?
                              /* TR: %s is an action that no key or button does now, e.g. "Walk" */
                              TRF(NOTE, "%s cleared (saved (this controller))")
                          : scope == 2 ?
                              /* TR: %s is an action that no key or button does now, e.g. "Walk" */
                              TRF(NOTE, "%s cleared (saved (all controllers))") :
                              /* TR: %s is an action that no key or button does now, e.g. "Walk" */
                              TRF(NOTE, "%s cleared (saved)"), act);
        if (scope == 1 && reset) name = strcasecmp(c.pad.bind[a], "none") ? c.pad.bind[a] : "";   /* the one it inherits now */
        /* TR: beside an action's name: it has no key or button now */
        ui_osd_toast(bind_action_label(a), name[0] ? UI_NAME(name) : TR(TOAST, "Cleared"), 1, 1500);
    } else {
        /* TR: %s is the reason, in English, e.g. "cannot write input.cfg" */
        menu_set_note(TRF(NOTE, "Cannot save: %s"), UI_NAME(input_last_error()));
    }
}
static MENU_NOINLINE void bind_set(int a, const char *name) { bind_set_ex(a, name, 0); }

/* after "Reset controls to default", saved. scope: 1 this controller's own bindings are gone, 0 the shared ones are the
 * defaults again (input_pad_reset_apply), else the keyboard's */
static MENU_NOINLINE void menu_say_bindings_reset(int scope) {
    if (scope == 1) {
        /* TR: this controller had bindings of its own; they are gone and it uses the ones that all controllers share */
        menu_set_note("%s", TR(NOTE, "Own bindings removed; shared ones apply (saved)"));
        ui_osd_toast(N_(TOAST, "Controls"), /* TR: this controller's own ones; now it uses the ones that all controllers share */
                     TR(TOAST, "Own bindings removed"), 1, 1600);
    } else if (scope == 0) {
        /* TR: the bindings that all controllers share are the defaults again; a controller that has its own keeps them */
        menu_set_note("%s", TR(NOTE, "Shared bindings reset; controllers' own ones stay (saved)"));
        ui_osd_toast(N_(TOAST, "Controls"), /* TR: the bindings that all controllers share are the defaults again */
                     TR(TOAST, "Shared bindings reset"), 1, 1600);
    } else {
        menu_set_note("%s", TR(NOTE, "Keyboard bindings restored to defaults (saved)"));
        ui_osd_toast(N_(TOAST, "Controls"), /* TR: the keyboard's keys are the default ones again */
                     TR(TOAST, "Defaults restored"), 1, 1600);
    }
}

/* after "Reload input.cfg": what input_reload returned */
static MENU_NOINLINE void menu_say_reloaded(int r) {
    if (r == 0)
        /* TR: %s is the file with the keys and buttons, e.g. "~/.config/albw-port/input.cfg" */
        menu_set_note(TRF(NOTE, "Reloaded %s"), input_config_path());
    else if (r == 1)
        /* TR: there is no such file, so the default keys and buttons apply; %s is the file, e.g.
         * "~/.config/albw-port/input.cfg" */
        menu_set_note(TRF(NOTE, "File not found, defaults used: %s"), input_config_path());
    else if (r == 2)
        /* TR: the file with the keys and buttons was read, but some of its lines are wrong and were left out; %s says which
         * ones, in English, e.g. "line 3: bad setting" */
        menu_set_note(TRF(NOTE, "Reloaded; skipped: %s"), UI_NAME(input_last_error()));
    else
        /* TR: the file cannot be read; the keys and buttons in use stay as they are; %s is the file, e.g.
         * "~/.config/albw-port/input.cfg" */
        menu_set_note(TRF(NOTE, "Cannot read, nothing changed: %s"), input_config_path());
}
/* ALBW_MENU_ROWS_BLOCK_END */

static MENU_NOINLINE void warp_init(void) {
    if (g_warp_course >= 0) return;
    int c, r;
    if (dbg_in_game() && dbg_area(&c, &r) && dbg_courses[c].label && r <= dbg_courses[c].rooms)
        g_warp_course = c, g_warp_room = r;
}
static int warp_course(void) { return g_warp_course >= 0 ? g_warp_course : 0; }

static MENU_NOINLINE const char *spawn_choice(int *k, int *n) {
    int count = 0;
    dbg_enemy_here(-1, &count);
    if (n) *n = count;
    if (!dbg_in_game() || !count) return NULL;
    int i = g_spawn_sel % count;
    if (k) *k = i;
    return dbg_enemy_here(i, NULL);
}

static MENU_NOINLINE void menu_gl_init(void) {
    ui_gl_init();
}

static SDL_Window *menu_window(void) {
    if (g_separate && !layout_separate_visible(&g_layout_cfg, SCREEN_TOP) && win_bottom)
        return win_bottom;
    return win;
}

static int menu_fullscreen(void) {
    return (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) != 0;
}

static const char *log_file(void) {
    const char *p = getenv("ALBW_LOG_FILE");
    return p && *p ? p : NULL;
}

/* ------------------------------------------------------------------ Updater sync (ss_convert ABI kept) */
/* ALBW_MENU_ROWS_BLOCK_BEGIN */
static MENU_NOINLINE int menu_upd_install_armed(void) {
    return g_confirm_mi == MI_UPD_INSTALL;
}

static MENU_NOINLINE void menu_upd_install_label(char *buf, size_t n) {
    char v[ALBW_UPD_VER_MAX + 2];
    int ver = update_ui_available(v, sizeof v);
    if (menu_upd_install_armed()) {
        /* TR: a question that waits for Confirm: end the game and install the update? Another line warns of the loss of
         * progress, so keep this one short, but say both. %s is the new version, e.g. "v0.8.0" */
        if (ver) ui_fmt(buf, n, TRF(LABEL, "Quit & update to %s?"), v);
        /* TR: a question that waits for Confirm: end the game and install the update? Another line warns of the loss of
         * progress, so keep this one short, but say both */
        else ui_fmt(buf, n, "%s", TR(LABEL, "Quit & update now?"));
    } else {
        /* TR: %s is the new version, e.g. "v0.8.0" */
        if (ver) ui_fmt(buf, n, TRF(LABEL, "Update to %s now"), v);
        else ui_fmt(buf, n, "%s", TR(LABEL, "Update now"));
    }
}
/* ALBW_MENU_ROWS_BLOCK_END */

static MENU_NOINLINE void menu_upd_install_exit(void) {
    if (update_ui_write_install_request() != 0) {
        fprintf(stderr, "update: failed to write one-shot install request token\n");
        menu_set_note("%s", TR(NOTE, "Cannot start the update: its request file cannot be written"));
        return;
    }
    fprintf(stderr, "update: handoff to the launcher for install (exit %d)\n", ALBW_UPD_EXIT_INSTALL);
    fflush(NULL);
    plat_shutdown();
    fflush(NULL);
    _exit(ALBW_UPD_EXIT_INSTALL);
}

static MENU_NOINLINE void menu_about_sync(void) {
    /* Kept out-of-line for ss_convert never_blocks ABI stability; items built dynamically by section */
    (void)update_ui_startup_status();
}

static MENU_NOINLINE void menu_update_sync(void) {
    update_ui_set_enabled(g_layout_cfg.update_check);
    if (update_ui_poll()) {
        char v[ALBW_UPD_VER_MAX + 2];
        if (update_ui_available(v, sizeof v))
            fprintf(stderr, "update: %s is available (Esc > Support)\n", v);
    }
    menu_about_sync();
}

static MENU_NOINLINE void menu_upd_install_press(void) {
    menu_update_sync();
    if (!update_ui_can_install()) {
        menu_disarm_confirm();
        menu_set_note("%s", TR(NOTE, "In-app update is not available for this release"));
        return;
    }
    if (!menu_upd_install_armed()) {
        menu_arm_confirm(MI_UPD_INSTALL);
        return;
    }
    menu_disarm_confirm();
    menu_upd_install_exit();
}

/* ------------------------------------------------------------------ Logs & Save Sets */
#define LOG_COPY_MAX (96 * 1024)
static MENU_NOINLINE void log_copy(void) {
    const char *path = log_file();
    if (!path) {
        menu_set_note("%s", TR(NOTE, "No log file: started from a terminal (output is in console)"));
        /* TR: the log could not be copied: the game was started from a terminal and has no log file */
        ui_osd_toast(N_(TOAST, "Log Copy"), TR(TOAST, "No file (terminal)"), 0, 1800);
        return;
    }
    fflush(stderr);
    FILE *f = fopen(path, "rb");
    /* TR: %s is a file, e.g. "~/.local/state/albw-port/last-run.log" */
    if (!f) { menu_set_note(TRF(NOTE, "Cannot read %s"), path); return; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f), from = n > LOG_COPY_MAX ? n - LOG_COPY_MAX : 0;
    fseek(f, from, SEEK_SET);
    char *buf = (char *)malloc(LOG_COPY_MAX + 512);
    if (!buf) { fclose(f); return; }
    const char *ver = getenv("ALBW_VERSION");
    const char *ren = (const char *)glGetString(GL_RENDERER);
    int h = snprintf(buf, 400, "ALBW native port %s | %s | %s\n%s",
                     ver && *ver ? ver : "(version unknown)", SDL_GetPlatform(),
                     ren ? ren : "(unknown)", from ? "[log start cut off]\n" : "");
    size_t hoff = h < 0 ? 0u : ((size_t)h >= 400u ? 399u : (size_t)h);
    size_t got = fread(buf + hoff, 1, LOG_COPY_MAX, f);
    fclose(f);
    buf[hoff + got] = 0;
    if (SDL_SetClipboardText(buf)) {
        menu_set_note(TRF(NOTE, "Log copied (%zu KB): paste into your GitHub issue"), (hoff + got + 1023) / 1024);
        ui_osd_toast(N_(TOAST, "Log Copied"), TR(TOAST, "In clipboard"), 1, 1800);
    } else {
        /* TR: %s is the system's reason, in English, e.g. "Clipboard is not available" */
        menu_set_note(TRF(NOTE, "Cannot copy: %s"), UI_NAME(SDL_GetError()));
    }
    free(buf);
}

static MENU_NOINLINE void log_enable(void) {
    /* TR: %s is the log file, e.g. "~/.local/state/albw-port/last-run.log" */
    if (log_file()) { menu_set_note(TRF(NOTE, "Logging active: %s"), log_file()); return; }
    const char *home = getenv("HOME"), *xs = getenv("XDG_STATE_HOME");
    static char path[1024];
    if (xs && *xs) snprintf(path, sizeof path, "%s/albw-port/", xs);
    else snprintf(path, sizeof path, "%s/.local/state/albw-port/", home && *home ? home : ".");
    SDL_CreateDirectory(path);
    strncat(path, "last-run.log", sizeof path - strlen(path) - 1);
    int rot = qol_rotate_log(path);   /* the previous log stays as last-run.log.1 (bug reports) */
    /* TR: %s is a file, e.g. "~/.local/state/albw-port/last-run.log" */
    if (!freopen(path, rot < 0 ? "a" : "w", stderr)) { menu_set_note(TRF(NOTE, "Cannot write %s"), path); return; }
    setvbuf(stderr, NULL, _IONBF, 0);
    static char env[1100];
    snprintf(env, sizeof env, "ALBW_LOG_FILE=%s", path);
    putenv(env);
    /* TR: %s is the log file, e.g. "~/.local/state/albw-port/last-run.log" */
    menu_set_note(TRF(NOTE, "Logging to %s"), path);
    /* TR: the game now writes its log to a file */
    ui_osd_toast(N_(TOAST, "Logging"), TR(TOAST, "Enabled"), 1, 1600);
}

static MENU_NOINLINE void log_folder(void) {
    const char *path = log_file();
    if (!path) { menu_set_note("%s", TR(NOTE, "No log file: started from a terminal")); return; }
    char dir[1024], url[1100];
    snprintf(dir, sizeof dir, "%s", path);
    for (char *c = dir; *c; c++) if (*c == '\\') *c = '/';
    char *sl = strrchr(dir, '/');
    if (sl) *sl = 0;
    snprintf(url, sizeof url, dir[1] == ':' ? "file:///%s" : "file://%s", dir);
    /* TR: %s is a folder, e.g. "~/.local/state/albw-port" */
    if (!SDL_OpenURL(url)) menu_set_note(TRF(NOTE, "Cannot open folder: %s"), dir);
}

const char *albw_save_root(void);
int albw_save_hold(void);
void albw_save_release(void);
int albw_list_subdirs(const char *dir, char (*names)[64], int max);
static int set_armed(void) {
    return g_confirm_mi == MI_SET_LOAD;
}

static void set_dirs(char *sets, size_t n, char *backup, size_t m) {
    char root[1024];
    snprintf(root, sizeof root, "%s", albw_save_root());
    char *sl = strrchr(root, '/');
    if (!sl) sl = strrchr(root, '\\');
    if (sl) *sl = 0;
    snprintf(sets, n, "%s/save-sets", root);
    snprintf(backup, m, "%s/save-backup", root);
}

static int set_cmp(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

static MENU_NOINLINE void set_scan(void) {
    char sets[1100], bk[1100];
    set_dirs(sets, sizeof sets, bk, sizeof bk);
    char keep[64] = "";
    if (set_n) snprintf(keep, sizeof keep, "%s", set_names[set_sel]);
    mkdir(sets, 0755);
    set_n = albw_list_subdirs(sets, set_names, SET_MAX);
    qsort(set_names, (size_t)set_n, sizeof set_names[0], set_cmp);
    set_sel = 0;
    for (int k = 0; k < set_n; k++) if (!strcmp(set_names[k], keep)) set_sel = k;
    if (set_armed() && (!set_n || strcmp(set_names[set_sel], keep))) menu_disarm_confirm();   /* the set asked about is gone */
    set_scanned = 1;
}
static void set_scan_once(void) { if (!set_scanned) set_scan(); }

/* 0; -1: from cannot be read; 1: to cannot be written; 2: something has that name already. to is always a new file: what
 * is there, also a link into the game's saves, is neither written to nor removed */
static int copy_file(const char *from, const char *to) {
    FILE *in = fopen(from, "rb");
    if (!in) return -1;
    int fd = open(to, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd < 0) {
        int taken = errno == EEXIST;
        fclose(in);
        return taken ? 2 : 1;
    }
    FILE *out = fdopen(fd, "wb");
    if (!out) {
        close(fd);
        fclose(in);
        remove(to);
        return 1;
    }
    char buf[8192];
    size_t k;
    int rc = 0;
    while ((k = fread(buf, 1, sizeof buf, in)) > 0)
        if (fwrite(buf, 1, k, out) != k) { rc = 1; break; }
    if (ferror(in)) rc = -1;
    fclose(in);
    int bad = fflush(out) != 0;
    if (!bad) bad = fsync(fileno(out)) != 0;   /* on disk before it takes a save's place */
    if ((fclose(out) != 0 || bad) && !rc) rc = 1;
    if (rc != 0) remove(to);
    return rc;
}

/* 1: the same; 0: not; -1: one of them cannot be read */
static int same_file(const char *a, const char *b) {
    FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
    int same = fa && fb ? 1 : -1;
    while (same == 1) {
        char x[4096], y[4096];
        size_t nx = fread(x, 1, sizeof x, fa), ny = fread(y, 1, sizeof y, fb);
        if (ferror(fa) || ferror(fb)) same = -1;
        else if (nx != ny || memcmp(x, y, nx)) same = 0;
        else if (nx == 0) break;
    }
    if (fa) fclose(fa);
    if (fb) fclose(fb);
    return same;
}

/* 1: a file that can be read; 0: nothing has that name; -1: something has it that cannot be read (a link to a file that
 * is gone too) */
static int file_there(const char *p) {
    struct stat st;
    FILE *f = fopen(p, "rb");
    if (f) { fclose(f); return 1; }
    return errno == ENOENT && lstat(p, &st) != 0 && errno == ENOENT ? 0 : -1;
}

#define SET_FILES 4
static const char *const set_files[SET_FILES] = { "Save_0.bin", "Save_1.bin", "Save_2.bin", "SaveCommon.bin" };

/* file k in dir; made: its copy there, NAME.new, or NAME.new2 .. if that name is taken */
static void set_path(char out[1500], const char *dir, int k, int made) {
    char no[12] = "";
    if (made > 1) snprintf(no, sizeof no, "%d", made);
    snprintf(out, 1500, "%s/%s%s%s", dir, set_files[k], made ? ".new" : "", no);
}

static MENU_NOINLINE int set_load_backup(const char *dst, const char *bdir, const char *bk) {
    if (mkdir(bk, 0755) != 0 && errno != EEXIST) return -1;
    if (mkdir(bdir, 0755) != 0) return -1;
    for (int k = 0; k < SET_FILES; k++) {
        char a[1500], b[1500];
        set_path(a, dst, k, 0);
        set_path(b, bdir, k, 0);
        int there = file_there(a);
        if (there < 0 || (there && copy_file(a, b) != 0)) return -1;
    }
    return 0;
}

/* a copy beside the game's file k (made[k]: which; 0: none) */
static int set_copy(const char *from, const char *dst, int k, int *made) {
    char b[1500];
    int rc = 2;
    for (made[k] = 0; rc == 2 && made[k] < 100;) {
        set_path(b, dst, k, ++made[k]);
        rc = copy_file(from, b);
    }
    if (rc) made[k] = 0;
    return rc;
}

/* the copies made here that did not take a save's place */
static void set_unstage(const char *dst, const int *made) {
    char b[1500];
    for (int k = 0; k < SET_FILES; k++) {
        if (!made[k]) continue;
        set_path(b, dst, k, made[k]);
        remove(b);
    }
}

/* the set's file k: in its folder, or in savedata/ there. As file_there */
static int set_file(char *a, size_t n, const char *sets, int k) {
    struct stat st;
    snprintf(a, n, "%s/%s/%s", sets, set_names[set_sel], set_files[k]);
    int there = file_there(a);
    if (there) return there;
    snprintf(a, n, "%s/%s/savedata", sets, set_names[set_sel]);
    /* EOVERFLOW: it is there, but the 32-bit build's stat cannot report a 64-bit inode number (as plat_mkdirs) */
    if (stat(a, &st) != 0 && errno != EOVERFLOW) return errno == ENOENT && lstat(a, &st) != 0 && errno == ENOENT ? 0 : -1;
    snprintf(a, n, "%s/%s/savedata/%s", sets, set_names[set_sel], set_files[k]);
    return file_there(a);
}

/* The set's files beside the game's: the game's own are not touched. How many; -1: one of them cannot be copied (the
 * note says which) */
static MENU_NOINLINE int set_stage(const char *sets, const char *dst, int *made) {
    int got = 0;
    for (int k = 0; k < SET_FILES; k++) {
        char a[1500];
        int there = set_file(a, sizeof a, sets, k);
        if (!there) continue;
        int rc = there < 0 ? -1 : set_copy(a, dst, k, made);
        if (rc) {
            menu_set_note(rc < 0 ? TRF(NOTE, "Cannot read %s") : TRF(NOTE, "Cannot write %s"),
                          rc < 0 ? a + strlen(sets) + 1 : set_files[k]);
            set_unstage(dst, made);
            return -1;
        }
        got++;
    }
    return got;
}

/* Each copy takes its save's place. One that cannot: those before it get their old content back (from bdir; !bdir: it was
 * the same) or go (had: the files the game had), and -1. If that fails too, the note says where the old ones are */
static MENU_NOINLINE int set_commit(const char *dst, const char *bdir, int *made, int had) {
    char a[1500], b[1500], old[1500];
    int k, done = 0, mixed = 0;
    for (k = 0; k < SET_FILES; k++) {
        if (!made[k]) continue;
        set_path(a, dst, k, made[k]);
        set_path(b, dst, k, 0);
        if (rename(a, b) != 0) break;
        made[k] = 0;
        done |= 1 << k;
    }
    if (k == SET_FILES) return 0;
    menu_set_note(TRF(NOTE, "Cannot write %s"), set_files[k]);
    while (k--) {
        if (!(done >> k & 1)) continue;
        set_path(b, dst, k, 0);
        if (!(had >> k & 1)) {
            if (remove(b) == 0) continue;
            fprintf(stderr, "menu: cannot remove %s: it is the other save folder's, there was none before\n", b);
        } else {
            if (!bdir) continue;
            set_path(old, bdir, k, 0);
            if (set_copy(old, dst, k, made) == 0) {
                set_path(a, dst, k, made[k]);
                if (rename(a, b) == 0) { made[k] = 0; continue; }
            }
            fprintf(stderr, "menu: cannot put %s back: the old one is %s\n", b, old);
        }
        mixed = 1;
    }
    if (mixed && bdir)
        /* TR: only some of the game's saves could be replaced by another save folder's; save-backup is a folder,
         * %s the one in it with the saves from before, e.g. "1766500000" */
        menu_set_note(TRF(NOTE, "Only some saves were replaced; the old ones are in save-backup/%s"), UI_NAME(strrchr(bdir, '/') + 1));
    set_unstage(dst, made);
    return -1;
}

/* The chosen set's files take the place of the game's, which are held (albw_save_hold). 1: they have; 0: they have not,
 * the note says why */
static MENU_NOINLINE int set_switch(void) {
    char sets[1100], bk[1100], dst[1400], bdir[1300], a[1500], b[1500];
    set_dirs(sets, sizeof sets, bk, sizeof bk);
    snprintf(dst, sizeof dst, "%s/savedata", albw_save_root());
#ifndef ALBW_WINDOWS   /* savedata may be a link: all of this in the folder it leads to now (the Windows loader has no realpath) */
    char *real = realpath(dst, NULL);
    if (real && strlen(real) < sizeof dst) strcpy(dst, real);
    free(real);
#endif
    for (int k = 0; k < SET_FILES; k++) {
        set_path(a, dst, k, 0);
        /* (not lstat: EOVERFLOW, see set_file) EINVAL: no link. What cannot be told could be one */
        if (readlink(a, b, 1) < 0 && (errno == EINVAL || errno == ENOENT)) continue;
        /* a save that is a link, to another slot or a synced folder: the player's own arrangement, not ours to undo or to
         * follow. (savedata itself may be one) */
        fprintf(stderr, "menu: %s is a link, or cannot be looked at: no save folder is loaded over it\n", a);
        menu_set_note(TRF(NOTE, "Cannot write %s"), set_files[k]);
        return 0;
    }
    mkdir(dst, 0755);
    int made[SET_FILES] = {0}, got = set_stage(sets, dst, made), had = 0, differs = 0;
    if (got < 0) return 0;
    /* TR: %s is the name of a save set, e.g. "any-percent" */
    if (!got) { menu_set_note(TRF(NOTE, "Set %s has no Save_*.bin files"), UI_NAME(set_names[set_sel])); return 0; }
    for (int k = 0; k < SET_FILES && differs >= 0; k++) {
        set_path(a, dst, k, 0);
        set_path(b, dst, k, made[k]);
        int there = file_there(a), same = there > 0 && made[k] ? same_file(a, b) : 0;   /* one the set does not have: kept too */
        if (there > 0) had |= 1 << k;
        if (there < 0 || same < 0) differs = -1;
        else if (there && !same) differs = 1;
    }
    snprintf(bdir, sizeof bdir, "%s/%ld", bk, (long)time(NULL));
    if (differs < 0 || (differs && set_load_backup(dst, bdir, bk) != 0)) {
        set_unstage(dst, made);
        menu_set_note("%s", TR(NOTE, "Backup failed: save files left unchanged"));
        return 0;
    }
    if (set_commit(dst, differs ? bdir : NULL, made, had) != 0) return 0;
    fprintf(stderr, "menu: save set %s loaded (%d files%s%s)\n", set_names[set_sel], got,
            differs ? ", backup in " : ", no backup needed", differs ? bdir : "");
    return 1;
}

static MENU_NOINLINE void set_load(void) {
    set_scan();
    if (!set_n) {
        char sets[1100], bk[1100];
        set_dirs(sets, sizeof sets, bk, sizeof bk);
        menu_disarm_confirm();
        /* TR: a save set is a folder of practice saves; %s is where they go, e.g. "~/.local/share/albw-port/save-sets" */
        menu_set_note(TRF(NOTE, "No save sets: add folders to %s"), sets);
        return;
    }
    if (!set_armed()) {
        menu_arm_confirm(MI_SET_LOAD);
        return;
    }
    menu_disarm_confirm();
    if (!albw_save_hold()) {   /* the game is saving now */
        menu_set_note("%s", TR(NOTE, "Backup failed: save files left unchanged"));
        return;
    }
    if (set_switch()) plat_restart();   /* held to this process's end: what the game would still save is the old folder's */
    albw_save_release();
}

static void route_saveset(const char *name) {
    set_scan();
    for (int k = 0; k < set_n; k++) if (!strcmp(set_names[k], name)) set_sel = k;
    fprintf(stderr, "route: saveset %s (%d sets)\n", set_n ? set_names[set_sel] : "-", set_n);
    set_load();
    set_load();
}

/* ------------------------------------------------------------------ Sliders & Toggles */
static void menu_zoom_set(int percent) {
    if (plat_zoom_set(percent)) {
        char zval[16];
        ui_percent(zval, sizeof zval, g_layout_cfg.zoom);
        /* TR: the distance of the camera (the row "Camera zoom out"); Preview is the small picture of the game at the right */
        menu_set_note(TRF(NOTE, "Camera zoom %d%% saved. Press P or click Preview to test it in-game"), g_layout_cfg.zoom);
        /* TR: how far away the camera is, in percent */
        ui_osd_toast(N_(TOAST, "Camera zoom"), zval, 0, 1400);
    }
}

/* ALBW_MENU_ROWS_BLOCK_BEGIN */
static MENU_NOINLINE int *slider_ptr(int i, int *lo, int *hi, int *step) {
    if (i == MI_ZOOM) { *lo = LAYOUT_ZOOM_MIN; *hi = LAYOUT_ZOOM_MAX; *step = 10; return &g_layout_cfg.zoom; }
    if (i == MI_BRIGHT) { *lo = LAYOUT_PIC_MIN; *hi = LAYOUT_PIC_MAX; *step = 5; return &g_layout_cfg.brightness; }
    if (i == MI_CONTRAST) { *lo = LAYOUT_PIC_MIN; *hi = LAYOUT_PIC_MAX; *step = 5; return &g_layout_cfg.contrast; }
    if (i == MI_UI_SCALE) { *lo = LAYOUT_UI_SCALE_MIN; *hi = LAYOUT_UI_SCALE_MAX; *step = 5; return &g_layout_cfg.ui_scale; }
    if (i == MI_RUMBLE_SUSTAIN) { *lo = 0; *hi = 100; *step = 10; return &g_layout_cfg.rumble_sustain; }
    if (i == MI_VOLUME) { *lo = 0; *hi = 100; *step = 5; return &g_layout_cfg.volume; }
    if (i == MI_WALK_SPEED) {
        *lo = IN_WALK_MIN; *hi = IN_WALK_MAX; *step = 5;
        g_menu_walk_pct = input_walk_speed();
        return &g_menu_walk_pct;
    }
    return NULL;
}
/* ALBW_MENU_ROWS_BLOCK_END */

static MENU_NOINLINE void menu_slider_set(int i, int v) {
    int lo, hi, step;
    int *p = slider_ptr(i, &lo, &hi, &step);
    if (!p) return;
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    if (i == MI_ZOOM) { menu_zoom_set(v); return; }
    if (v == *p) return;
    *p = v;
    if (i == MI_RUMBLE_SUSTAIN) {
        rumble_set_sustain(v / 100.0f);
        if (layout_save(&g_layout_cfg, NULL))
            menu_set_note("%s", TR(NOTE, "Cannot save rumble sustain setting"));
    } else if (i == MI_VOLUME) {
        aud_out_set_volume(qol_volume_gain(v));
        if (layout_save(&g_layout_cfg, NULL)) menu_set_note("%s", TR(NOTE, "Cannot save volume setting"));
    } else if (i == MI_WALK_SPEED) {
        input_set_walk_speed(v);
        if (input_save(NULL)) menu_set_note(TRF(NOTE, "Cannot save: %s"), UI_NAME(input_last_error()));
    } else {
        plat_layout_changed();
    }
}

static MENU_NOINLINE void menu_shader_loading_toggle(void) {
    g_layout_cfg.shader_startup = !g_layout_cfg.shader_startup;
    plat_layout_changed();
    menu_set_note("%s", TR(NOTE, "Shader loading saved; applies on next launch"));
}

static MENU_NOINLINE void menu_rumble_low_hp_toggle(void) {
    g_layout_cfg.rumble_low_hp = !g_layout_cfg.rumble_low_hp;
    rumble_hooks_set_low_hp(g_layout_cfg.rumble_low_hp);
    if (layout_save(&g_layout_cfg, NULL))
        menu_set_note("%s", TR(NOTE, "Cannot save low-HP rumble setting"));
}

/* ------------------------------------------------------------------ Conflict Detection & Defaults */
/* ALBW_MENU_ROWS_BLOCK_BEGIN */
static int tok_eq_ci(const char *a, int alen, const char *b, int blen) {
    if (alen != blen) return 0;
    for (int i = 0; i < alen; i++) {
        unsigned char ca = (unsigned char)a[i], cb = (unsigned char)b[i];
        if (tolower(ca) != tolower(cb)) return 0;
    }
    return 1;
}

static int bind_is_empty(const char *s) {
    if (!s) return 1;
    while (*s == ' ' || *s == '\t') s++;
    if (!*s) return 1;
    const char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t')) e--;
    return tok_eq_ci(s, (int)(e - s), "none", 4);
}

typedef struct {
    const char *tok[3];
    int len[3];
    int nt;
} BindAltSpan;

static int bind_parse_alts(const char *s, BindAltSpan out[6]) {
    int na = 0;
    if (!s || !*s) return 0;
    const char *p = s;
    while (*p && na < 6) {
        while (*p == ' ' || *p == '\t' || *p == ',') p++;
        if (!*p) break;
        const char *e = p;
        while (*e && *e != ',') e++;
        BindAltSpan alt = { {0}, {0}, 0 };
        int skip_alt = 0;
        const char *q = p;
        while (q < e) {
            while (q < e && (*q == ' ' || *q == '\t' || *q == '&')) q++;
            if (q >= e) break;
            const char *te = q;
            while (te < e && *te != '&') te++;
            const char *tt = te;
            while (tt > q && (tt[-1] == ' ' || tt[-1] == '\t')) tt--;
            int tl = (int)(tt - q);
            if (tl > 0) {
                if (tok_eq_ci(q, tl, "auto", 4) || tok_eq_ci(q, tl, "none", 4)) {
                    skip_alt = 1;
                } else if (alt.nt < 3) {
                    int dup = 0;
                    for (int k = 0; k < alt.nt; k++) {
                        if (tok_eq_ci(alt.tok[k], alt.len[k], q, tl)) { dup = 1; break; }
                    }
                    if (!dup) {
                        alt.tok[alt.nt] = q;
                        alt.len[alt.nt] = tl;
                        alt.nt++;
                    }
                }
            }
            q = te;
        }
        if (!skip_alt && alt.nt > 0)
            out[na++] = alt;
        p = e;
    }
    return na;
}

static int bind_alt_is_subset(const BindAltSpan *sub, const BindAltSpan *sup) {
    if (sub->nt <= 0 || sub->nt > sup->nt) return 0;
    for (int i = 0; i < sub->nt; i++) {
        int found = 0;
        for (int j = 0; j < sup->nt; j++) {
            if (tok_eq_ci(sub->tok[i], sub->len[i], sup->tok[j], sup->len[j])) {
                found = 1;
                break;
            }
        }
        if (!found) return 0;
    }
    return 1;
}

static int bind_alts_conflict(const char *s1, int act1, const char *s2, int act2) {
    BindAltSpan a1[6], a2[6];
    int n1 = bind_parse_alts(s1, a1);
    int n2 = bind_parse_alts(s2, a2);
    for (int i = 0; i < n1; i++) {
        for (int j = 0; j < n2; j++) {
            int sub12 = bind_alt_is_subset(&a1[i], &a2[j]);
            int sub21 = bind_alt_is_subset(&a2[j], &a1[i]);
            if (sub12 && sub21) return 1;
            if (sub12 && act2 < IN_MENU) return 1;
            if (sub21 && act1 < IN_MENU) return 1;
        }
    }
    return 0;
}

static MENU_NOINLINE int menu_bind_conflict(int a, char *out, size_t n) {
    if (a < 0 || a >= IN_ACTION_COUNT) return 0;
    InputConfig c;
    input_get_config(&c);
    /* PR #152 D4: the active controller's effective bindings (its own where it sets them, else the inherited
     * [gamepad] ones), the ones its rows show and edit */
    const char *cur = g_bind_pad ? menu_pad_profile(&c, a, NULL)->bind[a] : c.key[a];
    if (bind_is_empty(cur)) return 0;
    int hits = 0;
    if (out && n) out[0] = 0;
    for (int b = 0; b < IN_ACTION_COUNT; b++) {
        if (b == a) continue;
        /* Single-screen toggle / menu hotkeys don't conflict across opposing domains unless literally same group, still flag clearly */
        const char *other = g_bind_pad ? menu_pad_profile(&c, b, NULL)->bind[b] : c.key[b];
        if (bind_alts_conflict(cur, a, other, b)) {
            if (out && n) {
                size_t len = strlen(out);
                /* TR: between the names of a list */
                ui_fmt(out + len, n - len, "%s%s", hits ? TR(PILL, ", ") : "", TRV(bind_action_label(b)));
            }
            hits++;
        }
    }
    return hits;
}

/* separate windows: which are shown (1 top, 2 bottom) */
static int menu_windows_shown(void) {
    return (layout_separate_visible(&g_layout_cfg, SCREEN_TOP) ? 1 : 0) |
           (layout_separate_visible(&g_layout_cfg, SCREEN_BOTTOM) ? 2 : 0);
}

/* What row i shows for the value v, in the menu's language: for the row itself and its "Default" pill */
static MENU_NOINLINE const char *menu_value_name(int i, int v) {
    static const char *const auto_nm[] = { N_(VALUE, "Off"), N_(VALUE, "On"), N_(VALUE, "Auto") };
    static const char *const rumble_nm[] = {
        N_(VALUE, "Off"),
        /* TR: strength of the controller's vibration */
        NC_(VALUE, "vibration", "Low"),
        /* TR: strength of the controller's vibration */
        NC_(VALUE, "vibration", "Medium"),
        /* TR: strength of the controller's vibration */
        NC_(VALUE, "vibration", "High"),
    };
    static const char *const fps_nm[] = {
        N_(VALUE, "Off"),
        /* TR: where the FPS number shows: in a small box over the picture */
        N_(VALUE, "Overlay"),
        /* TR: where the FPS number shows: in the window's title */
        NC_(VALUE, "show fps", "Title"),
    };
    switch (i) {
    case MI_LANG:
        /* TR: the game's language is the system's */
        return v ? ui_lang_name(v) : TR(VALUE, "System");
    case MI_MENU_LANG: return v ? ui_lang_name(v) : TR(VALUE, "Auto");
    case MI_RES: return "1x (400x240)";   /* the default; the row counts pixels */
    case MI_FRAME_RATE: return "60 Hz";   /* the default; the row says whether 120 Hz runs */
    case MI_FILTER:
        /* TR: how the picture is made larger: with soft edges */
        return v ? TR(VALUE, "Smooth")
                 /* TR: how the picture is made larger: with sharp pixels */
                 : TR(VALUE, "Crisp");
    case MI_VSYNC: return TRV(auto_nm[(unsigned)v < 3 ? v : LAYOUT_VSYNC_AUTO]);
    case MI_STYLE:
        /* TR: this menu with its sections at the side, as large as the window allows */
        return v ? TR(VALUE, "Workspace")
                 /* TR: this menu with its sections in a bar on top */
                 : TR(VALUE, "Compact");
    case MI_WINDOWS:
        /* TR: a window for each of the two 3DS screens */
        return v ? TR(VALUE, "Two windows")
                 /* TR: both 3DS screens in one window */
                 : TR(VALUE, "Joined");
    /* TR: the Tab key, or a press of the right stick */
    case MI_SS_START: return v ? "Start" : TR(VALUE, "Tab / right stick");
    case MI_PRESET:
        if (!g_separate) return TRV(layout_preset_name(v));
        /* which windows are shown */
        return v == 3 ? /* TR: both windows are open */ TR(VALUE, "Both")
             : v & 1  ? /* TR: only the top screen's window is open */ TR(VALUE, "Top only")
                      : /* TR: only the bottom screen's window is open */ TR(VALUE, "Bottom only");
    case MI_SWAP:
        /* TR: the 3DS screen that lies in front */
        if (g_layout_cfg.preset == LAYOUT_CUSTOM) return v == SCREEN_TOP ? TR(VALUE, "Top") : TR(VALUE, "Bottom");
        /* TR: the two 3DS screens have changed places */
        return v ? TR(VALUE, "Swapped")
                 /* TR: the two 3DS screens are in their usual places */
                 : TR(VALUE, "Default");
    case MI_TOUCH: return TRV(auto_nm[(unsigned)v < 3 ? v : LAYOUT_TOUCH_ON]);
    case MI_SCREEN2: return TRV(auto_nm[(unsigned)v < 3 ? v : LAYOUT_S2_AUTO]);
    case MI_RUMBLE: return TRV(rumble_nm[(unsigned)v < 4 ? v : LAYOUT_RUMBLE_HIGH]);
    case MI_CVD: return TRV(qol_cvd_name(v));
    /* TR: the sound goes to the device that the operating system uses */
    case MI_AUDIO_DEV: return TR(VALUE, "System default");
    case MI_UPD_CHECK: return !v ? TR(VALUE, "Off") : /* TR: the game looks for an update each time it starts */ TR(VALUE, "Every launch");
    case MI_SHADERS:
        /* TR: when the shaders are prepared: all of them, before the game starts */
        return v ? TR(VALUE, "At startup")
                 /* TR: when the shaders are prepared: each one while the game is played, when it is first needed */
                 : TR(VALUE, "In game");
    case MI_DBG_FPS: return TRV(fps_nm[(unsigned)v < 3 ? v : LAYOUT_FPS_OFF]);
    case MI_DBG_EFT:
    case MI_DBG_FOG: return v ? TR(VALUE, "On") : /* TR: the effect is not drawn */ TR(VALUE, "Off (Hidden)");
    default: return v ? TR(VALUE, "On") : TR(VALUE, "Off");
    }
}

static MENU_NOINLINE int menu_item_modified(int i, char *def_buf, size_t def_n) {
    const LayoutConfig *c = &g_layout_cfg;
    LayoutConfig def;
    layout_defaults(&def);
    if (def_buf && def_n) def_buf[0] = 0;
    if (i >= MI_BIND_BASE && i < MI_BIND_BASE + IN_ACTION_COUNT) {
        int a = i - MI_BIND_BASE;
        InputConfig cur, id;
        input_get_config(&cur);
        input_defaults(&id);
        /* a controller's own binding (D4): its default is the inherited [gamepad] one, which reset restores */
        int scope = 0;
        const char *sc = g_bind_pad ? menu_pad_profile(&cur, a, &scope)->bind[a] : cur.key[a];
        const char *sd = g_bind_pad ? (scope == 1 ? cur.pad.bind[a] : id.pad.bind[a]) : id.key[a];
        const char *nc = bind_is_empty(sc) ? "" : sc;
        const char *nd = bind_is_empty(sd) ? "" : sd;
        int tog = (cur.toggle >> a) & 1;   /* hold-to-toggle (T / right-stick click) */
        int mod = strcmp(nc, nd) != 0 || tog;
        if (mod && def_buf && tog)
            /* TR: %s is a key or controller button, e.g. "Left Shift". "hold": by default the action works only while the
             * key is held; this one is set so that one press turns it on and the next one off */
            ui_fmt(def_buf, def_n, TRF(PILL, "Default: %s, hold"), nd[0] ? UI_NAME(nd) : "-");
        else if (mod && def_buf)
            /* TR: %s is a value as the row shows it, or a key or controller button, e.g. "At startup" */
            ui_fmt(def_buf, def_n, TRF(PILL, "Default: %s"), nd[0] ? UI_NAME(nd) : "-");
        return mod;
    }
    int now, dv, percent = 0;   /* the value, the default */
    switch (i) {
    case MI_LANG: now = c->language, dv = def.language; break;
    case MI_MENU_LANG: now = menu_lang_setting(), dv = def.menu_language; break;
    case MI_FULLSCREEN: now = menu_fullscreen(), dv = def.fullscreen; break;
    case MI_RES: now = render_get_scale(), dv = def.render_scale; break;
    case MI_WIDE: now = plat_widescreen_effective(), dv = def.widescreen; break;
    case MI_ZOOM: now = c->zoom, dv = def.zoom, percent = 1; break;
    case MI_BRIGHT: now = c->brightness, dv = def.brightness, percent = 1; break;
    case MI_CONTRAST: now = c->contrast, dv = def.contrast, percent = 1; break;
    case MI_FILTER: now = c->linear_filter, dv = def.linear_filter; break;
    case MI_INTEGER: now = c->integer_scale, dv = def.integer_scale; break;
    case MI_VSYNC: now = c->vsync, dv = def.vsync; break;
    case MI_FRAME_RATE: now = plat_frame_rate(), dv = def.frame_rate; break;
    case MI_UI_SCALE: now = c->ui_scale, dv = def.ui_scale, percent = 1; break;
    case MI_STYLE: now = c->menu_centered, dv = def.menu_centered; break;
    case MI_WINDOWS: now = g_separate, dv = def.separate; break;
    case MI_SINGLE: now = c->single_screen, dv = def.single_screen; break;
    case MI_SS_START: now = c->ss_start, dv = def.ss_start; break;
    case MI_SS_ITEMS: now = c->ss_items, dv = def.ss_items; break;
    case MI_PRESET:
        if (g_separate) now = menu_windows_shown(), dv = 3;
        else now = c->preset, dv = def.preset;
        break;
    case MI_SWAP:
        if (c->preset == LAYOUT_CUSTOM) now = c->custom_front, dv = def.custom_front;
        else now = c->swap, dv = def.swap;
        break;
    case MI_TOUCH: now = c->touch_controls, dv = def.touch_controls; break;
    case MI_SCREEN2: now = c->second_screen, dv = def.second_screen; break;
    case MI_RUMBLE: now = c->rumble, dv = def.rumble; break;
    case MI_RUMBLE_SUSTAIN: now = c->rumble_sustain, dv = def.rumble_sustain, percent = 1; break;
    case MI_RUMBLE_LOW_HP: now = c->rumble_low_hp, dv = def.rumble_low_hp; break;
    case MI_CVD: now = c->cvd, dv = def.cvd; break;
    case MI_VOLUME: now = c->volume, dv = def.volume, percent = 1; break;
    case MI_AUDIO_DEV: now = c->audio_device[0] != 0, dv = 0; break;
    case MI_WALK_SPEED: now = input_walk_speed(), dv = IN_WALK_DEFAULT, percent = 1; break;
    case MI_LED: now = c->gamepad_led, dv = def.gamepad_led; break;
    case MI_BG_PAUSE: now = c->bg_pause, dv = def.bg_pause; break;
    case MI_BG_MUTE: now = c->bg_mute, dv = def.bg_mute; break;
    case MI_BG_INPUT: now = c->bg_input, dv = def.bg_input; break;
    case MI_UPD_CHECK: now = c->update_check, dv = def.update_check; break;
    case MI_SHADERS: now = c->shader_startup, dv = def.shader_startup; break;
    case MI_DBG_FPS: now = c->fps_mode, dv = def.fps_mode; break;
    case MI_DBG_SPEED: now = g_dbg_speed, dv = 100, percent = 1; break;
    case MI_DBG_EFT: now = !g_dbg_eft_off, dv = 1; break;
    case MI_DBG_FOG: now = !g_dbg_fog_off, dv = 1; break;
    default: return 0;
    }
    if (now == dv) return 0;
    if (def_buf && percent) {
        char v[16];
        ui_percent(v, sizeof v, dv);
        ui_fmt(def_buf, def_n, TRF(PILL, "Default: %s"), v);
    } else if (def_buf) {
        ui_fmt(def_buf, def_n, TRF(PILL, "Default: %s"),
               i == MI_SWAP && c->preset != LAYOUT_CUSTOM ?   /* the row's word is "Default" */
                   /* TR: after "Default:": the two 3DS screens are in their usual places */
                   TR(PILL, "Not swapped") : menu_value_name(i, dv));
    }
    return 1;
}

/* Keep the preview out of every unrelated layout save. Only MI_LANG being
 * armed makes pending_language live. Moving away or cancelling discards it. */
static int pending_language;

/* the game's language as the row shows it (LayoutConfig.language), not the language of this menu */
static int menu_game_language(void) {
    return g_confirm_mi == MI_LANG ? pending_language : g_layout_cfg.language;
}
/* ALBW_MENU_ROWS_BLOCK_END */

static void menu_preview_language(int choice) {
    menu_disarm_confirm();
    if (cfg_language_forced()) {
        menu_set_note("%s", TR(NOTE, "Language locked by ALBW_LANGUAGE"));
        return;
    }
    if (choice == g_layout_cfg.language) return;
    pending_language = choice;
    menu_arm_confirm(MI_LANG);
}

static MENU_NOINLINE int menu_reset_item(int i) {
    LayoutConfig def;
    layout_defaults(&def);
    if (!menu_item_modified(i, NULL, 0)) return 0;

    if (i >= MI_BIND_BASE && i < MI_BIND_BASE + IN_ACTION_COUNT) {
        int a = i - MI_BIND_BASE;
        InputConfig id;
        input_defaults(&id);
        uint32_t tog = input_toggle_actions();
        if (tog & (1u << a)) input_set_toggle_actions(tog & ~(1u << a));   /* saved by bind_set */
        bind_set_ex(a, g_bind_pad ? id.pad.bind[a] : id.key[a], 1);
        return 1;
    }
    switch (i) {
    case MI_LANG: menu_preview_language(def.language); return 1;
    case MI_MENU_LANG: menu_lang_choose(def.menu_language); return 1;
    case MI_FULLSCREEN: plat_fullscreen_set(def.fullscreen); break;
    case MI_RES: plat_apply_render_scale(def.render_scale); g_layout_cfg.render_scale = render_get_scale(); plat_layout_changed(); break;
    case MI_WIDE: plat_widescreen_set(def.widescreen); break;
    case MI_ZOOM: plat_zoom_set(def.zoom); break;
    case MI_BRIGHT: g_layout_cfg.brightness = def.brightness; plat_layout_changed(); break;
    case MI_CONTRAST: g_layout_cfg.contrast = def.contrast; plat_layout_changed(); break;
    case MI_FILTER: g_layout_cfg.linear_filter = def.linear_filter; plat_layout_changed(); break;
    case MI_INTEGER: g_layout_cfg.integer_scale = def.integer_scale; plat_layout_changed(); break;
    case MI_VSYNC: g_layout_cfg.vsync = def.vsync; plat_apply_vsync(); plat_layout_changed(); break;
    case MI_FRAME_RATE: menu_frame_rate_set(def.frame_rate); break;
    case MI_UI_SCALE: g_layout_cfg.ui_scale = def.ui_scale; plat_layout_changed(); break;
    case MI_STYLE: g_layout_cfg.menu_centered = def.menu_centered; plat_layout_changed(); break;
    case MI_WINDOWS: if (g_layout_cfg.single_screen) plat_single_screen_set(0); if (g_separate != def.separate) plat_set_windows(def.separate, 1); break;
    case MI_SINGLE: plat_single_screen_set(def.single_screen); break;
    case MI_SS_START: g_layout_cfg.ss_start = def.ss_start; plat_layout_changed(); break;
    case MI_SS_ITEMS: g_layout_cfg.ss_items = def.ss_items; plat_layout_changed(); break;
    case MI_PRESET:
        if (g_separate) { g_layout_cfg.preset = LAYOUT_DEFAULT; plat_layout_changed(); plat_windows_visibility(); }
        else { g_layout_cfg.preset = def.preset; plat_layout_changed(); }
        break;
    case MI_SWAP:
        if (g_layout_cfg.preset == LAYOUT_CUSTOM) g_layout_cfg.custom_front = def.custom_front;
        else g_layout_cfg.swap = def.swap;
        plat_layout_changed();
        break;
    case MI_TOUCH: g_layout_cfg.touch_controls = def.touch_controls; plat_layout_changed(); break;
    case MI_SCREEN2: g_layout_cfg.second_screen = def.second_screen; plat_layout_changed(); break;
    case MI_RUMBLE: g_layout_cfg.rumble = def.rumble; rumble_set_level(def.rumble); layout_save(&g_layout_cfg, NULL); break;
    case MI_RUMBLE_SUSTAIN: g_layout_cfg.rumble_sustain = def.rumble_sustain; rumble_set_sustain(def.rumble_sustain / 100.0f); layout_save(&g_layout_cfg, NULL); break;
    case MI_RUMBLE_LOW_HP: g_layout_cfg.rumble_low_hp = def.rumble_low_hp; rumble_hooks_set_low_hp(0); layout_save(&g_layout_cfg, NULL); break;
    case MI_CVD: g_layout_cfg.cvd = def.cvd; layout_save(&g_layout_cfg, NULL); break;
    case MI_VOLUME: g_layout_cfg.volume = def.volume; aud_out_set_volume(1.0f); layout_save(&g_layout_cfg, NULL); break;
    case MI_AUDIO_DEV: g_layout_cfg.audio_device[0] = 0; aud_out_set_device(""); layout_save(&g_layout_cfg, NULL); break;
    case MI_WALK_SPEED: input_set_walk_speed(IN_WALK_DEFAULT); input_save(NULL); break;
    case MI_LED: g_layout_cfg.gamepad_led = def.gamepad_led; layout_save(&g_layout_cfg, NULL); break;
    case MI_BG_PAUSE: g_layout_cfg.bg_pause = def.bg_pause; layout_save(&g_layout_cfg, NULL); break;
    case MI_BG_MUTE: g_layout_cfg.bg_mute = def.bg_mute; plat_qol_bg_sync(); layout_save(&g_layout_cfg, NULL); break;
    case MI_BG_INPUT: g_layout_cfg.bg_input = def.bg_input; plat_qol_bg_sync(); layout_save(&g_layout_cfg, NULL); break;
    case MI_UPD_CHECK: g_layout_cfg.update_check = def.update_check; update_ui_set_enabled(def.update_check); layout_save(&g_layout_cfg, NULL); break;
    case MI_SHADERS: g_layout_cfg.shader_startup = def.shader_startup; plat_layout_changed(); break;
    case MI_DBG_FPS: g_layout_cfg.fps_mode = def.fps_mode; g_dbg_show_fps = 0; plat_layout_changed(); plat_layout_title(); break;
    case MI_DBG_SPEED: g_dbg_speed = 100; break;
    case MI_DBG_EFT: g_dbg_eft_off = 0; break;
    case MI_DBG_FOG: g_dbg_fog_off = 0; break;
    default: return 0;
    }
    /* TR: a setting has its default value again */
    ui_osd_toast(N_(TOAST, "Reset Default"), TR(TOAST, "Restored"), 1, 1400);
    menu_set_note("%s", TR(NOTE, "Setting restored to default"));
    return 1;
}

/* ------------------------------------------------------------------ Item Strings, Help & Activation */
/* ALBW_MENU_ROWS_BLOCK_BEGIN */
/* buf: for a help text that names buttons of the player's controller, as the footer does */
static MENU_NOINLINE const char *menu_help(int i, char *buf, size_t n) {
    if (i >= MI_BIND_BASE) {
        InputMenuLabels L;
        input_menu_labels(input_active_pad(NULL, 0), &L);
        if (i >= MI_BIND_BASE + IN_WALK && i < MI_BIND_BASE + IN_ACTION_COUNT)
            /* TR: %s is a controller button, e.g. "A". Hold-to-toggle: the first press starts the action and keeps it on, the
             * second ends it */
            ui_fmt(buf, n, TRF(HELP, "Hold for a slow walk (Walk speed). Enter / %s binds. T / right-stick click: hold-to-toggle "
                                     "(one press holds it, the next lets go)."), L.confirm);
        else if (i < MI_BIND_BASE + IN_ACTION_COUNT && (IN_TOGGLE_ACTIONS & (1u << (i - MI_BIND_BASE))))
            /* TR: the %s are controller buttons, e.g. "A" and e.g. "X". Hold-to-toggle: the first press starts the action and
             * keeps it on, the second ends it */
            ui_fmt(buf, n, TRF(HELP, "Enter / %s binds; Delete clears; Backspace / %s restores default. T / right-stick click: "
                                     "hold-to-toggle (one press holds it, the next lets go)."), L.confirm, L.reset);
        else
            /* TR: the %s are controller buttons, e.g. "A" and e.g. "X" */
            ui_fmt(buf, n, TRF(HELP, "Press Enter / %s or click to bind a new key or button. Delete clears; Backspace / %s "
                                     "restores default."), L.confirm, L.reset);
        return buf;
    }
    switch (i) {
    case MI_RESUME: return TR(HELP, "Close the menu and go back to the game.");
    case MI_SS_SLOT: return TR(HELP, "Select which of the 10 save-state slots Save and Load operate on.");
    /* TR: the whole state of the game, not a picture of it */
    case MI_SS_SAVE: return TR(HELP, "Save an instant snapshot of game state to the active slot (shortcut F6).");
    /* TR: the whole state of the game, not a picture of it */
    case MI_SS_LOAD: return TR(HELP, "Restore the saved snapshot from the active slot (shortcut F7).");
    case MI_SET_SEL: return TR(HELP, "Select a speedrun or practice save-set folder from save-sets/.");
    /* TR: a save set is a folder with save files of the game; a set need not have all of them. The backup is made only if
     * the game's files are not the same as the set's */
    case MI_SET_LOAD: return TR(HELP, "Replace the game's save files with the chosen folder's and restart. If they differ, the old "
                                      "ones are copied to save-backup/ first. Files the folder lacks stay.");
    case MI_MENU_LANG: return TR(HELP, "Language of this menu. Auto: the game language if you chose one, else the language of your "
                                       "computer or phone. Changes at once.");
    case MI_LANG:
#ifdef ALBW_ANDROID   /* no README or ~/.local on a phone: the app's own folder (android.c makes both). The whole
                       * path first: a portrait phone's detail card shows 2 or 3 lines (menu_help_fit_test) */
        if (menu_game_language() == 7)
            return TR(HELP, "Android/data/io.github.spacestate1.albwnative/files/.local/share/albw-port/portuguese: "
                            "copy the translation files here, then restart.");
        if (menu_game_language() == 8)
            return TR(HELP, "Android/data/io.github.spacestate1.albwnative/files/.local/share/albw-port/chinese: "
                            "copy the translation files here, then restart.");
#else
        if (menu_game_language() == 7) return TR(HELP, "Needs the translation files in the portuguese folder (see README). Restart to apply.");
        if (menu_game_language() == 8) return TR(HELP, "Needs the translation files in the chinese folder (see README). Restart to apply.");
#endif
        return TR(HELP, "Use < and > to choose a language. Restart to apply. Unsaved progress will be lost.");
    case MI_CONTROLS: return TR(HELP, "Reload input.cfg from disk after manual edits.");
    case MI_RESET: return TR(HELP, "Restart the game cleanly from boot. Unsaved game progress is lost.");
    case MI_QUIT: return TR(HELP, "Close ALBW. Unsaved game progress is lost.");
    case MI_PAD_LAYOUT: return TR(HELP, "Nintendo uses A on the right. Xbox uses A below. Labels follows the controller. Custom bindings stay in place.");
    case MI_BIND_DEV: return TR(HELP, "Switch between keyboard keys and controller buttons.");
    case MI_RUMBLE: return TR(HELP, "Controller vibration intensity preset (Off, Low, Medium, High).");
    /* TR: how strong the long, steady vibrations are, and the quiet ones in the background such as the heartbeat */
    case MI_RUMBLE_SUSTAIN: return TR(HELP, "Continuous tremor and ambient rumble scaling (0% to 100%).");
    /* TR: two short pulses each time, as a heart beats */
    case MI_RUMBLE_LOW_HP: return TR(HELP, "Gentle double-heartbeat pulse when Link has low hearts.");
    /* TR: a controller can have bindings of its own; without them it uses the ones that all controllers share, which the
     * player can change too. Two different resets: the first removes the own ones, the second makes the shared ones the
     * defaults again */
    case MI_BIND_RESET: return TR(HELP, "Keyboard: restore the default bindings. Controller: remove its own bindings, so that it "
                                        "uses the shared ones; if it has none, reset the shared ones to default.");
    case MI_TOUCH: return TR(HELP, "On-screen buttons for touchscreens. Auto hides them when a controller is used.");
    case MI_SCREEN2: return TR(HELP, "Display the 3DS bottom screen on a connected external display.");
    case MI_WINDOWS: return TR(HELP, "Use separate OS windows per 3DS screen or one joined window (shortcut F5).");
    case MI_FULLSCREEN: return TR(HELP, "Toggle fullscreen mode on the primary display (F11 or Alt+Enter).");
    case MI_TEXTURE_FOLDER: return TR(HELP, "Read replacement PNGs from your Azahar texture folder after restarting the game.");
    case MI_RES: return TR(HELP, "Internal 3D rendering scale (1x = 400x240 native). Higher values sharpen 3D geometry.");
    case MI_SINGLE: return TR(HELP, "Focus on one 3DS screen (F9). Tab / Right-Stick opens the bottom menu.");
    case MI_SS_START: return TR(HELP, "Start: opens Items and pauses, Select opens the Pause menu. Tab: Tab or right-stick click opens the bottom menu.");
    case MI_SS_ITEMS: return TR(HELP, "Draw X / Y / B equipped item buttons cleanly in the top screen corner in single-screen mode.");
    case MI_WIDE: return TR(HELP, "Render top screen at true 16:9 widescreen field of view without stretching (F10).");
    case MI_ZOOM: return TR(HELP, "Pull the camera back further (100% = original). Press P or click Live Preview to preview in-game.");
    case MI_ZOOM_PREVIEW: return TR(HELP, "Close the menu for a while to see and adjust the camera zoom in-game.");
    case MI_PRESET: return g_separate ? TR(HELP, "Choose which 3DS screen windows remain visible (F2).") : TR(HELP, "Joined-window arrangement preset (F2).");
    case MI_SWAP:
        /* TR: the row "Front screen": in the custom arrangement the two 3DS screens can overlap */
        return g_layout_cfg.preset == LAYOUT_CUSTOM ? TR(HELP, "Choose which 3DS screen is in front where the two overlap (F4).")
               /* TR: the row "Swap screens" */
               : TR(HELP, "Swap positions of the Top and Bottom 3DS screens (F4).");
    case MI_FILTER: return TR(HELP, "Smooth (bilinear) scaling vs Crisp (nearest-neighbor) pixel edges.");
    case MI_BRIGHT: return TR(HELP, "Adjust output picture brightness (50% to 150%; default 100%).");
    case MI_CONTRAST: return TR(HELP, "Adjust output picture contrast (50% to 150%; default 100%).");
    case MI_INTEGER: return TR(HELP, "Snap screen sizes to integer multiples of 3DS native resolution.");
    case MI_VSYNC: return TR(HELP, "Synchronize presentation with display refresh. Auto locks on 60/120/240 Hz displays.");
    case MI_FRAME_RATE: return TR(HELP, "120 Hz: on a 120 Hz display with VSync, an in-between picture is shown between game frames, so the "
                                        "camera, characters and objects move smoother. Particles still update at 60 Hz; the game itself "
                                        "always runs at 60.");
    case MI_UI_SCALE: return TR(HELP, "Size of this menu (80% to 150%).");
    case MI_STYLE: return TR(HELP, "Workspace: the sections at the side. Compact: the sections in a bar on top.");
    case MI_SHADERS: return TR(HELP, "At startup: prepare all shaders before the game starts, so that play does not "
                                     "stutter. In game: prepare each one when it is first needed. Takes effect at the "
                                     "next start.");
    case MI_LOG_COPY: return TR(HELP, "Copy GPU metadata and the tail of the log file to clipboard for issue reports.");
    case MI_LOG_FOLDER: return TR(HELP, "Open the directory containing log files.");
    case MI_REPORT: return TR(HELP, "Save a bug-report folder: report.txt (versions, GPU, changed settings; your user name and home folder removed), the logs and screenshots. Nothing is uploaded.");
    case MI_CVD: return TR(HELP, "Colour-vision correction (daltonization after Machado et al. 2009): shifts the colours you cannot tell apart into ones you can, keeping brightness and greys.");
    case MI_VOLUME: return TR(HELP, "Master volume of the game's sound (0% to 100%).");
    case MI_AUDIO_DEV: return TR(HELP, "Playback device. System default follows the operating system's choice; switches at once.");
    /* TR: how fast Link walks, as if the Circle Pad were pushed only so far */
    case MI_WALK_SPEED: return TR(HELP, "Circle-pad speed while the Walk key (Left Shift) is held (30% to 90%).");
    case MI_LED: return TR(HELP, "Controller light bar: dim blue at rest, red flash on hit, amber breathing at low health (DualSense, DualShock 4 and others).");
    case MI_BG_PAUSE: return TR(HELP, "Pause the game while another program has focus or the window is minimized.");
    case MI_BG_MUTE: return TR(HELP, "Silence the game while another program has focus or the window is minimized.");
    case MI_BG_INPUT: return TR(HELP, "Keep reading controllers while another program has focus.");
    case MI_LOG_PATH: return TR(HELP, "File path where stderr diagnostics are written during this session.");
    case MI_ABOUT_VER: return TR(HELP, "Application build version.");
    case MI_ABOUT_BUILD: return TR(HELP, "Compilation timestamp.");
    case MI_ABOUT_SITE: return TR(HELP, "Open the ALBW native port repository on GitHub.");
    case MI_UPD_INSTALL: return TR(HELP, "Quit, download the update, check its SHA-256, install it and restart; the previous version is kept as a backup and comes back if the update does not start.");
    /* TR: "source build": the player made this copy from the source code */
    case MI_UPD_GET: return TR(HELP, "Open the release page to download the update (this copy cannot update itself, for example a source build or a folder it cannot write to).");
    case MI_UPD_LATER: return TR(HELP, "Hide the title-screen update notice for 24 hours. The update stays here in Support.");
    case MI_UPD_SKIP: return TR(HELP, "Hide the title-screen notice for this version; a newer one shows it again. The update stays here in Support.");
    case MI_UPD_STATUS: return TR(HELP, "Result of the last update check; Enter opens the release notes on GitHub.");
    case MI_UPD_CHECK: return TR(HELP, "Ask GitHub for a newer release each time the game starts. The request carries the game version, and the tag of GitHub's last answer (ETag) when that answer can be reused; GitHub also sees your IP address.");
    case MI_WARP_COURSE: return TR(HELP, "Developer tool: choose destination course area.");
    case MI_WARP_ROOM: return TR(HELP, "Developer tool: choose destination room index.");
    case MI_WARP_GO: return TR(HELP, "Developer tool: warp immediately to the selected area and room.");
    case MI_SPAWN_SEL: return TR(HELP, "Developer tool: pick an actor loaded in the current room.");
    case MI_SPAWN_GO: return TR(HELP, "Developer tool: spawn the selected actor next to Link.");
    case MI_DBG_LOG: return TR(HELP, "Begin writing stderr diagnostics to last-run.log if launched from terminal.");
    case MI_DBG_EFT: return TR(HELP, "Toggle 3DS particle effects rendering on/off.");
    case MI_DBG_FOG: return TR(HELP, "Toggle 3DS distance fog rendering on/off.");
    case MI_DBG_FPS: return TR(HELP, "Display live FPS either as a translucent HUD Overlay pill, in Window Title, or Off.");
    case MI_DBG_SPEED: return TR(HELP, "Speed of the game (default 100%).");
    default: return NULL;
    }
}

/* what save-state slot `slot` holds: 1 a state, *when: its date as shown (form: ui_state_date); 0 nothing; -1 the folder's name is too long;
 * -2 no save states in this program */
static MENU_NOINLINE int menu_slot_state(int slot, char *when, size_t n, int form) {
    int64_t t = 0;
    int older = 0, has = albw_ss_slot_when(slot, &t, &older);
    if (n) when[0] = 0;
    if (has == 1) ui_state_date(when, n, t, older, form);
    return has;
}

/* the value of the row "Save state slot" */
static MENU_NOINLINE void menu_slot_value(char *val, size_t vn, int form) {
    char when[UI_VALUE_BYTES];
    int has = menu_slot_state(g_ss_slot, when, sizeof when, form);
    /* TR: %s is the date of the save state, e.g. "2026-12-22 14:05" */
    if (has == 1) ui_fmt(val, vn, TRF(VALUE, "Slot %d: %s"), g_ss_slot + 1, when);
    else if (has == 0) ui_fmt(val, vn, TRF(VALUE, "Slot %d: empty"), g_ss_slot + 1);
    /* TR: a save-state slot cannot be used: the path of the folder with the save states is too long */
    else if (has == -1) ui_fmt(val, vn, TRF(VALUE, "Slot %d: path too long"), g_ss_slot + 1);
    else ui_fmt(val, vn, TRF(VALUE, "Slot %d: Unavailable"), g_ss_slot + 1);
}

/* the size and margin (*pad) of row i's value val in its box, w wide; a save state's date gets shorter rather than cut */
static MENU_NOINLINE float menu_fit_value(int i, char *val, size_t vn, const UiMetrics *m, float w, float *pad) {
    float px = ui_value_px(m, val, w, pad);
    for (int form = 1; i == MI_SS_SLOT && form < UI_DATE_FORMS && ui_text_width(val, px) > w - *pad * 2.0f + 0.01f; form++) {
        menu_slot_value(val, vn, form);
        px = ui_value_px(m, val, w, pad);
    }
    float fit = px * (w - *pad * 2.0f) / ui_text_width(val, px) * 0.995f, least = ui_small_px(m);
    if (i == MI_MENU_LANG && fit < px * 0.994f && least < px) px = fit > least ? fit : least;   /* its label comes first (ui_pick_place) */
    return px;
}

/* the preview card's line while a save-state row is selected (qol_plat.c): what it does to the slot, for the input in use.
 * row: 0 slot, 1 save, 2 load; has: 1 the slot holds a state, 0 nothing, -1 a file that cannot be read */
static MENU_NOINLINE void menu_slot_hint(char *buf, size_t n, int row, int has) {
    int pad = g_input_hint_kind == 1, touch = g_input_hint_kind == 2;
    InputMenuLabels L;
    input_menu_labels(input_active_pad(NULL, 0), &L);
    /* what to press, before the ":" */
    const char *ok_key = pad ? L.confirm : touch ? /* TR: with a finger, on the screen */ TR(LEGEND, "Tap") :
                         /* TR: the key */ TR(LEGEND, "Enter");
    if (g_search_on)   /* a search result jumps to its row (menu_search_jump): it neither saves nor loads */
        /* TR: goes to this row in the menu's section File; %s is what to press, e.g. "Enter" */
        ui_fmt(buf, n, TRF(LEGEND, "%s: show in File"), ok_key);
    else if (row == 0)
        /* TR: %s is what to press, e.g. "Left / Right" */
        ui_fmt(buf, n, TRF(LEGEND, "%s: change slot"), pad ? TR(LEGEND, "D-pad Left / Right") : touch ? ok_key :
               /* TR: the arrow keys */ TR(LEGEND, "Left / Right"));
    else if (row == 1 && has)
        /* TR: makes a save state; the one that is in this slot now is lost: say that first, because the end can be cut off;
         * %s is what to press, e.g. "Enter" */
        ui_fmt(buf, n, TRF(LEGEND, "%s: replace this state"), ok_key);
    else if (row == 1)
        /* TR: makes a save state in this slot; %s is what to press, e.g. "Enter" */
        ui_fmt(buf, n, TRF(LEGEND, "%s: save here"), ok_key);
    else if (has > 0)
        /* TR: loads the save state in this slot; %s is what to press, e.g. "Enter" */
        ui_fmt(buf, n, TRF(LEGEND, "%s: load this state"), ok_key);
    else
        ui_fmt(buf, n, "%s", TR(LEGEND, "Nothing to load"));
}

/* The question that waits and whose answer loses unsaved progress, else -1. The footer warns while it waits (menu_draw),
 * so that the question itself can say what happens and stay short. A new one belongs here: menu_rows_test asks for it. */
static MENU_NOINLINE int menu_loss_question(void) {
    switch (g_confirm_mi) {
    case MI_LANG: case MI_RESET: case MI_QUIT: return g_confirm_mi;
    case MI_SET_LOAD: return set_armed() ? MI_SET_LOAD : -1;
    case MI_UPD_INSTALL: return menu_upd_install_armed() ? MI_UPD_INSTALL : -1;
    default: return -1;
    }
}
/* the keys behind that warning, as the row's two buttons are called; a finger has the buttons: "" */
static MENU_NOINLINE void menu_loss_keys(char *buf, size_t n, int mi) {
    int restart = mi == MI_LANG;
    buf[0] = 0;
    if (g_input_hint_kind == 1) {
        InputMenuLabels L;
        input_menu_labels(input_active_pad(NULL, 0), &L);
        /* TR: the %s are the controller buttons for Restart and Cancel, e.g. "A" and e.g. "B" */
        ui_fmt(buf, n, restart ? TRF(LEGEND, "%s Restart   |   %s Cancel")
                               /* TR: the %s are the controller buttons for Confirm and Cancel, e.g. "A" and e.g. "B" */
                               : TRF(LEGEND, "%s Confirm   |   %s Cancel"), L.confirm, L.cancel);
    } else if (g_input_hint_kind == 0)
        /* TR: keys and what they do: restart the game, or not */
        ui_fmt(buf, n, "%s", restart ? TR(LEGEND, "Enter Restart   |   Esc Cancel")
                             /* TR: keys and what they do: say yes to a question, or no */
                             : TR(LEGEND, "Enter Confirm   |   Esc Cancel"));
}

/* a row's label and value, in the menu's language */
static MENU_NOINLINE void menu_describe_row(int i, char *lbl, size_t ln, char *val, size_t vn,
                                            UiRowSpec *spec) {
#define LBL(text) ui_fmt(lbl, ln, "%s", text)
#define VAL(text) ui_fmt(val, vn, "%s", text)
    memset(spec, 0, sizeof(*spec));
    spec->enabled = 1;
    spec->kind = UI_ROW_ACTION;
    if (lbl && ln) lbl[0] = 0;
    if (val && vn) val[0] = 0;

    if (i >= MI_BIND_BASE && i < MI_BIND_BASE + IN_ACTION_COUNT) {
        int a = i - MI_BIND_BASE;
        InputConfig c;
        input_get_config(&c);
        int scope = 0;
        const InputPadProfile *prof = g_bind_pad ? menu_pad_profile(&c, a, &scope) : NULL;
        menu_scoped_label(lbl, ln, TRV(bind_action_label(a)), scope);
        if (a == g_bind_wait) {
            /* TR: the row waits for a button of the controller */
            if (g_bind_pad) VAL(TR(VALUE, "Press button..."));
            /* TR: the row waits for a key of the keyboard */
            else VAL(TR(VALUE, "Press key..."));
        } else {
            const char *b = prof ? prof->bind[a] : c.key[a];
            char resolved[IN_BIND_LEN];
            if (g_bind_pad && !strcmp(b, "auto")) {
                uint32_t id = input_active_pad(NULL, 0);
                if (id && !input_effective_binding(id, (InAction)a, resolved, sizeof resolved)) b = resolved;
            }
            /* TR: no key or button does this action */
            b = bind_is_empty(b) ? TR(VALUE, "Unbound") : UI_NAME(b);
            /* TR: %s is a key or controller button, e.g. "Left Shift"; "toggle": the first press starts the action and
             * keeps it on, the second ends it (Hold-to-toggle) */
            ui_fmt(val, vn, (c.toggle >> a) & 1 ? TRF(VALUE, "%s (toggle)") : "%s", b);
        }
        spec->kind = UI_ROW_CYCLE;
        spec->modified = menu_item_modified(i, NULL, 0);
        return;
    }

    int lo, hi, step;
    int *sptr = slider_ptr(i, &lo, &hi, &step);
    if (sptr) {
        spec->kind = UI_ROW_SLIDER;
        spec->has_slider = 1;
        spec->slider_t = hi > lo ? (float)(*sptr - lo) / (float)(hi - lo) : 0.0f;
        ui_percent(val, vn, *sptr);
        /* TR: the distance of the camera: 100% is the game's own, more is farther away */
        if (i == MI_ZOOM) LBL(TR(LABEL, "Camera zoom out"));
        else if (i == MI_BRIGHT) LBL(TR(LABEL, "Brightness"));
        else if (i == MI_CONTRAST) LBL(TR(LABEL, "Contrast"));
        /* TR: the size of this menu */
        else if (i == MI_UI_SCALE) LBL(TR(LABEL, "Menu UI scale"));
        else if (i == MI_VOLUME) LBL(TR(LABEL, "Master volume"));
        /* TR: how fast Link walks while the Walk key is held */
        else if (i == MI_WALK_SPEED) LBL(TR(LABEL, "Walk speed"));
        /* TR: strength of the controller's long, steady vibration (earthquakes and the like) */
        else LBL(TR(LABEL, "Rumble sustain"));
        spec->modified = menu_item_modified(i, NULL, 0);
        return;
    }

    switch (i) {
    case MI_RESUME:
        /* TR: closes this menu and goes back to the game */
        LBL(TR(LABEL, "Resume game")); VAL(TR(VALUE, "Resume"));
        break;
    case MI_SS_SLOT:
        /* TR: which of the 10 places for save states is used; a save state is a snapshot, not the game's own save */
        LBL(TR(LABEL, "Save state slot"));
        menu_slot_value(val, vn, 0);
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = spec->wide = 1;
        break;
    case MI_SS_SAVE:
        /* TR: an action: make a save state; F6 is its key */
        LBL(TR(LABEL, "Save state (F6)"));
        ui_fmt(val, vn, TRF(VALUE, "Slot %d"), g_ss_slot + 1);
        spec->enabled = (albw_ss_request != NULL);
        break;
    case MI_SS_LOAD: {
        char when[UI_VALUE_BYTES];
        int has = menu_slot_state(g_ss_slot, when, sizeof when, 0) == 1;
        /* TR: an action: go back to a save state; F7 is its key */
        LBL(TR(LABEL, "Load state (F7)"));
        /* TR: the save-state slot holds nothing */
        VAL(has ? when : TR(VALUE, "Empty"));
        spec->enabled = albw_ss_request != NULL && has;
        break;
    }
    case MI_SET_SEL:
        set_scan_once();
        /* TR: which save set: a folder with saves of the game to practise with */
        LBL(TR(LABEL, "Save folder"));
        /* TR: there is no folder to choose */
        VAL(set_n ? UI_NAME(set_names[set_sel]) : TRC(VALUE, "save folder", "None"));
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = set_n > 1;
        spec->wide = 1;
        break;
    case MI_SET_LOAD:
        /* TR: a question that waits for Confirm: replace the game's saves by those of the chosen folder, and restart? Another
         * line warns of the loss of progress, so keep this one short, but say both */
        LBL(set_armed() ? TR(LABEL, "Replace saves & restart?")
            /* TR: an action: replace the game's saves by those of the chosen folder */
            : TR(LABEL, "Switch save folder"));
        VAL(TR(VALUE, "Apply"));
        spec->kind = UI_ROW_CONFIRM;
        spec->armed = set_armed();
        break;
    case MI_MENU_LANG:
        menu_lang_label(lbl, ln);
        menu_lang_entry(val, vn, menu_lang_setting());
        spec->kind = UI_ROW_PICK;
        break;
    case MI_LANG: {
        int lang = menu_game_language();
        const char *name = menu_value_name(i, lang);
        char shown[UI_VALUE_BYTES];   /* German or Italian in layout.cfg with the American ROM: the game uses English */
        int english = (unsigned)lang < 9 && !layout_language_available(lang, albw_rom_usa());
        /* TR: %s is a language, by its own name, that this copy of the game does not have, so that it plays in English, e.g.
         * "Deutsch" */
        ui_fmt(shown, sizeof shown, english ? TRF(VALUE, "%s (USA ROM: English)") : "%s", UI_NAME(name));
        spec->armed = g_confirm_mi == MI_LANG;
        /* TR: the language of the game's own texts, not of this menu */
        LBL(spec->armed ? shown : TR(LABEL, "Game language"));
        VAL(shown);
        spec->kind = UI_ROW_RESTART_CYCLE;
        spec->has_stepper = 1;
        break;
    }
    case MI_RESET:
        /* TR: a question that waits for Confirm: start the program again from the beginning? */
        LBL(g_confirm_mi == i ? TR(LABEL, "Restart from boot now?")
            /* TR: an action: the program starts again from the beginning; nothing is erased */
            : TR(LABEL, "Reset game"));
        VAL(TR(VALUE, "Restart"));
        spec->kind = UI_ROW_CONFIRM;
        spec->armed = (g_confirm_mi == i);
        break;
    case MI_QUIT:
        /* TR: ALBW is this program's name; the question waits for Confirm */
        LBL(g_confirm_mi == i ? TR(LABEL, "Quit ALBW now?")
            /* TR: an action: ends the program */
            : TR(LABEL, "Quit game"));
        VAL(TR(VALUE, "Quit"));
        spec->kind = UI_ROW_CONFIRM;
        spec->armed = (g_confirm_mi == i);
        break;
    case MI_PAD_LAYOUT: {
        InputConfig cfg;
        input_get_config(&cfg);
        int scope = 0;
        const InputPadProfile *prof = menu_pad_profile(&cfg, IN_EDIT_LAYOUT, &scope);
        /* TR: where A, B, X and Y are on the controller */
        menu_scoped_label(lbl, ln, TR(LABEL, "Button layout"), scope);
        /* TR: as the letters printed on the controller's own buttons say */
        VAL(prof->layout == IN_LAYOUT_LABELS ? TR(VALUE, "Labels") : prof->layout == IN_LAYOUT_XBOX ? "Xbox" : "Nintendo");
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = 1;
        break;
    }
    case MI_BIND_DEV: {
        char name[UI_VALUE_BYTES];
        /* TR: whose keys or buttons the rows below show and change: the keyboard's or the controller's */
        LBL(TR(LABEL, "Target device"));
        if (!g_bind_pad) VAL(TR(VALUE, "Keyboard"));
        else if (!input_active_pad(name, sizeof name)) VAL(TR(VALUE, "No controller"));
        /* TR: a controller whose name is not known */
        else VAL(name[0] ? UI_NAME(name) : TR(VALUE, "Controller"));   /* its own name is never translated */
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = spec->wide = 1;
        break;
    }
    case MI_CONTROLS:
        /* TR: input.cfg is the file with the keys and buttons */
        LBL(TR(LABEL, "Reload input.cfg"));
        VAL(TR(VALUE, "Reload"));
        break;
    case MI_RUMBLE:
        LBL(TR(LABEL, "Rumble strength"));
        VAL(menu_value_name(i, g_layout_cfg.rumble));
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = 1;
        break;
    case MI_RUMBLE_LOW_HP:
        /* TR: the controller vibrates like a heartbeat when Link has few hearts left */
        LBL(TR(LABEL, "Low-HP heartbeat rumble"));
        VAL(menu_value_name(i, g_layout_cfg.rumble_low_hp));
        spec->kind = UI_ROW_TOGGLE;
        spec->on = g_layout_cfg.rumble_low_hp;
        break;
    case MI_CVD:
        /* TR: changes the picture's colours for players who confuse some of them */
        LBL(TR(LABEL, "Color vision"));
        VAL(menu_value_name(i, g_layout_cfg.cvd));
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = 1;
        break;
    case MI_AUDIO_DEV:
        LBL(TR(LABEL, "Audio device"));
        VAL(g_layout_cfg.audio_device[0] ? UI_NAME(g_layout_cfg.audio_device) : menu_value_name(i, 0));
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = spec->wide = 1;
        break;
    case MI_LED:
        /* TR: the controller's light shows how many hearts Link has left */
        LBL(TR(LABEL, "Controller light health"));
        VAL(menu_value_name(i, g_layout_cfg.gamepad_led));
        spec->kind = UI_ROW_TOGGLE;
        spec->on = g_layout_cfg.gamepad_led;
        break;
    case MI_BG_PAUSE:
    case MI_BG_MUTE:
    case MI_BG_INPUT: {
        int on = i == MI_BG_PAUSE ? g_layout_cfg.bg_pause : i == MI_BG_MUTE ? g_layout_cfg.bg_mute : g_layout_cfg.bg_input;
        /* TR: the game stops while another program has the focus */
        LBL(i == MI_BG_PAUSE ? TR(LABEL, "Pause in background")
            /* TR: the game's sound is off while another program has the focus */
            : i == MI_BG_MUTE ? TR(LABEL, "Mute in background")
            /* TR: the controller still plays the game while another program has the focus */
            : TR(LABEL, "Controllers in background"));
        VAL(menu_value_name(i, on));
        spec->kind = UI_ROW_TOGGLE;
        spec->on = on;
        break;
    }
    case MI_BIND_RESET:
        LBL(g_confirm_mi != i ?
            /* TR: an action, for the keyboard or the controllers: a controller that has bindings of its own loses only those and
             * uses the ones that all controllers share, which need not be the defaults: do not write "defaults" */
            TR(LABEL, "Reset controls to default")
            /* TR: a question that waits for Confirm. A binding is the key or button of an action */
            : !g_bind_reset_pad ? TR(LABEL, "Reset keyboard bindings?")
            /* TR: a question that waits for Confirm: remove the bindings that only this controller has? It then uses the ones
             * that all controllers share, which need not be the defaults: do not write "defaults" */
            : g_bind_reset.own ? TR(LABEL, "Remove controller's own bindings?")
            /* TR: a question that waits for Confirm: make the bindings that all controllers share the defaults again? A
             * controller that has its own keeps them: do not write "of all controllers" */
            : TR(LABEL, "Reset shared controller bindings?"));
        /* TR: an action: back to the defaults */
        VAL(TR(VALUE, "Reset"));
        spec->kind = UI_ROW_CONFIRM;
        spec->armed = (g_confirm_mi == i);
        break;
    case MI_WINDOWS:
        LBL(TR(LABEL, "Window mode (F5)"));
        VAL(menu_value_name(i, g_separate));
        spec->kind = UI_ROW_TOGGLE;
        break;
    case MI_FULLSCREEN:
        LBL(TR(LABEL, "Fullscreen (F11)"));
        VAL(menu_value_name(i, menu_fullscreen()));
        spec->kind = UI_ROW_TOGGLE;
        spec->on = menu_fullscreen();
        break;
    case MI_TEXTURE_FOLDER:
        /* TR: Azahar is another program's name: replacement pictures from its folder */
        LBL(TR(LABEL, "Azahar textures"));
        VAL(TR(VALUE, "Choose folder"));
        break;
    case MI_RES:
        /* TR: the resolution the 3D picture is drawn at: 1x is the 3DS's own */
        LBL(TR(LABEL, "Internal 3D scale"));
        ui_fmt(val, vn, "%dx (%dp)", render_get_scale(), render_get_scale() * 240);
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = 1;
        break;
    case MI_WIDE:
        LBL(TR(LABEL, "Widescreen 16:9 (F10)"));
        VAL(menu_value_name(i, plat_widescreen_effective()));
        spec->kind = UI_ROW_TOGGLE;
        spec->on = plat_widescreen_effective();
        break;
    case MI_FILTER:
        LBL(TR(LABEL, "Texture filter"));
        VAL(menu_value_name(i, g_layout_cfg.linear_filter));
        spec->kind = UI_ROW_TOGGLE;
        spec->on = g_layout_cfg.linear_filter;
        break;
    case MI_INTEGER:
        /* TR: the picture is made larger by whole numbers only: 2x, 3x, 4x */
        LBL(TR(LABEL, "Integer scale"));
        VAL(menu_value_name(i, g_layout_cfg.integer_scale));
        spec->kind = UI_ROW_TOGGLE;
        spec->on = g_layout_cfg.integer_scale;
        break;
    case MI_VSYNC:
        LBL("VSync");
        VAL(menu_value_name(i, g_layout_cfg.vsync));
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = 1;
        break;
    case MI_FRAME_RATE:
        LBL(TR(LABEL, "Frame rate"));
        if (plat_frame_rate() != 120) VAL("60 Hz");
        else {
            int st = pace_sub_status(g_sub.active, g_sub.lost, g_dbg_speed, g_sub_force);   /* (Debug > Speed: inactive) */
            VAL(st == PACE_SUB_ST_ON     ? "120 Hz"
                /* TR: 120 Hz is chosen, but the game shows 60 at the moment, because 120 was not reached */
                : st == PACE_SUB_ST_LOST ? TR(VALUE, "120 Hz (60 for now)")
                /* TR: 120 Hz is chosen, but cannot be used here */
                                         : TR(VALUE, "120 Hz (inactive)"));
        }
        spec->kind = UI_ROW_TOGGLE;
        break;
    case MI_STYLE:
        /* TR: how this menu is arranged */
        LBL(TR(LABEL, "Pause menu layout"));
        VAL(menu_value_name(i, g_layout_cfg.menu_centered));
        spec->kind = UI_ROW_TOGGLE;
        break;
    case MI_SINGLE:
        /* TR: only one of the two 3DS screens is shown */
        LBL(TR(LABEL, "Single-screen mode (F9)"));
        VAL(menu_value_name(i, g_layout_cfg.single_screen));
        spec->kind = UI_ROW_TOGGLE;
        spec->on = g_layout_cfg.single_screen;
        break;
    case MI_SS_START:
        /* TR: which button opens the game's Items page in single-screen mode; the value beside it is that button */
        LBL(TR(LABEL, "Open Items with"));
        VAL(menu_value_name(i, g_layout_cfg.ss_start));
        spec->kind = UI_ROW_CYCLE;
        break;
    case MI_SS_ITEMS:
        /* TR: the items on X, Y and B are shown in a corner of the picture */
        LBL(TR(LABEL, "Corner X/Y/B HUD items"));
        VAL(menu_value_name(i, g_layout_cfg.ss_items));
        spec->kind = UI_ROW_TOGGLE;
        spec->on = g_layout_cfg.ss_items;
        break;
    case MI_PRESET:
        /* TR: each 3DS screen has a window: which of them are shown */
        LBL(g_separate ? TR(LABEL, "Visible windows (F2)")
            /* TR: how the two 3DS screens are arranged in one window */
            : TR(LABEL, "Screen layout (F2)"));
        VAL(menu_value_name(i, g_separate ? menu_windows_shown() : g_layout_cfg.preset));
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = spec->wide = 1;
        break;
    case MI_SWAP:
        /* TR: which of the two 3DS screens lies in front where they overlap */
        LBL(g_layout_cfg.preset == LAYOUT_CUSTOM ? TR(LABEL, "Front screen (F4)")
            /* TR: the two 3DS screens change places */
            : TR(LABEL, "Swap screens (F4)"));
        VAL(menu_value_name(i, g_layout_cfg.preset == LAYOUT_CUSTOM ? g_layout_cfg.custom_front : g_layout_cfg.swap));
        spec->kind = UI_ROW_TOGGLE;
        break;
    case MI_TOUCH:
        /* TR: buttons drawn on the touchscreen */
        LBL(TR(LABEL, "On-screen controls"));
        VAL(menu_value_name(i, g_layout_cfg.touch_controls));
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = 1;
        break;
    case MI_SCREEN2:
        /* TR: the 3DS's bottom screen on another display beside the main one */
        LBL(TR(LABEL, "Second display"));
        VAL(menu_value_name(i, g_layout_cfg.second_screen));
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = 1;
        break;
    case MI_EDIT:
        /* TR: move and size the two 3DS screens freely in the window */
        LBL(TR(LABEL, "Edit custom screen layout (F3)"));
        VAL(/* TR: an action */ TR(VALUE, "Open"));
        break;
    case MI_ZOOM_PREVIEW:
        /* TR: see the camera's distance in the game, without this menu */
        LBL(TR(LABEL, "Preview zoom in-game"));
        VAL(TR(VALUE, "Preview"));
        break;
    case MI_UPD_INSTALL:
        menu_upd_install_label(lbl, ln);
        VAL(TR(VALUE, "Install"));
        spec->kind = UI_ROW_CONFIRM;
        spec->armed = menu_upd_install_armed();
        break;
    case MI_UPD_GET: {
        char v[ALBW_UPD_VER_MAX + 2];
        /* TR: opens the web page of the update; %s is the new version, e.g. "v0.8.0" */
        if (update_ui_available(v, sizeof v)) ui_fmt(lbl, ln, TRF(LABEL, "Get %s from GitHub"), v);
        else LBL(TR(LABEL, "Get the update from GitHub"));
        VAL(/* TR: an action */ TR(VALUE, "Open"));
        break;
    }
    case MI_UPD_LATER:
        /* TR: the notice of an update stays away for 24 hours */
        LBL(TR(LABEL, "Remind me later"));
        VAL("24 h");
        break;
    case MI_UPD_SKIP: {
        char v[ALBW_UPD_VER_MAX + 2];
        int ver = update_ui_available(v, sizeof v);
        if (update_ui_notice_state() == ALBW_UPD_NOTICE_SKIPPED) {
            /* TR: the player wants no notice of this update; %s is its version, e.g. "v0.8.0" */
            if (ver) ui_fmt(lbl, ln, TRF(LABEL, "Skipped %s (no notice)"), v);
            else LBL(TR(LABEL, "Skipped this version (no notice)"));
            /* TR: do not skip that version any more: its notice comes back */
            VAL(TR(VALUE, "Undo"));
        } else {
            /* TR: no notice of this update any more; %s is its version, e.g. "v0.8.0" */
            if (ver) ui_fmt(lbl, ln, TRF(LABEL, "Skip %s"), v);
            else LBL(TR(LABEL, "Skip this version"));
            VAL(TR(VALUE, "Skip"));
        }
        break;
    }
    case MI_UPD_STATUS:
        LBL(TR(LABEL, "Update status"));
        update_ui_status_text(val, vn);
        spec->kind = UI_ROW_INFO;   /* its value is drawn; Enter opens the release notes all the same */
        break;
    case MI_UPD_CHECK:
        /* TR: a setting, not an action: whether the game looks for an update by itself */
        LBL(TR(LABEL, "Auto check for updates"));
        VAL(g_layout_cfg.update_check && albw_upd_env_off(getenv("ALBW_NO_UPDATE_CHECK"))
                /* TR: switched off from outside, by the environment variable ALBW_NO_UPDATE_CHECK */
                ? TR(VALUE, "Env Off") : menu_value_name(i, g_layout_cfg.update_check));
        spec->kind = UI_ROW_TOGGLE;
        break;
    case MI_LOG_COPY:
        /* TR: the log, a text file that helps to find errors, goes to the clipboard */
        LBL(TR(LABEL, "Copy diagnostic log")); VAL(TR(VALUE, "Copy"));
        break;
    case MI_LOG_FOLDER: LBL(TR(LABEL, "Open log folder")); VAL(TR(VALUE, "Open")); break;
    case MI_REPORT:
        LBL(TR(LABEL, "Create bug report"));
        /* TR: an action: write the report to a folder; nothing is sent */
        VAL(TRC(VALUE, "bug report", "Save"));
        break;
    case MI_LOG_PATH:
        /* TR: where the log of this run of the game is */
        LBL(TR(LABEL, "Session log file"));
        /* TR: there is no log file: the log appears in the terminal */
        VAL(log_file() ? log_file() : TR(VALUE, "Console only"));
        spec->kind = UI_ROW_INFO;
        break;
    case MI_ABOUT_VER: {
        const char *v = getenv("ALBW_VERSION");
        /* TR: the version of this program */
        LBL(TR(LABEL, "Port version"));
        VAL(v && *v ? v : "dev");
        spec->kind = UI_ROW_INFO;
        break;
    }
    case MI_ABOUT_BUILD: {
        char date[16];
        /* TR: the day on which this version was compiled, not the day it was released; a date stands beside it */
        LBL(TR(LABEL, "Built"));
        ui_build_date(date, sizeof date, __DATE__);
        VAL(date);
        spec->kind = UI_ROW_INFO;
        break;
    }
    case MI_ABOUT_SITE:
        LBL(TR(LABEL, "Project website"));
        VAL("GitHub");
        break;
    case MI_SHADERS:
        /* TR: when the shaders (small programs that draw the picture) are prepared */
        LBL(TR(LABEL, "Prewarm shaders"));
        VAL(menu_value_name(i, g_layout_cfg.shader_startup));
        spec->kind = UI_ROW_TOGGLE;
        break;
    case MI_DBG_FPS:
        /* TR: the number of pictures per second */
        LBL(TR(LABEL, "Show FPS"));
        VAL(menu_value_name(i, g_layout_cfg.fps_mode));
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = 1;
        break;
    case MI_DBG_SPEED:
        /* TR: the speed of the game; never "emulation": this program is no emulator */
        LBL(TR(LABEL, "Emulation speed"));
        if (g_dbg_speed) ui_percent(val, vn, g_dbg_speed);
        /* TR: the game's speed: as fast as the computer can */
        else VAL(TR(VALUE, "Unlimited"));
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = 1;
        break;
    case MI_DBG_LOG:
        LBL(TR(LABEL, "Diagnostic log file"));
        VAL(log_file() ? TR(VALUE, "On") : /* TR: an action: start writing the log to a file */ TR(VALUE, "Enable"));
        spec->kind = UI_ROW_ACTION;
        break;
    case MI_DBG_EFT:
        /* TR: small effects such as sparks, smoke and leaves. EFT stays as it is */
        LBL(TR(LABEL, "Particles (EFT)"));
        VAL(menu_value_name(i, !g_dbg_eft_off));
        spec->kind = UI_ROW_TOGGLE;
        spec->on = !g_dbg_eft_off;
        break;
    case MI_DBG_FOG:
        LBL(TR(LABEL, "Distance fog"));
        VAL(menu_value_name(i, !g_dbg_fog_off));
        spec->kind = UI_ROW_TOGGLE;
        spec->on = !g_dbg_fog_off;
        break;
    case MI_WARP_COURSE:
        warp_init();
        /* TR: a tool for developers: the area of the game that Link is moved to */
        LBL(TR(LABEL, "Warp area"));
        VAL(dbg_courses[warp_course()].label);
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = spec->wide = 1;
        break;
    case MI_WARP_ROOM:
        warp_init();
        /* TR: the number of the room in that area */
        LBL(TR(LABEL, "Warp room"));
        ui_fmt(val, vn, "%d / %d", g_warp_room, dbg_courses[warp_course()].rooms);
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = 1;
        break;
    case MI_WARP_GO:
        /* TR: moves Link to the chosen area and room */
        LBL(TR(LABEL, "Warp now"));
        VAL(/* TR: an action: do it */ TR(VALUE, "Go"));
        spec->enabled = dbg_in_game();
        break;
    case MI_SPAWN_SEL: {
        int k = 0, count = 0;
        const char *e = spawn_choice(&k, &count);
        /* TR: a tool for developers: which enemy the row below puts next to Link */
        LBL(TR(LABEL, "Spawn enemy"));
        if (e) ui_fmt(val, vn, "%s (%d/%d)", e + (strncmp(e, "Enemy", 5) ? 0 : 5), k + 1, count);
        /* TR: there is no enemy in this room */
        else if (dbg_in_game()) VAL(TR(VALUE, "None loaded"));
        /* TR: what the player must do first: start a game */
        else VAL(TR(VALUE, "Start game"));
        spec->kind = UI_ROW_CYCLE;
        spec->has_stepper = count > 1;
        spec->wide = 1;
        spec->enabled = count > 0;
        break;
    }
    case MI_SPAWN_GO:
        /* TR: puts the enemy chosen above into the game */
        LBL(TR(LABEL, "Spawn next to Link"));
        VAL(TR(VALUE, "Spawn"));
        spec->enabled = spawn_choice(NULL, NULL) != NULL;
        break;
    default: break;
    }
    if (spec->armed)
        spec->yes = i == MI_LANG ? TR(BUTTON, "Restart") : TR(BUTTON, "Confirm"), spec->no = TR(BUTTON, "Cancel");
#undef LBL
#undef VAL
    spec->modified = menu_item_modified(i, NULL, 0);
}

/* a row's top in the whole list */
static float menu_row_top(int i) { return g_menu_wl.rows[i].row.y - g_menu_wl.body_clip.y + g_menu_wl.scroll_y; }
/* how much of row i, or how far it all, is above or below the list's window (scrolled to scroll_y) */
static float menu_row_cut(int i, float scroll_y) {
    float above = scroll_y - menu_row_top(i), below = g_menu_wl.rows[i].row.h - above - g_menu_wl.body_clip.h;
    return (above > 0.0f ? above : 0.0f) + (below > 0.0f ? below : 0.0f);
}

/* every box of the menu. It scrolls to the selected row when that is another one, and while it asks a question: that and
 * its buttons, which can stand below it (ui_question_place), are in view. In new sizes (the window, the text or the menu
 * size) the row at the top of the list stays there. The selected row, if it was in view, is not cut more than before, whatever
 * has made the rows higher or the list lower (a new width alone can); a list that was too low for all of it cut it, not the
 * player: a new size shows as much of it as fits. It can have been scrolled away: then it stays away */
static MENU_NOINLINE void menu_place_rows(const UiMetrics *m, const UiRowSpec *specs, int n, int preview_mask) {
    int ask = g_menu_sel >= 0 && g_menu_sel < n && specs[g_menu_sel].armed;
    int drawn = g_menu_cur == g_menu_ensured_sec, top = 0;
    int low = 0;   /* the list was lower than the selected row */
    float row_h = g_menu_wl.row_h, part = 0.0f, cut = -1.0f;   /* cut: of the selected row; -1: it is not in view */
    UiRect clip = g_menu_wl.body_clip;
    if (drawn && g_menu_wl.row_count > 0) {
        while (top < g_menu_wl.row_count - 1 && menu_row_top(top + 1) <= g_menu_scroll_y) top++;
        part = (g_menu_scroll_y - menu_row_top(top)) / g_menu_wl.rows[top].row.h;
        if (g_menu_sel >= 0 && g_menu_sel < g_menu_wl.row_count) {
            float mid = menu_row_top(g_menu_sel) + g_menu_wl.rows[g_menu_sel].row.h * 0.5f - g_menu_scroll_y;
            if (mid > 0.0f && mid < clip.h) cut = menu_row_cut(g_menu_sel, g_menu_scroll_y), low = g_menu_wl.rows[g_menu_sel].row.h > clip.h;
        }
    }
    ui_workspace_compute(&g_menu_wl, m, specs, n, g_menu_scroll_y, preview_mask);
    int sized = drawn && (row_h != g_menu_wl.row_h || clip.w != g_menu_wl.body_clip.w || clip.h != g_menu_wl.body_clip.h);
    if (sized && g_menu_scroll_y > 0.0f && top < g_menu_wl.row_count) {
        float at = menu_row_top(top) + part * g_menu_wl.rows[top].row.h;
        if (at < g_menu_scroll_y - 0.05f || at > g_menu_scroll_y + 0.05f) {   /* (else it is there but for the rounding) */
            g_menu_scroll_y = at;
            ui_workspace_compute(&g_menu_wl, m, specs, n, g_menu_scroll_y, preview_mask);
        }
    }
    if (sized && low) cut = 0.0f;
    int hidden = cut >= 0.0f && g_menu_sel < g_menu_wl.row_count && menu_row_cut(g_menu_sel, g_menu_wl.scroll_y) > cut + 0.05f;
    if (g_menu_cur != g_menu_ensured_sec || g_menu_sel != g_menu_ensured_sel || ask || hidden) {
        g_menu_scroll_y = ui_workspace_ensure_visible(&g_menu_wl, g_menu_sel, g_menu_scroll_y);
        ui_workspace_compute(&g_menu_wl, m, specs, n, g_menu_scroll_y, preview_mask);
        g_menu_ensured_sec = g_menu_cur;
        g_menu_ensured_sel = g_menu_sel;
    }
    g_menu_scroll_y = g_menu_wl.scroll_y;
    g_menu_wl_valid = 1;
}

static MENU_NOINLINE int menu_collect_section(int sec, int *out, int max_n);
static MENU_NOINLINE void menu_describe_row(int i, char *lbl, size_t ln, char *val, size_t vn, UiRowSpec *spec);

/* settings search: every section's rows whose label, value, help text or section has each word of the query
 * (qol_search_match), in the menu's language or in English. Cached per query: describing a bind row copies the whole
 * input config. */
static MENU_NOINLINE int menu_search_items(int *out, int max_n) {
    static int cache[UI_MAX_VISIBLE_ROWS], cache_n = -1;
    static int cache_lang;
    static char cache_q[64];
    static uint64_t cache_ns;
    uint64_t now = plat_ticks_ns();
    int lang = menu_lang_get();
    if (cache_n < 0 || cache_lang != lang || strcmp(cache_q, g_search_q) || now - cache_ns > 500000000ull) {
        cache_n = 0;
        snprintf(cache_q, sizeof cache_q, "%s", g_search_q);
        cache_ns = now;
        cache_lang = lang;
        for (int s = 0; s < UI_SEC_COUNT; s++) {
            int ids[UI_MAX_VISIBLE_ROWS];
            int k = menu_collect_section(s, ids, UI_MAX_VISIBLE_ROWS);
            for (int j = 0; j < k && cache_n < UI_MAX_VISIBLE_ROWS; j++) {
                char lbl[2][UI_LABEL_BYTES], val[2][UI_VALUE_BYTES], help[2][UI_HELP_BYTES];
                const char *f[8];
                UiRowSpec sp;
                int nf = 0;
                for (int en = 0; en < 2; en++) {   /* the menu's language, then English: a language's name too, which is its own else */
                    int was = menu_lang_force_english(en);
                    menu_describe_row(ids[j], lbl[en], sizeof lbl[en], val[en], sizeof val[en], &sp);
                    f[nf++] = lbl[en], f[nf++] = val[en], f[nf++] = menu_help(ids[j], help[en], sizeof help[en]);
                    f[nf++] = TRV(UI_SEC_NAMES[s]);
                    menu_lang_force_english(was);
                }
                if (qol_search_match(g_search_q, f, nf)) cache[cache_n++] = ids[j];
            }
        }
    }
    int n = cache_n < max_n ? cache_n : max_n;
    memcpy(out, cache, (size_t)n * sizeof *out);
    return n;
}

static MENU_NOINLINE int menu_collect_items(int sec, int *out, int max_n) {
    if (g_search_on) return menu_search_items(out, max_n);
    return menu_collect_section(sec, out, max_n);
}

/* the section and row of item mi (outside search); 0 = not shown anywhere now */
static int menu_find_item(int mi, int *sec, int *row) {
    for (int s = 0; s < UI_SEC_COUNT; s++) {
        int ids[UI_MAX_VISIBLE_ROWS];
        int k = menu_collect_section(s, ids, UI_MAX_VISIBLE_ROWS);
        for (int j = 0; j < k; j++)
            if (ids[j] == mi) { *sec = s; *row = j; return 1; }
    }
    return 0;
}

/* select row `mi` in the current list if it is there (1); rows come and go after Later / Skip (review R7) */
static int menu_select_mi(int mi) {
    int ids[UI_MAX_VISIBLE_ROWS];
    int k = menu_collect_items(g_menu_cur, ids, UI_MAX_VISIBLE_ROWS);
    for (int j = 0; j < k; j++)
        if (ids[j] == mi) { g_menu_sel = j; menu_sync_scroll(); return 1; }
    return 0;
}
static void menu_upd_reselect(void) {
    if (!menu_select_mi(MI_UPD_SKIP) && !menu_select_mi(MI_UPD_INSTALL)) menu_select_mi(MI_UPD_GET);
    /* the rows moved: clicks are ignored until they are drawn again, so a queued second click on the row that
       went away cannot land on the one now in its place (code review N5) */
    g_menu_wl_valid = 0;
}

static MENU_NOINLINE int menu_collect_section(int sec, int *out, int max_n) {
    int n = 0;
#define ADD(id) do { if (n < max_n) out[n++] = (id); } while (0)
    switch (sec) {
    case UI_SEC_FILE:
        ADD(MI_RESUME); ADD(MI_SS_SLOT); ADD(MI_SS_SAVE); ADD(MI_SS_LOAD);
        ADD(MI_SET_SEL); ADD(MI_SET_LOAD); ADD(MI_MENU_LANG); ADD(MI_LANG); ADD(MI_RESET); ADD(MI_QUIT);
        break;
    case UI_SEC_DISPLAY:
#ifndef ALBW_ANDROID
        if (!g_gamescope) ADD(MI_FULLSCREEN);
#endif
        ADD(MI_RES);
#ifdef ALBW_ANDROID
        ADD(MI_TEXTURE_FOLDER);
#endif
        ADD(MI_WIDE); ADD(MI_ZOOM); ADD(MI_ZOOM_PREVIEW); ADD(MI_BRIGHT); ADD(MI_CONTRAST); ADD(MI_CVD);
        ADD(MI_FILTER); ADD(MI_INTEGER); ADD(MI_VSYNC);
#ifndef ALBW_ANDROID   /* frame_rate 120: SDL desktop only (no in-between pictures on Android, PR #104 F3) */
        ADD(MI_FRAME_RATE);
#endif
        ADD(MI_UI_SCALE); ADD(MI_STYLE);
        break;
    case UI_SEC_SCREENS:
#ifndef ALBW_ANDROID
        if (!g_gamescope) ADD(MI_WINDOWS);
#endif
        ADD(MI_SINGLE);
        if (g_layout_cfg.single_screen) { ADD(MI_SS_START); ADD(MI_SS_ITEMS); }
        ADD(MI_PRESET);
        if (!g_separate && !g_layout_cfg.single_screen) ADD(MI_SWAP);
#ifdef ALBW_ANDROID
        ADD(MI_TOUCH); ADD(MI_SCREEN2);
#endif
        if (!g_layout_cfg.single_screen) ADD(MI_EDIT);
        break;
    case UI_SEC_CONTROLS:
        ADD(MI_VOLUME);
#ifndef ALBW_ANDROID
        ADD(MI_AUDIO_DEV);
#endif
        /* Button layout always listed: toggling Target device must not shift the rows under the cursor */
        ADD(MI_BIND_DEV); ADD(MI_PAD_LAYOUT); ADD(MI_CONTROLS); ADD(MI_RUMBLE); ADD(MI_RUMBLE_SUSTAIN);
        ADD(MI_RUMBLE_LOW_HP); ADD(MI_LED); ADD(MI_WALK_SPEED); ADD(MI_BIND_RESET);
        for (int a = 0; a < IN_ACTION_COUNT; a++) ADD(MI_BIND_BASE + a);
        break;
    case UI_SEC_SUPPORT:
        /* SPEC-update-flow 5.2: the update first (install, or the release page), then the notice choices */
        if (update_ui_available(NULL, 0)) {
            int ns = update_ui_notice_state();
            if (update_ui_can_install()) ADD(MI_UPD_INSTALL);
            else ADD(MI_UPD_GET);
            if (ns == ALBW_UPD_NOTICE_SHOW) ADD(MI_UPD_LATER);
            if (ns != ALBW_UPD_NOTICE_NONE) ADD(MI_UPD_SKIP);   /* also while "later" runs (review R8) */
        }
        ADD(MI_UPD_STATUS); ADD(MI_UPD_CHECK);
        ADD(MI_LOG_COPY); ADD(MI_LOG_FOLDER); ADD(MI_REPORT); ADD(MI_LOG_PATH);
        ADD(MI_ABOUT_VER); ADD(MI_ABOUT_BUILD); ADD(MI_ABOUT_SITE);
        break;
    case UI_SEC_ADVANCED:
        ADD(MI_BG_PAUSE); ADD(MI_BG_MUTE);
#ifndef ALBW_ANDROID
        ADD(MI_BG_INPUT);
#endif
        ADD(MI_SHADERS); ADD(MI_DBG_FPS); ADD(MI_DBG_SPEED); ADD(MI_DBG_LOG);
        ADD(MI_DBG_EFT); ADD(MI_DBG_FOG);
        ADD(MI_WARP_COURSE); ADD(MI_WARP_ROOM); ADD(MI_WARP_GO);
        ADD(MI_SPAWN_SEL); ADD(MI_SPAWN_GO);
        break;
    default: break;
    }
#undef ADD
    return n;
}
/* ALBW_MENU_ROWS_BLOCK_END */

static MENU_NOINLINE void menu_exec_confirm(int i) {
    if (g_confirm_mi != i || !menu_confirm_ready()) return;
    if (g_input_other && !g_confirm_other) {
        /* from the other window: this one only brings the menu's to the front (menu_event) and the question has to be seen
         * again; if the focus stays there all the same, the next one counts */
        g_confirm_other = 1, g_confirm_shown_ns = 0;
        return;
    }
    if (i == MI_SET_LOAD) { set_load(); return; }   /* these two take the question themselves */
    if (i == MI_UPD_INSTALL) { menu_upd_install_press(); return; }
    menu_disarm_confirm();
    switch (i) {
    case MI_QUIT: g_quit_req = 1; g_menu_open = 0; break;
    case MI_LANG: {
        LayoutConfig next = g_layout_cfg;
        next.language = pending_language;
        if (layout_save(&next, NULL)) {
            menu_set_note("%s", TR(NOTE, "Cannot save language. Game unchanged."));
            break;
        }
        g_layout_cfg.language = next.language;
        fprintf(stderr, "menu: restarting for language %s\n", next.language ? menu_lang_key(next.language) : "system");
        plat_restart();
        break;
    }
    case MI_RESET: fprintf(stderr, "menu: reset game\n"); plat_restart(); break;
    case MI_BIND_RESET: {
        /* F8: one scope, as armed (D4): this controller's own bindings, or the shared ones, or the keyboard */
        InputConfig c, d;
        input_get_config(&c);
        int scope = -2;
        if (g_bind_reset_pad) scope = input_pad_reset_apply(&g_bind_reset, &c);
        else {
            input_defaults(&d);
            memcpy(c.key, d.key, sizeof c.key);
        }
        if (scope == -1) {
            /* TR: another controller is in use than the one the question was about; no binding was changed */
            menu_set_note("%s", TR(NOTE, "Controller changed: nothing reset"));
            break;
        }
        if (input_set_config(&c) == 0 && input_save(NULL) == 0) {
            menu_say_bindings_reset(scope);
        } else {
            menu_set_note(TRF(NOTE, "Cannot save: %s"), UI_NAME(input_last_error()));
        }
        break;
    }
    default: break;
    }
}

static void bind_wait_begin(int a) {
    g_bind_wait = a;
    g_bind_click = 0;
    input_capture_reset();
}

static MENU_NOINLINE void menu_activate(int i, int dir) {
    g_menu_note[0] = 0;
    g_menu_note_live[0] = 0;

    if (g_confirm_mi >= 0 && g_confirm_mi != i)
        menu_disarm_confirm();

    if (i >= MI_BIND_BASE && i < MI_BIND_BASE + IN_ACTION_COUNT) {
        if (dir < 0) bind_set(i - MI_BIND_BASE, "");
        else bind_wait_begin(i - MI_BIND_BASE);
        return;
    }

    int lo, hi, step;
    int *sptr = slider_ptr(i, &lo, &hi, &step);
    if (sptr) {
        if (dir == 0) menu_slider_set(i, *sptr + step);
        else menu_slider_set(i, *sptr + step * dir);
        return;
    }

    switch (i) {
    case MI_RESUME: g_zoom_preview_active = 0; g_menu_open = 0; break;
    case MI_ZOOM_PREVIEW: menu_enter_zoom_preview(); break;
    case MI_QUIT:
    case MI_RESET:
    case MI_BIND_RESET:
        if (g_confirm_mi == i) menu_exec_confirm(i);
        else menu_arm_confirm(i);
        break;
    case MI_SET_LOAD:
        if (set_armed()) { menu_exec_confirm(i); break; }
        set_scan();
        if (!set_n) {
            char sets[1100], bk[1100];
            set_dirs(sets, sizeof sets, bk, sizeof bk);
            menu_disarm_confirm();
            menu_set_note(TRF(NOTE, "No save sets: add folders to %s"), sets);
        } else {
            menu_arm_confirm(i);
        }
        break;
    case MI_UPD_INSTALL:
        if (menu_upd_install_armed()) menu_exec_confirm(i);
        else menu_upd_install_press();
        break;
#ifdef ALBW_ANDROID
    case MI_TEXTURE_FOLDER: {
        extern int albw_choose_textures(void);
        if (albw_choose_textures()) menu_set_note("%s", TR(NOTE, "Cannot open the Android folder picker"));
        break;
    }
#endif
    case MI_BIND_DEV: g_bind_pad ^= 1; break;
    case MI_PAD_LAYOUT: {
        InputConfig cfg;
        input_get_config(&cfg);
        static const int layouts[] = { IN_LAYOUT_POSITIONAL, IN_LAYOUT_XBOX, IN_LAYOUT_LABELS };
        int scope = 0;
        InputPadProfile *prof = menu_pad_profile(&cfg, IN_EDIT_LAYOUT, &scope);   /* D4 */
        int pos = prof->layout == IN_LAYOUT_XBOX ? 1 : prof->layout == IN_LAYOUT_LABELS ? 2 : 0;
        prof->layout = layouts[(pos + (dir < 0 ? 2 : 1)) % 3];
        if (input_set_config(&cfg) || input_save(NULL)) menu_set_note(TRF(NOTE, "Cannot save: %s"), UI_NAME(input_last_error()));
        /* TR: where A, B, X and Y are; a button that the player bound by hand stays as it is */
        else menu_set_note("%s", scope == 1 ? TR(NOTE, "Layout saved (this controller). Custom button bindings take priority.")
                                 /* TR: where A, B, X and Y are; a button that the player bound by hand stays as it is */
                                 : scope == 2 ? TR(NOTE, "Layout saved (all controllers). Custom button bindings take priority.")
                                 /* TR: where A, B, X and Y are; a button that the player bound by hand stays as it is */
                                 : TR(NOTE, "Layout saved. Custom button bindings take priority."));
        break;
    }
    case MI_RUMBLE:
        g_layout_cfg.rumble = (g_layout_cfg.rumble + (dir < 0 ? 3 : 1)) % 4;
        rumble_set_level(g_layout_cfg.rumble);
        if (layout_save(&g_layout_cfg, NULL))
            menu_set_note("%s", TR(NOTE, "Cannot save rumble setting"));
        else if (rumble_master_locked())
            menu_set_note("%s", TR(NOTE, "Saved; ALBW_RUMBLE overrides it this run"));
        break;
    case MI_RUMBLE_LOW_HP: menu_rumble_low_hp_toggle(); break;
    case MI_CVD:
        g_layout_cfg.cvd = (g_layout_cfg.cvd + (dir < 0 ? LAYOUT_CVD_COUNT - 1 : 1)) % LAYOUT_CVD_COUNT;
        if (layout_save(&g_layout_cfg, NULL)) menu_set_note("%s", TR(NOTE, "Cannot save color vision setting"));
        else ui_osd_toast(N_(TOAST, "Color vision"), menu_value_name(MI_CVD, g_layout_cfg.cvd), 1, 1400);
        break;
    case MI_AUDIO_DEV: {
        static char names[32][128];
        int nd = aud_out_list_devices(names, 32), cur = -1;
        for (int k = 0; k < nd; k++) if (!strcmp(names[k], g_layout_cfg.audio_device)) { cur = k; break; }
        /* -1 = the system default, then each device in turn */
        int next = cur + (dir < 0 ? -1 : 1);
        if (next < -1) next = nd - 1;
        if (next >= nd) next = -1;
        snprintf(g_layout_cfg.audio_device, sizeof g_layout_cfg.audio_device, "%s", next < 0 ? "" : names[next]);
        if (aud_out_set_device(g_layout_cfg.audio_device)) menu_set_note("%s", TR(NOTE, "Cannot open that device: no sound"));
        if (layout_save(&g_layout_cfg, NULL)) menu_set_note("%s", TR(NOTE, "Cannot save audio device"));
        break;
    }
    case MI_LED:
        g_layout_cfg.gamepad_led ^= 1;
        if (layout_save(&g_layout_cfg, NULL)) menu_set_note("%s", TR(NOTE, "Cannot save controller light setting"));
        break;
    case MI_BG_PAUSE: g_layout_cfg.bg_pause ^= 1; layout_save(&g_layout_cfg, NULL); break;
    case MI_BG_MUTE: g_layout_cfg.bg_mute ^= 1; plat_qol_bg_sync(); layout_save(&g_layout_cfg, NULL); break;
    case MI_BG_INPUT: g_layout_cfg.bg_input ^= 1; plat_qol_bg_sync(); layout_save(&g_layout_cfg, NULL); break;
    case MI_WINDOWS:
        if (g_layout_cfg.single_screen) plat_single_screen_set(0);
        else plat_set_windows(!g_separate, 1);
        break;
    case MI_PRESET:
        if (g_separate) { plat_separate_cycle(dir < 0); break; }
        g_layout_cfg.preset = (g_layout_cfg.preset + (dir < 0 ? LAYOUT_PRESET_COUNT - 1 : 1)) % LAYOUT_PRESET_COUNT;
        plat_layout_changed();
        break;
    case MI_SINGLE: plat_single_screen_set(!g_layout_cfg.single_screen); break;
    case MI_SS_START: g_layout_cfg.ss_start ^= 1; plat_layout_changed(); break;
    case MI_SS_ITEMS: g_layout_cfg.ss_items ^= 1; plat_layout_changed(); break;
    case MI_MENU_LANG: menu_lang_open(0); break;
    case MI_LANG:
        menu_preview_language(layout_language_next(menu_game_language(), dir, albw_rom_usa()));   /* USA ROM: no DE / IT */
        break;
    case MI_TOUCH:
        g_layout_cfg.touch_controls = (g_layout_cfg.touch_controls + (dir < 0 ? 2 : 1)) % 3;
        plat_layout_changed();
        break;
    case MI_SCREEN2:
        g_layout_cfg.second_screen = (g_layout_cfg.second_screen + (dir < 0 ? 1 : 2)) % 3;
        plat_layout_changed();
        break;
    case MI_WIDE: plat_widescreen_set(!plat_widescreen_effective()); break;
    case MI_SWAP:
        if (g_layout_cfg.preset == LAYOUT_CUSTOM) g_layout_cfg.custom_front ^= 1;
        else g_layout_cfg.swap ^= 1;
        plat_layout_changed();
        break;
    case MI_FILTER: g_layout_cfg.linear_filter ^= 1; plat_layout_changed(); break;
    case MI_INTEGER: g_layout_cfg.integer_scale ^= 1; plat_layout_changed(); break;
    case MI_RES: {
        int r = render_get_scale() + (dir < 0 ? -1 : 1);
        if (r < 1) r = 8;
        if (r > 8) r = 1;
        plat_apply_render_scale(r);
        g_layout_cfg.render_scale = render_get_scale();
        plat_layout_changed();
        break;
    }
    case MI_FULLSCREEN: plat_fullscreen_set(!menu_fullscreen()); break;
    case MI_SHADERS: menu_shader_loading_toggle(); break;
    case MI_VSYNC:
        g_layout_cfg.vsync = (g_layout_cfg.vsync + (dir < 0 ? 1 : 2)) % 3;
        plat_apply_vsync();
        plat_layout_changed();
        if (!cfg.vsync) menu_set_note("%s", TR(NOTE, "Saved; vsync stays off this run (--no-vsync)"));
        break;
    case MI_FRAME_RATE: menu_frame_rate_set(plat_frame_rate() == 120 ? 60 : 120); break;
    case MI_STYLE: g_layout_cfg.menu_centered ^= 1; plat_layout_changed(); break;
    case MI_EDIT:
        if (g_separate) plat_set_windows(0, 1);
        g_layout_editing = 1;
        plat_layout_update();
        layout_make_custom(&g_layout_cfg, &g_layout);
        plat_qol_cursor_show();
        layout_edit_end(&g_layout_edit);
        plat_layout_cursor(0);
        plat_layout_changed();
        g_zoom_preview_active = 0;
        g_menu_open = 0;
        break;
    case MI_CONTROLS:
        menu_say_reloaded(input_reload());
        break;
    case MI_LOG_COPY: log_copy(); break;
    case MI_LOG_FOLDER: log_folder(); break;
    case MI_REPORT: plat_qol_report(); break;
    case MI_SET_SEL:
        set_scan();
        if (!set_n) {
            char sets[1100], bk[1100];
            set_dirs(sets, sizeof sets, bk, sizeof bk);
            /* TR: %s is where the save sets go, e.g. "~/.local/share/albw-port/save-sets" */
            menu_set_note(TRF(NOTE, "Put set folders in %s"), sets);
        } else {
            set_sel = (set_sel + (dir < 0 ? set_n - 1 : 1)) % set_n;
        }
        break;
    case MI_UPD_STATUS:
    case MI_UPD_GET:
        menu_update_sync();
        if (update_ui_open_releases() == 0) menu_set_note("%s", TR(NOTE, "Opened GitHub Releases"));
        else menu_set_note("%s", update_ui_last_error());
        break;
    case MI_UPD_LATER:
        if (update_ui_later() == 0) menu_set_note("%s", TR(NOTE, "The update notice is hidden for 24 hours"));
        else menu_set_note("%s", TR(NOTE, "Cannot save the reminder"));
        menu_upd_reselect();
        break;
    case MI_UPD_SKIP: {
        int skipped = update_ui_notice_state() == ALBW_UPD_NOTICE_SKIPPED;
        if (update_ui_skip(!skipped) != 0) menu_set_note("%s", TR(NOTE, "Cannot save the choice"));
        else if (!skipped) menu_set_note("%s", TR(NOTE, "No notice for this version; a newer one shows it again"));
        else if (update_ui_notice_state() == ALBW_UPD_NOTICE_LATER) menu_set_note("%s", TR(NOTE, "Skip undone; Remind me later still hides the notice"));
        else menu_set_note("%s", TR(NOTE, "The update notice is back"));
        menu_upd_reselect();
        break;
    }
    case MI_UPD_CHECK:
        g_layout_cfg.update_check ^= 1;
        update_ui_set_enabled(g_layout_cfg.update_check);
        menu_about_sync();
        if (layout_save(&g_layout_cfg, NULL))
            menu_set_note("%s", TR(NOTE, "Cannot save update setting"));
        else if (g_layout_cfg.update_check && albw_upd_env_off(getenv("ALBW_NO_UPDATE_CHECK")))
            menu_set_note("%s", TR(NOTE, "Saved; ALBW_NO_UPDATE_CHECK overrides this run"));
        else
            menu_set_note("%s", g_layout_cfg.update_check ? TR(NOTE, "Update check on every launch enabled")
                                                         : TR(NOTE, "Update checks disabled"));
        break;
    case MI_ABOUT_SITE: SDL_OpenURL("https://github.com/spacestate1/albw-native"); break;
    case MI_SS_SLOT: g_ss_slot = (g_ss_slot + (dir < 0 ? SS_SLOTS_UI - 1 : 1)) % SS_SLOTS_UI; break;
    case MI_SS_SAVE:
        if (!albw_ss_request) { menu_set_note("%s", TR(NOTE, "Save states are unavailable here")); break; }
        albw_ss_request(1, g_ss_slot);
        g_zoom_preview_active = 0;
        g_menu_open = 0;
        break;
    case MI_SS_LOAD: {
        if (!albw_ss_request) { menu_set_note("%s", TR(NOTE, "Save states are unavailable here")); break; }
        char when[UI_VALUE_BYTES];
        if (menu_slot_state(g_ss_slot, when, sizeof when, 0) != 1) {
            menu_set_note(TRF(NOTE, "Save slot %d is empty"), g_ss_slot + 1);
            break;
        }
        albw_ss_request(2, g_ss_slot);
        g_zoom_preview_active = 0;
        g_menu_open = 0;
        break;
    }
    case MI_WARP_COURSE: {
        warp_init();
        int c = warp_course();
        do c = (c + (dir < 0 ? DBG_COURSES - 1 : 1)) % DBG_COURSES; while (!dbg_courses[c].label);
        g_warp_course = c;
        g_warp_room = 1;
        break;
    }
    case MI_WARP_ROOM: {
        warp_init();
        g_warp_course = warp_course();
        int max = dbg_courses[g_warp_course].rooms;
        g_warp_room = (g_warp_room - 1 + (dir < 0 ? max - 1 : 1)) % max + 1;
        break;
    }
    case MI_WARP_GO:
        warp_init();
        if (!dbg_in_game()) { menu_set_note("%s", TR(NOTE, "Start a game first")); break; }
        dbg_request_warp(warp_course(), g_warp_room);
        g_zoom_preview_active = 0;
        g_menu_open = 0;
        break;
    case MI_SPAWN_SEL: {
        int count = 0, k = 0;
        if (spawn_choice(&k, &count)) g_spawn_sel = (k + (dir < 0 ? count - 1 : 1)) % count;
        break;
    }
    case MI_SPAWN_GO: {
        const char *e = spawn_choice(NULL, NULL);
        if (!e) menu_set_note("%s", dbg_in_game() ? TR(NOTE, "No enemy loaded in this room") : TR(NOTE, "Start a game first"));
        /* TR: %s is an enemy's name in English, e.g. "EnemySoldier" */
        else if (!dbg_request_spawn(e)) menu_set_note(TRF(NOTE, "%s is not loaded here"), e);
        else { g_zoom_preview_active = 0; g_menu_open = 0; }
        break;
    }
    case MI_DBG_LOG: log_enable(); break;
    case MI_DBG_EFT:
        g_dbg_eft_off ^= 1;
        menu_set_note("%s", g_dbg_eft_off ? TR(NOTE, "Particles disabled") : TR(NOTE, "Particles enabled"));
        break;
    case MI_DBG_FOG:
        g_dbg_fog_off ^= 1;
        menu_set_note("%s", g_dbg_fog_off ? TR(NOTE, "Fog disabled") : TR(NOTE, "Fog enabled"));
        break;
    case MI_DBG_FPS:
        g_layout_cfg.fps_mode = (g_layout_cfg.fps_mode + (dir < 0 ? 2 : 1)) % 3;
        g_dbg_show_fps = (g_layout_cfg.fps_mode == LAYOUT_FPS_TITLE);
        plat_layout_title();
        plat_layout_changed();
        break;
    case MI_DBG_SPEED: {
        int n = (int)(sizeof menu_speeds / sizeof menu_speeds[0]), k = 0;
        while (k < n && menu_speeds[k] != g_dbg_speed) k++;
        if (k == n) k = 2;
        g_dbg_speed = menu_speeds[(k + (dir < 0 ? n - 1 : 1)) % n];
        break;
    }
    default: break;
    }
}

/* ------------------------------------------------------------------ Navigation & Workspace Helpers */
static MENU_NOINLINE void menu_enter_zoom_preview(void) {
    g_menu_cur = UI_SEC_DISPLAY;
    g_zoom_preview_active = 1;
    menu_disarm_confirm();
    g_menu_open = 0;
}

/* before each event (now: when it was made) and each picture: a question ends when its time is over (the save folder 3 s,
 * the update 8 s), when another row is selected, however that came (a click, a list that has changed; the pointer selects
 * none meanwhile), and when the list was scrolled under it. The rows stay where they are drawn: a click in the same poll
 * still finds the row under it */
static MENU_NOINLINE void menu_confirm_check(uint64_t now) {
    if (g_confirm_mi < 0) return;
    uint64_t limit = g_confirm_mi == MI_SET_LOAD ? 3000000000ull : g_confirm_mi == MI_UPD_INSTALL ? 8000000000ull : 0;
    int items[UI_MAX_VISIBLE_ROWS], n = menu_collect_items(g_menu_cur, items, UI_MAX_VISIBLE_ROWS), valid = g_menu_wl_valid;
    if ((limit && g_confirm_shown_ns && now >= g_confirm_shown_ns + limit) ||
        g_menu_sel < 0 || g_menu_sel >= n || items[g_menu_sel] != g_confirm_mi ||
        (valid && g_menu_scroll_y != g_menu_wl.scroll_y)) {
        menu_disarm_confirm();
        g_menu_wl_valid = valid;
    }
}

/* a menu opens: nothing of the last one's questions */
static MENU_NOINLINE void menu_confirm_reset(void) {
    menu_disarm_confirm();
    g_confirm_drawn = g_confirm_away = g_confirm_swaps = 0;
    g_poll_ns = g_poll_prev_ns = g_input_ns = plat_ticks_ns();
}

static MENU_NOINLINE void menu_confirm_poll(void) {
    g_poll_prev_ns = g_poll_ns;
    g_poll_ns = plat_ticks_ns();
}

/* Each event first: when it was made. SDL's timestamp says so, also when that was before the last poll: it came late. But
 * X11 stamps an event when it finds it, and some programs that type have their own clock: a time after this poll began, or
 * more than 2 s before the last one, only says that it was made since that one. (Not more than 2 s: with a clock that slow
 * the question that ends after 3 s could not be answered.) Then what ends the time a question has been seen: without the
 * focus, or minimized, nobody may look at it. It starts again when that is over. A press says so too: some window managers
 * never give the focus (back), and a controller works without it */
static MENU_NOINLINE void menu_confirm_event(const SDL_Event *e) {
    uint64_t t = e->common.timestamp;
    g_input_ns = t < g_poll_ns && t + 2000000000ull >= g_poll_prev_ns ? t : g_poll_prev_ns;
    g_input_other = 0;
    switch (e->type) {
    case SDL_EVENT_WINDOW_FOCUS_LOST: case SDL_EVENT_WINDOW_MINIMIZED: case SDL_EVENT_WINDOW_HIDDEN:
    case SDL_EVENT_DID_ENTER_BACKGROUND:
        g_confirm_away = 1, g_confirm_shown_ns = 0;
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: case SDL_EVENT_WINDOW_RESTORED: case SDL_EVENT_WINDOW_SHOWN:
    case SDL_EVENT_DID_ENTER_FOREGROUND:
        g_confirm_away = g_confirm_other = 0, g_confirm_shown_ns = 0;
        break;
    case SDL_EVENT_KEY_DOWN: {
        SDL_Window *mw = menu_window();
        g_input_other = mw && e->key.windowID && e->key.windowID != SDL_GetWindowID(mw);   /* (0: no window has the focus) */
        if (!e->key.repeat) g_confirm_away = 0;
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_FINGER_DOWN: g_confirm_away = 0; break;
    default: break;
    }
}

/* w x h of r or more are in the window and in the list */
static int menu_in_view(UiRect r, float w, float h, int ww, int wh) {
    UiRect c = g_menu_wl.body_clip;
    float x0 = uid_maxf(r.x, uid_maxf(c.x, 0.0f)), x1 = uid_minf(r.x + r.w, uid_minf(c.x + c.w, (float)ww));
    float y0 = uid_maxf(r.y, uid_maxf(c.y, 0.0f)), y1 = uid_minf(r.y + r.h, uid_minf(c.y + c.h, (float)wh));
    return x1 - x0 > w && y1 - y0 > h;
}

/* The question's words begin in the window (in an Arabic menu at the right), and most of its Confirm button is there */
static int menu_confirm_visible(int ww, int wh) {
    const UiRowLayout *rl = &g_menu_wl.rows[g_menu_sel];
    UiRect q = rl->label;
    float w = 3.0f * g_menu_wl.m.body_px;
    if (ui_text_rtl() && q.w > w + 1.0f) q.x += q.w - w - 1.0f, q.w = w + 1.0f;
    return menu_in_view(q, w, q.h * 0.75f, ww, wh) &&
           menu_in_view(rl->confirm_btn, rl->confirm_btn.w * 0.5f, rl->confirm_btn.h * 0.75f, ww, wh);
}

/* the picture asks the question with its buttons in another place than the last one did (the text size, a turned phone): a
 * press on its way there was aimed at the old picture and answers nothing. The question's own time goes on (menu_confirm_check) */
static void menu_confirm_moved(void) {
    UiRect b = g_menu_wl.rows[g_menu_sel].confirm_btn, a = g_confirm_at;
    if (b.x != a.x || b.y != a.y || b.w != a.w || b.h != a.h) g_confirm_placed_ns = 0;
    g_confirm_at = b;
}

/* The menu's window has had its swap (swapped: SDL's answer). The question in the picture is seen from now on, if the
 * picture has got there; if not, its time starts again. A swap that has not worked once since the menu opened may only
 * say so (a driver's wrong answer): then the question is taken for seen 2 s later, or from the first swap that works */
static MENU_NOINLINE void menu_confirm_shown(bool swapped) {
    if (swapped && !g_confirm_swaps) g_confirm_swaps = 1, g_confirm_shown_ns = g_confirm_placed_ns = 0;
    if (g_confirm_mi < 0 || g_confirm_drawn < 2 || g_confirm_away || (!swapped && g_confirm_swaps) ||
        (SDL_GetWindowFlags(menu_window()) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN | SDL_WINDOW_OCCLUDED)))
        g_confirm_shown_ns = 0;
    else {
        uint64_t seen = plat_ticks_ns() + (swapped ? 0 : 2000000000ull);
        if (!g_confirm_shown_ns) g_confirm_shown_ns = seen;
        if (!g_confirm_placed_ns) g_confirm_placed_ns = seen;
    }
}

/* Enter or the confirm button on the selected row */
static void menu_accept(int mi, int dir) {
    if (g_confirm_mi < 0 && g_confirm_drawn) return;   /* meant for a question on the screen that is over */
    if (mi == MI_LANG && g_confirm_mi == mi && dir > 0) menu_exec_confirm(mi);
    else menu_activate(mi, dir);
}

static MENU_NOINLINE void menu_adjust(int dir) {
    int items[UI_MAX_VISIBLE_ROWS];
    int n = menu_collect_items(g_menu_cur, items, UI_MAX_VISIBLE_ROWS);
    if (g_menu_sel < 0 || g_menu_sel >= n) return;
    int mi = items[g_menu_sel];
    if (mi >= MI_BIND_BASE && mi < MI_BIND_BASE + IN_ACTION_COUNT) return;
    int lo, hi, step;
    if (slider_ptr(mi, &lo, &hi, &step)) {
        menu_activate(mi, dir);
        return;
    }
    UiRowSpec sp;
    char lbl[UI_LABEL_BYTES], val[UI_VALUE_BYTES];
    menu_describe_row(mi, lbl, sizeof lbl, val, sizeof val, &sp);
    if (sp.kind == UI_ROW_TOGGLE || sp.kind == UI_ROW_CYCLE || sp.kind == UI_ROW_RESTART_CYCLE || sp.kind == UI_ROW_PICK)
        menu_activate(mi, dir);
}

static MENU_NOINLINE void menu_wheel_scroll(int by) {
    g_menu_scroll_y += (float)by * 42.0f;
    if (g_menu_wl_valid) {
        if (g_menu_scroll_y < 0.0f) g_menu_scroll_y = 0.0f;
        if (g_menu_scroll_y > g_menu_wl.max_scroll_y) g_menu_scroll_y = g_menu_wl.max_scroll_y;
    }
}

#ifdef ALBW_ANDROID
static uint32_t menu_touch_add(uint32_t h, const void *p, size_t n) {   /* FNV-1a */
    for (const unsigned char *c = p; n--; c++) h = (h ^ *c) * 16777619u;
    return h;
}

/* What a press on row mi would act on, as one number (MenuTouch, below). For every row its own words and value: the question
 * it asks, the version it names, the value it starts from. Then what it takes from elsewhere without saying so */
static MENU_NOINLINE uint32_t menu_touch_on(int mi) {
    char lbl[UI_LABEL_BYTES], val[UI_VALUE_BYTES], ver[ALBW_UPD_VER_MAX + 2] = "";
    UiRowSpec sp;
    menu_describe_row(mi, lbl, sizeof lbl, val, sizeof val, &sp);
    if (sp.kind == UI_ROW_INFO) val[0] = 0;   /* only tells: the state of the update */
    const char *name = NULL;
    int64_t with[4] = {0, 0, 0, 0};
    int older = 0;
    if (mi == MI_SS_SAVE || mi == MI_SS_LOAD) {   /* the slot, and the state in it, to the second */
        with[0] = g_ss_slot, with[1] = albw_ss_slot_when(g_ss_slot, &with[2], &older), with[3] = older;
    } else if (mi == MI_SET_LOAD) name = set_n ? set_names[set_sel] : NULL;
    else if (mi == MI_UPD_LATER) update_ui_available(ver, sizeof ver), name = ver;
    else if (mi == MI_PAD_LAYOUT || mi == MI_BIND_RESET || (mi >= MI_BIND_BASE && mi < MI_BIND_BASE + IN_ACTION_COUNT))
        with[0] = g_bind_pad, with[1] = g_bind_pad || mi == MI_PAD_LAYOUT ? input_active_pad(NULL, 0) : 0;
    else if (mi == MI_WARP_ROOM || mi == MI_WARP_GO) with[0] = warp_course(), with[1] = g_warp_room;
    else if (mi == MI_SPAWN_GO) name = spawn_choice(NULL, NULL);
    else if (mi == MI_EDIT) {   /* the screens as they are become the player's own layout, if it is not that; a controller may just have gone */
        plat_layout_update();
        with[0] = g_layout_cfg.preset == LAYOUT_CUSTOM;
    }
    InputConfig c;
    if (g_bind_pad && mi >= MI_BIND_BASE && mi < MI_BIND_BASE + IN_ACTION_COUNT)   /* what the reset of a controller's own button gives back */
        input_get_config(&c), name = c.pad.bind[mi - MI_BIND_BASE];
    uint32_t h = menu_touch_add(2166136261u, lbl, strlen(lbl) + 1);
    h = menu_touch_add(h, val, strlen(val) + 1);
    if (name) h = menu_touch_add(h, name, strlen(name));
    if (mi == MI_EDIT) h = menu_touch_add(h, &g_layout, sizeof g_layout);
    return menu_touch_add(h, with, sizeof with);
}
#endif

static MENU_NOINLINE void menu_search_open(int on);
static MENU_NOINLINE void menu_search_jump(int mi);
static MENU_NOINLINE void menu_search_pad(void);

/* ALBW_MENU_EVENT_BLOCK_BEGIN: the menu's events, to ALBW_MENU_EVENT_BLOCK_END, and the loop that takes them
 * (menu_run, below): platform/test/name_event_test.c runs Name Entry inside it */
#ifdef ALBW_ANDROID
static void vpad_menu_reset(void);   /* vpad.c */
static int vpad_menu_event(const SDL_Event *e);
static int vpad_menu_finger(void);
#endif
static MENU_NOINLINE void menu_sync_scroll(void) {
    if (!g_menu_wl_valid) return;
    g_menu_scroll_y = ui_workspace_ensure_visible(&g_menu_wl, g_menu_sel, g_menu_scroll_y);
}

/* one row or five (the page keys, which keep to the rows). Between the last row and the first stands the language button:
 * one press Up after a change of the section, and in a search that finds nothing */
static MENU_NOINLINE void menu_move(int d) {
    int items[UI_MAX_VISIBLE_ROWS];
    int n = menu_collect_items(g_menu_cur, items, UI_MAX_VISIBLE_ROWS);
    int one = d == 1 || d == -1;
    menu_disarm_confirm();
    if (g_menu_lang_focus) {
        if (!one || n <= 0) return;
        g_menu_lang_focus = 0;
        g_menu_sel = d > 0 ? 0 : n - 1;
    } else if (one && (n <= 0 || g_menu_sel + d < 0 || g_menu_sel + d >= n)) {
        g_menu_lang_focus = 1;
        return;
    } else if (n > 0) g_menu_sel = ((g_menu_sel + d) % n + n) % n;
    else return;
    menu_sync_scroll();
}

static MENU_NOINLINE void menu_switch(int d) {
    if (g_search_on) menu_search_open(0);   /* a section tab / Tab / LB / RB leaves the search for that section */
    menu_disarm_confirm();
    g_menu_wl_valid = 0;
    g_menu_cur = ((g_menu_cur + d) % UI_SEC_COUNT + UI_SEC_COUNT) % UI_SEC_COUNT;
    g_menu_sel = 0;
    g_menu_lang_focus = 0;
    g_menu_scroll_y = 0.0f;
}

/* The item of a row as it is drawn. -1: none, or the list has changed since: the press was aimed at a row that another one
 * has replaced */
static int menu_row_item(int row, const int *items, int n) {
    return row >= 0 && row < n && row < g_menu_wl.row_count && g_menu_wl_items[row] == items[row] ? items[row] : -1;
}

/* a held slider follows the pointer, wherever its row has gone; not in another section */
static MENU_NOINLINE void menu_slider_drag(int mi, float mx) {
    int lo, hi, step;
    for (int r = 0; r < g_menu_wl.row_count; r++) {
        UiRect tr = g_menu_wl.rows[r].slider_track;
        if (g_menu_wl_items[r] != mi || tr.w <= 0.0f) continue;
        if (slider_ptr(mi, &lo, &hi, &step)) menu_slider_set(mi, lo + (int)((float)(hi - lo) * uid_clampf((mx - tr.x) / tr.w, 0.0f, 1.0f) + 0.5f));
        return;
    }
}

/* What is held, a finger or the mouse button, does nothing any more until it is let go: the window or the text size is another
 * one, and with it what is under that place, or which value. (Not for the menu size: its slider is dragged) */
static void menu_let_go(void) {
    g_slider_drag_mi = -1;
    g_scroll_drag = 0;
#ifdef ALBW_ANDROID
    vpad_menu_reset();
#endif
}
/* before each picture (m: its sizes) */
static MENU_NOINLINE void menu_view_check(const UiMetrics *m) {
    const UiMetrics *was = &g_menu_wl.m;
    if (m->fb_w != was->fb_w || m->fb_h != was->fb_h || uid_maxf(m->scale_100 - was->scale_100, was->scale_100 - m->scale_100) > 0.001f) menu_let_go();
}

static int menu_in_rect(UiRect r, float mx, float my) { return mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h; }
static int menu_hit_search_pill(float mx, float my) { return menu_in_rect(g_menu_hdr.pill, mx, my); }
static int menu_hit_lang(float mx, float my) { return menu_in_rect(g_menu_hdr.lang_hit, mx, my); }

/* ------------------------------------------------------------------ The language button and the picker */
static int g_lang_pick;           /* the picker is open: it takes the input, over the menu */
static int g_lang_sel;            /* its selected entry: a value of LayoutConfig.menu_language */
static UiLangPicker g_lang_box;   /* its boxes, set by menu_draw */
static int g_lang_box_valid;      /* ... since it opened */
static uint64_t g_lang_changed_ns;   /* when it opened or closed */

/* the second click of a double click is not the menu's (or the picker's) that has come under the pointer, also when it is
 * found late: by when it was made (menu_confirm_event). (A finger: asked as it goes down, vpad_menu_event) */
static int menu_lang_click_early(void) {
    return g_lang_changed_ns && g_input_ns < g_lang_changed_ns + 350000000ull;
}

static void menu_lang_show(int on) {
    g_lang_pick = on;
    g_lang_box_valid = 0;
    g_lang_changed_ns = plat_ticks_ns();
#ifdef ALBW_ANDROID
    vpad_menu_reset();   /* a finger that is down does nothing until it is lifted */
#endif
}

/* The globe on the title screen (SPEC-menu-language 11, question 3): the way into the menu for a mouse or a finger alone, and
 * for who cannot read. A press on it opens the menu with the picker; that, left without a choice, closes the menu too. */
static UiTitleGlobe g_title_globe;   /* as drawn last (menu_title_globe); empty: not shown */
static int g_globe_pressed;       /* the menu opens or is open through it, and no language is chosen yet: 1 mouse, 2 finger */
static int g_globe_mouse;         /* the left button is still down that pressed the globe, or was as the menu closed at the title */
static int g_title_up;            /* the title waits for a press, by the game's memory as this frame began to be shown */

/* the left button (1) or a finger (2) goes down, or a finger is lifted, in the menu's window: where, in its pixels; when that
 * was made: a slow frame finds it late. how 0: the event is none of these */
typedef struct { int how; float x, y; uint64_t ns; } MenuPress;
static MenuPress g_close_press;   /* what closed the menu at the title, if that was one */
static MENU_NOINLINE MenuPress menu_press(const SDL_Event *e) {
    SDL_Window *mw = menu_window();
    uint64_t t = e->common.timestamp, now = plat_ticks_ns();
    MenuPress p = { .ns = t < now && t + 2000000000ull >= now ? t : now };
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button == SDL_BUTTON_LEFT && e->button.windowID == SDL_GetWindowID(mw)) {
        float pd = SDL_GetWindowPixelDensity(mw);
        p.x = e->button.x * pd, p.y = e->button.y * pd;
        p.how = e->button.which == SDL_TOUCH_MOUSEID ? 2 : 1;
    }
#ifdef ALBW_ANDROID   /* (elsewhere SDL makes a click of it) */
    if (e->type == SDL_EVENT_FINGER_DOWN || e->type == SDL_EVENT_FINGER_UP) {
        int globe = g_title_globe.fb_w > 0;   /* else the menu's: one of them has been drawn */
        p.x = e->tfinger.x * (float)(globe ? g_title_globe.fb_w : g_menu_wl.m.fb_w);
        p.y = e->tfinger.y * (float)(globe ? g_title_globe.fb_h : g_menu_wl.m.fb_h);
        p.how = 2;
    }
#endif
    return p;
}

/* plat_end_frame, once a frame, after a save state was loaded and before the pictures: the one place that asks the game whether
 * the title is shown, as it needs the app core. The pictures and menu_run_end, which run without the core too, go by g_title_up */
static MENU_NOINLINE void title_globe_frame(void) {
    g_title_up = albw_title_shown();
    if (g_title_up) return;
    g_title_globe.hit = (UiRect){ 0 };
    g_close_press.how = 0;
}

/* the second half of the double click or double tap whose first closed the menu: with the same button or a finger, soon, near it */
static int menu_close_press_again(const MenuPress *p) {
    const MenuPress *c = &g_close_press;
    float reach = c->how == 2 ? uid_maxf(48.0f * g_menu_wl.m.scale, g_menu_wl.m.touch_px) : 8.0f * g_menu_wl.m.scale;
    float dx = p->x - c->x, dy = p->y - c->y;
    return c->how && p->how == c->how && p->ns < c->ns + 350000000ull && dx * dx + dy * dy <= reach * reach;
}

/* plat_poll: 1: the event was the globe's, and the game gets nothing of it. Acts as it goes down, as MENU does. The second
 * press of a double click that closed the menu is nobody's either */
static MENU_NOINLINE int title_globe_event(const SDL_Event *e) {
    if (e->type == SDL_EVENT_FINGER_UP) return 0;
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button == SDL_BUTTON_LEFT) g_globe_mouse = 0;   /* a new press */
    MenuPress p = menu_press(e);
    if (!p.how) return 0;
    int again = menu_close_press_again(&p);
    g_close_press.how = 0;
    if (!again && !menu_in_rect(g_title_globe.hit, p.x, p.y)) return 0;
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN) g_globe_mouse = 1;
    if (!again) g_globe_pressed = p.how;
    return 1;
}

/* the left button as the game sees it (it reads the state, not the events): not until the globe's press is over */
static int title_globe_mouse(int down) {
    if (!down) g_globe_mouse = 0;
    return down && !g_globe_mouse;
}

/* the key and the active controller's button that open the menu: only the default ones have a short name. Both, as in the update
 * notice: a controller that is plugged in need not be the one in the player's hands */
static int binding_has(const char *b, const char *element) {
    size_t n = strlen(element);
    for (; *b; b += strcspn(b, ",")) {
        while (*b == ',' || *b == ' ') b++;   /* (no strspn: the Windows loader does not provide it) */
        if (!strncmp(b, element, n) && (!b[n] || b[n] == ',' || b[n] == ' ')) return 1;
    }
    return 0;
}
static MENU_NOINLINE const char *menu_open_key(void) {
    uint32_t pad = input_active_pad(NULL, 0);
    int esc = 0, l3 = 0;
    char b[IN_BIND_LEN];
    for (int a = IN_MENU; a <= IN_QUIT; a++) {
#ifndef ALBW_ANDROID   /* (there the on-screen MENU, Back) */
        if (!input_effective_binding(0, (InAction)a, b, sizeof b)) esc |= binding_has(b, "Escape");
#endif
        if (pad && !input_effective_binding(pad, (InAction)a, b, sizeof b)) l3 |= binding_has(b, "leftstick");
    }
    return esc && l3 ? "Esc / L3" : esc ? "Esc" : l3 ? "L3" : NULL;
}

/* from the button, else from the row in File: the focus is there again when the picker closes */
static MENU_NOINLINE void menu_lang_open(int from_button) {
    menu_disarm_confirm();
    g_bind_wait = -1;   /* (a finger, on a phone) */
    g_slider_drag_mi = -1;
    g_scroll_drag = 0;
    g_hover_row = g_hover_sec = -1;
    g_menu_lang_focus = from_button;
    g_lang_sel = menu_lang_setting();
    menu_lang_show(1);
}

/* left without a choice: back to the menu, or to the title screen it was opened from */
static MENU_NOINLINE void menu_lang_cancel(void) {
    menu_lang_show(0);
    if (g_globe_pressed) g_menu_open = 0;
}

static MENU_NOINLINE void menu_lang_pick(int setting) {
    int button = g_menu_lang_focus;
    g_globe_pressed = 0;   /* the menu stays, in the language just chosen */
    menu_lang_show(0);
    if (g_search_on) menu_search_open(0);
    g_menu_lang_focus = button;
    menu_lang_choose(setting);
}

/* a click, or a tap on the entry the finger went down on (menu_touch_click_norm), in pixels */
static MENU_NOINLINE void menu_lang_click(float mx, float my) {
    if (!g_lang_box_valid || menu_lang_click_early()) return;
    int at = ui_lang_picker_hit(&g_lang_box, mx, my);
    if (at >= 0) menu_lang_pick(at);
    else if (at != UI_PICK_NONE) menu_lang_cancel();   /* X, or beside it */
}

static void menu_lang_move(int dx, int dy) {
    g_lang_sel = (g_lang_sel + dy + ML_COUNT) % ML_COUNT;
    if (!dx || !g_lang_box_valid || g_lang_box.cols != 2 || g_lang_sel == ML_AUTO) return;
    int right = g_lang_sel > ML_IT;   /* two columns of four */
    if (right != (dx > 0)) g_lang_sel += dx * 4;
}

/* the left stick's step, once until it is centred again: -1 or 1, 0 none */
static int g_menu_stick_lock;   /* its axes that made their move */
static int menu_stick_step(const SDL_Event *e) {
    int ax = e->gaxis.axis, v = e->gaxis.value;
    if (ax != SDL_GAMEPAD_AXIS_LEFTX && ax != SDL_GAMEPAD_AXIS_LEFTY) return 0;
    int dir = (v > IN_MENU_STICK) ? 1 : (v < -IN_MENU_STICK ? -1 : 0);
    int bit = (ax == SDL_GAMEPAD_AXIS_LEFTX ? 2 : 1);
    if (!dir) { g_menu_stick_lock &= ~bit; return 0; }
    if (!g_menu_open || (g_menu_stick_lock & bit)) return 0;
    g_menu_stick_lock |= bit;
    g_input_hint_kind = 1;
    return dir;
}

static int menu_key_fullscreen(const SDL_Event *e) {   /* F11, Alt+Enter */
    SDL_Keymod mod = e->key.mod;
    return e->key.key == SDLK_F11 || ((e->key.key == SDLK_RETURN || e->key.key == SDLK_KP_ENTER) && (mod & SDL_KMOD_ALT) &&
                                      !(mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)));
}

/* the search's key, as its button names it: "/", also where the keyboard has it on Shift (the event names the key without
 * it: 7 on a German one); the number pad's; Ctrl+F */
static int menu_key_search(const SDL_Event *e) {
    SDL_Keycode k = e->key.key;
    if (e->key.repeat) return 0;
    if (k == SDLK_SLASH || k == SDLK_KP_DIVIDE || (k == SDLK_F && (e->key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)))) return 1;
    return SDL_GetKeyFromScancode(e->key.scancode, e->key.mod, false) == SDLK_SLASH;
}

/* the open picker. 1: the event is done; 0: one of those that go on as in the menu (the window, controllers, a release) */
static MENU_NOINLINE int menu_lang_event(const SDL_Event *e) {
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN: {
        SDL_Keycode k = e->key.key;
        if (menu_key_fullscreen(e)) return 0;
        if (k != SDLK_AC_BACK) g_input_hint_kind = 0;
        if (k == SDLK_UP || k == SDLK_DOWN) menu_lang_move(0, k == SDLK_UP ? -1 : 1);
        else if (k == SDLK_LEFT || k == SDLK_RIGHT) menu_lang_move(k == SDLK_LEFT ? -1 : 1, 0);
        else if (e->key.repeat) break;
        else if (k == SDLK_ESCAPE || k == SDLK_AC_BACK) menu_lang_cancel();
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) menu_lang_pick(g_lang_sel);
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        input_handle_event(e);   /* the active controller */
        g_input_hint_kind = 1;
        switch (input_menu_button(e->gbutton.which, e->gbutton.button)) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: menu_lang_move(0, -1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: menu_lang_move(0, 1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: menu_lang_move(-1, 0); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: menu_lang_move(1, 0); break;
        case SDL_GAMEPAD_BUTTON_SOUTH: menu_lang_pick(g_lang_sel); break;
        case SDL_GAMEPAD_BUTTON_EAST:
        case SDL_GAMEPAD_BUTTON_START:
        case SDL_GAMEPAD_BUTTON_BACK:
        case SDL_GAMEPAD_BUTTON_LEFT_STICK: menu_lang_cancel(); break;
        default: break;
        }
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        input_handle_event(e);
        int step = menu_stick_step(e);
        if (e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) menu_lang_move(0, step);
        else menu_lang_move(step, 0);
        break;
    }
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        SDL_Window *mw = menu_window();
        SDL_WindowID mwid = mw ? SDL_GetWindowID(mw) : 0;
        float pd = SDL_GetWindowPixelDensity(mw);
        if (e->type == SDL_EVENT_MOUSE_MOTION) {
            if (!g_lang_box_valid || (mwid && e->motion.windowID != mwid)) break;
            int at = ui_lang_picker_hit(&g_lang_box, e->motion.x * pd, e->motion.y * pd);
            if (at >= 0) g_lang_sel = at;
            break;
        }
        if (e->button.which != SDL_TOUCH_MOUSEID) g_input_hint_kind = 0;
        if (e->button.button == SDL_BUTTON_LEFT && (!mwid || e->button.windowID == mwid))
            menu_lang_click(e->button.x * pd, e->button.y * pd);
        break;
    }
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_MOUSE_WHEEL: break;
    default: return 0;
    }
    plat_qol_event(e);
    return 1;
}

/* the button has the focus: accept opens the picker, and what works on a row does nothing. 1: the event is done */
static MENU_NOINLINE int menu_lang_button_event(const SDL_Event *e) {
    if (e->type == SDL_EVENT_KEY_DOWN && !menu_key_fullscreen(e)) {
        switch (e->key.key) {
        case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE:
            g_input_hint_kind = 0;
            if (!e->key.repeat) menu_lang_open(1);
            return 1;
        case SDLK_BACKSPACE: return !g_search_on;   /* there it edits the query */
        case SDLK_LEFT: case SDLK_RIGHT: case SDLK_PAGEUP: case SDLK_PAGEDOWN: case SDLK_DELETE: case SDLK_T: case SDLK_P:
        case SDLK_PLUS: case SDLK_EQUALS: case SDLK_KP_PLUS: case SDLK_MINUS: case SDLK_KP_MINUS:
        case SDLK_F5: case SDLK_F9: case SDLK_F10:
            return 1;
        default: return 0;   /* Up, Down, Tab, Escape, the search's keys */
        }
    }
    if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
        switch (input_menu_button(e->gbutton.which, e->gbutton.button)) {
        case SDL_GAMEPAD_BUTTON_SOUTH:
            g_input_hint_kind = 1;
            menu_lang_open(1);
            return 1;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: case SDL_GAMEPAD_BUTTON_WEST:
        case SDL_GAMEPAD_BUTTON_NORTH: case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
            return 1;
        default: return 0;
        }
    return 0;
}

/* ------------------------------------------------------------------ Touch Bridge (used by vpad.c) */
#ifdef ALBW_ANDROID
/* What a tap at a place would do: the kind of thing under it, whose it is, and what it would act on now (0: that says it all).
 * A tap is one only where the finger is lifted over the same as it went down on, however the menu has changed meanwhile
 * (menu_touch_click_norm; SPEC-menu-language 4.4) */
typedef struct { int kind, id; uint32_t now; } MenuTouch;
enum { MENU_TOUCH_LANG = UI_HIT_BODY + 1, MENU_TOUCH_SEARCH, MENU_TOUCH_RESULT, MENU_TOUCH_PICKER };
static MenuTouch g_touch_down;   /* what the finger went down on */

/* what a press on the preview does: 0 nothing, 1 the zoom in the game, 2 and 3 the other screen in place of this one */
static MENU_NOINLINE int menu_touch_preview(void) {
    int items[UI_MAX_VISIBLE_ROWS], n = menu_collect_items(g_menu_cur, items, UI_MAX_VISIBLE_ROWS);
    if (g_slot_preview_shown) return 0;   /* the slot card: no flip, no zoom preview */
    if (g_menu_cur == UI_SEC_DISPLAY && g_menu_sel >= 0 && g_menu_sel < n &&
        (items[g_menu_sel] == MI_ZOOM || items[g_menu_sel] == MI_ZOOM_PREVIEW)) return 1;
    return g_layout_cfg.single_screen ? 2 + g_layout_cfg.show_bottom : 0;
}

static MENU_NOINLINE MenuTouch menu_touch_at(float mx, float my, const UiHitResult *hr) {
    MenuTouch t = { UI_HIT_NONE, -1, 0 };
    if (g_lang_pick) {   /* nothing of the menu is under it */
        t.kind = MENU_TOUCH_PICKER, t.id = g_lang_box_valid ? ui_lang_picker_hit(&g_lang_box, mx, my) : UI_PICK_NONE;
        return t;
    }
    if (!g_menu_wl_valid) return t;
    if (menu_hit_lang(mx, my)) t.kind = MENU_TOUCH_LANG;
    else if (menu_hit_search_pill(mx, my)) t.kind = MENU_TOUCH_SEARCH, t.now = g_search_on;
    else if (hr->kind >= UI_HIT_ROW && hr->kind <= UI_HIT_ROW_CANCEL) {
        int items[UI_MAX_VISIBLE_ROWS];
        int n = menu_collect_items(g_menu_cur, items, UI_MAX_VISIBLE_ROWS);
        t.id = menu_row_item(hr->index, items, n);
        if (t.id < 0) return t;
        t.kind = g_search_on ? MENU_TOUCH_RESULT : hr->kind == UI_HIT_ROW_VALUE ? UI_HIT_ROW : (int)hr->kind;
        if (!g_search_on) t.now = menu_touch_on(t.id);   /* (a result only shows its row) */
    } else if (hr->kind == UI_HIT_PREVIEW) t.kind = hr->kind, t.now = (uint32_t)menu_touch_preview();
    else t.kind = hr->kind, t.id = hr->index;
    return t;
}

/* a finger goes down. On a slider's track: whose (out_item), else -1. Nothing happens yet: it can be a swipe (vpad_menu_event) */
static MENU_NOINLINE UiHitResult menu_touch_hit_norm(float nx, float ny, int *out_item) {
    float mx = nx * (float)g_menu_wl.m.fb_w;
    float my = ny * (float)g_menu_wl.m.fb_h;
    UiHitResult r = ui_workspace_hit(&g_menu_wl, mx, my);
    g_touch_down = menu_touch_at(mx, my, &r);
    r.kind = g_touch_down.kind == UI_HIT_ROW_SLIDER ? UI_HIT_ROW_SLIDER : UI_HIT_NONE;
    if (out_item) *out_item = r.kind == UI_HIT_ROW_SLIDER ? g_touch_down.id : -1;
    return r;
}

static MENU_NOINLINE void menu_touch_slider_norm(int mi, float nx) {
    if (g_menu_wl_valid) menu_slider_drag(mi, nx * (float)g_menu_wl.m.fb_w);
}

/* Lifted without a swipe or a drag: the slider goes to the finger's place, if a tap where it went down is still for the same */
static MENU_NOINLINE void menu_touch_slider_tap_norm(float nx, float ny, float to_nx) {
    float mx = nx * (float)g_menu_wl.m.fb_w;
    float my = ny * (float)g_menu_wl.m.fb_h;
    UiHitResult hr = ui_workspace_hit(&g_menu_wl, mx, my);
    MenuTouch t = menu_touch_at(mx, my, &hr);
    if (t.kind == UI_HIT_ROW_SLIDER && t.id == g_touch_down.id && t.now == g_touch_down.now) menu_touch_slider_norm(t.id, to_nx);
}

static MENU_NOINLINE void menu_touch_scroll_px(float dy_norm) {
    if (!g_menu_wl_valid || g_lang_pick) return;
    g_menu_scroll_y += dy_norm * (float)g_menu_wl.m.fb_h;
    if (g_menu_scroll_y < 0.0f) g_menu_scroll_y = 0.0f;
    if (g_menu_scroll_y > g_menu_wl.max_scroll_y) g_menu_scroll_y = g_menu_wl.max_scroll_y;
}

static MENU_NOINLINE void menu_touch_click_norm(float nx, float ny, int is_secondary) {
    float mx = nx * (float)g_menu_wl.m.fb_w;
    float my = ny * (float)g_menu_wl.m.fb_h;
    UiHitResult hr = ui_workspace_hit(&g_menu_wl, mx, my);
    MenuTouch t = menu_touch_at(mx, my, &hr);
    if (t.kind == UI_HIT_NONE || t.kind != g_touch_down.kind || t.id != g_touch_down.id || t.now != g_touch_down.now) return;
    if (g_lang_pick) {
        menu_lang_click(mx, my);
        return;
    }
    if (menu_hit_lang(mx, my)) {
        menu_lang_open(1);
        return;
    }
    if (menu_hit_search_pill(mx, my)) {
        if (g_search_on) menu_search_open(0);
        else menu_search_pad();
        return;
    }
    int items[UI_MAX_VISIBLE_ROWS];
    int n = menu_collect_items(g_menu_cur, items, UI_MAX_VISIBLE_ROWS);
    if (g_search_on && hr.index >= 0 && hr.index < n && hr.kind >= UI_HIT_ROW && hr.kind <= UI_HIT_ROW_CANCEL) {
        menu_search_jump(items[hr.index]);
        return;
    }
    if (hr.kind >= UI_HIT_ROW && hr.kind <= UI_HIT_ROW_CANCEL) g_menu_lang_focus = 0;
    switch (hr.kind) {
    case UI_HIT_OUTSIDE:
    case UI_HIT_CLOSE: menu_disarm_confirm(); g_zoom_preview_active = 0; g_menu_open = 0; break;
    case UI_HIT_SECTION: menu_switch(hr.index - g_menu_cur); break;
    case UI_HIT_PREVIEW:
        if (t.now == 1) menu_enter_zoom_preview();
        else if (t.now) plat_single_screen_flip();
        break;
    case UI_HIT_ROW_CONFIRM:
        if (hr.index >= 0 && hr.index < n) menu_exec_confirm(items[hr.index]);
        break;
    case UI_HIT_ROW_CANCEL: menu_disarm_confirm(); break;
    case UI_HIT_ROW_RESET:
        if (hr.index >= 0 && hr.index < n) { g_menu_sel = hr.index; menu_reset_item(items[hr.index]); }
        break;
    case UI_HIT_ROW_DEC:
        if (hr.index >= 0 && hr.index < n) { g_menu_sel = hr.index; menu_activate(items[hr.index], -1); }
        break;
    case UI_HIT_ROW_INC:
        if (hr.index >= 0 && hr.index < n) { g_menu_sel = hr.index; menu_activate(items[hr.index], 1); }
        break;
    case UI_HIT_ROW_VALUE:
    case UI_HIT_ROW:
        if (hr.index >= 0 && hr.index < n) {
            g_menu_sel = hr.index;
            if (g_confirm_mi != items[hr.index])
                menu_activate(items[hr.index], is_secondary ? -1 : 1);
        }
        break;
    default: break;
    }
}
#endif

/* ------------------------------------------------------------------ Event Handling */
/* ------------------------------------------------------------------ Settings search & hold-to-toggle */
static MENU_NOINLINE void menu_search_open(int on) {
    g_search_on = on;
    g_search_q[0] = 0;
    g_menu_sel = 0;
    g_menu_lang_focus = 0;
    g_menu_scroll_y = 0.0f;
    g_menu_ensured_sec = -1;
    menu_disarm_confirm();
    g_menu_wl_valid = 0;   /* another list: a click in the same poll finds no row of it under the picture's */
    if (on) SDL_StartTextInput(menu_window());
    else SDL_StopTextInput(menu_window());
}

/* Enter on a result: its own section, that row selected */
static MENU_NOINLINE void menu_search_jump(int mi) {
    int s, r;
    menu_search_open(0);
    if (menu_find_item(mi, &s, &r)) {
        g_menu_cur = s;
        g_menu_sel = r;
        g_menu_ensured_sec = -1;
    }
}

/* Back / View on a controller, a tap on the search field (vpad.c, Android): type the query in the Name Entry overlay */
static MENU_NOINLINE void menu_search_pad(void) {
    char q[64];
    /* the search leaves an armed prompt (as menu_search_open does), and before Name Entry, whose events (a
     * controller's removal too) do not pass menu_event: a prompt armed for a controller unplugged there would
     * otherwise survive a cancelled search */
    menu_disarm_confirm();
#ifdef ALBW_ANDROID
    vpad_menu_reset();   /* a finger on the menu lifts over the box, unseen here */
#endif
    int ok = plat_text_entry(g_search_on ? g_search_q : "", q, sizeof q, 24) == 1;
    if (g_quit_req) {   /* a window closed during Name Entry (ne_event ate the event): leave the menu too */
        g_menu_open = 0;
        return;
    }
    if (!ok) {   /* cancelled: ne_run stopped text input; a search in progress keeps typing */
        if (g_search_on) SDL_StartTextInput(menu_window());
        return;
    }
    menu_search_open(q[0] != 0);
    snprintf(g_search_q, sizeof g_search_q, "%s", q);
    if (g_search_on) SDL_StopTextInput(menu_window());   /* typed already: no keyboard pops up */
}

/* T / right-stick click on a bind row: hold-to-toggle for that action */
static MENU_NOINLINE void menu_toggle_hold(int mi) {
    if (mi < MI_BIND_BASE || mi >= MI_BIND_BASE + IN_ACTION_COUNT) return;
    int a = mi - MI_BIND_BASE;
    if (!(IN_TOGGLE_ACTIONS & (1u << a))) {
        /* TR: %s is an action, e.g. "Esc Menu"; hold-to-toggle: the first press starts it, the second ends it */
        menu_set_note(TRF(NOTE, "%s cannot be hold-to-toggle"), TRV(bind_action_label(a)));
        return;
    }
    uint32_t t = input_toggle_actions() ^ (1u << a);
    input_set_toggle_actions(t);
    input_toggle_reset();
    if (input_save(NULL)) {
        menu_set_note(TRF(NOTE, "Cannot save: %s"), UI_NAME(input_last_error()));
        return;
    }
    int on = (t >> a) & 1;
    const char *act = TRV(bind_action_label(a));
    /* TR: %s is an action, e.g. "Walk": the first press starts it and keeps it on, the second ends it */
    menu_set_note(on ? TRF(NOTE, "%s: press to hold, press again to let go (saved)")
                  /* TR: %s is an action, e.g. "Walk": it works as long as its key or button is down */
                  : TRF(NOTE, "%s: held while pressed (saved)"), act);
    /* TR: beside an action's name: the first press starts the action and keeps it on, the second ends it */
    ui_osd_toast(bind_action_label(a), on ? TR(TOAST, "Hold-to-toggle") :
                 /* TR: beside an action's name: it works as long as its key or button is down */
                 TR(TOAST, "Hold"), 1, 1400);
}

static char *ne_last(char *s);   /* below (Name Entry) */
/* 1 = the event was the search's */
static MENU_NOINLINE int menu_search_event(const SDL_Event *e, const int *items, int n) {
    switch (e->type) {
    case SDL_EVENT_TEXT_INPUT: {
        size_t len = strlen(g_search_q);
        for (const char *t = e->text.text, *c = t; t && *t; c = t) {   /* whole characters: none is cut by the end */
            ui_utf8_next(&t);
            size_t k = (size_t)(t - c);
            if (len + k >= sizeof g_search_q) break;
            if ((unsigned char)*c >= 0x20) memcpy(g_search_q + len, c, k), len += k;
        }
        g_search_q[len] = 0;
        g_menu_sel = 0;
        g_menu_lang_focus = 0;
        g_menu_scroll_y = 0.0f;
        g_menu_ensured_sec = -1;
        return 1;
    }
    case SDL_EVENT_KEY_DOWN: {
        SDL_Keycode k = e->key.key;
        if (k == SDLK_ESCAPE) { if (!e->key.repeat) menu_search_open(0); return 1; }
        if (k == SDLK_BACKSPACE) {
            if (g_search_q[0]) *ne_last(g_search_q) = 0;
            else if (!e->key.repeat) menu_search_open(0);
            g_menu_sel = 0;
            g_menu_lang_focus = 0;
            return 1;
        }
        if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && !(e->key.mod & SDL_KMOD_ALT)) {   /* Alt+Enter: fullscreen */
            if (!e->key.repeat && g_menu_sel >= 0 && g_menu_sel < n) menu_search_jump(items[g_menu_sel]);
            return 1;
        }
        /* arrows, page keys, F11 / Alt+Enter: as usual, and Tab (menu_switch closes the search); letters only type (TEXT_INPUT) */
        return !(k == SDLK_UP || k == SDLK_DOWN || k == SDLK_PAGEUP || k == SDLK_PAGEDOWN || k == SDLK_F11 || k == SDLK_TAB ||
                 ((e->key.mod & SDL_KMOD_ALT) && (k == SDLK_RETURN || k == SDLK_KP_ENTER)));
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        g_input_hint_kind = 1;
        switch (input_menu_button(e->gbutton.which, e->gbutton.button)) {
        case SDL_GAMEPAD_BUTTON_SOUTH:
            if (g_menu_sel >= 0 && g_menu_sel < n) menu_search_jump(items[g_menu_sel]);
            return 1;
        case SDL_GAMEPAD_BUTTON_EAST: menu_search_open(0); return 1;
        case SDL_GAMEPAD_BUTTON_BACK: menu_search_pad(); return 1;
        case SDL_GAMEPAD_BUTTON_DPAD_UP:
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        case SDL_GAMEPAD_BUTTON_START:
        case SDL_GAMEPAD_BUTTON_LEFT_STICK:
            return 0;   /* navigate results, switch section (closes search), or close menu */
        default:
            return 1;   /* do not adjust, reset, or toggle settings directly from search results */
        }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        return e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX;   /* keep vertical scroll, block horizontal adjust */
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        SDL_Window *mw = menu_window();
        SDL_WindowID mwid = mw ? SDL_GetWindowID(mw) : 0;
        if (!g_menu_wl_valid || (e->button.button != SDL_BUTTON_LEFT && e->button.button != SDL_BUTTON_RIGHT) ||
            (mwid && e->button.windowID != mwid)) return 0;
        float pd = SDL_GetWindowPixelDensity(mw);
        float mx = e->button.x * pd, my = e->button.y * pd;
        if (e->button.button == SDL_BUTTON_LEFT && menu_hit_search_pill(mx, my)) {
            menu_search_open(0);
            return 1;
        }
        UiHitResult hr = ui_workspace_hit(&g_menu_wl, mx, my);
        if (hr.index >= 0 && hr.index < n && hr.kind >= UI_HIT_ROW && hr.kind <= UI_HIT_ROW_CANCEL) {
            if (e->button.button == SDL_BUTTON_LEFT && menu_row_item(hr.index, items, n) >= 0) menu_search_jump(items[hr.index]);
            return 1;
        }
        return 0;
    }
    default: return 0;
    }
}

/* menu_run hands over every event of the poll that closed the menu too. They keep the books, as in ne_event, but press
 * nothing: not the selected row (Return after Escape would save a state), nor, while still held, the game's buttons.
 * 1: the event is done */
static MENU_NOINLINE int menu_closed_event(const SDL_Event *e) {
    g_bind_wait = -1;   /* a touch can close the menu while a binding waits for its key */
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:   /* a repeat: held since before, the game's */
        if (!e->key.repeat) input_suppress_scancode_until_release((int)e->key.scancode);
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        input_handle_event(e);   /* the active controller */
        input_suppress_pad_button_until_release(e->gbutton.which, e->gbutton.button);
        break;
    case SDL_EVENT_FINGER_DOWN: g_ui_touch_seen = 1; break;
    case SDL_EVENT_FINGER_MOTION: case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_CANCELED: case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_MOUSE_MOTION: case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_WHEEL: break;
    default: return 0;   /* quit, releases, sticks (see menu_event), controllers, the window */
    }
    plat_qol_event(e);
    return 1;
}

static MENU_NOINLINE void menu_open_event(const SDL_Event *e) {
#ifdef ALBW_ANDROID
    vpad_follow(e);   /* a finger the game still holds */
#endif
    if (!g_menu_open && menu_closed_event(e)) return;
    menu_confirm_event(e);
    menu_confirm_check(g_input_ns);
#ifdef ALBW_ANDROID
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.key == SDLK_AC_BACK && e->key.repeat) return;   /* a held Back is one Back */
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.key == SDLK_AC_BACK && g_bind_wait >= 0) {
        g_bind_wait = -1;
        return;
    }
    if (vpad_menu_event(e)) {
        /* once it is lifted: without the keys' hints the button and the list's entries move, away from under it. (Not at
         * the end of a second finger, which does nothing) */
        if ((e->type == SDL_EVENT_FINGER_UP || e->type == SDL_EVENT_FINGER_CANCELED) && !vpad_menu_finger()) g_input_hint_kind = 2;
        return;
    }
    if (g_lang_pick && menu_lang_event(e)) return;
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.key == SDLK_AC_BACK) {
        if (g_confirm_mi >= 0) { menu_disarm_confirm(); return; }
        g_zoom_preview_active = 0;
        g_menu_open = 0;
        return;
    }
#else
    if (e->type == SDL_EVENT_FINGER_DOWN) {
        g_ui_touch_seen = 1;
        g_input_hint_kind = 2;
        return;
    }
    if (g_lang_pick && menu_lang_event(e)) return;
#endif
    if (e->type == SDL_EVENT_WINDOW_FOCUS_LOST || e->type == SDL_EVENT_WINDOW_MINIMIZED) {
        g_slider_drag_mi = -1;
        g_scroll_drag = 0;
        plat_rumble_focus_sync();
    } else if (e->type == SDL_EVENT_WINDOW_FOCUS_GAINED || e->type == SDL_EVENT_WINDOW_RESTORED) {
        plat_rumble_focus_sync();
    }
    plat_qol_event(e);   /* background mute while the menu is open too */

    if (g_bind_wait >= 0) {
        if (e->type == SDL_EVENT_QUIT || e->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
            g_bind_wait = -1; g_quit_req = 1; g_menu_open = 0; return;
        }
        if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat && e->key.key == SDLK_ESCAPE) {
            g_bind_wait = -1; return;
        }
        if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat && e->key.key == SDLK_DELETE) {
            bind_set(g_bind_wait, ""); g_bind_wait = -1; return;
        }
        /* a click cancels, for who has neither Esc nor the target device, and does only that. On its release: Linux reports
         * a PlayStation controller's touchpad button as a click too, and its button event binds it before that.
         * (Android: the left button comes as a finger, vpad_menu_event; Back cancels) */
        if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN) { g_bind_click = e->button.button; return; }
        if (e->type == SDL_EVENT_MOUSE_BUTTON_UP && e->button.button == g_bind_click) { g_bind_wait = -1; return; }
        input_handle_event(e);
#ifndef ALBW_ANDROID   /* (there a controller's button is bound whatever the target: below) */
        if (!g_bind_pad && e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
            input_menu_button(e->gbutton.which, e->gbutton.button) == SDL_GAMEPAD_BUTTON_EAST) {
            g_bind_wait = -1; return;
        }
#endif
        char nm[48];
        uint32_t id;
        if (input_capture(nm, sizeof nm, &id)) {
            /* Never let a keyboard event silently become a controller binding. */
#ifdef ALBW_ANDROID
            /* Android: a physical button is unambiguous even when the keyboard was selected */
            if (id) g_bind_pad = 1;
            else if (g_bind_pad) { menu_set_note("%s", TR(NOTE, "Press a controller button or cancel with Back")); return; }
#else
            /* desktop: the target device stays as chosen (a stray stick crossing must not rebind the
             * controller while a key is wanted); input_check_binding refuses the other device */
            if (!id && g_bind_pad) { menu_set_note("%s", TR(NOTE, "Press a controller button or cancel with Esc")); return; }
#endif
            char err[160];
            if (input_check_binding(nm, !g_bind_pad, (InAction)g_bind_wait, err, sizeof err) == 0) {
                bind_set(g_bind_wait, nm);
                g_bind_wait = -1;
            }
        }
        return;
    }

    /* An armed prompt's legend names the buttons of the controller that was active when it was armed
     * (menu_pad_legend); a button of another controller, whose layout may differ, disarms it rather
     * than confirming or cancelling with that controller's own mapping. */
    if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && g_confirm_mi >= 0 && e->gbutton.which != g_confirm_pad) {
        input_handle_event(e);
        menu_disarm_confirm();
        return;
    }
    /* Controller hot-plug while the menu is open (plat_poll does not run): keep input.c's list current, and
     * disarm a prompt whose controller went away (F8: a reset armed for it must not fall to another one). */
    if (e->type == SDL_EVENT_JOYSTICK_ADDED || e->type == SDL_EVENT_GAMEPAD_ADDED ||
        e->type == SDL_EVENT_GAMEPAD_REMOVED || e->type == SDL_EVENT_GAMEPAD_REMAPPED) {
        input_handle_event(e);
        if (e->type == SDL_EVENT_GAMEPAD_REMOVED && g_confirm_mi >= 0 && e->gdevice.which == g_confirm_pad)
            menu_disarm_confirm();
        return;
    }
    /* Keep the active controller and axis threshold state current during navigation. */
    uint32_t active_before = input_active_pad(NULL, 0);
    if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e->type == SDL_EVENT_GAMEPAD_AXIS_MOTION)
        input_handle_event(e);
    /* A stick or trigger crossing on another controller makes that one active: the prompt's legend and the Target
     * device row would then describe it while the prompt still belongs to the controller it was armed with, so it
     * disarms, as for another controller's button above. Only this event's switch counts: drift below the press
     * threshold changes nothing, and a prompt armed with no controller stays armed when the first one connects and
     * becomes active (F8 round 2) */
    if (e->type == SDL_EVENT_GAMEPAD_AXIS_MOTION && g_confirm_mi >= 0 &&
        input_active_pad_left(g_confirm_pad, active_before, input_active_pad(NULL, 0)))
        menu_disarm_confirm();
    int items[UI_MAX_VISIBLE_ROWS];
    int n = menu_collect_items(g_menu_cur, items, UI_MAX_VISIBLE_ROWS);
    SDL_Window *mw = menu_window();
    SDL_WindowID mwid = mw ? SDL_GetWindowID(mw) : 0;
    float pd = SDL_GetWindowPixelDensity(mw);
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN && menu_lang_click_early()) return;
    if (g_menu_lang_focus && menu_lang_button_event(e)) return;
    if (g_search_on && menu_search_event(e, items, n)) return;

    switch (e->type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        g_quit_req = 1; g_zoom_preview_active = 0; g_menu_open = 0; return;
    case SDL_EVENT_KEY_DOWN: {
        g_input_hint_kind = 0;
        SDL_Keycode k = e->key.key;
        SDL_Keymod mod = e->key.mod;
        int shift = (mod & SDL_KMOD_SHIFT) != 0;

        if (!e->key.repeat && menu_key_fullscreen(e)) {
            plat_fullscreen_toggle((int)e->key.scancode);
            return;
        }
        if (k == SDLK_ESCAPE) {
            if (!e->key.repeat) {
                if (g_confirm_mi >= 0) menu_disarm_confirm();
                else { g_zoom_preview_active = 0; g_menu_open = 0; }
            }
            return;
        }
        if (k == SDLK_BACKSPACE) {
            if (!e->key.repeat && g_menu_sel >= 0 && g_menu_sel < n)
                menu_reset_item(items[g_menu_sel]);
            return;
        }
        if (k == SDLK_UP) menu_move(-1);
        else if (k == SDLK_DOWN) menu_move(1);
        else if (k == SDLK_LEFT) menu_adjust(-1);
        else if (k == SDLK_RIGHT) menu_adjust(1);
        else if (k == SDLK_TAB) menu_switch(shift ? -1 : 1);
        else if (k == SDLK_PAGEUP) {
            if (g_menu_cur == UI_SEC_DISPLAY && g_menu_sel >= 0 && g_menu_sel < n && items[g_menu_sel] == MI_ZOOM)
                menu_activate(MI_ZOOM, -1);
            else menu_move(-5);
        }
        else if (k == SDLK_PAGEDOWN) {
            if (g_menu_cur == UI_SEC_DISPLAY && g_menu_sel >= 0 && g_menu_sel < n && items[g_menu_sel] == MI_ZOOM)
                menu_activate(MI_ZOOM, 1);
            else menu_move(5);
        }
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
            if (!e->key.repeat && g_menu_sel >= 0 && g_menu_sel < n)
                menu_accept(items[g_menu_sel], shift ? -1 : 1);
            if (g_input_other && g_confirm_mi >= 0) SDL_RaiseWindow(mw);   /* the question wants its own window's keys */
        }
        else if ((k == SDLK_PLUS || k == SDLK_EQUALS || k == SDLK_KP_PLUS) && !e->key.repeat) {
            menu_adjust(1);
        }
        else if ((k == SDLK_MINUS || k == SDLK_KP_MINUS) && !e->key.repeat) {
            menu_adjust(-1);
        }
        else if (k == SDLK_DELETE && !e->key.repeat) {
            if (g_menu_sel >= 0 && g_menu_sel < n) {
                int mi = items[g_menu_sel];
                if (mi >= MI_BIND_BASE && mi < MI_BIND_BASE + IN_ACTION_COUNT)
                    bind_set(mi - MI_BIND_BASE, "");
                else
                    menu_adjust(-1);
            }
        }
        else if ((k == SDLK_P) && !e->key.repeat && g_menu_cur == UI_SEC_DISPLAY &&
                 g_menu_sel >= 0 && g_menu_sel < n &&
                 (items[g_menu_sel] == MI_ZOOM || items[g_menu_sel] == MI_ZOOM_PREVIEW)) {
            menu_enter_zoom_preview();
        }
        else if ((k == SDLK_F5 || k == SDLK_F9 || k == SDLK_F10) && !e->key.repeat) {
            plat_layout_event(e);
        }
        else if (menu_key_search(e)) {
            menu_search_open(1);
        }
        else if (k == SDLK_T && !e->key.repeat && g_menu_sel >= 0 && g_menu_sel < n) {
            menu_toggle_hold(items[g_menu_sel]);
        }
        return;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        g_input_hint_kind = 1;
        switch (input_menu_button(e->gbutton.which, e->gbutton.button)) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: menu_move(-1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: menu_move(1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: menu_adjust(-1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: menu_adjust(1); break;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: menu_switch(-1); break;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: menu_switch(1); break;
        case SDL_GAMEPAD_BUTTON_SOUTH:
            if (g_menu_sel >= 0 && g_menu_sel < n) menu_accept(items[g_menu_sel], 1);
            break;
        case SDL_GAMEPAD_BUTTON_WEST:
            if (g_menu_sel >= 0 && g_menu_sel < n) menu_reset_item(items[g_menu_sel]);
            break;
        case SDL_GAMEPAD_BUTTON_NORTH:
            if (g_menu_cur == UI_SEC_DISPLAY && g_menu_sel >= 0 && g_menu_sel < n &&
                (items[g_menu_sel] == MI_ZOOM || items[g_menu_sel] == MI_ZOOM_PREVIEW))
                menu_enter_zoom_preview();
            else
                menu_adjust(-1);
            break;
        case SDL_GAMEPAD_BUTTON_EAST:
        case SDL_GAMEPAD_BUTTON_START:
            if (g_confirm_mi >= 0) menu_disarm_confirm();
            else { g_zoom_preview_active = 0; g_menu_open = 0; }
            break;
        case SDL_GAMEPAD_BUTTON_LEFT_STICK:
            if (g_confirm_mi >= 0) menu_disarm_confirm();
            else {
                input_suppress_pad_button_until_release(e->gbutton.which, SDL_GAMEPAD_BUTTON_LEFT_STICK);
                g_zoom_preview_active = 0;
                g_menu_open = 0;
            }
            break;
        case SDL_GAMEPAD_BUTTON_BACK: menu_search_pad(); break;
        case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
            /* R3 just after opening is the tail of an L3+R3 habit (the old MENU chord), not a
             * hold-to-toggle change that would be saved to input.cfg */
            if (plat_ticks_ns() - g_menu_opened_ns < MENU_R3_GRACE_NS) break;
            if (g_menu_sel >= 0 && g_menu_sel < n) menu_toggle_hold(items[g_menu_sel]);
            break;
        default: break;
        }
        return;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        int step = menu_stick_step(e);
        if (step && e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) menu_move(step);
        else if (step && !g_menu_lang_focus) menu_adjust(step);
        return;
    }
    case SDL_EVENT_MOUSE_MOTION:
        if (!g_menu_wl_valid || (mwid && e->motion.windowID != mwid)) return;
        if ((g_slider_drag_mi >= 0 || g_scroll_drag) && !(e->motion.state & SDL_BUTTON_LMASK)) {
            g_slider_drag_mi = -1;
            g_scroll_drag = 0;
        }
        {
            float mx = e->motion.x * pd, my = e->motion.y * pd;
            if (g_slider_drag_mi >= 0) {
                menu_slider_drag(g_slider_drag_mi, mx);
                return;
            }
            if (g_scroll_drag && g_menu_wl.scrollbar_track.h > 0.0f) {
                float t = uid_clampf((my - g_menu_wl.scrollbar_track.y) / g_menu_wl.scrollbar_track.h, 0.0f, 1.0f);
                g_menu_scroll_y = t * g_menu_wl.max_scroll_y;
                return;
            }
            UiHitResult hr = ui_workspace_hit(&g_menu_wl, mx, my);
            g_hover_lang = menu_hit_lang(mx, my);
            g_hover_sec = (hr.kind == UI_HIT_SECTION) ? hr.index : -1;
            g_hover_row = (hr.index >= 0 && hr.kind >= UI_HIT_ROW && hr.kind <= UI_HIT_ROW_CANCEL) ? hr.index : -1;
            if (g_hover_row >= 0 && g_hover_row < n && g_confirm_mi < 0) {   /* a question stays: the pointer is on its way to Confirm */
                g_menu_sel = g_hover_row; /* highlight matches hover cleanly, NEVER switches tabs! */
                g_menu_lang_focus = 0;
            }
        }
        return;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (e->button.which != SDL_TOUCH_MOUSEID) g_input_hint_kind = 0;
        if (!g_menu_wl_valid || (mwid && e->button.windowID != mwid)) return;
        if (e->button.button == SDL_BUTTON_LEFT || e->button.button == SDL_BUTTON_RIGHT) {
            float mx = e->button.x * pd, my = e->button.y * pd;
            int back = (e->button.button == SDL_BUTTON_RIGHT);
            if (!back && menu_hit_search_pill(mx, my)) {
                menu_search_open(1);
                return;
            }
            if (!back && menu_hit_lang(mx, my)) {
                menu_lang_open(1);
                return;
            }
            UiHitResult hr = ui_workspace_hit(&g_menu_wl, mx, my);
            if (hr.kind >= UI_HIT_ROW && hr.kind <= UI_HIT_ROW_CANCEL) {
                if (menu_row_item(hr.index, items, n) < 0) return;
                g_menu_lang_focus = 0;
            }
            switch (hr.kind) {
            case UI_HIT_OUTSIDE:
            case UI_HIT_CLOSE:
                menu_disarm_confirm(); g_zoom_preview_active = 0; g_menu_open = 0;
                break;
            case UI_HIT_SECTION:
                menu_switch(hr.index - g_menu_cur);
                break;
            case UI_HIT_SCROLLBAR:
                if (g_menu_wl.max_scroll_y > 0.0f) {
                    g_scroll_drag = 1;
                    g_menu_scroll_y = hr.slider_t * g_menu_wl.max_scroll_y;
                }
                break;
            case UI_HIT_PREVIEW:
                if (g_slot_preview_shown) break;   /* the slot card: no flip, no zoom preview */
                if (g_menu_cur == UI_SEC_DISPLAY && g_menu_sel >= 0 && g_menu_sel < n &&
                    (items[g_menu_sel] == MI_ZOOM || items[g_menu_sel] == MI_ZOOM_PREVIEW))
                    menu_enter_zoom_preview();
                else if (g_layout_cfg.single_screen)
                    plat_single_screen_flip();
                break;
            case UI_HIT_ROW_CONFIRM:
                if (back && g_confirm_mi == MI_LANG) break;
                if (hr.index >= 0 && hr.index < n) menu_exec_confirm(items[hr.index]);
                break;
            case UI_HIT_ROW_CANCEL:
                menu_disarm_confirm();
                break;
            case UI_HIT_ROW_RESET:
                if (hr.index >= 0 && hr.index < n) { g_menu_sel = hr.index; menu_reset_item(items[hr.index]); }
                break;
            case UI_HIT_ROW_DEC:
                if (hr.index >= 0 && hr.index < n) { g_menu_sel = hr.index; menu_activate(items[hr.index], -1); }
                break;
            case UI_HIT_ROW_INC:
                if (hr.index >= 0 && hr.index < n) { g_menu_sel = hr.index; menu_activate(items[hr.index], 1); }
                break;
            case UI_HIT_ROW_SLIDER:
                if (hr.index >= 0 && hr.index < n) {
                    int mi = items[hr.index];
                    int lo, hi, step;
                    g_menu_sel = hr.index;
                    if (slider_ptr(mi, &lo, &hi, &step)) {
                        menu_slider_set(mi, lo + (int)((float)(hi - lo) * hr.slider_t + 0.5f));
                        if (!back) g_slider_drag_mi = mi;
                    }
                }
                break;
            case UI_HIT_ROW_VALUE:
            case UI_HIT_ROW:
                if (hr.index >= 0 && hr.index < n) {
                    g_menu_sel = hr.index;
                    if (g_confirm_mi != items[hr.index])
                        menu_activate(items[hr.index], back ? -1 : 1);
                }
                break;
            default: break;
            }
        }
        return;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e->button.button == SDL_BUTTON_LEFT) { g_slider_drag_mi = -1; g_scroll_drag = 0; }
        return;
    case SDL_EVENT_MOUSE_WHEEL:
        if (mwid && e->wheel.windowID != mwid) return;
        menu_wheel_scroll(e->wheel.y < 0 ? 1 : (e->wheel.y > 0 ? -1 : 0));
        return;
    default:
        input_handle_event(e);
        if (e->type == SDL_EVENT_WINDOW_MOVED || e->type == SDL_EVENT_WINDOW_RESIZED ||
            e->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
            plat_window_geom_event(e->window.windowID);
            if (!g_separate) plat_layout_update();
            /* what comes in this poll is for the new window already; the other window of two is not the menu's */
            if (e->type != SDL_EVENT_WINDOW_MOVED && (!mwid || e->window.windowID == mwid)) menu_let_go();
        }
        if (e->type == SDL_EVENT_WINDOW_DISPLAY_CHANGED || e->type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED)
            plat_check_display_vsync();
        return;
    }
}

static MENU_NOINLINE void menu_event(const SDL_Event *e) {
    int open = g_menu_open;
    menu_open_event(e);
    if (g_menu_open) return;
    MenuPress p = menu_press(e);
    if (open) g_close_press = p;   /* it closed the menu */
    else if (p.how && e->type != SDL_EVENT_FINGER_UP) g_close_press.how = 0;   /* the second press came in the same poll: done */
}
/* ALBW_MENU_EVENT_BLOCK_END */

/* ALBW_MENU_LANG_BLOCK_BEGIN: to ALBW_MENU_LANG_BLOCK_END (platform/test/menu_atlas_test.c) */
/* The menu in another language (ML_EN .. ML_ZH) from the next picture on: its atlas, the direction of its texts. Needs the
 * GL context. The selected row stays, and in view (it can get higher); texts of the old language (notes, toasts) go, and a
 * queued click finds no row that has moved. (menu_search_items keeps its results by language.) */
static MENU_NOINLINE void menu_lang_apply(int lang) {
    int used = ui_lang_use(lang);
    if (used != lang) fprintf(stderr, "menu: %s cannot be drawn: English for this run\n", menu_lang_key(lang));
    g_menu_note[0] = g_menu_note_live[0] = 0;
    g_osd_count = 0;
    g_menu_wl_valid = 0;
    g_menu_ensured_sec = -1;
}
/* ALBW_MENU_LANG_BLOCK_END */

/* ALBW_MENU_EVENT_BLOCK_BEGIN (the menu's language as set) */
static const char *g_menu_lang_why = "set";   /* for the log and the bug report: "set", or what Auto went by */
/* the language of a setting (SPEC 3.2) */
static MENU_NOINLINE int menu_lang_resolved(int setting) {
    char list[16][24];
    const char *tag[16];
    int n = plat_system_languages(list, 16);
    for (int i = 0; i < n; i++) tag[i] = list[i];
    const char *forced = getenv("ALBW_LANGUAGE");
    g_menu_lang_auto = menu_lang_resolve(ML_AUTO, forced, g_layout_cfg.language, tag, n, &g_menu_lang_why);
    int lang = setting ? menu_lang_resolve(setting, NULL, 0, NULL, 0, &g_menu_lang_why) : g_menu_lang_auto;
    fprintf(stderr, "menu: language %s (%s)\n", menu_lang_key(lang), g_menu_lang_why);
    return lang;
}
/* a pick in the picker, or the row's reset: from the next picture on, no restart */
static MENU_NOINLINE void menu_lang_choose(int setting) {
    g_menu_lang_env = -1;
    g_layout_cfg.menu_language = setting;
    int unsaved = layout_save(&g_layout_cfg, NULL);
    menu_lang_apply(menu_lang_resolved(setting));
    if (unsaved) menu_set_note("%s", TR(NOTE, "The menu language could not be saved. It lasts until you close the game."));
}
/* plat_init, once there is a GL context */
static MENU_NOINLINE void menu_lang_start(void) {
    const char *v = getenv("ALBW_MENU_LANGUAGE");   /* for this run only: not written to layout.cfg unless one is picked */
    g_menu_lang_env = v && *v ? layout_menu_language(v) : -1;
    menu_lang_apply(menu_lang_resolved(menu_lang_setting()));
}
/* ALBW_MENU_EVENT_BLOCK_END */

/* ------------------------------------------------------------------ Workspace Rendering */
/* PR #152 D1: the controller legends name the buttons that really confirm, cancel, reset and do the
 * alternate action (input_menu_labels: the effective mapping, as the active controller prints them), so a
 * Nintendo-layout game on an Xbox pad (Android: east confirms) says "B Activate" and "A/Start/L3 Close". */
enum { LEG_MAIN, LEG_COMPACT, LEG_ZOOM };   /* Name Entry's: ne_draw (ui_ne_legend) */
static MENU_NOINLINE const char *menu_pad_legend(char *buf, size_t n, int which) {
    InputMenuLabels L;
    input_menu_labels(input_active_pad(NULL, 0), &L);
    switch (which) {
    case LEG_COMPACT:
        /* TR: buttons and what they do: move, other section, press the row, close this menu; the %s are two controller
         * buttons, e.g. "A" and e.g. "B" */
        ui_fmt(buf, n, TRF(LEGEND, "D-Pad Nav   |   LB/RB Tab   |   %s Act   |   %s/Start/L3 Close"), L.confirm, L.cancel);
        break;
    case LEG_ZOOM:
        /* TR: "Zoom" and "Reset": the distance of the camera; the %s are three controller buttons, e.g. "Y", e.g. "X" and
         * e.g. "B" */
        ui_fmt(buf, n, TRF(LEGEND, "Left/Right Zoom   |   %s Preview In-Game   |   %s Reset 100%%   |   %s Close"),
               L.alt, L.reset, L.cancel);
        break;
    default:
        /* TR: buttons and what they do: move and change a value, other section, press the row, back to its default, close
         * this menu; the %s are three controller buttons, e.g. "A", e.g. "X" and e.g. "B" */
        ui_fmt(buf, n, TRF(LEGEND, "D-Pad Nav / Adjust   |   LB/RB Sections   |   %s Activate   |   %s Reset Default   |   "
                                   "%s/Start/L3 Close"), L.confirm, L.reset, L.cancel);
        break;
    }
    return buf;
}

/* ALBW_MENU_EVENT_BLOCK_BEGIN (the picker's boxes) */
/* the open picker, over the menu */
static MENU_NOINLINE void menu_lang_draw(const UiMetrics *m) {
    char first[UI_VALUE_BYTES];
    const char *names[ML_COUNT] = { first };
    menu_lang_entry(first, sizeof first, ML_AUTO);
    for (int i = ML_EN; i < ML_COUNT; i++) names[i] = ui_lang_name(i);
    /* the two buttons' names, for who cannot read this menu */
    InputMenuLabels L;
    if (g_input_hint_kind == 1) input_menu_labels(input_active_pad(NULL, 0), &L);
    else L = (InputMenuLabels){ .confirm = "Enter", .cancel = "Esc" };
    int keys = g_input_hint_kind != 2;
    ui_lang_picker_compute(&g_lang_box, m, names, keys ? L.confirm : NULL, keys ? L.cancel : NULL);
    g_lang_box_valid = 1;
    ui_draw_lang_picker(&g_lang_box, m, names, menu_lang_setting(), g_lang_sel, L.confirm, L.cancel);
}
/* ALBW_MENU_EVENT_BLOCK_END */

static MENU_NOINLINE void menu_draw(int ww, int wh) {
    g_confirm_drawn = 0;
    if (ww <= 0 || wh <= 0) return;

    static int items[UI_MAX_VISIBLE_ROWS];
    static char lbls[UI_MAX_VISIBLE_ROWS][UI_LABEL_BYTES];
    static char vals[UI_MAX_VISIBLE_ROWS][UI_VALUE_BYTES];
    static UiRowSpec specs[UI_MAX_VISIBLE_ROWS];
    int n = menu_collect_items(g_menu_cur, items, UI_MAX_VISIBLE_ROWS);
    if (g_menu_sel >= n) g_menu_sel = n > 0 ? n - 1 : 0;
    menu_confirm_check(plat_ticks_ns());

    for (int i = 0; i < n; i++)
        menu_describe_row(items[i], lbls[i], sizeof lbls[i], vals[i], sizeof vals[i], &specs[i]);

    UiMetrics m;
    ui_get_menu_metrics(menu_window(), ww, wh, &m);
    if (!g_layout_cfg.menu_centered && m.bp == UI_BP_DESKTOP)
        m.bp = UI_BP_HANDHELD; /* Compact style option selects cleaner 2-pane compact bar view */
    for (int s = 0; s < UI_SEC_COUNT; s++) m.tab_label_em = uid_maxf(m.tab_label_em, ui_text_width(TRV(UI_SEC_NAMES[s]), 1.0f));
    for (int i = 0; i < n; i++)   /* the armed language row shows the language as its label: its arrows must not move */
        ui_row_measure(&specs[i], &m, items[i] == MI_LANG ? TR(LABEL, "Game language") : lbls[i], vals[i]);

    int prev_mask = 3;
    if (g_layout_cfg.single_screen)
        prev_mask = g_layout_cfg.show_bottom ? 2 : 1;
    else if (g_separate) {
        int t = layout_separate_visible(&g_layout_cfg, SCREEN_TOP);
        int b = layout_separate_visible(&g_layout_cfg, SCREEN_BOTTOM);
        prev_mask = (t ? 1 : 0) | (b ? 2 : 0);
        if (!prev_mask) prev_mask = 1;
    } else if (g_layout_cfg.preset == LAYOUT_TOP_ONLY) prev_mask = 1;
    else if (g_layout_cfg.preset == LAYOUT_BOTTOM_ONLY) prev_mask = 2;
    if (plat_widescreen_effective()) prev_mask |= UI_PREVIEW_WIDESCREEN;

    menu_view_check(&m);
    menu_place_rows(&m, specs, n, prev_mask);
    memcpy(g_menu_wl_items, items, (size_t)n * sizeof *items);

    float dp = m.scale;
    float body_px = m.body_px;
    float sub_px = uid_maxf(ui_text_dp(12.0f) * dp, ui_text_dp(12.0f));
    float val_px = uid_maxf(ui_text_dp(13.0f) * dp, ui_text_dp(13.0f));

    menu_note_drawn();
    if (!ui_begin(ww, wh)) return;

    /* Dim backdrop */
    ui_rect((UiRect){ 0.0f, 0.0f, (float)ww, (float)wh }, UI_COL_BACKDROP);

    /* Outer Obsidian Workspace Shell */
    ui_round_rect(g_menu_wl.outer, 14.0f * dp, UI_COL_PANEL);
    ui_round_rect_outline(g_menu_wl.outer, 14.0f * dp, 1.2f * dp, UI_COL_BORDER_HI);

    /* Header: X, the language button, the search pill, the title, the section (ui_header_compute: what fits) */
    {
        /* "Search  /" or the query being typed */
        char sq[UI_LABEL_BYTES];
        if (g_search_on && g_search_q[0]) ui_fmt(sq, sizeof sq, "%s_", g_search_q);
        else if (g_search_on) ui_fmt(sq, sizeof sq, "%s _", TR(BUTTON, "Type to search"));
        /* TR: button that starts a search in this menu; / is its key */
        else ui_fmt(sq, sizeof sq, "%s", TR(BUTTON, "Search  /"));
        /* TR: in place of the section's name while a search is on */
        const char *tag = g_search_on ? TR(TAB, "Search") : TRV(UI_SEC_NAMES[g_menu_cur]);
        const char *lang = ui_lang_name(menu_lang_get());
        ui_header_compute(&g_menu_hdr, &g_menu_wl, lang, g_input_hint_kind != 2, tag, sq, g_search_on);
        UiRect pill = g_menu_hdr.pill, stag = g_menu_hdr.tag;
        if (g_menu_hdr.title.w > 0.0f) ui_text_clipped_left(g_menu_hdr.title, 4.0f * dp, g_menu_hdr.title_px, UI_COL_INK, "ALBW Workspace");
        if (pill.w > 0.0f) {
            ui_round_rect(pill, 8.0f * dp, g_search_on ? UI_COL_GOLD_SOFT : UI_COL_SURFACE_ALT);
            ui_round_rect_outline(pill, 8.0f * dp, 1.0f * dp, g_search_on ? UI_COL_GOLD : UI_COL_BORDER);
            if (g_search_on && g_search_q[0]) ui_text_sign(pill, 12.0f * dp, sub_px, UI_COL_GOLD, sq);   /* typed text: its own direction */
            else ui_text_centered_y(pill, 0, 12.0f * dp, sub_px, g_search_on ? UI_COL_GOLD : UI_COL_INK_MUTED, sq);
        }
        if (stag.w > 0.0f) {
            ui_round_rect(stag, 6.0f * dp, UI_COL_GOLD_SOFT);
            ui_text_centered_y(stag, 0, 6.0f * dp, sub_px, UI_COL_GOLD, tag);
        }
        ui_draw_lang_button(&g_menu_hdr, dp, lang, g_menu_lang_focus, g_hover_lang);
    }
    ui_round_rect(g_menu_wl.close_btn, 8.0f * dp, UI_COL_SURFACE_ALT);
    ui_round_rect_outline(g_menu_wl.close_btn, 8.0f * dp, 1.0f * dp, UI_COL_BORDER);
    ui_text_sign(g_menu_wl.close_btn, 2.0f * dp, uid_maxf(body_px, 0.30f * m.touch_px), UI_COL_INK_MUTED, "X");

    /* Section Rail / Tabs */
    if (g_menu_wl.rail.w > 0.0f) {
        ui_round_rect(g_menu_wl.rail, 10.0f * dp, UI_COL_SURFACE);
        ui_round_rect_outline(g_menu_wl.rail, 10.0f * dp, 1.0f * dp, UI_COL_BORDER);
    }
    for (int s = 0; s < UI_SEC_COUNT; s++) {
        UiRect tr = g_menu_wl.section_tab[s];
        if (tr.w <= 0.0f) continue;
        int cur = (s == g_menu_cur);
        int hov = (s == g_hover_sec);
        UiCol bg = cur ? UI_COL_GOLD_SOFT : (hov ? UI_COL_SURFACE_ALT : (g_menu_wl.rail.w > 0 ? (UiCol){0,0,0,0} : UI_COL_SURFACE));
        if (bg.a > 0.01f) ui_round_rect(tr, 8.0f * dp, bg);
        if (cur) {
            ui_round_rect_outline(tr, 8.0f * dp, 1.2f * dp, UI_COL_GOLD);
            if (g_menu_wl.rail.w > 0.0f)
                ui_round_rect((UiRect){ tr.x + 3.0f * dp, tr.y + 7.0f * dp, 3.5f * dp, tr.h - 14.0f * dp }, 2.0f * dp, UI_COL_GOLD);
        }
        int align = (g_menu_wl.rail.w > 0.0f) ? -1 : 0;
        float pad = (g_menu_wl.rail.w > 0.0f) ? 14.0f * dp : 4.0f * dp;
        ui_text_centered_y(tr, align, pad, ui_tab_px(&g_menu_wl), cur ? UI_COL_GOLD : (hov ? UI_COL_INK : UI_COL_INK_MUTED), TRV(UI_SEC_NAMES[s]));
    }

    /* Center Settings Card & Scissored Scrollable Rows */
    ui_round_rect(g_menu_wl.body, 10.0f * dp, UI_COL_SURFACE);
    ui_round_rect_outline(g_menu_wl.body, 10.0f * dp, 1.0f * dp, UI_COL_BORDER);

    const char *reset_clipped = NULL;   /* the armed reset prompt's label, when its row cuts it */
    ui_push_scissor(g_menu_wl.body_clip);
    for (int i = 0; i < n && i < UI_MAX_VISIBLE_ROWS; i++) {
        const UiRowLayout *rl = &g_menu_wl.rows[i];
        if (!rl->active) continue;
        int mi = items[i];
        int sel = (i == g_menu_sel && !g_menu_lang_focus);
        int hov = (i == g_hover_row);
        int conflict = (mi >= MI_BIND_BASE && mi < MI_BIND_BASE + IN_ACTION_COUNT) ? menu_bind_conflict(mi - MI_BIND_BASE, NULL, 0) : 0;

        UiCol row_bg = sel ? UI_COL_SURFACE_ALT : (hov ? ui_col_alpha(UI_COL_SURFACE_ALT, 0.55f) : (UiCol){0,0,0,0});
        if (conflict) row_bg = sel ? UI_COL_CRIMSON_SOFT : ui_col_alpha(UI_COL_CRIMSON, 0.10f);
        if (row_bg.a > 0.01f) ui_round_rect(rl->row, 8.0f * dp, row_bg);
        if (sel) {
            ui_round_rect_outline(rl->row, 8.0f * dp, 1.1f * dp, conflict ? UI_COL_CRIMSON : UI_COL_GOLD);
            ui_round_rect((UiRect){ rl->row.x + 2.5f * dp, rl->row.y + 6.0f * dp, 3.0f * dp, rl->row.h - 12.0f * dp },
                          1.5f * dp, conflict ? UI_COL_CRIMSON : UI_COL_GOLD);
        }

        /* Fable Lorule-violet modified dot */
        float lx = rl->label.x;
        int rtl = ui_text_rtl();   /* the dot before the label: at the right */
        if (rl->spec.modified && !rl->no_dot)
            ui_circle(rtl ? lx + rl->label.w - 4.0f * dp : lx + 4.0f * dp, rl->label.y + rl->label.h * 0.5f, 3.5f * dp,
                      UI_COL_VIOLET);
        UiRect lrect = ui_row_label_box(rl, &m);
        UiCol lcol = !rl->spec.enabled ? UI_COL_INK_DIM : (conflict ? UI_COL_CRIMSON : (sel ? UI_COL_INK : UI_COL_INK_MUTED));
        ui_text_fitted(lrect, body_px, rl->label_min_px, lcol, lbls[i]);
        if (mi == MI_BIND_RESET && rl->spec.armed) {
            UiTextLines fit;
            ui_text_lines(&fit, lbls[i], lrect, body_px, ui_label_min_px(&m));
            if (fit.cut) reset_clipped = lbls[i];   /* its end is cut off: the footer says it */
        }

        /* Right-hand row controls */
        if (rl->spec.armed) {
            const char *yes = rl->spec.yes, *no = rl->spec.no;
            float button_px = ui_confirm_px(rl, val_px, yes, no);
            ui_round_rect(rl->confirm_btn, 6.0f * dp, UI_COL_CRIMSON);
            ui_text_centered_y(rl->confirm_btn, 0, 4.0f * dp, button_px, UI_COL_INK, yes);
            ui_round_rect(rl->cancel_btn, 6.0f * dp, UI_COL_SURFACE);
            ui_round_rect_outline(rl->cancel_btn, 6.0f * dp, 1.0f * dp, UI_COL_BORDER_HI);
            ui_text_centered_y(rl->cancel_btn, 0, 4.0f * dp, button_px, UI_COL_INK_MUTED, no);
        }
        if (!rl->spec.armed || rl->spec.has_stepper) {
            if (rl->spec.modified && rl->reset_btn.w > 0.0f) {
                ui_round_rect(rl->reset_btn, 6.0f * dp, UI_COL_VIOLET_SOFT);
                ui_round_rect_outline(rl->reset_btn, 6.0f * dp, 1.0f * dp, ui_col_alpha(UI_COL_VIOLET, 0.70f));
                ui_text_centered_y(rl->reset_btn, 0, 2.0f * dp, sub_px, UI_COL_VIOLET, "R");
            }
            if (rl->dec_btn.w > 0.0f) {
                ui_round_rect(rl->dec_btn, 6.0f * dp, UI_COL_PANEL);
                ui_round_rect_outline(rl->dec_btn, 6.0f * dp, 1.0f * dp, UI_COL_BORDER);
                ui_text_sign(rl->dec_btn, 2.0f * dp, body_px, UI_COL_INK_MUTED, "<");
            }
            if (rl->inc_btn.w > 0.0f) {
                ui_round_rect(rl->inc_btn, 6.0f * dp, UI_COL_PANEL);
                ui_round_rect_outline(rl->inc_btn, 6.0f * dp, 1.0f * dp, UI_COL_BORDER);
                ui_text_sign(rl->inc_btn, 2.0f * dp, body_px, UI_COL_INK_MUTED, ">");
            }
            if (rl->slider_track.w > 0.0f) {
                float th = 6.0f * dp;
                UiRect bar = { rl->slider_track.x + 6.0f * dp,
                               rl->slider_track.y + (rl->slider_track.h - th) * 0.5f,
                               uid_maxf(12.0f, rl->slider_track.w - 12.0f * dp),
                               th };
                ui_round_rect(bar, th * 0.5f, UI_COL_PANEL);
                float fw = bar.w * uid_clampf(rl->spec.slider_t, 0.0f, 1.0f);
                if (fw > 0.0f) {
                    UiRect fill = { bar.x, bar.y, uid_maxf(th, fw), th };
                    ui_round_rect(fill, th * 0.5f, sel ? UI_COL_GOLD : UI_COL_EMERALD);
                }
                ui_circle(bar.x + fw, bar.y + th * 0.5f, 6.5f * dp, UI_COL_INK);
            }
            if (rl->value_pill.w > 0.0f && vals[i][0]) {
                int active_bind = (mi >= MI_BIND_BASE && (mi - MI_BIND_BASE) == g_bind_wait);
                UiCol pbg = active_bind ? UI_COL_GOLD_SOFT :
                            rl->spec.on ? UI_COL_EMERALD_SOFT :
                            UI_COL_PANEL;
                UiCol vcol = active_bind ? UI_COL_GOLD :
                             !rl->spec.enabled ? UI_COL_INK_DIM :
                             conflict ? UI_COL_CRIMSON :
                             rl->spec.on ? UI_COL_EMERALD :
                             UI_COL_INK;
                ui_round_rect(rl->value_pill, 6.0f * dp, pbg);
                if (active_bind) ui_round_rect_outline(rl->value_pill, 6.0f * dp, 1.0f * dp, UI_COL_GOLD);
                float pad, vpx = menu_fit_value(mi, vals[i], sizeof vals[i], &m, rl->value_pill.w, &pad);
                ui_text_clipped_left(rl->value_pill, pad, vpx, vcol, vals[i]);
            }
        }
    }
    ui_pop_scissor();

    /* Scrollbar */
    if (g_menu_wl.scrollbar_track.w > 0.0f && g_menu_wl.scrollbar_thumb.h > 0.0f) {
        ui_round_rect(g_menu_wl.scrollbar_track, 4.0f * dp, UI_COL_PANEL);
        ui_round_rect(g_menu_wl.scrollbar_thumb, 4.0f * dp, UI_COL_BORDER_HI);
    }

    /* Right-hand Inspector: Sol Live Preview + Detail/Conflict Card */
    int sel_mi = g_menu_lang_focus ? MI_MENU_LANG :   /* the button: that row's title and help */
                 (g_menu_sel >= 0 && g_menu_sel < n) ? items[g_menu_sel] : MI_RESUME;
    int slot_row = sel_mi == MI_SS_SLOT ? 0 : sel_mi == MI_SS_SAVE ? 1 : sel_mi == MI_SS_LOAD ? 2 : -1;
    g_slot_preview_shown = slot_row >= 0 && (g_menu_cur == UI_SEC_FILE || g_search_on) && g_menu_wl.preview_card.w > 0.0f;
    plat_qol_slot_preview(&g_menu_wl, g_ss_slot, g_slot_preview_shown ? slot_row : -1);   /* -1: hidden */
    if (!g_slot_preview_shown && g_menu_wl.preview_card.w > 0.0f) {
        char pnote[UI_LEGEND_BYTES];
        if (g_menu_cur == UI_SEC_DISPLAY && (sel_mi == MI_ZOOM || sel_mi == MI_ZOOM_PREVIEW))
            /* TR: under a small picture of the game: how far away the camera is; the P key, or a click on the picture, shows
             * it in the game */
            ui_fmt(pnote, sizeof pnote, TRF(LEGEND, "Camera zoom %d%% \xc2\xb7 P / click: in-game"), g_layout_cfg.zoom);
        else if (g_layout_cfg.single_screen)
            /* TR: single-screen mode: which 3DS screen is shown; a click on the picture changes to the other one */
            ui_fmt(pnote, sizeof pnote, "%s", g_layout_cfg.show_bottom ? TR(LEGEND, "Single-screen: Bottom shown (click to flip)")
                                              /* TR: single-screen mode: which 3DS screen is shown; a click on the picture
                                               * changes to the other one */
                                              : TR(LEGEND, "Single-screen: Top shown (click to flip)"));
        else
            /* TR: under the picture of the game, which stands still while this menu is open */
            ui_fmt(pnote, sizeof pnote, "%s", TR(LEGEND, "Paused at current game frame"));
        ui_draw_live_preview(&g_menu_wl, g_layout_cfg.zoom, pnote, 1);
    }

    if (g_menu_wl.detail_card.w > 0.0f && g_menu_wl.detail_card.h > 30.0f) {
        UiRect dc = g_menu_wl.detail_card;
        ui_round_rect(dc, 10.0f * dp, UI_COL_SURFACE);
        ui_round_rect_outline(dc, 10.0f * dp, 1.0f * dp, UI_COL_BORDER);

        char def_txt[UI_VALUE_BYTES];
        int mod = !g_menu_lang_focus && menu_item_modified(sel_mi, def_txt, sizeof def_txt);
        char conf_txt[UI_NOTE_BYTES] = "";
        int has_conf = (sel_mi >= MI_BIND_BASE && sel_mi < MI_BIND_BASE + IN_ACTION_COUNT)
                       ? menu_bind_conflict(sel_mi - MI_BIND_BASE, conf_txt, sizeof conf_txt) : 0;

        char hbuf[UI_HELP_BYTES];
        const char *htxt = menu_help(sel_mi, hbuf, sizeof hbuf);
        UiDetailLayout d;
        char lang_title[UI_LABEL_BYTES];
        const char *title = g_menu_lang_focus ? menu_lang_label(lang_title, sizeof lang_title) : g_menu_sel >= 0 && g_menu_sel < n ? lbls[g_menu_sel] : "";
        ui_detail_compute(&d, &g_menu_wl, title, has_conf, mod && def_txt[0], g_menu_note_live, htxt);
        if (d.title.w > 0.0f)
            ui_text_fitted(d.title, ui_dp_px(&m, ui_text_dp(14.0f)), ui_dp_px(&m, ui_least_dp(11.0f)), UI_COL_INK, title);
        if (d.pill.w > 0.0f) {
            char msg[UI_NOTE_BYTES];
            /* TR: this key OR controller button also does other actions; %s is their list, e.g. "D-Pad Up, Walk" */
            if (has_conf) ui_fmt(msg, sizeof msg, TRF(PILL, "Shared key with: %s"), conf_txt);
            if (d.tall) ui_round_rect(d.pill, 5.0f * dp, has_conf ? UI_COL_CRIMSON_SOFT : UI_COL_VIOLET_SOFT);
            UiRect pr = d.pill;
            if (d.tall) pr.x += 6.0f * dp, pr.w -= 12.0f * dp;
            ui_text_fitted(pr, d.px, ui_dp_px(&m, ui_least_dp(11.0f)), has_conf ? UI_COL_CRIMSON : UI_COL_VIOLET, has_conf ? msg : def_txt);
        }
        if (d.note.w > 0.0f) ui_draw_wrapped_text(d.note, d.note_px, UI_COL_GOLD, g_menu_note_live, UI_DETAIL_GAP(&m));
        if (htxt && d.help.w > 0.0f) ui_draw_wrapped_text(d.help, d.help_px, UI_COL_INK_MUTED, htxt, UI_DETAIL_GAP(&m));
    }

    /* Dynamic KB / Pad / Touch Footer Legend (or transient feedback when detail card is absent) */
    {
        UiRect fr = g_menu_wl.footer;
        ui_rect((UiRect){ fr.x, fr.y, fr.w, 1.0f }, UI_COL_BORDER);
        UiRect lr = ui_footer_box(&g_menu_wl);
        float small_px = ui_dp_px(&m, ui_least_dp(11.0f));
        char padleg[UI_LEGEND_BYTES];
        int loss = menu_loss_question();
        if (loss >= 0) {   /* the warning first, whole: it gets the footer to itself, in two lines where one is too narrow */
            char line[2][UI_LEGEND_BYTES];
            float fpx = sub_px;
            menu_loss_keys(padleg, sizeof padleg, loss);
            int k = ui_warn_lines(line, TR(LEGEND, "Unsaved progress will be lost!"), padleg, sub_px, lr.w, lr.h, &fpx);
            for (int i = 0; i < k; i++)
                ui_text_clipped_left((UiRect){ lr.x, lr.y + lr.h * (float)i / (float)k, lr.w, lr.h / (float)k }, 0.0f, fpx,
                                     UI_COL_GOLD, line[i]);
        } else if (g_confirm_mi == MI_BIND_RESET && reset_clipped) {
            /* the whole label, else (a high pixel density or UI scale: F8 round 2) its scope first, smaller if need
             * be: what is reset must not be cut */
            const char *scope = !g_bind_reset_pad ? reset_clipped
                                /* TR: "Remove controller's own bindings?", shorter, where there is no room for it */
                                : g_bind_reset.own ? TR(LEGEND, "Remove own bindings?")
                                /* TR: "Reset shared controller bindings?", shorter, where there is no room for it */
                                : TR(LEGEND, "Reset shared bindings?");
            const char *const fit[2] = { reset_clipped, scope };
            float fpx = sub_px;
            int k = ui_fit_line(fit, 2, sub_px, 12.0f, lr.w, &fpx);
            ui_text_clipped_left(lr, 0.0f, fpx, UI_COL_GOLD, fit[k]);
        } else if (g_menu_wl.detail_card.w <= 0.0f && g_menu_note_live[0]) {
            UiTextLines t;
            ui_footer_note(&t, g_menu_note_live, &g_menu_wl);
            ui_text_drawn(lr, &t, UI_COL_GOLD, g_menu_note_live);
        } else {
            const char *legend =
                g_input_hint_kind == 1 ? menu_pad_legend(padleg, sizeof padleg, LEG_MAIN) :
                g_input_hint_kind == 2 ? TR(LEGEND, "Tap Section / Item   |   Drag Sliders   |   Swipe List   |   Back Close") :
                                         /* TR: keys and what they do; Tab is a key */
                                         TR(LEGEND, "Up/Down Select   |   Left/Right Adjust   |   Tab Sections   |   "
                                                    "Enter Activate   |   Backspace Reset   |   Esc Close");
            /* on the language button too: these keys, and no others, do something there */
            if (g_menu_wl.m.bp == UI_BP_COMPACT || (g_menu_lang_focus && g_input_hint_kind != 2)) {
                legend = g_input_hint_kind == 1 ? menu_pad_legend(padleg, sizeof padleg, LEG_COMPACT) :
                         g_input_hint_kind == 2 ? /* TR: X is the button at the top right */
                                                  TR(LEGEND, "Tap Section / Item   |   Swipe List   |   X Close") :
                                                  /* TR: keys and what they do; Tab is a key, Act: press the row */
                                                  TR(LEGEND, "Up/Down   |   Tab   |   Enter Act   |   Esc Close");
            } else if (g_menu_cur == UI_SEC_DISPLAY && (sel_mi == MI_ZOOM || sel_mi == MI_ZOOM_PREVIEW)) {
                legend = g_input_hint_kind == 1 ? menu_pad_legend(padleg, sizeof padleg, LEG_ZOOM) :
                                                  /* TR: keys and what they do; "Zoom": the distance of the camera */
                                                  TR(LEGEND, "Left/Right Zoom   |   P / Click Preview: Live In-Game   |   "
                                                             "Backspace Reset   |   Esc Close");
            }
            char shown[UI_LEGEND_BYTES];
            float fpx = ui_legend_fit(shown, sizeof shown, legend, sub_px, small_px, lr.w);
            ui_text_clipped_left(lr, 0.0f, fpx, UI_COL_INK_MUTED, shown);
        }
    }

    if (g_lang_pick) menu_lang_draw(&m);
    ui_end();
    g_confirm_drawn = g_confirm_mi < 0 ? 0 : 1 + menu_confirm_visible(ww, wh);
    if (g_confirm_drawn) menu_confirm_moved();
    plat_qol_menu_drawn(g_menu_wl.m.fb_w, g_menu_wl.m.fb_h);   /* ALBW_QOL_SCRIPT (debug) */
}

/* ALBW_MENU_EVENT_BLOCK_BEGIN (the loop) */
/* menu_run is inlined into plat_end_frame (a fixed stack frame): its entry / exit work stays out of line */
static MENU_NOINLINE void menu_run_begin(void) {
#ifdef ALBW_ANDROID
    g_bind_pad = input_pad_count() > 0;
    vpad_menu_reset();   /* a finger that was down as the last menu closed */
#endif
    g_menu_stick_lock &= input_menu_stick();   /* a stick let go in the game; one held through the zoom preview made its move */
    g_menu_opened_ns = plat_ticks_ns();
    g_menu_lang_focus = g_lang_pick = g_hover_lang = g_close_press.how = 0;
    if (g_globe_pressed) menu_lang_open(1);
    g_title_globe.fb_w = 0;   /* from here to its next picture the menu's size counts: the phone may be turned (menu_press) */
    interp_note_cfg_event(INTERP_CFG_PAUSE);   /* paused: a retained frame is not interpolated across the menu */
}

/* plat_poll: MENU, QUIT or the title's globe opens the menu. Whose buttons it names until the first press in it; tap: the
 * on-screen MENU button */
static MENU_NOINLINE void menu_opened_by(int tap) {
    if (g_globe_pressed) g_input_hint_kind = g_globe_pressed == 2 ? 2 : 0;
    else if (input_menu_by_pad()) g_input_hint_kind = 1;
#ifdef ALBW_ANDROID
    else if (tap) g_input_hint_kind = 2;   /* (its Back is no keyboard: as before) */
#else
    else g_input_hint_kind = 0;
    (void)tap;
#endif
}

static MENU_NOINLINE void menu_run_end(void) {
    interp_note_cfg_event(INTERP_CFG_PAUSE);
    g_lang_pick = g_globe_pressed = 0;   /* the window closed over it */
    g_slider_drag_mi = -1;   /* a drag the close cut short (L3 / B mid-drag) must not keep the cursor shown */
    g_scroll_drag = 0;
    input_require_fresh_press();   /* MENU still held from closing / bind capture: no instant re-open */
    if (g_title_up) {   /* there any press starts the game: what closed the menu (B, A or Enter on Resume, a click) is not one */
        input_suppress_held();
        g_globe_mouse = 1;   /* (title_globe_mouse: until it is up, or pressed anew) */
    } else g_close_press.how = 0;
}

static void menu_run(void) {
#if defined(__i386__)
    /* Preserve the exact 0x3ec stack frame of baseline fca88606 plat_end_frame() so
     * ss_convert.c callsite_map() converts v0.3.0 save states across builds byte-identically.
     * 0x2f0 since plat_window_layout() became noinline: its LayoutConfig copy (layout_compute_single)
     * left this frame, so LayoutConfig can grow without moving it. */
    char abi_frame_pad[0x2f0];
    __asm__ volatile("" : : "r"(abi_frame_pad) : "memory");
#endif
    plat_rumble_pause_set(RMB_PAUSE_MENU, 1);
    menu_gl_init();
    menu_confirm_reset();
    g_menu_ensured_sec = -1;
    g_menu_ensured_sel = -1;
    g_slider_drag_mi = -1;
    g_scroll_drag = 0;
    g_bind_wait = -1;
    menu_run_begin();
    while (g_menu_open) {
        SDL_Event e;
        bool swapped = false;
        menu_confirm_poll();
        while (SDL_PollEvent(&e)) menu_event(&e);
        if (!g_menu_open) break;
        menu_update_sync();
        if (!g_separate) {
            plat_layout_update();
            SDL_GL_MakeCurrent(win, ctx);
            plat_composite(&g_layout);
            menu_draw(g_layout.ww, g_layout.wh);
            swapped = SDL_GL_SwapWindow(win);
        } else {
            SDL_Window *mw = menu_window();
            for (int s = SCREEN_BOTTOM; s >= SCREEN_TOP; s--) {   /* mw is the last one */
                if (!layout_separate_visible(&g_layout_cfg, s)) continue;
                Layout l;
                SDL_GL_MakeCurrent(plat_window_of(s), ctx);
                plat_window_layout(s, &l);
                plat_composite(&l);
                if (plat_window_of(s) == mw) menu_draw(l.ww, l.wh);
                swapped = SDL_GL_SwapWindow(plat_window_of(s));
            }
            SDL_GL_MakeCurrent(win, ctx);
        }
        menu_confirm_shown(swapped);
        pace_to(plat_ticks_ns(), 100);
    }
    menu_disarm_confirm();
#ifdef ALBW_ANDROID
    vpad_menu_reset();
#endif
    g_menu_wl_valid = 0;
    menu_run_end();
    plat_rumble_pause_set(RMB_PAUSE_MENU, 0);
    pace_restart();
}
/* ALBW_MENU_EVENT_BLOCK_END */

/* ------------------------------------------------------------------ Standalone Banner / Hint / Zoom Pills */
static const char *title_hint_text(void) {
    /* TR: on the title screen. {A} is the picture of the A button */
    return TR(CARD, "Press {A} or Enter");
}

/* Authentic floating ALBW title prompt matched to the 3DS bottom-screen styling
 * (warm orange fill with dark-red outline, inline (A) button medallion, gentle pulse). */
static void menu_title_hint(int ww, int wh, float rx, float ry, float rw, float rh) {
    if (ww <= 0 || wh <= 0 || rw <= 0.0f || rh <= 0.0f) return;
    menu_gl_init();

    uint64_t period_ns = 2400000000ULL;
    float phase = (float)(plat_ticks_ns() % period_ns) / (float)period_ns;
    float tri = phase < 0.5f ? phase * 2.0f : (1.0f - phase) * 2.0f;
    float ease = tri * tri * (3.0f - 2.0f * tri);
    float alpha = 0.78f + 0.22f * ease;

    UiCol fill = { 0.96f + 0.04f * ease, 0.58f + 0.11f * ease, 0.24f + 0.11f * ease, alpha };
    UiCol stroke = { 0.306f, 0.071f, 0.031f, alpha };
    UiCol shadow = { 0.140f, 0.030f, 0.015f, 0.45f * alpha };
    UiCol med_bg = { 0.360f, 0.086f, 0.043f, alpha };
    UiCol med_fg = { 1.000f, 0.914f, 0.722f, alpha };

    UiTitleHint h;
    ui_title_hint_compute(&h, (UiRect){ rx, ry, rw, rh }, title_hint_text());
    const char *pre = h.pre, *post = h.post;
    float cap_em = ui_font_cap_height_em(), px = h.px, rad = h.rad;
    float sc = px / 24.0f;
    float x0 = h.line.x;
    float cap_cy = h.line.y + rad;
    float by = cap_cy + 0.5f * cap_em * px;
    float med_cx = x0 + h.pre_w + h.gap + rad;
    float pre_x = x0, post_x = med_cx + rad + h.gap;
    if (ui_text_rtl()) {   /* what comes before the button stands right of it */
        med_cx = x0 + h.post_w + h.gap + rad;
        pre_x = med_cx + rad + h.gap;
        post_x = x0;
    }
    float a_px = px * 0.76f;
    float a_w = ui_text_width("A", a_px);
    float a_by = cap_cy + 0.5f * cap_em * a_px;
    float sx = 1.0f * sc, sy = 2.0f * sc;

    if (!ui_begin(ww, wh)) return;
    ui_text_outlined(pre_x + sx, by + sy, px, shadow, shadow, pre);
    ui_circle(med_cx + sx, cap_cy + sy, rad + 1.5f * sc, shadow);
    ui_text_outlined(post_x + sx, by + sy, px, shadow, shadow, post);

    ui_text_outlined(pre_x, by, px, fill, stroke, pre);
    ui_circle(med_cx, cap_cy, rad + 1.5f * sc, stroke);
    ui_circle(med_cx, cap_cy, rad, med_bg);
    ui_circle_ring(med_cx, cap_cy, rad, uid_maxf(1.4f, 1.5f * sc), fill);
    ui_text_outlined(med_cx - a_w * 0.5f, a_by, a_px, med_fg, stroke, "A");
    ui_text_outlined(post_x, by, px, fill, stroke, post);
    ui_end();
}

static UiRect g_upd_notice;   /* the update toast in this picture; empty: none */
static int globe_under(UiRect u) {
    UiRect b = g_title_globe.box;
    return b.x < u.x + u.w && u.x < b.x + b.w && b.y < u.y + u.h && u.y < b.y + b.h;
}
/* the title toast was drawn this recently (ns): opening the menu then lands on Support (menu_update_opened) */
static uint64_t g_upd_toast_drawn_ns;

/* the menu just opened (platform.c): while the update toast is up, start at Support, on the update row */
static void menu_update_opened(void) {
    if (!g_upd_toast_drawn_ns || plat_ticks_ns() - g_upd_toast_drawn_ns > 500000000ull) return;
    g_upd_toast_drawn_ns = 0;
    g_menu_cur = UI_SEC_SUPPORT;
    g_menu_sel = 0;
    update_ui_toast_end();
}

/* 1 once the top screen shows a picture, not the black of the boot: three rows of its target (at 1/4, 1/2 and
 * 3/4 of its height) read through a readback ring (no pipeline stall; the answer 1-3 frames late) every 6th
 * frame, judged lit when 2 % of the pixels have a channel above 32. Called only while a toast is due and no
 * picture has been seen, so a launch without an update reads nothing. -1: only a synchronous readback is
 * available here (ALBW_NO_ASYNC_READBACK, no fences or PBOs), which would stall the frame: the toast does not
 * wait for a picture then (code review N2). */
static int menu_upd_top_picture(void) {
    static unsigned frame;
    Readback *rb = &g_rb[RB_UPD];
    const Target *t = &screens[SCREEN_TOP];
    int w = t->w, h = t->h;
    rb_mode_init();
    if (rb->sync) return -1;
    if (w <= 0 || h <= 0 || !t->fbo) return 0;
    if (frame++ % 6 == 0 && rb_begin(rb, (size_t)w * 3 * 4, 0)) {
        if (rb->sync) { rb_end(rb); return -1; }   /* rb_begin fell back to synchronous: read nothing */
        glBindFramebuffer(0x8CA8 /* GL_READ_FRAMEBUFFER */, t->fbo);
        for (int r = 0; r < 3; r++) rb_px(rb, (size_t)r * w * 4, 0, h * (r + 1) / 4, w, 1);
        glBindFramebuffer(0x8CA8 /* GL_READ_FRAMEBUFFER */, 0);
        rb_end(rb);
    }
    const uint8_t *px = rb_poll(rb, NULL);
    if (!px) return 0;
    int lit = 0;
    for (int k = 0; k < w * 3; k++) {
        const uint8_t *p = px + (size_t)k * 4;
        lit += p[0] > 32 || p[1] > 32 || p[2] > 32;
    }
    return lit * 50 >= w * 3;
}

static MENU_NOINLINE void menu_update_banner(GLuint fbo, const Layout *l) {
    /* static: frame_rate 120's second composite (g_comp_repeat) draws the text the tick's first one got */
    static char txt[UI_NOTE_BYTES];
    static int status_shown;
    static uint64_t status_until_ns;   /* the startup status toast is up until then: the update toast waits */
    static int pic_seen, pic_wait;     /* the game has shown a picture / frames the toast has waited for one */
    static int drawn;                  /* the tick's first composite drew the toast (frame_rate 120: g_comp_repeat) */
    if (fbo != 0) return;
    g_upd_notice = (UiRect){ 0 };
    if (g_comp_repeat) {   /* the second composite: what the first one drew - nothing read or counted again */
        if (!drawn || g_menu_open || !l->visible[SCREEN_TOP]) return;
        goto draw;
    }
    drawn = 0;
    update_ui_confirm_boot();
    if (!status_shown) {   /* after an update or a rollback: what the launcher did (SPEC-update-flow 5.2) */
        status_shown = 1;
        int kind = update_ui_startup_status_kind();
        if (kind) {
            char st[UI_TOAST_VALUE_BYTES];
            update_ui_startup_text(st, sizeof st);
            /* TR: a noun: the program has a new version */
            ui_osd_toast(kind == 1 ? N_(TOAST, "Update")
                         /* TR: an update did not work, and the old version is back */
                         : N_(TOAST, "Update problem"), st, kind == 1 ? 1 : 2, 8000);
            fprintf(stderr, "update: %s\n", update_ui_startup_status());
            status_until_ns = plat_ticks_ns() + 8000000000ull;
        }
    }
    if (g_menu_open || !l->visible[SCREEN_TOP]) return;
    menu_update_sync();
    if (status_until_ns && plat_ticks_ns() < status_until_ns) return;   /* the same place on screen */
    if (!g_at_title) return;
    /* the toast and its 720 frames wait for the game's first picture: they ran out over the black boot before
       the title otherwise (the headless run). A readback that never answers lets it start after 1800 frames. */
    if (!pic_seen) {
        if (!update_ui_banner_due()) return;
        int pic = menu_upd_top_picture();
        if (!pic && ++pic_wait < 1800) return;
        pic_seen = 1;
        rb_cancel(&g_rb[RB_UPD]);
        fprintf(stderr, "update: the title toast starts (%s)\n", pic > 0 ? "the game shows a picture"
                : pic < 0 ? "no stall-free readback: not waiting for a picture" : "no picture seen in 1800 frames");
    }
    if (!update_ui_banner_text(txt, sizeof txt)) return;
    drawn = 1;
    g_upd_toast_drawn_ns = plat_ticks_ns();
draw:
    menu_gl_init();
    UiMetrics m;
    ui_get_window_metrics(win, l->ww, l->wh, &m);
    float dp = m.scale;
    UiRect top = { l->r[SCREEN_TOP].x, l->r[SCREEN_TOP].y, l->r[SCREEN_TOP].w, l->r[SCREEN_TOP].h };
    UiSlotBox b;
    ui_slot_box(&b, UI_BOX_NOTICE, &m, top, ui_text_width(txt, ui_slot_px(UI_BOX_NOTICE, &m, top)));
    g_upd_notice = b.box;
    if (!ui_begin(l->ww, l->wh)) return;
    ui_round_rect(b.box, b.box.h * 0.5f, ui_col_alpha(UI_COL_PANEL, 0.90f));
    ui_round_rect_outline(b.box, b.box.h * 0.5f, 1.0f * dp, UI_COL_GOLD);
    ui_slot_line(UI_BOX_NOTICE, &m, top, b.text, UI_COL_GOLD, txt);
    ui_end();
}

#ifdef ALBW_ANDROID
static void vpad_title_view(UiTitleView *v);   /* vpad.c */
#endif
/* the title screen's globe, in the menu's own window (not on a second display); not while a menu or the layout editor is open */
static MENU_NOINLINE void menu_title_globe(GLuint fbo, const Layout *l) {
    if (fbo != 0 || g_menu_open) return;
    if (g_separate ? !l->visible[menu_window() == win ? SCREEN_TOP : SCREEN_BOTTOM] : l != &g_layout) return;
    g_title_globe.hit = (UiRect){ 0 };
    if (!g_title_up || g_layout_editing || g_zoom_preview_active) return;
    UiTitleView v = { .area = { 0, 0, (float)l->ww, (float)l->wh } };
    UiRect *at[2] = { &v.top, &v.bottom };
    for (int s = SCREEN_TOP; s <= SCREEN_BOTTOM; s++)
        if (l->visible[s]) *at[s] = (UiRect){ l->r[s].x, l->r[s].y, l->r[s].w, l->r[s].h };
    if (plat_single_screen_active()) v.hint = title_hint_text();
    v.fps = ui_osd_fps_box(l);
#ifdef ALBW_ANDROID
    vpad_title_view(&v);
#endif
    menu_gl_init();
    UiMetrics m, rows;
    SDL_Window *mw = menu_window();
    ui_get_window_metrics(mw, l->ww, l->wh, &m);
    ui_get_menu_metrics(mw, l->ww, l->wh, &rows);
    if (rows.phone) v.label_px = rows.body_px;
    const char *name = ui_lang_name(menu_lang_get()), *key = menu_open_key();
    if (!ui_title_globe_compute(&g_title_globe, &m, &v, name, key)) return;
    /* the smallest windows have no room for both: the notice first, for its 12 s, and a toast (as the last picture had it) */
    if (globe_under(g_upd_notice) || globe_under(g_osd_toasts_box)) {
        g_title_globe.hit = (UiRect){ 0 };
        return;
    }
    float mx, my, pd = SDL_GetWindowPixelDensity(mw);
    SDL_GetMouseState(&mx, &my);
    int hover = SDL_GetMouseFocus() == mw && SDL_CursorVisible() && menu_in_rect(g_title_globe.hit, mx * pd, my * pd);
    if (!ui_begin(l->ww, l->wh)) return;
    ui_draw_title_globe(&g_title_globe, name, key, hover);
    ui_end();
}

/* ------------------------------------------------------------------ Name Entry (MTSDF + On-screen Keypad) */
/* The text is UTF-8; g_ne_max counts letters (code points: every letter Name Entry takes is one UTF-16 unit,
 * the unit the game's limit counts). The game's own name (plat_name_entry) takes the characters that the font the
 * game draws it with has (name_chars.h), accented letters from the keyboard only. With the Arabic font that is also
 * the Arabic letters: typed on the keyboard, or from the Arabic keypad (shown first) or the D-pad cycle; the
 * switch key, Tab or the alternate face button toggles the keypad. The settings search takes plain ASCII.
 * Only the thread that draws touches these variables; a name asked for by another thread comes as an NeRequest. */
static char g_ne_text[128], g_ne_old[128];
static unsigned g_ne_max;
static int g_ne_ok, g_ne_fresh;
static int g_ne_font;                   /* NAME_FONT_*: which characters may be typed */
static int g_ne_base;                   /* the input just before appended the last letter: a combining mark may join it */
static int g_ne_arabic_ok, g_ne_page;   /* Arabic letters allowed; the keypad shows them (UI_NE_ARABIC) */
static UiNeLayout g_ne_layout;
static int g_ne_open;
/* ALBW_NE_EDIT_BLOCK_BEGIN: the name's editing, to ALBW_NE_EDIT_BLOCK_END (platform/test/name_entry_test.c) */
static const char ne_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 .-'!?";
/* the Arabic keypad's letters in the D-pad cycle's order (hamza .. yaa, then the hamza and madda forms) */
static const uint16_t ne_ar_chars[] = {
    0x0627, 0x0628, 0x062A, 0x062B, 0x062C, 0x062D, 0x062E, 0x062F, 0x0630, 0x0631, 0x0632, 0x0633, 0x0634,
    0x0635, 0x0636, 0x0637, 0x0638, 0x0639, 0x063A, 0x0641, 0x0642, 0x0643, 0x0644, 0x0645, 0x0646, 0x0647,
    0x0648, 0x064A, 0x0629, 0x0649, 0x0621, 0x0623, 0x0625, 0x0622, 0x0624, 0x0626,
};

static unsigned ne_letters(const char *s) {
    unsigned n = 0;
    while (*s) { ui_utf8_next(&s); n++; }
    return n;
}

/* the start of the last letter of s (s itself when empty) */
static char *ne_last(char *s) {
    size_t n = strlen(s);
    while (n && ((unsigned char)s[n - 1] & 0xC0u) == 0x80u) n--;
    return s + (n ? n - 1 : 0);
}

/* A character the rule refuses changes nothing (the fresh default name stays too), except a combining mark right after
 * the letter it belongs to (some input methods type e, then U+0301): that letter gets its accent, if a name may hold
 * the result. Only the letter the input just before appended: in a full name the e is refused, and its mark must not
 * land on the letter before it. */
static void ne_add(uint32_t c) {
    int base = g_ne_base;
    g_ne_base = 0;
    if (!name_cp_allowed(g_ne_font, c)) {
        if (!base) return;
        char *last = ne_last(g_ne_text);
        const char *q = last;
        c = name_compose(ui_utf8_next(&q), c);
        if (!c || !name_cp_allowed(g_ne_font, c)) return;
        *last = 0;
    }
    if (g_ne_fresh) g_ne_text[0] = 0, g_ne_fresh = 0;
    size_t n = strlen(g_ne_text);
    if (ne_letters(g_ne_text) >= g_ne_max) return;
    if (c < 0x80) {
        if (n + 1 < sizeof g_ne_text) g_ne_text[n] = (char)c, g_ne_text[n + 1] = 0, g_ne_base = 1;
    } else if (n + 2 < sizeof g_ne_text) {   /* every other letter a name may hold (up to U+064A): two bytes */
        g_ne_text[n] = (char)(0xC0 | (c >> 6)), g_ne_text[n + 1] = (char)(0x80 | (c & 0x3F)), g_ne_text[n + 2] = 0;
    }
}

/* typed text (one text event); a letter and its combining mark may also come in two. ui_utf8_next gives '?' for broken
 * UTF-8, a character a name may hold: here that is U+FFFD instead, which no name takes. */
static void ne_type(const char *t) {
    while (t && *t) {
        char first = *t;
        uint32_t c = ui_utf8_next(&t);
        ne_add(c == '?' && first != '?' ? 0xFFFDu : c);
    }
}

static void ne_del(void) {
    g_ne_base = 0;
    if (g_ne_fresh) { g_ne_text[0] = 0, g_ne_fresh = 0; return; }
    *ne_last(g_ne_text) = 0;
}

static void ne_cycle_letter(int d) {
    g_ne_fresh = 0;
    if (!g_ne_text[0]) {
        if (g_ne_page == UI_NE_ARABIC)
            ne_add(ne_ar_chars[d > 0 ? 0 : (int)(sizeof ne_ar_chars / sizeof *ne_ar_chars) - 1]);
        else
            ne_add(d > 0 ? 'A' : '!');
        return;
    }
    char *last = ne_last(g_ne_text);
    const char *q = last;
    uint32_t cp = ui_utf8_next(&q);
    if (g_ne_page == UI_NE_ARABIC) {
        int m = (int)(sizeof ne_ar_chars / sizeof *ne_ar_chars), k = 0;
        while (k < m && ne_ar_chars[k] != cp) k++;
        if (k == m) k = 0;
        *last = 0;
        ne_add(ne_ar_chars[((k + d) % m + m) % m]);
        return;
    }
    const char *p = cp < 0x80 ? strchr(ne_chars, (int)cp) : NULL;
    int k = p ? (int)(p - ne_chars) : 0, m = (int)sizeof ne_chars - 1;
    *last = 0;
    ne_add((uint32_t)(unsigned char)ne_chars[((k + d) % m + m) % m]);
}

static void ne_cycle(int d) {
    ne_cycle_letter(d);
    g_ne_base = 0;
}

static void ne_switch_page(void) {
    g_ne_base = 0;
    if (g_ne_arabic_ok) g_ne_page = g_ne_page == UI_NE_ARABIC ? UI_NE_LATIN_SWITCH : UI_NE_ARABIC;
}

/* a new text: font = NAME_FONT_* (only the Arabic one has the Arabic letters and opens on their keypad) */
static void ne_begin(const char *initial, unsigned max_len, int font) {
    g_ne_max = max_len && max_len < 63 ? max_len : 63;
    snprintf(g_ne_old, sizeof g_ne_old, "%s", initial ? initial : "");
    snprintf(g_ne_text, sizeof g_ne_text, "%s", g_ne_old);
    g_ne_fresh = 1;
    g_ne_base = 0;
    g_ne_font = font;
    g_ne_arabic_ok = font == NAME_FONT_ARABIC;
    g_ne_page = g_ne_arabic_ok ? UI_NE_ARABIC : UI_NE_LATIN;
}
/* ALBW_NE_EDIT_BLOCK_END */

/* the letters the game's font draws with the Arabic language (rtl_core.h shapes them): hamza .. ghain, faa .. yaa */
static int ne_is_arabic(uint32_t cp) { return (cp >= 0x0621u && cp <= 0x063Au) || (cp >= 0x0641u && cp <= 0x064Au); }

/* text (UTF-8, Name Entry's letters) -> the glyphs to draw (rtl_visual_line); *rtl: an RTL paragraph */
static int ne_visual(const char *s, uint16_t *out, int cap, int *rtl) {
    uint16_t logical[64];
    int n = 0;
    while (*s && n < (int)(sizeof logical / sizeof *logical)) {
        uint32_t cp = ui_utf8_next(&s);
        logical[n++] = (uint16_t)(cp <= 0xFFFFu ? cp : '?');
    }
    return rtl_visual_line(logical, n, out, cap, rtl);
}

static int ne_has_arabic(const char *s) {
    while (*s) if (ne_is_arabic(ui_utf8_next(&s))) return 1;
    return 0;
}

/* ALBW_NE_EVENT_BLOCK_BEGIN: its events, to ALBW_NE_EVENT_BLOCK_END, and the loop that takes them (ne_run, below):
 * platform/test/name_event_test.c */
static void ne_finish(int ok) {
    g_ne_ok = ok;
    if (!ok) snprintf(g_ne_text, sizeof g_ne_text, "%s", g_ne_old);
    g_ne_open = 0;
}

static int ne_in_rect(UiRect r, float x, float y) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static MENU_NOINLINE void ne_hit_tap(float mx, float my) {
    for (int k = 0; k < g_ne_layout.nkeys; k++) {
        if (ne_in_rect(g_ne_layout.keys[k], mx, my)) { ne_add(g_ne_layout.key_cp[k]); return; }
    }
    if (g_ne_layout.lang_btn.w > 0.0f && ne_in_rect(g_ne_layout.lang_btn, mx, my)) { ne_switch_page(); return; }
    if (ne_in_rect(g_ne_layout.space_btn, mx, my)) { ne_add(' '); return; }
    if (ne_in_rect(g_ne_layout.del_btn, mx, my)) { ne_del(); return; }
    if (ne_in_rect(g_ne_layout.ok_btn, mx, my)) { ne_finish(1); return; }
    if (ne_in_rect(g_ne_layout.cancel_btn, mx, my)) { ne_finish(0); return; }
}

/* ne_run hands over every event of the poll that brought the answer too, so that none of them acts on the menu the box
 * was opened from (Return after Escape would press its selected row). They keep the books, but the first answer stands. */
static MENU_NOINLINE void ne_event(const SDL_Event *e) {
    SDL_Window *tw = menu_window();
    float pd = SDL_GetWindowPixelDensity(tw);
    plat_qol_event(e);   /* background mute and cursor auto-hide while Name Entry is up, as in menu_event */
#ifdef ALBW_ANDROID
    vpad_follow(e);   /* a finger the game still holds */
#endif
    if (!g_ne_open) {   /* answered */
        switch (e->type) {
        case SDL_EVENT_QUIT: case SDL_EVENT_WINDOW_CLOSE_REQUESTED: g_quit_req = 1; return;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: input_handle_event(e); return;
        case SDL_EVENT_FINGER_DOWN: g_ui_touch_seen = 1; return;
        case SDL_EVENT_TEXT_INPUT: case SDL_EVENT_KEY_DOWN: case SDL_EVENT_MOUSE_BUTTON_DOWN: return;
        default: break;
        }
    }
    switch (e->type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        g_quit_req = 1; ne_finish(0); return;
    case SDL_EVENT_TEXT_INPUT:
        ne_type(e->text.text);
        return;
    case SDL_EVENT_KEY_DOWN: {
        SDL_Keycode k = e->key.key;
        SDL_Keymod mod = e->key.mod;
        int alt = (mod & SDL_KMOD_ALT) != 0;
        int ctrl_gui = (mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
        if (k == SDLK_F11 || (alt && !ctrl_gui && (k == SDLK_RETURN || k == SDLK_KP_ENTER))) {
            if (!e->key.repeat) plat_fullscreen_toggle((int)e->key.scancode);
            else input_suppress_scancode_until_release((int)e->key.scancode);
            return;
        }
        switch (k) {
        case SDLK_RETURN: case SDLK_KP_ENTER: if (!e->key.repeat) ne_finish(1); break;
        case SDLK_ESCAPE: case SDLK_AC_BACK: if (!e->key.repeat) ne_finish(0); break;
        case SDLK_BACKSPACE: ne_del(); break;
        case SDLK_UP: ne_cycle(-1); break;
        case SDLK_DOWN: ne_cycle(1); break;
        case SDLK_TAB: if (!e->key.repeat) ne_switch_page(); break;
        default: break;
        }
        return;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        input_handle_event(e);   /* the active controller, whose buttons the legend names (as menu_event) */
        switch (input_menu_button(e->gbutton.which, e->gbutton.button)) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: ne_cycle(-1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: ne_cycle(1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: case SDL_GAMEPAD_BUTTON_SOUTH:
            ne_add(g_ne_page == UI_NE_ARABIC ? ne_ar_chars[0] : 'A');
            break;
        case SDL_GAMEPAD_BUTTON_NORTH: ne_switch_page(); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: case SDL_GAMEPAD_BUTTON_EAST: ne_del(); break;
        case SDL_GAMEPAD_BUTTON_START: ne_finish(1); break;
        case SDL_GAMEPAD_BUTTON_BACK: ne_finish(0); break;
        default: break;
        }
        return;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (e->button.button == SDL_BUTTON_LEFT) {
            if (tw && e->button.windowID != SDL_GetWindowID(tw)) return;
            ne_hit_tap(e->button.x * pd, e->button.y * pd);
        }
        return;
    case SDL_EVENT_FINGER_DOWN:
        g_ui_touch_seen = 1;
        if (g_ne_layout.fb_w > 0 && g_ne_layout.fb_h > 0 &&
            (e->tfinger.windowID == 0 || !tw || e->tfinger.windowID == SDL_GetWindowID(tw))) {
            ne_hit_tap(e->tfinger.x * (float)g_ne_layout.fb_w,
                       e->tfinger.y * (float)g_ne_layout.fb_h);
        }
        return;
    default:
        input_handle_event(e);
        if (e->type == SDL_EVENT_WINDOW_MOVED || e->type == SDL_EVENT_WINDOW_RESIZED)
            plat_window_geom_event(e->window.windowID);
        if (e->type == SDL_EVENT_WINDOW_DISPLAY_CHANGED || e->type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED)
            plat_check_display_vsync();
        if (e->type == SDL_EVENT_WINDOW_FOCUS_LOST || e->type == SDL_EVENT_WINDOW_FOCUS_GAINED ||
            e->type == SDL_EVENT_WINDOW_MINIMIZED || e->type == SDL_EVENT_WINDOW_RESTORED)
            plat_rumble_focus_sync();
        return;
    }
}
/* ALBW_NE_EVENT_BLOCK_END */

static MENU_NOINLINE void ne_draw(int ww, int wh) {
    if (ww <= 0 || wh <= 0) return;
    SDL_Window *tw = menu_window();
    UiMetrics m;
    ui_get_menu_metrics(tw, ww, wh, &m);
    InputMenuLabels L;
    uint32_t pad_id = input_active_pad(NULL, 0);   /* none: the legend keeps the keyboard's keys (round 2 R1) */
    input_menu_labels(pad_id, &L);
    const char *const pad_names[3] = { L.confirm, L.cancel, L.alt };   /* the hint's lines follow the legend (N1) */
    ui_ne_layout_compute_page(&g_ne_layout, &m, g_ne_arabic_ok ? g_ne_page : UI_NE_LATIN,
                              pad_id ? pad_names : NULL);
    float dp = m.scale;

    if (!ui_begin(ww, wh)) return;
    ui_rect((UiRect){ 0.0f, 0.0f, (float)ww, (float)wh }, UI_COL_BACKDROP);
    ui_round_rect(g_ne_layout.outer, 12.0f * dp, UI_COL_PANEL);
    ui_round_rect_outline(g_ne_layout.outer, 12.0f * dp, 1.2f * dp, UI_COL_BORDER_HI);

    float tpx = uid_maxf(16.0f * dp, 14.0f), hpx = uid_maxf(ui_text_dp(11.0f) * dp, ui_text_dp(11.0f));
    ui_text_clipped_left(g_ne_layout.title, 0.0f, tpx, UI_COL_GOLD, TRV(UI_NE_TITLE));
    if (g_ne_layout.note.w > 0.0f) {   /* Arabic names show only in Arabic: at the other end of the title's line, on its
                                        * baseline, or in its own row under the title (ui_ne_layout_compute_page) */
        const char *const note[2] = { TRV(UI_NE_NOTE_AR), TRV(UI_NE_NOTE_AR_SHORT) };
        UiRect r = g_ne_layout.note;
        float npx = hpx;
        const char *s = note[ui_fit_line(note, 2, hpx, 9.0f, r.w, &npx)];
        int own_row = r.y > g_ne_layout.title.y;
        ui_push_scissor(r);
        ui_text(own_row != ui_text_rtl() ? r.x : r.x + r.w - ui_text_width(s, npx),
                own_row ? ui_baseline_center_y(r, npx) : ui_baseline_center_y(g_ne_layout.title, tpx), npx,
                UI_COL_INK_DIM, s);
        ui_pop_scissor();
    }

    ui_round_rect(g_ne_layout.field, 8.0f * dp, UI_COL_BEZEL);
    ui_round_rect_outline(g_ne_layout.field, 8.0f * dp, 1.2f * dp, UI_COL_GOLD);
    const char *caret = (SDL_GetTicks() / 500) % 2 ? "_" : " ";
    float fpx = uid_maxf(16.0f * dp, 14.0f);
    UiCol ink = g_ne_fresh ? UI_COL_INK_MUTED : UI_COL_INK;
    if (ne_has_arabic(g_ne_text)) {
        /* joined letters in visual order; an Arabic name is right-aligned with the caret at its left end */
        uint16_t vis[64];
        int rtl = 0, nv = ne_visual(g_ne_text, vis, 64, &rtl);
        float pad = 12.0f * dp, w = ui_text_u16_width(vis, nv, fpx), cw = ui_text_width("_", fpx);
        UiRect f = g_ne_layout.field;
        float by = ui_baseline_center_y(f, fpx);
        float x = rtl ? uid_maxf(f.x + pad + cw, f.x + f.w - pad - w) : f.x + pad;
        ui_push_scissor(f);
        ui_text_u16(x, by, fpx, ink, vis, nv);
        ui_text(rtl ? x - cw : x + w, by, fpx, ink, caret);
        ui_pop_scissor();
    } else {
        char box[160];
        int rtl = ui_text_rtl();
        ui_fmt(box, sizeof box, "%s%s", g_ne_text, caret);
        ui_text_set_rtl(0);   /* the name's own direction, not the menu's */
        ui_text_clipped_left(g_ne_layout.field, 12.0f * dp, fpx, ink, box);
        ui_text_set_rtl(rtl);
    }

    float kpx = uid_maxf(12.0f * dp, 12.0f);
    for (int k = 0; k < g_ne_layout.nkeys; k++) {
        uint16_t cp = g_ne_layout.key_cp[k];
        UiRect r = g_ne_layout.keys[k];
        ui_round_rect(r, 5.0f * dp, UI_COL_SURFACE);
        ui_round_rect_outline(r, 5.0f * dp, 0.8f * dp, UI_COL_BORDER);
        if (cp < 0x80) {
            char chs[2] = { (char)cp, 0 };
            ui_text_centered_y(r, 0, 1.0f, kpx, UI_COL_INK, chs);
        } else {
            uint16_t form;   /* the letter's isolated form */
            int rtl, nf = rtl_visual_line(&cp, 1, &form, 1, &rtl);
            ui_text_u16(r.x + (r.w - ui_text_u16_width(&form, nf, kpx * 1.15f)) * 0.5f,
                        ui_baseline_center_y(r, kpx), kpx * 1.15f, UI_COL_INK, &form, nf);
        }
    }

    float bpx = ui_ne_button_px(&g_ne_layout, uid_maxf(ui_text_dp(12.0f) * dp, ui_text_dp(12.0f)));
    if (g_ne_layout.lang_btn.w > 0.0f) {   /* names the other keypad: "ABC" / "عربي" */
        UiRect r = g_ne_layout.lang_btn;
        ui_round_rect(r, 6.0f * dp, UI_COL_SURFACE_ALT);
        ui_round_rect_outline(r, 6.0f * dp, 1.0f * dp, UI_COL_GOLD);
        ui_text_centered_y(r, 0, 2.0f, bpx, UI_COL_GOLD, g_ne_page == UI_NE_ARABIC ? UI_NE_BTN_LATIN : UI_NE_BTN_ARABIC);
    }

    ui_round_rect(g_ne_layout.space_btn, 6.0f * dp, UI_COL_SURFACE_ALT);
    ui_text_centered_y(g_ne_layout.space_btn, 0, 2.0f, bpx, UI_COL_INK_MUTED, TRV(UI_NE_BTN_SPACE));
    ui_round_rect(g_ne_layout.del_btn, 6.0f * dp, UI_COL_SURFACE_ALT);
    ui_text_centered_y(g_ne_layout.del_btn, 0, 2.0f, bpx, UI_COL_CRIMSON, TRV(UI_NE_BTN_DELETE));
    ui_round_rect(g_ne_layout.cancel_btn, 6.0f * dp, UI_COL_SURFACE);
    ui_round_rect_outline(g_ne_layout.cancel_btn, 6.0f * dp, 1.0f * dp, UI_COL_BORDER);
    ui_text_centered_y(g_ne_layout.cancel_btn, 0, 2.0f, bpx, UI_COL_INK_MUTED, TRV(UI_NE_BTN_CANCEL));
    ui_round_rect(g_ne_layout.ok_btn, 6.0f * dp, UI_COL_EMERALD_SOFT);
    ui_round_rect_outline(g_ne_layout.ok_btn, 6.0f * dp, 1.1f * dp, UI_COL_EMERALD);
    ui_text_centered_y(g_ne_layout.ok_btn, 0, 2.0f, bpx, UI_COL_EMERALD, TRV(UI_NE_BTN_OK));

    if (g_ne_layout.hint.h > 0.0f) {   /* with the Arabic letters, Tab / the alternate button switch the keypad */
        char padleg[UI_LEGEND_BYTES];
        float lpx = hpx;
        int lines = 1;
        ui_ne_legend(padleg, sizeof padleg, g_ne_arabic_ok, pad_id != 0, L.confirm, L.cancel, L.alt, hpx,
                     g_ne_layout.hint.w, g_ne_layout.hint_lines, &lpx, &lines);
        UiRect r = g_ne_layout.hint;
        char *nl = lines == 2 ? strchr(padleg, '\n') : NULL;
        if (nl) {   /* two lines, each in half of the hint */
            *nl = 0;
            r.h *= 0.5f;
            ui_text_clipped_left(r, 0.0f, lpx, UI_COL_INK_DIM, padleg);
            r.y += r.h;
            ui_text_clipped_left(r, 0.0f, lpx, UI_COL_INK_DIM, nl + 1);
        } else {
            ui_text_clipped_left(r, 0.0f, lpx, UI_COL_INK_DIM, padleg);
        }
    }
    ui_end();
}

/* ALBW_NE_EVENT_BLOCK_BEGIN (the loop) */
static void ne_run(void) {
    plat_rumble_pause_set(RMB_PAUSE_NE, 1);
    menu_gl_init();
    SDL_Window *tw = menu_window();
    SDL_StartTextInput(tw);
    g_ne_open = 1;
    while (g_ne_open) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) ne_event(&e);   /* all of them, after the answer too (see ne_event) */
        if (!g_ne_open) break;
        if (!g_separate) {
            plat_layout_update();
            SDL_GL_MakeCurrent(win, ctx);
            plat_composite(&g_layout);
            ne_draw(g_layout.ww, g_layout.wh);
            SDL_GL_SwapWindow(win);
        } else {
            for (int s = SCREEN_BOTTOM; s >= SCREEN_TOP; s--) {
                if (!layout_separate_visible(&g_layout_cfg, s)) continue;
                Layout l;
                SDL_GL_MakeCurrent(plat_window_of(s), ctx);
                plat_window_layout(s, &l);
                plat_composite(&l);
                if (plat_window_of(s) == tw) ne_draw(l.ww, l.wh);
                SDL_GL_SwapWindow(plat_window_of(s));
            }
            SDL_GL_MakeCurrent(win, ctx);
        }
        pace_to(plat_ticks_ns(), 100);
    }
    SDL_StopTextInput(tw);
    input_require_fresh_press();   /* L3 held through Name Entry (it ignores L3): no pause menu after OK */
    plat_rumble_pause_set(RMB_PAUSE_NE, 0);
    pace_restart();
}
/* ALBW_NE_EVENT_BLOCK_END */

/* ALBW_NE_OPEN_BLOCK_BEGIN: how the box is opened, to ALBW_NE_OPEN_BLOCK_END (platform/test/name_open_test.c) */
/* What a thread asks for. It belongs to that thread, which waits until done, so it may point to that thread's own data;
 * the thread that draws reads it and writes the answer. */
typedef struct {
    const char *initial;
    char *out;
    size_t n;
    unsigned max_len;
    int font;
    int ok, done;
} NeRequest;
static NeRequest *g_ne_req;   /* the one that waits; NULL: none (set and cleared under g_ne_mu) */
static pthread_mutex_t g_ne_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_ne_cv = PTHREAD_COND_INITIALIZER;

/* the thread that draws: shows the box and answers r */
static void ne_answer(NeRequest *r) {
    static const char *const source[] = {"the settings search", "the ROM's font", "the Arabic font", "a replaced font"};
    ne_begin(r->initial, r->max_len, r->font);
    fprintf(stderr, "name entry: open (\"%s\", up to %u letters, %s)\n", g_ne_old, g_ne_max, source[r->font + 1]);
    ne_run();
    snprintf(r->out, r->n, "%s", g_ne_text);
    r->ok = g_ne_ok;
}

/* The thread that draws, once a frame. It looks for a request without the mutex, so g_ne_req is stored with release and
 * loaded with acquire: what the request holds is visible with it, on ARM too. */
static void ne_service(void) {
    NeRequest *r = __atomic_load_n(&g_ne_req, __ATOMIC_ACQUIRE);
    if (!r) return;
    ne_answer(r);
    pthread_mutex_lock(&g_ne_mu);
    __atomic_store_n(&g_ne_req, NULL, __ATOMIC_RELAXED);
    r->done = 1;   /* r is gone once its thread sees this */
    pthread_cond_broadcast(&g_ne_cv);   /* its thread, and one that waits to ask */
    pthread_mutex_unlock(&g_ne_mu);
}

static int ne_open(const char *initial, char *out, size_t n, unsigned max_len, int font) {
    if (!win || !ctx || !n) return -1;
    NeRequest r = {initial, out, n, max_len, font, 0, 0};
    if (SDL_GL_GetCurrentContext() == ctx) {   /* this thread draws */
        ne_answer(&r);
        return r.ok;
    }
    pthread_mutex_lock(&g_ne_mu);
    albw_sched_block_begin();
    while (g_ne_req) pthread_cond_wait(&g_ne_cv, &g_ne_mu);   /* another thread's request first */
    __atomic_store_n(&g_ne_req, &r, __ATOMIC_RELEASE);
    while (!r.done) pthread_cond_wait(&g_ne_cv, &g_ne_mu);
    pthread_mutex_unlock(&g_ne_mu);
    albw_sched_block_end();
    return r.ok;
}

/* plain ASCII text (the settings search) */
int plat_text_entry(const char *initial, char *out, size_t n, unsigned max_len) {
    return ne_open(initial, out, n, max_len, NAME_FONT_NONE);
}

/* the game's player name (sdk/services.c, the software keyboard): the letters its font has. The font is asked for here,
 * before ne_open takes a lock, and goes with the request: the box itself never waits for the file system's lock. */
int plat_name_entry(const char *initial, char *out, size_t n, unsigned max_len) {
    return ne_open(initial, out, n, max_len, albw_name_font());
}
/* ALBW_NE_OPEN_BLOCK_END */
