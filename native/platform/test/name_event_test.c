/* Name Entry's events (menu.c ALBW_NE_EVENT_BLOCK, the box's own loop included, with ALBW_NE_EDIT_BLOCK) and the Esc
 * menu around it (ALBW_MENU_EVENT_BLOCK: menu_event, menu_move, menu_switch, menu_search_pad, the language picker, menu_run's loop), extracted by
 * tools/run_host_tests.sh. Typed text reaches the name; the box's first answer stands; the box takes all events of a
 * poll, so the menu it was opened from never acts on what came with the answer; the menu acts on nothing after the event
 * that closed it; and the menu's own language is found, chosen and left again by keys, controller, mouse and finger (SPEC-menu-language
 * 4), on a menu of six sections with the real boxes. SDL, the window, the drawing and the menu's rows are stand-ins; its queue is a list of frames, as
 * SDL_PollEvent ends one poll at the events pumped for it. Built a second time with ALBW_ANDROID: the touch bridge and
 * the real vpad.c with it, and what the game's fingers hold after the box, the menu or a background pause
 * (qol_plat.c ALBW_BG_PAUSE_BLOCK). */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "layout.h"
#include "name_chars.h"
#include "platform.h"
#include "ui_layout.h"

#define MENU_NOINLINE __attribute__((noinline))

/* ---- SDL, as far as the box uses it */
enum {
    FRAME_END,   /* (not SDL's) */
    SDL_EVENT_QUIT, SDL_EVENT_TEXT_INPUT, SDL_EVENT_KEY_DOWN, SDL_EVENT_KEY_UP,
    SDL_EVENT_GAMEPAD_BUTTON_DOWN, SDL_EVENT_GAMEPAD_BUTTON_UP, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_FINGER_DOWN,
    SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED,
    SDL_EVENT_WINDOW_MOVED, SDL_EVENT_WINDOW_RESIZED, SDL_EVENT_WINDOW_DISPLAY_CHANGED, SDL_EVENT_WINDOW_FOCUS_LOST,
    SDL_EVENT_WINDOW_FOCUS_GAINED, SDL_EVENT_WINDOW_MINIMIZED, SDL_EVENT_WINDOW_RESTORED,
    SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED, SDL_EVENT_WINDOW_MOUSE_ENTER, SDL_EVENT_WINDOW_MOUSE_LEAVE,
    SDL_EVENT_WINDOW_EXPOSED, SDL_EVENT_WINDOW_SHOWN, SDL_EVENT_WINDOW_HIDDEN, SDL_EVENT_WINDOW_CLOSE_REQUESTED,
    SDL_EVENT_DISPLAY_FIRST = SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED, SDL_EVENT_DISPLAY_LAST = SDL_EVENT_DISPLAY_FIRST,
    SDL_EVENT_WINDOW_FIRST = SDL_EVENT_WINDOW_MOVED, SDL_EVENT_WINDOW_LAST = SDL_EVENT_WINDOW_CLOSE_REQUESTED,
    /* the menu's and the background pause's */
    SDL_EVENT_AUDIO_DEVICE_ADDED, SDL_EVENT_AUDIO_DEVICE_REMOVED, SDL_EVENT_JOYSTICK_REMOVED, SDL_EVENT_JOYSTICK_ADDED, SDL_EVENT_GAMEPAD_ADDED, SDL_EVENT_GAMEPAD_REMOVED,
    SDL_EVENT_GAMEPAD_REMAPPED, SDL_EVENT_GAMEPAD_AXIS_MOTION, SDL_EVENT_MOUSE_MOTION, SDL_EVENT_MOUSE_BUTTON_UP,
    SDL_EVENT_MOUSE_WHEEL, SDL_EVENT_FINGER_MOTION, SDL_EVENT_FINGER_UP, SDL_EVENT_FINGER_CANCELED,
    SDL_EVENT_DID_ENTER_BACKGROUND, SDL_EVENT_DID_ENTER_FOREGROUND,
};
enum {
    SDLK_RETURN = 1, SDLK_KP_ENTER, SDLK_ESCAPE, SDLK_AC_BACK, SDLK_BACKSPACE, SDLK_UP, SDLK_DOWN, SDLK_TAB, SDLK_F11,
    SDLK_LEFT, SDLK_RIGHT, SDLK_PAGEUP, SDLK_PAGEDOWN, SDLK_SPACE, SDLK_PLUS, SDLK_EQUALS, SDLK_KP_PLUS, SDLK_MINUS,
    SDLK_KP_MINUS, SDLK_DELETE, SDLK_P, SDLK_F5, SDLK_F9, SDLK_F10, SDLK_SLASH, SDLK_F, SDLK_T,
    SDLK_7, SDLK_KP_DIVIDE,   /* (keys_off has a bit for 31) */
};
enum { SDL_KMOD_ALT = 1, SDL_KMOD_CTRL = 2, SDL_KMOD_GUI = 4, SDL_KMOD_SHIFT = 8 };
enum {
    SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_START,
    SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT,
    SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
    SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK,
};
enum { SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY };
enum { SDL_BUTTON_LEFT = 1, SDL_BUTTON_MIDDLE, SDL_BUTTON_RIGHT, SDL_BUTTON_X1, SDL_BUTTON_X2, SDL_BUTTON_LMASK = 1, SDL_TOUCH_MOUSEID = -1 };
typedef int SDL_Window, SDL_WindowID, SDL_Keycode, SDL_Keymod;
typedef uint64_t SDL_FingerID;
typedef uint32_t Uint32;
typedef struct {
    int type;
    struct { uint64_t timestamp; } common;
    struct { const char *text; } text;
    struct { int key, mod, scancode, windowID; bool repeat; } key;
    struct { unsigned which; int button; } gbutton;
    struct { unsigned which; } gdevice;
    struct { int axis, value; } gaxis;
    struct { int which, button, windowID; float x, y; } button;
    struct { int windowID, state; float x, y; } motion;
    struct { int windowID; float y; } wheel;
    struct { int windowID; float x, y; SDL_FingerID fingerID; } tfinger;
    struct { int windowID; } window;
    struct { int displayID; } display;
} SDL_Event;

static SDL_Event queue[32];
static int queued;
static bool SDL_PollEvent(SDL_Event *e) {
    if (!queued) return false;
    *e = queue[0];
    memmove(queue, queue + 1, (size_t)--queued * sizeof *queue);
    return e->type != FRAME_END;
}
/* a German keyboard: "/" is Shift+7, and the event names the 7. (Scancodes are the keys' numbers here) */
static SDL_Keycode SDL_GetKeyFromScancode(int scancode, SDL_Keymod mod, bool key_event) {
    return !key_event && scancode == SDLK_7 && (mod & SDL_KMOD_SHIFT) ? SDLK_SLASH : (SDL_Keycode)scancode;
}
static float SDL_GetWindowPixelDensity(SDL_Window *w) { (void)w; return 1.0f; }
static int SDL_GetWindowID(SDL_Window *w) { return *w; }
static int text_input;
static void SDL_StartTextInput(SDL_Window *w) { (void)w; text_input = 1; }
static void SDL_StopTextInput(SDL_Window *w) { (void)w; text_input = 0; }
static void SDL_GL_MakeCurrent(SDL_Window *w, int *c) { (void)w, (void)c; }
static void SDL_RaiseWindow(SDL_Window *w) { (void)w; }
static bool SDL_GL_SwapWindow(SDL_Window *w) { (void)w; return true; }

/* ---- the platform layer */
#ifdef ALBW_ANDROID   /* the layout and what vpad.c needs */
#define VPAD_SHIM_MENU
#include "vpad_shim.inc"
static void vpad_follow(const SDL_Event *e);
#else
static Layout g_layout;
static LayoutConfig g_layout_cfg;
static void plat_layout_update(void) {}
#endif
enum { RMB_PAUSE_NE, RMB_PAUSE_MENU, RMB_PAUSE_FOCUS };
static int window = 1, context, *win = &window, *ctx = &context, g_separate, g_quit_req, g_ui_touch_seen;
static int g_menu_open, g_menu_sel, g_menu_cur;
static int rumble_paused, fresh_press, qol_events, input_events, geom_events, focus_events, drawn;
static unsigned keys_off, pads_off, pad2_off;   /* scancodes and buttons (controllers 0 and 1) the game does not see until they are let go (bit masks) */
static int captured;                  /* input_capture: a key (1) or button (2) pressed since */
static SDL_Window *menu_window(void) { return win; }
static SDL_Window *plat_window_of(int s) { (void)s; return win; }
static void plat_window_layout(int s, Layout *l) { (void)s; *l = g_layout; }
static void plat_composite(const Layout *l) { (void)l; }
static void menu_gl_init(void) {}
static struct { int focused, muted; } g_qol = {1, 0};
static void plat_qol_event(const SDL_Event *e) {
    if (e->type == SDL_EVENT_WINDOW_FOCUS_GAINED) g_qol.focused = 1;
    qol_events++;
}
static int fullscreens;
static void plat_fullscreen_toggle(int sc) { (void)sc; fullscreens++; }
static void plat_window_geom_event(int id) { (void)id; geom_events++; }
static void plat_check_display_vsync(void) {}
static void plat_rumble_focus_sync(void) { focus_events++; }
static void plat_rumble_pause_set(int why, int on) { rumble_paused = on ? rumble_paused | 1 << why : rumble_paused & ~(1 << why); }
enum { IN_MENU_STICK = 20000 };
static int stick_held;   /* the left stick as it is when the menu opens: 1 up / down */
static int input_menu_stick(void) { return stick_held; }
static void input_suppress_scancode_until_release(int sc) { keys_off |= 1u << sc; }
static void input_suppress_pad_button_until_release(uint32_t id, int b) { *(id ? &pad2_off : &pads_off) |= 1u << b; }
static void input_handle_event(const SDL_Event *e) {
    input_events++;
    if (e->type == SDL_EVENT_KEY_UP) keys_off &= ~(1u << e->key.scancode);
    if (e->type == SDL_EVENT_GAMEPAD_BUTTON_UP) *(e->gbutton.which ? &pad2_off : &pads_off) &= ~(1u << e->gbutton.button);
    if (e->type == SDL_EVENT_KEY_DOWN) captured = 1;
    if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) captured = 2;
}
static int opened_by_pad;
static int input_menu_by_pad(void) { return opened_by_pad; }
static int title, held_off;   /* the title screen waits for a press; times all that is held was kept from the game */
static int no_core, reads_without_core;   /* the app core is given up: the menu's loop and what follows it (plat_end_frame) */
int albw_title_shown(void) { reads_without_core += no_core; return title; }
static void input_suppress_held(void) { held_off++; }
static int input_menu_button(int which, int button) { (void)which; return button; }
static void input_require_fresh_press(void) { fresh_press++; }
static void input_capture_reset(void) { captured = 0; }
static uint64_t now_ns;
uint64_t plat_ticks_ns(void) { return now_ns; }
static void pace_restart(void) {}
static int boxes, still_open;   /* boxes opened from the menu; ones still open after the last event */
static int quit_frames;         /* frames the menu went on for with the window closed */
static void pace_to(uint64_t now, int percent);

static char g_ne_text[128], g_ne_old[128];
static unsigned g_ne_max;
static int g_ne_ok, g_ne_fresh, g_ne_font, g_ne_base, g_ne_arabic_ok, g_ne_page, g_ne_open;
static UiNeLayout g_ne_layout;
static void ne_draw(int ww, int wh) { (void)ww, (void)wh; drawn++; }

/* the background pause: it ends with the focus, or (an error, still_open) with the last event */
enum { INTERP_CFG_PAUSE };
static void interp_note_cfg_event(int why) { (void)why; }
static void aud_out_set_mute(int on) { (void)on; }
static void plat_qol_bg_sync(void) { plat_rumble_pause_set(RMB_PAUSE_FOCUS, !g_qol.focused); }
static bool SDL_PushEvent(SDL_Event *e) { queue[queued++] = *e; return true; }
static bool SDL_WaitEventTimeout(SDL_Event *e, int ms) {
    (void)e, (void)ms;
    if (!queued && !g_quit_req) still_open++, g_quit_req = 1;
    return true;
}
#include "bg_pause_block.inc"

#include "ne_edit_block.inc"
#include "ne_event_block.inc"

/* after the last event the box is closed for the test (an error, still_open), or else the menu */
static void pace_to(uint64_t now, int percent) {
    (void)now, (void)percent;
    if (g_quit_req && g_menu_open && !g_ne_open) quit_frames++;
    if (queued) return;
    if (g_ne_open) still_open++, g_ne_open = 0;
    else g_menu_open = 0;
}

/* ---- the menu: one row (menu_row) in every section, "Save state" if a test does not say another; a search for "-" finds
 * none. full: the sections of full_rows, in a window of full_w x full_h, with the boxes of ui_layout.c */
enum { MI_SS_SAVE, MI_ZOOM, MI_ZOOM_PREVIEW, MI_LANG, MI_MENU_LANG, MI_BIND_BASE, MI_PLAIN = 100 };
typedef enum { IN_ACTION_COUNT = 1, IN_MENU, IN_QUIT } InAction;
enum { IN_BIND_LEN = 96 };
enum { IN_TOGGLE_ACTIONS = 1 };
#define MENU_R3_GRACE_NS 250000000ull
static int g_bind_pad, g_bind_wait, g_bind_click, g_confirm_mi = -1, g_menu_wl_valid, g_slider_drag_mi, g_scroll_drag;
static int g_slot_preview_shown, g_hover_row, g_search_on;
int g_input_hint_kind, g_menu_ensured_sec, g_menu_ensured_sel, g_zoom_preview_active, g_hover_sec;   /* set here, read by the drawing */
float g_menu_scroll_y;
static uint32_t g_confirm_pad;
static uint64_t g_menu_opened_ns, g_input_ns;
static int g_input_other;
static char g_search_q[64];
static UiWorkspaceLayout g_menu_wl;
static int g_menu_wl_items[UI_MAX_VISIBLE_ROWS];
static UiHeaderLayout g_menu_hdr;
static int menu_row, saves, found, slides, binds;
static int full, full_w, full_h, accepted;   /* accepted: the last plain row that was activated */
static int all_sliders;                      /* full: each row is a slider */
static float full_ds;
static int line, fails;
/* one row: a step leads to the language button, the next one back */
static int moved(void);
#define moves moved()
static const int full_rows[UI_SEC_COUNT][20] = {   /* 0 ends */
    { MI_PLAIN, MI_PLAIN + 1, MI_MENU_LANG, MI_LANG, MI_PLAIN + 2 },
    { MI_ZOOM, MI_ZOOM_PREVIEW, MI_PLAIN + 3 },
    { MI_PLAIN + 4 },
    { MI_PLAIN + 5, MI_PLAIN + 6, MI_PLAIN + 7, MI_BIND_BASE, MI_PLAIN + 8, MI_PLAIN + 9, MI_PLAIN + 10, MI_PLAIN + 11, MI_PLAIN + 12,
      MI_PLAIN + 13, MI_PLAIN + 14, MI_PLAIN + 15, MI_PLAIN + 16, MI_PLAIN + 17, MI_PLAIN + 18, MI_PLAIN + 19 },
    { MI_PLAIN + 20, MI_PLAIN + 21 },
    { MI_PLAIN + 22, MI_PLAIN + 23, MI_PLAIN + 24, MI_PLAIN + 25, MI_PLAIN + 26, MI_PLAIN + 27, MI_PLAIN + 28 },
};
static void menu_disarm_confirm(void) { g_confirm_mi = -1; }
static void menu_confirm_poll(void) {}   /* (the questions: menu_confirm_test.c) */
static void menu_confirm_event(const SDL_Event *e) { g_input_ns = e->common.timestamp ? e->common.timestamp : now_ns; }
static void menu_confirm_shown(bool swapped) { (void)swapped; }
static void menu_confirm_reset(void) {}
static void menu_confirm_check(uint64_t now) { (void)now; }
static void menu_update_sync(void) {}
/* 100 x 100 pixels: the menu with the row in its middle, a slider in the row's right half for MI_ZOOM */
static int menu_collect_items(int sec, int *out, int max_n);
static void menu_lang_draw(const UiMetrics *m);
static void menu_view_check(const UiMetrics *m);
static int picker_open(void);
static void full_draw(void) {
    UiMetrics m;
    static UiRowSpec specs[UI_MAX_VISIBLE_ROWS];
    int items[UI_MAX_VISIBLE_ROWS], n = menu_collect_items(g_menu_cur, items, UI_MAX_VISIBLE_ROWS);
    for (int i = 0; i < n; i++)
        g_menu_wl_items[i] = items[i], specs[i] = (UiRowSpec){ .kind = items[i] == MI_MENU_LANG ? UI_ROW_PICK : items[i] == MI_ZOOM ? UI_ROW_SLIDER : UI_ROW_ACTION, .enabled = 1, .has_slider = items[i] == MI_ZOOM };
#ifdef ALBW_ANDROID
    int touch = 1;
#else
    int touch = g_ui_touch_seen;
#endif
    ui_compute_metrics(&m, full_w, full_h, 1.0f, full_ds, 100, touch, 0, 0, 0, 0, 0);
#ifdef ALBW_ANDROID
    ui_metrics_phone(&m, full_ds);
#endif
    menu_view_check(&m);
    ui_workspace_compute(&g_menu_wl, &m, specs, n, g_menu_scroll_y, 3);
    static int sec = -1, sel;
    if (sec != g_menu_cur || sel != g_menu_sel) g_menu_scroll_y = ui_workspace_ensure_visible(&g_menu_wl, g_menu_sel, g_menu_scroll_y);
    sec = g_menu_cur, sel = g_menu_sel;
    ui_workspace_compute(&g_menu_wl, &m, specs, n, g_menu_scroll_y, 3);
    ui_header_compute(&g_menu_hdr, &g_menu_wl, ui_lang_name(menu_lang_get()), g_input_hint_kind != 2, "Controls", "Search  /", g_search_on);
    g_menu_wl_valid = 1;
    if (picker_open()) menu_lang_draw(&m);
}
static void menu_draw(int ww, int wh) {
    (void)ww, (void)wh;
    if (full) { full_draw(); return; }
    g_menu_wl = (UiWorkspaceLayout){.m = {.fb_w = 100, .fb_h = 100}, .outer = {10, 10, 80, 80}, .body_clip = {10, 10, 80, 80}, .row_count = 1};
    g_menu_wl.rows[0].active = 1;
    g_menu_wl_items[0] = menu_row;
    g_menu_wl.rows[0].row = (UiRect){20, 40, 60, 20};
    if (menu_row == MI_ZOOM) g_menu_wl.rows[0].slider_track = (UiRect){50, 40, 30, 20};
    g_menu_wl_valid = 1;
}
static uint32_t active_pad;
static uint32_t input_active_pad(char *name, size_t n) { (void)name, (void)n; return active_pad; }
static const char *menu_binding, *quit_binding;   /* what opens the menu on the keyboard */
static const char *pad_menu_binding, *pad_quit_binding;   /* ... on the active controller; NULL: it is gone */
static int input_effective_binding(uint32_t id, InAction a, char *out, size_t n) {
    const char *b = id ? (a == IN_MENU ? pad_menu_binding : pad_quit_binding) : a == IN_MENU ? menu_binding : quit_binding;
    return b ? (snprintf(out, n, "%s", b), 0) : -1;
}
static int menu_collect_items(int sec, int *out, int max_n) {
    if (g_search_on && !strcmp(g_search_q, "-")) return 0;
    if (!full) { out[0] = menu_row; return 1; }
    int n = 0;   /* a search finds four */
    if (g_search_on) out[n++] = MI_MENU_LANG, out[n++] = MI_ZOOM, out[n++] = MI_PLAIN + 9, out[n++] = MI_PLAIN + 22;
    else while (n < 20 && n < max_n && full_rows[sec][n]) out[n] = all_sliders ? MI_ZOOM : full_rows[sec][n], n++;
    return n;
}
static int menu_find_item(int mi, int *sec, int *row) {
    found++;
    *sec = *row = 0;
    if (full) for (int s = 0; s < UI_SEC_COUNT; s++) for (int i = 0; i < 20; i++) if (full_rows[s][i] == mi) { *sec = s, *row = i; return 1; }
    return !full;
}
static void menu_lang_open(int from_button);
static void bind_wait_begin(int a);
static void menu_enter_zoom_preview(void) { g_zoom_preview_active = 1, g_menu_open = 0; }
#ifdef ALBW_ANDROID
static uint32_t menu_touch_on(int mi) { (void)mi; return 0; }   /* (menu_confirm_test) */
#endif
static void menu_activate(int mi, int dir) {
    (void)dir;
    if (mi == MI_SS_SAVE) saves++, g_menu_open = 0;
    if (mi == MI_ZOOM_PREVIEW) menu_enter_zoom_preview();
    if (mi == MI_BIND_BASE) bind_wait_begin(0);
    if (mi == MI_MENU_LANG) menu_lang_open(0);
    if (mi >= MI_PLAIN) accepted = mi;
}
static void menu_accept(int mi, int dir) { menu_activate(mi, dir); }
static int zoom = 50;
static int *slider_ptr(int i, int *lo, int *hi, int *step) { *lo = 0, *hi = 100, *step = 1; return i == MI_ZOOM ? &zoom : NULL; }
static void menu_slider_set(int i, int v) { (void)i; zoom = v, slides++; }
static float uid_maxf(float a, float b) { return a > b ? a : b; }
static float uid_clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static int input_capture(char *out, size_t n, uint32_t *id) {
    int r = captured;
    captured = 0, *id = r == 2;
    snprintf(out, n, r == 2 ? "south" : "X");
    return r != 0;
}
static int input_check_binding(const char *name, int kb, InAction a, char *err, size_t n) {   /* refuses the other device's */
    (void)a, (void)err, (void)n;
    return strcmp(name, kb ? "X" : "south") ? -1 : 0;
}
static void bind_set(int a, const char *name) { (void)a, (void)name; binds++; }
int plat_text_entry(const char *initial, char *out, size_t n, unsigned max_len) {   /* (ne_open, on the thread that draws) */
    boxes++;
    ne_begin(initial, max_len, NAME_FONT_NONE);
    ne_run();
    snprintf(out, n, "%s", g_ne_text);
    return g_ne_ok;
}
/* what else menu_event calls: these events reach none of it */
static int unexpected(const char *what, ...) {
    fprintf(stderr, "name_event_test.c:%d: unexpected call in %s\n", line, what);
    fails++;
    return 0;
}
#define UNEXPECTED(...) unexpected(__func__, ##__VA_ARGS__)
#define menu_adjust UNEXPECTED
#define menu_reset_item UNEXPECTED
#define menu_exec_confirm UNEXPECTED
#define menu_wheel_scroll UNEXPECTED
#define input_active_pad_left UNEXPECTED
#define input_toggle_actions UNEXPECTED
#define input_set_toggle_actions UNEXPECTED
#define input_toggle_reset UNEXPECTED
#define input_save UNEXPECTED
#define ui_osd_toast UNEXPECTED
#define plat_layout_event UNEXPECTED
#define plat_single_screen_flip UNEXPECTED
/* the menu's language: the setting goes to a layout.cfg, the letters of one language can fail to load */
static char g_menu_note[UI_NOTE_BYTES], g_menu_note_live[UI_NOTE_BYTES];
static int g_osd_count, no_letters, notes;
static __attribute__((format(printf, 1, 2))) void menu_set_note(const char *fmt, ...) {
    if (!full) UNEXPECTED();
    snprintf(g_menu_note, sizeof g_menu_note, "%s", fmt);
    notes++;
}
static int letters(int atlas) { return !(no_letters && atlas == (no_letters == ML_ZH ? UI_ATLAS_ZH : UI_ATLAS_AR)); }
static int ui_lang_use(int lang) {
    menu_lang_set(lang == no_letters ? ML_EN : lang);
    ui_text_set_rtl(menu_lang_get() == ML_AR);
    return menu_lang_get();
}
static char cfg_file[80];
static const char *system_language = "de_DE";
static int plat_system_languages(char out[][24], int max) { (void)max; snprintf(out[0], 24, "%s", system_language); return 1; }
static struct { char auto_name[UI_VALUE_BYTES], zh[40]; int tick, sel, foot; } shown;   /* the picker as drawn last */
static void ui_draw_lang_picker(const UiLangPicker *p, const UiMetrics *m, const char *const names[ML_COUNT], int tick, int sel,
                                const char *ok, const char *cancel) {
    (void)m;
    snprintf(shown.auto_name, sizeof shown.auto_name, "%s", names[ML_AUTO]);
    snprintf(shown.zh, sizeof shown.zh, "%s", names[ML_ZH]);
    shown.tick = tick, shown.sel = sel, shown.foot = p->ok.w > 0.0f && ok && cancel;
}
typedef struct { const char *confirm, *cancel, *reset, *alt; } InputMenuLabels;
static void input_menu_labels(uint32_t id, InputMenuLabels *l) { (void)id; *l = (InputMenuLabels){"Cross", "Circle", "Square", "Triangle"}; }
#include "menu_lang_block.inc"
static const char *bind_action_label(int a) { (void)a; UNEXPECTED(); return ""; }
static const char *input_last_error(void) { UNEXPECTED(); return ""; }
static void menu_search_open(int on);
static void menu_search_jump(int mi);
static void menu_search_pad(void);
#include "menu_event_block.inc"
static int moved(void) { return g_menu_lang_focus; }
static int picker_open(void) { return g_lang_pick; }
#ifdef ALBW_ANDROID
#include "vpad.c"
#endif

#define ACUTE "\xCC\x81"   /* U+0301 */
#define KEY(k) {.type = SDL_EVENT_KEY_DOWN, .key = {.key = SDLK_##k, .scancode = SDLK_##k}}
#define REPEAT(k) {.type = SDL_EVENT_KEY_DOWN, .key = {.key = SDLK_##k, .scancode = SDLK_##k, .repeat = true}}
#define KEY_UP(k) {.type = SDL_EVENT_KEY_UP, .key = {.key = SDLK_##k, .scancode = SDLK_##k}}
#define TEXT(s) {.type = SDL_EVENT_TEXT_INPUT, .text = {s}}
#define PAD(b) {.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN, .gbutton = {0, SDL_GAMEPAD_BUTTON_##b}}
#define PAD2(b) {.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN, .gbutton = {1, SDL_GAMEPAD_BUTTON_##b}}
#define PAD_UP(b) {.type = SDL_EVENT_GAMEPAD_BUTTON_UP, .gbutton = {0, SDL_GAMEPAD_BUTTON_##b}}
#define STICK(v) {.type = SDL_EVENT_GAMEPAD_AXIS_MOTION, .gaxis = {SDL_GAMEPAD_AXIS_LEFTY, v}}
#define NEXT_FRAME {.type = FRAME_END}

/* the box over these events; then its answer, and how many events it left (those of a later poll) */
static void box(const SDL_Event *e, int n, int ok, const char *want, int left) {
    memcpy(queue, e, (size_t)n * sizeof *e);
    queued = n;
    fresh_press = g_quit_req = g_ne_ok = still_open = qol_events = input_events = geom_events = 0;
    ne_begin("Link", 10, NAME_FONT_STOCK);
    ne_run();
    if (g_ne_ok != ok || strcmp(g_ne_text, want) || queued != left || still_open) {
        fprintf(stderr, "name_event_test.c:%d: result %d (want %d), \"%s\" (want \"%s\"), %d event(s) left (want %d)%s\n",
                line, g_ne_ok, ok, g_ne_text, want, queued, left, still_open ? ", box still open" : "");
        fails++;
    }
    assert(!text_input && !rumble_paused && fresh_press == 1);
}
/* the Esc menu over these events, its one row selected; then the saves asked for, the boxes opened, the search */
static void menu(const SDL_Event *e, int n, int want_saves, int want_boxes, const char *query) {
    memcpy(queue, e, (size_t)n * sizeof *e);
    queued = n;
    g_quit_req = g_menu_sel = g_search_on = still_open = saves = boxes = found = quit_frames = 0;
    g_zoom_preview_active = slides = binds = qol_events = input_events = geom_events = focus_events = 0;
    keys_off = pads_off = pad2_off = fresh_press = 0;
    g_search_q[0] = 0;
    g_menu_open = 1;
    menu_run();
    if (saves != want_saves || boxes != want_boxes || strcmp(g_search_q, query) || queued || found || still_open || quit_frames) {
        fprintf(stderr, "name_event_test.c:%d: %d save(s) (want %d), %d box(es) (want %d), search \"%s\" (want \"%s\")%s%s%s\n",
                line, saves, want_saves, boxes, want_boxes, g_search_q, query, found ? ", jumped to a result" : "",
                still_open ? ", box still open" : "", quit_frames ? ", the menu went on after the window closed" : "");
        fails++;
    }
    assert(!rumble_paused && fresh_press == 1 + boxes);
}
/* the background pause over these events; then how many it kept for the game's next poll (taken here) */
static void bg_pause(const SDL_Event *e, int n, int want_kept) {
    memcpy(queue, e, (size_t)n * sizeof *e);
    queued = n;
    g_quit_req = still_open = input_events = g_qol.focused = 0;
    g_layout_cfg.bg_pause = 1;
    qol_bg_pause_wait();
    if (queued != want_kept || still_open) {
        fprintf(stderr, "name_event_test.c:%d: %d event(s) kept (want %d)%s\n", line, queued, want_kept, still_open ? ", still paused" : "");
        fails++;
    }
    queued = g_layout_cfg.bg_pause = rumble_paused = 0, g_qol.focused = 1;
}
#define EVENTS(...) (const SDL_Event[]){__VA_ARGS__}, (int)(sizeof((const SDL_Event[]){__VA_ARGS__}) / sizeof(SDL_Event))
#define CHECK(x) do { if (!(x)) fprintf(stderr, "name_event_test.c:%d: not so: %s\n", __LINE__, #x), fails++; } while (0)
#define BOX line = __LINE__, box
#define MENU line = __LINE__, menu
#define BG_PAUSE line = __LINE__, bg_pause
#define FOCUS {.type = SDL_EVENT_WINDOW_FOCUS_GAINED}
#define CLOSE {.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED}
#define FINGER(fx, fy) {.type = SDL_EVENT_FINGER_DOWN, .tfinger = {.x = fx, .y = fy}}
#define CLICK(cx, cy) {.type = SDL_EVENT_MOUSE_BUTTON_DOWN, .button = {.button = SDL_BUTTON_LEFT, .windowID = 1, .x = cx, .y = cy}}
#define MOUSE(b, cx, cy) {.type = SDL_EVENT_MOUSE_BUTTON_DOWN, .button = {.button = b, .windowID = 1, .x = cx, .y = cy}}
#define MOUSE_UP(b, cx, cy) {.type = SDL_EVENT_MOUSE_BUTTON_UP, .button = {.button = b, .windowID = 1, .x = cx, .y = cy}}
#define DRAG(cx, cy) {.type = SDL_EVENT_MOUSE_MOTION, .motion = {.windowID = 1, .state = SDL_BUTTON_LMASK, .x = cx, .y = cy}}
#define FINGER_EV(what, id, fx, fy) {.type = SDL_EVENT_FINGER_##what, .tfinger = {.fingerID = id, .x = fx, .y = fy}}
#define ONE(k) (1u << (k))

#ifdef ALBW_ANDROID
/* fingers in the game (vpad_event, as plat_poll does), then the box or the menu over e; n_held: the fingers still held
 * in the game after it, keys / pad / pen: what they hold */
static void game(const SDL_Event *e, int n) {
    for (int i = 0; i < n; i++) CHECK(vpad_event(&e[i]) == 1);
}
static void held(int n_held, uint32_t keys, int pad, int pen) {
    int16_t sx = 0, sy = 0;
    int tx, ty, p = vpad_stick(&sx, &sy) ? (sx > 0 ? 1 : -1) : 0, t = vpad_touch(&tx, &ty);
    if (vp_nf != n_held || vpad_keys() != keys || p != pad || t != pen) {
        fprintf(stderr, "name_event_test.c:%d: in the game after it %d finger(s) (want %d), keys %#x (want %#x), circle pad %d (want %d), stylus %d (want %d)\n",
                line, vp_nf, n_held, vpad_keys(), keys, p, pad, t, pen);
        fails++;
    }
    vp_nf = 0;
}
#define GAME line = __LINE__, game
#define HELD line = __LINE__, held

static void test_held_fingers(void) {
    layout_defaults(&g_layout_cfg);
    g_layout_cfg.touch_controls = LAYOUT_TOUCH_ON;
    t_ww = 1920, t_wh = 1080;
    plat_layout_update();
    float ax = 0, ay = 0, bx = 0, by = 0;   /* A, B, the circle pad's right and left, the bottom screen */
    for (int i = 0; i < vp_nbtn; i++) {
        if (vp_btn[i].key == KEY_A) ax = vp_btn[i].x / t_ww, ay = vp_btn[i].y / t_wh;
        if (vp_btn[i].key == KEY_B) bx = vp_btn[i].x / t_ww, by = vp_btn[i].y / t_wh;
    }
    float px = (vp_px + vp_pr * 0.8f) / t_ww, lx = (vp_px - vp_pr * 0.8f) / t_ww, py = vp_py / t_wh;
    const LayoutRect *b = &g_layout.r[SCREEN_BOTTOM];
    float tx = (b->x + b->w / 2.0f) / t_ww, ty = (b->y + b->h / 2.0f) / t_wh;
    const SDL_Event down[] = {FINGER_EV(DOWN, 1, px, py), FINGER_EV(DOWN, 2, ax, ay), FINGER_EV(DOWN, 3, tx, ty)};
#define DOWN3 GAME(down, 3)
#define UP3 FINGER_EV(UP, 1, px, py), FINGER_EV(UP, 2, ax, ay), FINGER_EV(CANCELED, 3, tx, ty)
    DOWN3;
    HELD(3, KEY_A, 1, 1);

    /* lifted while the menu, the name box, or the search's box over the menu is open; also after what closed it */
    DOWN3;
    MENU(EVENTS(NEXT_FRAME, UP3, NEXT_FRAME, KEY(ESCAPE)), 0, 0, "");
    HELD(0, 0, 0, 0);
    DOWN3;
    MENU(EVENTS(NEXT_FRAME, KEY(AC_BACK), UP3), 0, 0, "");
    HELD(0, 0, 0, 0);
    DOWN3;
    BOX(EVENTS(TEXT("a"), UP3, NEXT_FRAME, KEY(RETURN)), 1, "a", 0);
    HELD(0, 0, 0, 0);
    DOWN3;
    BOX(EVENTS(TEXT("a"), KEY(RETURN), UP3), 1, "a", 0);
    HELD(0, 0, 0, 0);
    DOWN3;
    MENU(EVENTS(PAD(BACK), NEXT_FRAME, UP3, KEY(ESCAPE), NEXT_FRAME, KEY(ESCAPE)), 0, 1, "");
    HELD(0, 0, 0, 0);
    /* while a key binding waits */
    menu_row = MI_BIND_BASE;
    DOWN3;
    MENU(EVENTS(KEY(RETURN), NEXT_FRAME, UP3, KEY(ESCAPE), KEY(ESCAPE)), 0, 0, "");
    HELD(0, 0, 0, 0);
    menu_row = MI_SS_SAVE;
    /* lifted during a background pause, also in the poll that ends it; moved there; put down there: not the game's */
    DOWN3;
    BG_PAUSE(EVENTS(NEXT_FRAME, UP3, NEXT_FRAME, FOCUS), 1);
    HELD(0, 0, 0, 0);
    DOWN3;
    BG_PAUSE(EVENTS(FOCUS, UP3), 1);
    HELD(0, 0, 0, 0);
    DOWN3;
    BG_PAUSE(EVENTS(FINGER_EV(MOTION, 1, lx, py), FINGER_EV(UP, 3, tx, ty), NEXT_FRAME, FOCUS), 1);
    HELD(2, KEY_A, -1, 0);
    BG_PAUSE(EVENTS(FINGER_EV(DOWN, 1, px, py), FINGER_EV(MOTION, 1, lx, py), FOCUS), 1);
    GAME(EVENTS(FINGER_EV(MOTION, 1, px, py)));
    HELD(0, 0, 0, 0);

    /* a tap on the bottom screen opens the box: the same finger number then types and answers */
    GAME(&down[2], 1);
    BOX(EVENTS(TEXT("a"), FINGER_EV(UP, 3, tx, ty), NEXT_FRAME, FINGER_EV(DOWN, 3, 0.75f, 0.75f)), 1, "a", 0);
    GAME(EVENTS(FINGER_EV(MOTION, 3, tx, ty)));
    HELD(0, 0, 0, 0);

    /* still held: still held in the game, where it is now */
    DOWN3;
    MENU(EVENTS(NEXT_FRAME, KEY(ESCAPE)), 0, 0, "");
    HELD(3, KEY_A, 1, 1);
    DOWN3;
    BOX(EVENTS(FINGER_EV(MOTION, 1, lx, py), FINGER_EV(MOTION, 2, bx, by), KEY(RETURN)), 1, "Link", 0);
    HELD(3, KEY_B, -1, 1);
    DOWN3;
    MENU(EVENTS(NEXT_FRAME, FINGER_EV(MOTION, 1, lx, py), FINGER_EV(MOTION, 2, bx, by), KEY(ESCAPE)), 0, 0, "");
    GAME(EVENTS(FINGER_EV(UP, 2, bx, by)));
    HELD(2, 0, -1, 1);

    /* a finger that goes down over the menu or the box is theirs: nothing in the game, also when lifted there */
    MENU(EVENTS(NEXT_FRAME, FINGER_EV(DOWN, 1, px, py), FINGER_EV(MOTION, 1, lx, py), KEY(ESCAPE)), 0, 0, "");
    GAME(EVENTS(FINGER_EV(MOTION, 1, px, py)));
    HELD(0, 0, 0, 0);
    BOX(EVENTS(FINGER_EV(DOWN, 1, px, py), FINGER_EV(DOWN, 2, ax, ay)), 0, "Link", 0);   /* (the first on Cancel) */
    GAME(EVENTS(FINGER_EV(MOTION, 1, px, py), FINGER_EV(UP, 1, px, py), FINGER_EV(UP, 2, ax, ay)));
    HELD(0, 0, 0, 0);

    /* the menu's own finger, lifted while the search's box is up: the next finger is taken, and drags nothing */
    MENU(EVENTS(NEXT_FRAME, FINGER_EV(DOWN, 1, 0.5f, 0.5f), PAD(BACK), NEXT_FRAME, FINGER_EV(UP, 1, 0.5f, 0.5f), KEY(ESCAPE),
                NEXT_FRAME, FINGER_EV(DOWN, 2, 0.5f, 0.5f), FINGER_EV(UP, 2, 0.5f, 0.5f)), 1, 1, "");
    menu_row = MI_ZOOM;
    MENU(EVENTS(NEXT_FRAME, FINGER_EV(DOWN, 1, 0.55f, 0.5f), FINGER_EV(MOTION, 1, 0.65f, 0.5f), PAD(BACK), NEXT_FRAME, FINGER_EV(UP, 1, 0.65f, 0.5f), KEY(ESCAPE),
                NEXT_FRAME, FINGER_EV(DOWN, 1, 0.3f, 0.5f), FINGER_EV(MOTION, 1, 0.31f, 0.5f), KEY(ESCAPE)), 0, 1, "");
    CHECK(slides == 1);
    menu_row = MI_SS_SAVE;
}
#endif

/* a key binding's wait ends without the target device; the Down after it moves in the menu: the wait is over, the menu
 * still open, its row not pressed again */
static void bind_target(int pad) {
#ifdef ALBW_ANDROID
    t_pads = pad;   /* the target as the menu opens: a controller that is there */
#else
    g_bind_pad = pad;
#endif
}
static void test_bind_wait_ends(void) {
    menu_row = MI_BIND_BASE, g_menu_cur = UI_SEC_CONTROLS;
    /* the mouse alone, for either target: any button, on the row or beside the menu; the click that began it does not */
    const SDL_Event press[2] = {KEY(T), PAD(NORTH)};
    for (int pad = 0; pad < 2; pad++) {
        bind_target(pad);
        for (int b = SDL_BUTTON_LEFT; b <= SDL_BUTTON_X2; b++)
            for (int at = 5; at <= 50; at += 45) {
                MENU(EVENTS(NEXT_FRAME, CLICK(50, 50), MOUSE_UP(SDL_BUTTON_LEFT, 50, 50), NEXT_FRAME, MOUSE(b, at, at),
                            MOUSE_UP(b, at, at), KEY(DOWN)), 0, 0, "");
                CHECK(!binds && moves == 1);
            }
        MENU(EVENTS(NEXT_FRAME, CLICK(50, 50), NEXT_FRAME, MOUSE_UP(SDL_BUTTON_LEFT, 50, 50), press[pad]), 0, 0, "");
        CHECK(binds == 1);
    }
    /* a click is one button's: the release of another, held since before the wait, does not end it (the
     * touchpad button again) */
    bind_target(1);
    MENU(EVENTS(NEXT_FRAME, MOUSE(SDL_BUTTON_MIDDLE, 5, 5), PAD(SOUTH), NEXT_FRAME, CLICK(50, 50),
                MOUSE_UP(SDL_BUTTON_MIDDLE, 5, 5), PAD(NORTH), PAD(DPAD_DOWN)), 0, 0, "");
    CHECK(binds == 1 && moves == 1);
    bind_target(0);
    /* one that began in an earlier wait (Escape ended it; on Android Back, and a tap on the row begins the next) */
#ifdef ALBW_ANDROID
    MENU(EVENTS(NEXT_FRAME, KEY(RETURN), MOUSE(SDL_BUTTON_RIGHT, 50, 50), KEY(AC_BACK), FINGER_EV(DOWN, 1, 0.5f, 0.5f),
                FINGER_EV(UP, 1, 0.5f, 0.5f), MOUSE_UP(SDL_BUTTON_RIGHT, 50, 50), KEY(T)), 0, 0, "");
    CHECK(binds == 1);
#endif
    MENU(EVENTS(NEXT_FRAME, KEY(RETURN), MOUSE(SDL_BUTTON_RIGHT, 50, 50), KEY(ESCAPE), KEY(RETURN),
                MOUSE_UP(SDL_BUTTON_RIGHT, 50, 50), KEY(T)), 0, 0, "");
    CHECK(binds == 1);
    /* a PlayStation controller's touchpad button on Linux: the same press is a mouse click too, and that comes first */
    bind_target(1);
    MENU(EVENTS(PAD(SOUTH), NEXT_FRAME, CLICK(50, 50), PAD(NORTH), NEXT_FRAME, MOUSE_UP(SDL_BUTTON_LEFT, 50, 50), PAD(DPAD_DOWN)), 0, 0, "");
    CHECK(binds == 1 && moves == 1);
    /* a controller target: every button is bound, the one that cancels elsewhere too */
    for (int b = SDL_GAMEPAD_BUTTON_SOUTH; b <= SDL_GAMEPAD_BUTTON_RIGHT_STICK; b++) {
        MENU(EVENTS(PAD(SOUTH), NEXT_FRAME, {.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN, .gbutton = {0, b}}, PAD(DPAD_DOWN)), 0, 0, "");
        CHECK(binds == 1 && moves == 1);
    }
    /* a keyboard target: the controller's cancel button ends it, no other (Android binds any of them instead) */
    bind_target(0);
#ifndef ALBW_ANDROID
    MENU(EVENTS(PAD(SOUTH), NEXT_FRAME, PAD(EAST), PAD_UP(EAST), PAD(DPAD_DOWN)), 0, 0, "");
    CHECK(!binds && moves == 1);
    MENU(EVENTS(PAD(SOUTH), NEXT_FRAME, PAD(DPAD_DOWN), PAD(SOUTH), PAD(START), KEY(T), PAD(DPAD_DOWN)), 0, 0, "");
    CHECK(binds == 1 && moves == 1);
#else
    MENU(EVENTS(KEY(RETURN), NEXT_FRAME, PAD(EAST)), 0, 0, "");
    CHECK(binds == 1);
#endif
    bind_target(0);
}

/* ---- the menu's own language (SPEC-menu-language 4): one event at a time on the menu of six sections, drawn after each */
static void ev(SDL_Event e) {
    menu_event(&e);
    if (g_menu_open) menu_draw(0, 0);
}
static void evs(const SDL_Event *e, int n) { for (int i = 0; i < n; i++) ev(e[i]); }
#define EV(...) evs(EVENTS(__VA_ARGS__))
static SDL_Event click(UiRect r) { return (SDL_Event)CLICK(r.x + r.w / 2, r.y + r.h / 2); }
static SDL_Event hover(UiRect r) {
    return (SDL_Event){.type = SDL_EVENT_MOUSE_MOTION, .motion = {.windowID = 1, .x = r.x + r.w / 2, .y = r.y + r.h / 2}};
}
static void later(void) { now_ns += 1000000000ull; }   /* no double click */
static UiRect beside(void) { return (UiRect){g_lang_box.panel.x - 8, g_lang_box.panel.y, 4, 4}; }
static int language_in_file(void) { LayoutConfig c; return layout_load(&c, NULL) ? -1 : c.menu_language; }

static void view(int w, int h, float ds) { full_w = w, full_h = h, full_ds = ds; }
/* the menu in the language of a setting, opened at a row */
static void open_menu(int setting, int sec, int sel) {
    later();
    g_menu_lang_env = -1, g_layout_cfg.menu_language = setting;
    layout_save(&g_layout_cfg, NULL);
    menu_lang_apply(menu_lang_resolved(setting));
    g_menu_open = full = 1;
    g_menu_cur = sec, g_menu_sel = sel, g_menu_scroll_y = 0;
    g_search_on = g_quit_req = notes = accepted = found = slides = binds = saves = boxes = 0;
    keys_off = pads_off = pad2_off = 0;
    g_search_q[0] = 0;
    g_bind_wait = -1, g_slider_drag_mi = -1, g_confirm_mi = -1;
    g_input_hint_kind = 0;
    menu_run_begin();
    menu_draw(0, 0);
}
static void state(int focus, int picker, int setting) {
    if (g_menu_lang_focus == focus && g_lang_pick == picker && g_layout_cfg.menu_language == setting && language_in_file() == setting && g_menu_open)
        return;
    fprintf(stderr, "name_event_test.c:%d: focus %d (want %d), picker %d (want %d), setting %d, in the file %d (want %d)%s\n", line, g_menu_lang_focus,
            focus, g_lang_pick, picker, g_layout_cfg.menu_language, language_in_file(), setting, g_menu_open ? "" : ", the menu closed");
    fails++;
}
#define STATE line = __LINE__, state
#define ON_BUTTON 1
#define ON_ROW 0

static void test_way_to_the_button(void) {
    /* from any section and row: change the section, then Up; that opens the picker with one press more */
    const SDL_Event change[] = { KEY(TAB), {.type = SDL_EVENT_KEY_DOWN, .key = {.key = SDLK_TAB, .mod = SDL_KMOD_SHIFT}}, PAD(LEFT_SHOULDER), PAD(RIGHT_SHOULDER) };
    const SDL_Event up[] = { KEY(UP), PAD(DPAD_UP) }, accept[] = { KEY(RETURN), KEY(KP_ENTER), KEY(SPACE), PAD(SOUTH) };
    for (int sec = 0; sec < UI_SEC_COUNT; sec++)
        for (int c = 0; c < 4; c++)
            for (int a = 0; a < 4; a++)
                for (int search = 0; search < 3; search++) {   /* also from a search with results, and without */
                    open_menu(ML_AR, sec, sec == UI_SEC_CONTROLS ? 7 : 0);
                    if (search) EV(KEY(SLASH), TEXT(search == 1 ? "v" : "-"), KEY(DOWN));
                    ev(change[c]);
                    CHECK(!g_search_on && g_menu_sel == 0 && !g_menu_lang_focus);
                    ev(up[a == 3]);
                    STATE(ON_BUTTON, 0, ML_AR);
                    ev(accept[a]);
                    STATE(ON_BUTTON, 1, ML_AR);
                    CHECK(g_lang_sel == ML_AR && !accepted && !found);
                }
    /* one stop between the last row and the first, both ways; the page keys pass it by */
    open_menu(ML_EN, 0, 0);
    EV(KEY(UP));
    STATE(ON_BUTTON, 0, ML_EN);
    EV(KEY(UP));
    CHECK(!g_menu_lang_focus && g_menu_sel == 4);
    EV(KEY(UP), KEY(DOWN));
    CHECK(!g_menu_lang_focus && g_menu_sel == 4);
    EV(KEY(DOWN));
    STATE(ON_BUTTON, 0, ML_EN);
    EV(KEY(DOWN));
    CHECK(!g_menu_lang_focus && g_menu_sel == 0);
    EV(KEY(PAGEUP));
    CHECK(!g_menu_lang_focus && g_menu_sel == 0);   /* five rows */
    EV(KEY(DOWN), KEY(PAGEDOWN));
    CHECK(!g_menu_lang_focus && g_menu_sel == 1);
    /* the stick: one step until it is let go */
    open_menu(ML_EN, 1, 0);
    EV(STICK(-30000), STICK(-31000));
    STATE(ON_BUTTON, 0, ML_EN);
    EV(STICK(0), STICK(-30000), STICK(0));
    CHECK(!g_menu_lang_focus && g_menu_sel == 2);
    /* a search that finds nothing: Up and Down reach it, and stay; typing goes on in the query */
    open_menu(ML_EN, 2, 0);
    EV(KEY(SLASH), TEXT("-"), KEY(UP));
    STATE(ON_BUTTON, 0, ML_EN);
    EV(KEY(UP), KEY(DOWN));
    STATE(ON_BUTTON, 0, ML_EN);
    EV(KEY(BACKSPACE), TEXT("v"));
    CHECK(g_search_on && !strcmp(g_search_q, "v") && !g_menu_lang_focus);
    EV(KEY(UP), TEXT("w"));
    CHECK(!strcmp(g_search_q, "vw") && !g_menu_lang_focus);
    EV(KEY(ESCAPE), KEY(UP), KEY(TAB));   /* a change of the section: a row */
    CHECK(!g_menu_lang_focus && g_menu_cur == 3);
    /* what works on a row does nothing on the button: the setting, the row and the menu stay (UNEXPECTED: menu_adjust ...) */
    open_menu(ML_EN, 1, 0);
    EV(KEY(UP), KEY(LEFT), KEY(RIGHT), KEY(BACKSPACE), KEY(DELETE), KEY(T), KEY(P), KEY(PLUS), KEY(EQUALS), KEY(KP_PLUS), KEY(MINUS),
       KEY(KP_MINUS), KEY(PAGEUP), KEY(PAGEDOWN), KEY(F5), KEY(F9), KEY(F10), PAD(DPAD_LEFT), PAD(DPAD_RIGHT), PAD(WEST), PAD(NORTH),
       {.type = SDL_EVENT_GAMEPAD_AXIS_MOTION, .gaxis = {SDL_GAMEPAD_AXIS_LEFTX, 30000}},
       {.type = SDL_EVENT_GAMEPAD_AXIS_MOTION, .gaxis = {SDL_GAMEPAD_AXIS_LEFTX, 0}});
    later();
    EV(PAD(RIGHT_STICK), {.type = SDL_EVENT_KEY_DOWN, .key = {.key = SDLK_RETURN, .repeat = true}});
    STATE(ON_BUTTON, 0, ML_EN);
    CHECK(!g_zoom_preview_active && g_menu_sel == 0);
    open_menu(ML_EN, UI_SEC_CONTROLS, 3);   /* hold-to-toggle neither, with a binding's row as the last one */
    later();
    g_menu_lang_focus = 1;
    EV(PAD(RIGHT_STICK), KEY(T));
    STATE(ON_BUTTON, 0, ML_EN);
    open_menu(ML_EN, 1, 0);
    EV(KEY(UP));
    /* the mouse over it: lit, no focus; over a row: the row */
    ev(hover(g_menu_hdr.lang));
    CHECK(g_hover_lang && g_menu_lang_focus);
    ev(hover(g_menu_wl.rows[2].label));
    CHECK(!g_hover_lang && !g_menu_lang_focus && g_menu_sel == 2);
    ev(hover(g_menu_hdr.lang));
    CHECK(g_hover_lang && !g_menu_lang_focus && g_menu_sel == 2);
    /* opening the menu again: a row */
    EV(KEY(UP), KEY(UP), KEY(UP));
    STATE(ON_BUTTON, 0, ML_EN);
    EV(KEY(ESCAPE));
    CHECK(!g_menu_open);
    menu_run_begin();
    CHECK(!g_menu_lang_focus);
}

static void test_picker(void) {
    /* every way to close it: nothing changes, the focus is where it was; the menu is open, and closes with one press more */
    const SDL_Event close[] = { KEY(ESCAPE), KEY(AC_BACK), PAD(EAST), PAD(START), PAD(BACK), PAD(LEFT_STICK) };
    for (int k = 0; k < 8; k++)
        for (int row = 0; row < 2; row++) {
            open_menu(ML_ZH, 0, 2);
            if (row) EV(KEY(RETURN));
            else EV(KEY(TAB), KEY(UP), KEY(RETURN));
            STATE(!row, 1, ML_ZH);
            CHECK(g_lang_sel == ML_ZH && shown.tick == ML_ZH);
            EV(KEY(DOWN), KEY(DOWN));
            CHECK(shown.sel == ML_EN && shown.tick == ML_ZH);
            later();
            if (k < 6) ev(close[k]);
            else ev(click(k == 6 ? g_lang_box.close : beside()));
            STATE(!row, 0, ML_ZH);
            CHECK(menu_lang_get() == ML_ZH && (!row || g_menu_sel == 2) && !boxes && !pads_off);
            EV(KEY(ESCAPE));
            CHECK(!g_menu_open);
        }
    /* a choice by keys, controller and mouse: at once, saved, back where it was opened; a wrong one is put right by the same */
    for (int row = 0; row < 2; row++) {
        open_menu(ML_AUTO, 0, 2);
        CHECK(menu_lang_get() == ML_DE);
        if (row) EV(KEY(RETURN));
        else EV(PAD(RIGHT_SHOULDER), PAD(DPAD_UP), PAD(SOUTH));
        CHECK(!strcmp(shown.auto_name, "Auto: Deutsch") || !strcmp(shown.auto_name, "Automatisch: Deutsch"));
        CHECK(shown.tick == ML_AUTO && shown.sel == ML_AUTO && shown.foot);
        EV(PAD(DPAD_UP), PAD(DPAD_UP), PAD(DPAD_UP), PAD(SOUTH));   /* round the end: Chinese, Portuguese, Arabic */
        STATE(!row, 0, ML_AR);
        CHECK(menu_lang_get() == ML_AR && ui_text_rtl() && !g_osd_count);
        EV(KEY(RETURN), KEY(DOWN), KEY(DOWN), KEY(SPACE));
        STATE(!row, 0, ML_ZH);
        CHECK(menu_lang_get() == ML_ZH && !ui_text_rtl());
        EV(KEY(RETURN));
        later();
        ev(hover(g_lang_box.entry[ML_ES]));
        CHECK(shown.sel == ML_ES && shown.tick == ML_ZH);
        ev(hover(g_lang_box.line));
        CHECK(shown.sel == ML_ES);
        ev(click(g_lang_box.line));   /* between two entries */
        STATE(!row, 1, ML_ZH);
        ev((SDL_Event)MOUSE(SDL_BUTTON_RIGHT, g_lang_box.entry[ML_ES].x + 9, g_lang_box.entry[ML_ES].y + 9));
        STATE(!row, 1, ML_ZH);
        ev(click(g_lang_box.entry[ML_ES]));
        STATE(!row, 0, ML_ES);
        EV(KEY(RETURN), STICK(-30000), STICK(0), PAD(SOUTH));
        STATE(!row, 0, ML_IT);
        EV(KEY(RETURN), KEY(UP), KEY(UP), KEY(UP), KEY(UP), KEY(RETURN));
        STATE(!row, 0, ML_AUTO);
        CHECK(menu_lang_get() == ML_DE && !accepted && !notes);
    }
    /* the mouse alone: the button, then an entry; the second click of a double click does nothing in what came under it */
    open_menu(ML_AR, UI_SEC_CONTROLS, 0);
    ev(click(g_menu_hdr.lang));
    STATE(ON_BUTTON, 1, ML_AR);
    now_ns += 100000000ull;
    ev(click(beside()));   /* the second click on the button: beside the picker */
    STATE(ON_BUTTON, 1, ML_AR);
    later();
    int lang = ML_EN;   /* an entry over a row */
    while (lang < ML_ZH && ui_workspace_hit(&g_menu_wl, g_lang_box.entry[lang].x + 200, g_lang_box.entry[lang].y + 9).kind != UI_HIT_ROW) lang++;
    UiRect on = {g_lang_box.entry[lang].x + 199, g_lang_box.entry[lang].y + 8, 2, 2};
    ev(click(on));
    STATE(ON_BUTTON, 0, lang);
    now_ns += 100000000ull;
    ev(click(on));   /* on a row of the menu now */
    STATE(ON_BUTTON, 0, lang);
    CHECK(!accepted && !saves);
    later();
    ev(click(on));   /* a click of its own */
    CHECK((accepted || g_bind_wait >= 0) && !g_menu_lang_focus);
    open_menu(ML_EN, 0, 0);
    ev(click(g_menu_wl.rows[2].label));   /* the row in File */
    STATE(ON_ROW, 1, ML_EN);
    CHECK(g_menu_sel == 2);
    /* two columns where the window is low: the entry beside it, nothing on Auto or towards the edges */
    view(640, 400, 1);
    open_menu(ML_FR, 1, 0);
    EV(KEY(UP), KEY(RETURN));
    CHECK(g_lang_box.cols == 2);
    EV(KEY(LEFT));
    CHECK(shown.sel == ML_FR);
    EV(KEY(RIGHT), PAD(DPAD_RIGHT));
    CHECK(shown.sel == ML_AR);
    EV({.type = SDL_EVENT_GAMEPAD_AXIS_MOTION, .gaxis = {SDL_GAMEPAD_AXIS_LEFTX, -30000}},
       {.type = SDL_EVENT_GAMEPAD_AXIS_MOTION, .gaxis = {SDL_GAMEPAD_AXIS_LEFTX, 0}});
    CHECK(shown.sel == ML_FR);
    EV(KEY(UP), KEY(UP), KEY(RIGHT), KEY(LEFT));
    CHECK(shown.sel == ML_AUTO);
    view(1280, 720, 1);
    /* all else is swallowed: the query, the rows, the sections, the wheel stay as they are */
    open_menu(ML_EN, 1, 1);
    EV(KEY(SLASH), TEXT("v"), KEY(UP), KEY(SPACE), TEXT(" "), KEY(TAB), KEY(SLASH), TEXT("x"), KEY(BACKSPACE), KEY(DELETE), KEY(F5), KEY(F9),
       KEY(PAGEDOWN), KEY(T), KEY(P), PAD(LEFT_SHOULDER), PAD(WEST), PAD(NORTH), PAD(RIGHT_STICK),
       {.type = SDL_EVENT_MOUSE_WHEEL, .wheel = {.windowID = 1, .y = -1}});
    STATE(ON_BUTTON, 1, ML_EN);
    CHECK(g_search_on && !strcmp(g_search_q, "v") && g_menu_cur == 1 && !g_menu_scroll_y);
    EV(KEY(ESCAPE));   /* back to the query */
    CHECK(g_search_on && !strcmp(g_search_q, "v") && g_menu_lang_focus);
    EV(KEY(RETURN), KEY(DOWN), KEY(RETURN));   /* a choice ends it */
    STATE(ON_BUTTON, 0, ML_FR);
    CHECK(!g_search_on && !text_input && !found);
    /* Enter held since it opened the list chooses nothing in it; the arrows repeat */
    EV(KEY(RETURN), REPEAT(RETURN), REPEAT(SPACE), REPEAT(ESCAPE));
    STATE(ON_BUTTON, 1, ML_FR);
    EV(KEY(DOWN), REPEAT(DOWN));
    CHECK(shown.sel == ML_IT);
    EV(KEY(ESCAPE));
    /* a controller's events reach input.c in the list as well: which one is active, its stick */
    EV(KEY(RETURN));
    input_events = 0;
    EV(PAD(DPAD_DOWN), PAD(LEFT_SHOULDER), STICK(-30000), STICK(0));
    CHECK(input_events == 4 && g_input_hint_kind == 1);
    EV(PAD(EAST));
    /* a row lit by the mouse is not lit behind the list */
    ev(hover(g_menu_wl.rows[1].label));
    CHECK(g_hover_row == 1);
    EV(KEY(UP), KEY(UP), KEY(RETURN));
    CHECK(g_lang_pick && g_hover_row < 0 && g_hover_sec < 0);
    EV(KEY(ESCAPE));
#ifndef ALBW_ANDROID
    /* a finger on a computer comes as a click after it: it is no mouse, and the list shows no keys */
    EV(FINGER(0.5f, 0.5f));
    later();
    SDL_Event by_touch = click(g_menu_hdr.lang);
    by_touch.button.which = SDL_TOUCH_MOUSEID;
    ev(by_touch);
    STATE(ON_BUTTON, 1, ML_FR);
    CHECK(!shown.foot);
    later();
    by_touch = click(g_lang_box.line);
    by_touch.button.which = SDL_TOUCH_MOUSEID;
    ev(by_touch);
    CHECK(!shown.foot && g_input_hint_kind == 2);
    g_ui_touch_seen = 0;
    EV(KEY(ESCAPE));
#endif
    /* the setting is not searched for a second time: the same entry again is saved and stays */
    EV(KEY(RETURN), KEY(RETURN));
    STATE(ON_BUTTON, 0, ML_FR);
    /* a question that waits is gone, a slider let go */
    open_menu(ML_EN, 0, 3);
    g_confirm_mi = MI_LANG;
    ev(click(g_menu_hdr.lang));
    CHECK(g_confirm_mi < 0 && g_lang_pick);
    open_menu(ML_EN, 1, 0);
    g_slider_drag_mi = MI_ZOOM;
    EV(KEY(UP), KEY(RETURN), DRAG(700, 300));
    CHECK(!slides && g_slider_drag_mi < 0);
    /* the window: full screen as in the menu, closed over it */
    EV(KEY(F11), {.type = SDL_EVENT_KEY_DOWN, .key = {.key = SDLK_RETURN, .mod = SDL_KMOD_ALT}},
       {.type = SDL_EVENT_KEY_DOWN, .key = {.key = SDLK_RETURN, .mod = SDL_KMOD_ALT | SDL_KMOD_CTRL}});
    CHECK(fullscreens == 2 && !g_lang_pick);   /* (Ctrl+Alt+Enter is Enter) */
    EV(KEY(RETURN), {.type = SDL_EVENT_GAMEPAD_ADDED}, CLOSE);
    CHECK(!g_menu_open && g_quit_req);
    menu_run_end();
    CHECK(!g_lang_pick);
    g_quit_req = 0;
}

static void test_picker_and_bindings(void) {
    /* a row that waits for a key or a button: the click on the button ends that and no more; the next one opens the list */
    for (int pad = 0; pad < 2; pad++) {
        open_menu(ML_EN, UI_SEC_CONTROLS, 3);
        g_bind_pad = pad;
        EV(KEY(RETURN));
        CHECK(g_bind_wait == 0);
        UiRect r = g_menu_hdr.lang;
        ev(click(r));
        ev((SDL_Event)MOUSE_UP(SDL_BUTTON_LEFT, r.x + 5, r.y + 5));
        CHECK(g_bind_wait < 0 && !g_lang_pick && !binds);
        ev(click(r));
        STATE(ON_BUTTON, 1, ML_EN);
    }
    g_bind_pad = 0;
}

static void test_language_start(void) {
    /* the letters of a language do not load: English for this run, the setting is kept, and the list says so */
    open_menu(ML_EN, 1, 0);
    no_letters = ML_ZH;
    EV(KEY(UP), KEY(RETURN));
    CHECK(!strcmp(shown.zh, "Chinese"));
    EV(KEY(UP), KEY(UP), KEY(RETURN));
    STATE(ON_BUTTON, 0, ML_ZH);
    CHECK(menu_lang_get() == ML_EN);
    no_letters = 0;
    EV(KEY(RETURN));
    CHECK(!strcmp(shown.zh, "\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87"));
    /* it cannot be saved: it lasts until the game ends, and a note says so */
    setenv("ALBW_LAYOUT_CFG", "/proc/none/layout.cfg", 1);
    EV(KEY(UP), KEY(RETURN));
    CHECK(menu_lang_get() == ML_PT && g_layout_cfg.menu_language == ML_PT && notes == 1);
    setenv("ALBW_LAYOUT_CFG", cfg_file, 1);
    /* ALBW_MENU_LANGUAGE in place of the setting; the file keeps its own until one is picked */
    open_menu(ML_FR, 1, 0);
    g_menu_lang_env = ML_IT;
    menu_lang_apply(menu_lang_resolved(menu_lang_setting()));
    CHECK(menu_lang_get() == ML_IT);
    STATE(ON_ROW, 0, ML_FR);
    EV(KEY(UP), KEY(RETURN));
    CHECK(shown.tick == ML_IT);
    EV(KEY(DOWN), KEY(RETURN));
    STATE(ON_BUTTON, 0, ML_ES);
    CHECK(menu_lang_get() == ML_ES && menu_lang_setting() == ML_ES);
    /* ... read as the game starts; a bad one is as none */
    static const struct { const char *is; int lang; } var[] = { { "pt", ML_PT }, { "Chinese", ML_ZH }, { "auto", ML_DE }, { "xx", ML_FR }, { "", ML_FR } };
    for (size_t i = 0; i < sizeof var / sizeof *var; i++) {
        g_layout_cfg.menu_language = ML_FR;
        setenv("ALBW_MENU_LANGUAGE", var[i].is, 1);
        menu_lang_start();
        CHECK(menu_lang_get() == var[i].lang && g_layout_cfg.menu_language == ML_FR);
    }
    unsetenv("ALBW_MENU_LANGUAGE");
    menu_lang_start();
    CHECK(menu_lang_get() == ML_FR);
    /* Auto follows ALBW_LANGUAGE, else the game language that the player chose, else the computer's */
    setenv("ALBW_LANGUAGE", "it", 1);
    g_layout_cfg.language = ML_AR;
    open_menu(ML_AUTO, 1, 0);
    CHECK(menu_lang_get() == ML_IT && !strcmp(g_menu_lang_why, "auto: ALBW_LANGUAGE"));
    unsetenv("ALBW_LANGUAGE");
    g_layout_cfg.language = ML_AR;
    open_menu(ML_AUTO, 1, 0);
    CHECK(menu_lang_get() == ML_AR && !strcmp(g_menu_lang_why, "auto: game language"));
    g_layout_cfg.language = 0;
    system_language = "ja_JP";
    open_menu(ML_AUTO, 1, 0);
    CHECK(menu_lang_get() == ML_EN);
    system_language = "de_DE";
}

/* what opened the menu decides which buttons it names, before the first press in it */
static void test_opened_by(void) {
#ifdef ALBW_ANDROID
    enum { TAP = 2, KEYS = 1 };   /* (Back is no keyboard: as before) */
#else
    enum { TAP = 0, KEYS = 0 };
#endif
    opened_by_pad = 1;
    menu_opened_by(0);
    CHECK(g_input_hint_kind == 1);
    opened_by_pad = 0;
    menu_opened_by(0);
    CHECK(g_input_hint_kind == KEYS);
    menu_opened_by(1);   /* the on-screen MENU button */
    CHECK(g_input_hint_kind == TAP);
}

#ifdef ALBW_ANDROID
static SDL_Event finger(int type, int id, UiRect r) {
    return (SDL_Event){.type = type, .tfinger = {.fingerID = (SDL_FingerID)id, .x = (r.x + r.w / 2) / full_w, .y = (r.y + r.h / 2) / full_h}};
}
#define F_DOWN(r) finger(SDL_EVENT_FINGER_DOWN, 1, r)
#define F_MOVE(r) finger(SDL_EVENT_FINGER_MOTION, 1, r)
#define F_UP(r) finger(SDL_EVENT_FINGER_UP, 1, r)
static void tap(UiRect r) { ev(F_DOWN(r)), ev(F_UP(r)); }
/* the second tap of a double tap does nothing in what came under it, whenever it is lifted: every language, every row */
static void test_double_taps(void) {
    for (all_sliders = 0; all_sliders < 2; all_sliders++) {
        int over = 0;   /* entries over a row, or over its slider */
        for (int lang = ML_AUTO; lang < ML_COUNT; lang++)
            for (int late = 0; late < 2; late++) {
                open_menu(ML_EN, UI_SEC_CONTROLS, 5);
                float scroll = g_menu_scroll_y;   /* on a phone the list is longer than its place */
                tap(g_menu_hdr.lang);
                later();
                UiRect on = g_lang_box.entry[lang], track = g_menu_wl.rows[0].slider_track;
                if (all_sliders && track.x + track.w / 2 > on.x && track.x + track.w / 2 < on.x + on.w) on.x = track.x, on.w = track.w;
                tap(on);
                now_ns += 200000000ull;
                ev(F_DOWN(on));
                now_ns += late ? 200000000ull : 50000000ull;
                ev(F_MOVE(on)), ev(F_UP(on));
                STATE(ON_BUTTON, 0, lang);
                CHECK(!accepted && !slides && g_bind_wait < 0 && g_menu_scroll_y == scroll && g_menu_cur == UI_SEC_CONTROLS);
                UiHitResult r = ui_workspace_hit(&g_menu_wl, on.x + on.w / 2, on.y + on.h / 2);
                later();
                tap(on);   /* a tap of its own */
                if (r.kind != (all_sliders ? UI_HIT_ROW_SLIDER : UI_HIT_ROW)) continue;
                over++;
                CHECK(slides || accepted || g_bind_wait >= 0);
            }
        CHECK(over > 0);
    }
    all_sliders = 0;
    /* the other way: the second tap on the button, over an entry, X or beside the list */
    open_menu(ML_EN, 1, 0);
    UiRect lang = g_menu_hdr.lang;
    tap(lang);
    now_ns += 200000000ull;
    ev(F_DOWN(lang));
    now_ns += 200000000ull;
    ev(F_UP(lang));
    STATE(ON_BUTTON, 1, ML_EN);
}
/* after a controller: the button and the list keep their places until the finger is lifted, so that the tap counts */
static void test_tap_after_pad(void) {
    for (int i = 0; i < 20; i++) {
        open_menu(ML_EN, UI_SEC_CONTROLS, 0);
        EV(PAD(DPAD_DOWN));
        UiRect b = g_menu_hdr.lang, at = { b.x + b.w * ((float)i + 0.5f) / 20.0f, b.y + b.h / 2, 0, 0 };
        tap(at);
        STATE(ON_BUTTON, 1, ML_EN);
        CHECK(!boxes && g_input_hint_kind == 2 && !shown.foot);
        EV(KEY(AC_BACK));
        for (int lang = ML_AUTO; lang < ML_COUNT; lang++) {
            open_menu(ML_EN, UI_SEC_CONTROLS, 0);
            EV(PAD(DPAD_UP), PAD(SOUTH));
            CHECK(shown.foot);
            later();
            b = g_lang_box.entry[lang];
            tap((UiRect){ b.x + b.w / 2, b.y + b.h * ((float)i + 0.5f) / 20.0f, 0, 0 });
            STATE(ON_BUTTON, 0, lang);
        }
    }
}
/* ... and a second finger's end does not move them from under the first */
static void test_second_finger_after_pad(void) {
    static const int ends[] = { SDL_EVENT_FINGER_UP, SDL_EVENT_FINGER_CANCELED };
    UiRect far_off = { 1, 1, 0, 0 };
    for (int k = 0; k < 2; k++) {
        for (int i = 0; i < 20; i++) {
            open_menu(ML_EN, UI_SEC_CONTROLS, 0);
            EV(PAD(DPAD_UP));
            UiRect b = g_menu_hdr.lang, at = { b.x + b.w * ((float)i + 0.5f) / 20.0f, b.y + b.h / 2, 0, 0 };
            ev(F_DOWN(at)), ev(finger(SDL_EVENT_FINGER_DOWN, 2, far_off)), ev(finger(ends[k], 2, far_off));
            CHECK(g_input_hint_kind == 1);
            ev(F_UP(at));
            STATE(ON_BUTTON, 1, ML_EN);
            CHECK(g_input_hint_kind == 2);
        }
        for (int lang = ML_AUTO; lang < ML_COUNT; lang++)
            for (int i = 0; i < 20; i++) {
                open_menu(ML_EN, UI_SEC_CONTROLS, 0);
                EV(PAD(DPAD_UP), PAD(SOUTH));
                later();
                UiRect b = g_lang_box.entry[lang], at = { b.x + b.w / 2, b.y + b.h * ((float)i + 0.5f) / 20.0f, 0, 0 };
                ev(F_DOWN(at)), ev(finger(SDL_EVENT_FINGER_DOWN, 2, far_off)), ev(finger(ends[k], 2, far_off));
                STATE(ON_BUTTON, 1, ML_EN);
                CHECK(shown.foot && g_input_hint_kind == 1);
                ev(F_UP(at));
                STATE(ON_BUTTON, 0, lang);
                CHECK(g_input_hint_kind == 2);
            }
    }
    /* one that nothing follows (it was down when the list came up) still shows the hints of touch when it is lifted */
    open_menu(ML_EN, UI_SEC_CONTROLS, 0);
    UiRect b = g_menu_hdr.lang;
    ev(F_DOWN(b));
    EV(PAD(DPAD_UP), PAD(SOUTH));
    CHECK(shown.foot);
    ev(F_UP(b));
    STATE(ON_BUTTON, 1, ML_EN);
    CHECK(g_input_hint_kind == 2);
}
static void test_picker_fingers(void) {
    static const float views[2][2] = { { 1080, 2400 }, { 2400, 1080 } };
    for (int v = 0; v < 2; v++) {
        view((int)views[v][0], (int)views[v][1], 2.625f);
        open_menu(ML_AR, 3, 5);
        /* two taps to English; no hint of keys in the list */
        tap(g_menu_hdr.lang);
        STATE(ON_BUTTON, 1, ML_AR);
        CHECK(!shown.foot && g_input_hint_kind == 2);
        later();
        tap(g_lang_box.entry[ML_EN]);
        STATE(ON_BUTTON, 0, ML_EN);
        later();
        tap(g_menu_hdr.lang);
        later();
        /* let go on another entry, up or beside it; the touch taken away; X and beside the list only when it began there */
        UiRect fr = g_lang_box.entry[ML_FR], de = g_lang_box.entry[ML_DE], ar = g_lang_box.entry[ML_AR];
        ev(F_DOWN(fr)), ev(F_MOVE(de)), ev(F_UP(de));
        STATE(ON_BUTTON, 1, ML_EN);
        ev(F_DOWN(fr)), ev(F_UP(de));
        STATE(ON_BUTTON, 1, ML_EN);
        ev(F_DOWN(fr)), ev(F_UP(ar));
        STATE(ON_BUTTON, 1, ML_EN);
        ev(F_DOWN(fr)), ev(finger(SDL_EVENT_FINGER_CANCELED, 1, fr)), ev(F_UP(fr));
        STATE(ON_BUTTON, 1, ML_EN);
        ev(F_DOWN(fr)), ev(F_UP(g_lang_box.close));
        STATE(ON_BUTTON, 1, ML_EN);
        ev(F_DOWN(fr)), ev(F_UP(beside()));
        STATE(ON_BUTTON, 1, ML_EN);
        /* a second finger does nothing, the first one's tap counts */
        ev(F_DOWN(fr)), ev(finger(SDL_EVENT_FINGER_DOWN, 2, de)), ev(finger(SDL_EVENT_FINGER_UP, 2, de));
        STATE(ON_BUTTON, 1, ML_EN);
        ev(F_UP(fr));
        STATE(ON_BUTTON, 0, ML_FR);
        /* a finger that was down when the list came up: nothing, and the next tap works */
        later();
        ev(F_DOWN(fr));
        EV(KEY(RETURN));
        later();
        STATE(ON_BUTTON, 1, ML_FR);
        g_touch_down = (MenuTouch){MENU_TOUCH_PICKER, ML_FR, 0};
        ev(F_MOVE(fr)), ev(F_UP(fr));
        STATE(ON_BUTTON, 1, ML_FR);
        tap(g_lang_box.entry[ML_ZH]);
        STATE(ON_BUTTON, 0, ML_ZH);
        /* a double tap on an entry: the second one presses nothing in the menu */
        EV(KEY(RETURN));
        later();
        UiRect on = g_lang_box.entry[ML_PT];
        tap(on);
        now_ns += 100000000ull;
        tap(on);
        STATE(ON_BUTTON, 0, ML_PT);
        CHECK(!accepted && g_menu_cur == 3);
        /* X, beside it, Back */
        for (int k = 0; k < 3; k++) {
            later();
            tap(g_menu_hdr.lang);
            later();
            if (k == 2) EV(KEY(AC_BACK));
            else tap(k ? beside() : g_lang_box.close);
            STATE(ON_BUTTON, 0, ML_PT);
            CHECK(g_input_hint_kind == 2);
        }
        EV(KEY(AC_BACK));
        CHECK(!g_menu_open);
        /* from a row that waits for a key: at once; from the row in File; a tap on a row takes the focus back */
        open_menu(ML_EN, UI_SEC_CONTROLS, 3);
        g_bind_pad = 0;
        EV(KEY(RETURN));
        CHECK(g_bind_wait == 0);
        tap(g_menu_hdr.lang);
        STATE(ON_BUTTON, 1, ML_EN);
        CHECK(g_bind_wait < 0);
        EV(KEY(AC_BACK));
        later();
        tap(g_menu_wl.rows[2].label);
        CHECK(accepted == MI_PLAIN + 7 && !g_menu_lang_focus);
        open_menu(ML_EN, UI_SEC_FILE, 0);
        tap(g_menu_wl.rows[2].label);
        STATE(ON_ROW, 1, ML_EN);
        /* a swipe over the list scrolls nothing behind it */
        open_menu(ML_EN, UI_SEC_CONTROLS, 0);
        tap(g_menu_hdr.lang);
        later();
        ev(F_DOWN(de)), ev(F_MOVE(fr)), ev(F_MOVE(g_lang_box.entry[ML_AUTO])), ev(F_UP(g_lang_box.entry[ML_AUTO]));
        CHECK(!g_menu_scroll_y && g_lang_pick);
        test_double_taps();
        test_tap_after_pad();
        test_second_finger_after_pad();
    }
    view(1280, 720, 1);
}
#endif

/* ---- the globe on the title screen: plat_poll gives each event to title_globe_event first, and opens the menu with menu_opened_by
 * when it was pressed (menu_run_begin, the drawing: menu_run) */
static int globe_ev(SDL_Event e) { return title_globe_event(&e); }
static void globe_open(int by_menu_key) {
    CHECK(!g_menu_open && (by_menu_key || g_globe_pressed));
    title_globe_frame();
    no_core = 1;
    g_menu_cur = g_menu_sel = 0;
    g_menu_open = 1;
    menu_opened_by(0);
    menu_run_begin();
    menu_draw(0, 0);
}
/* the menu closed itself: what menu_run does then. At the title, however it closed, nothing that is held is the game's (each of
 * them would start it): the keys, the controllers' buttons, the mouse's until it is let go or pressed anew */
static void globe_closed(void) {
    int before = held_off;
    CHECK(!g_menu_open);
    menu_run_end();
    CHECK(!reads_without_core);
    no_core = reads_without_core = 0;
    CHECK(!g_globe_pressed && !g_lang_pick && held_off == before + title);
    CHECK(title_globe_mouse(1) == !title && !title_globe_mouse(0) && title_globe_mouse(1) && !title_globe_mouse(0));
}
/* the press after the one that closed the menu with `by`: taken from the game only as the second half of its double click */
static SDL_Event moved_by(SDL_Event e, float px, uint64_t ms) {
#ifdef ALBW_ANDROID
    e.type = SDL_EVENT_FINGER_DOWN;
    e.tfinger.x += e.tfinger.x < 0.5f ? px / (float)full_w : -px / (float)full_w;
#else
    e.button.x += e.button.x < 640 ? px : -px;
#endif
    e.common.timestamp = now_ns + ms * 1000000ull;
    return e;
}
static void test_press_after_close(void) {
#ifdef ALBW_ANDROID
    enum { NEAR = 40, FAR = 160 };
    #define PRESSED(e) (!globe_ev(e))
    #define CLOSE_KEY KEY(AC_BACK)
#else
    enum { NEAR = 5, FAR = 60 };
    /* the game reads the button's state after the poll that has the event, also of the first poll after the menu */
    #define PRESSED(e) (!globe_ev(e) && title_globe_mouse(1))
    #define CLOSE_KEY KEY(ESCAPE)
#endif
    for (int k = 0; k < 9 * 2 * 2; k++) {
        int by_x = k / 9 % 2;
        title = k / 18 == 0;
        later();
        title_globe_frame();
        globe_open(1);
        later();
        UiRect r = by_x ? g_menu_wl.close_btn : (UiRect){1, 1, 2, 2};
        SDL_Event by = click(r);
#ifdef ALBW_ANDROID
        by = finger(SDL_EVENT_FINGER_UP, 1, r);
        ev(F_DOWN(r));
#endif
        by.common.timestamp = now_ns;
        SDL_Event next = moved_by(by, k % 9 == 2 || k % 9 == 3 ? FAR : NEAR, k % 9 == 4 ? 360 : 200);
        if (k % 9 == 8) EV(CLOSE_KEY);   /* closed by a key, the finger or button only near by */
        else ev(by);
        CHECK(!g_menu_open);
        if (k % 9 == 7) ev(next);                      /* the second half came in the poll that closed the menu */
        globe_closed();
        now_ns += 400000000ull;
        switch (k % 9) {
        case 0: CHECK(PRESSED(next) == !title); break;
        case 1:                                        /* found late by a slow frame; and only one press is the second */
            later();
            CHECK(PRESSED(next) == !title && !title_globe_mouse(0) && PRESSED(next));
            break;
        case 5:
            CHECK(PRESSED(moved_by(by, FAR, 0)) && !title_globe_mouse(0) && PRESSED(next));
            break;
        case 6: {                                      /* not the same button */
            SDL_Event other = next;
            other.button.which = by.button.which == SDL_TOUCH_MOUSEID ? 0 : SDL_TOUCH_MOUSEID;
#ifdef ALBW_ANDROID
            other = (SDL_Event)CLICK(r.x + r.w / 2, r.y + r.h / 2);
#endif
            CHECK(!globe_ev(other));
            break;
        }
        default: CHECK(PRESSED(next)); break;          /* elsewhere, too late, after a key */
        }
        title_globe_mouse(0);
    }
#ifdef ALBW_ANDROID
    /* the phone is turned while the menu is open: what is near goes by the window as it is now, also for the finger that closed
     * the menu (420: where that was in the window as the globe was drawn last) */
    for (int k = 0; k < 4; k++) {
        view(k % 2 ? 1920 : 1080, k % 2 ? 1080 : 1920, 2.0f);
        title = 1;
        later();
        title_globe_frame();
        g_title_globe = (UiTitleGlobe){ .fb_w = full_w, .fb_h = full_h };
        globe_open(1);
        view(full_h, full_w, 2.0f);
        menu_draw(0, 0);
        later();
        UiRect r = { 4, (float)full_h * 0.5f, 2, 2 };
        ev(F_DOWN(r));
        ev(finger(SDL_EVENT_FINGER_UP, 1, r));
        CHECK(!g_menu_open);
        globe_closed();
        g_title_globe.fb_w = full_w, g_title_globe.fb_h = full_h;   /* drawn again */
        r.y += k < 2 ? 20.0f : k == 2 ? 420.0f : -420.0f;
        CHECK(PRESSED(finger(SDL_EVENT_FINGER_DOWN, 2, r)) == (k >= 2));
        title_globe_mouse(0);
    }
    view(1280, 720, 1);
#endif
    #undef PRESSED
    #undef CLOSE_KEY
    /* a state that was loaded, or the title gone, by the frame after: nothing is taken any more */
    title = 1;
    later();
    globe_open(1);
    ev((SDL_Event)CLICK(2, 2));
    globe_closed();
    g_title_globe.hit = (UiRect){ 10, 690, 120, 24 };
    title = 0;
    title_globe_frame();
    CHECK(g_title_globe.hit.w <= 0 && !globe_ev((SDL_Event)CLICK(2, 2)) && !globe_ev((SDL_Event)CLICK(20, 700)));
    title_globe_mouse(0);
}
static void test_title_globe(void) {
    static const UiRect at = { 10, 690, 120, 24 };
    const SDL_Event on = click(at), beside_it = CLICK(at.x + at.w + 1, at.y);
    g_layout_cfg.menu_language = ML_EN, g_menu_lang_env = -1;
    menu_lang_apply(ML_EN);
    g_menu_open = g_search_on = 0;
    title = 1;
    later();
    /* not shown: nothing is its */
    g_title_globe = (UiTitleGlobe){ .fb_w = full_w, .fb_h = full_h };
    CHECK(!globe_ev(on) && !g_globe_pressed && title_globe_mouse(1));
    /* shown: only the left button, on it, in the menu's window */
    g_title_globe.box = g_title_globe.hit = at;
    CHECK(!globe_ev(beside_it) && !g_globe_pressed && title_globe_mouse(1) && !title_globe_mouse(0));
    CHECK(!globe_ev((SDL_Event)MOUSE(SDL_BUTTON_RIGHT, 20, 700)) && !globe_ev((SDL_Event)MOUSE_UP(SDL_BUTTON_LEFT, 20, 700)));
    CHECK(!globe_ev((SDL_Event)KEY(RETURN)) && !globe_ev((SDL_Event)PAD(SOUTH)) && !g_globe_pressed);
    SDL_Event other = on;
    other.button.windowID = 2;
    CHECK(!globe_ev(other) && !g_globe_pressed);

    /* a click: the picker, over File; the game sees no button until it is let go and pressed again */
    CHECK(globe_ev(on) && g_globe_pressed && !title_globe_mouse(1));
    globe_open(0);
    CHECK(g_lang_pick && g_menu_open && g_input_hint_kind == 0 && shown.foot && g_menu_cur == UI_SEC_FILE);
    CHECK(!title_globe_mouse(1) && !title_globe_mouse(0) && title_globe_mouse(1));
    /* the double click's second one chooses nothing */
    now_ns += 100000000ull;
    ev(click(g_lang_box.entry[ML_ZH]));
    CHECK(g_lang_pick && menu_lang_get() == ML_EN);
    /* left without a choice, each way: back at the title, in one step, and nothing of it is the game's */
    for (int how = 0; how < 8; how++) {
        if (how) {
            later();
            CHECK(globe_ev(on));
            globe_open(0);
        }
        CHECK(!title_globe_mouse(0));
        later();
        switch (how) {
        case 0: EV(KEY(ESCAPE)); break;
        case 1: EV(PAD(EAST)); break;
        case 2: EV(PAD(START)); break;
        case 3: EV(PAD(BACK)); break;
        case 4: EV(PAD(LEFT_STICK)); break;
        case 5: ev(click(g_lang_box.close)); break;
        case 6: ev(click(beside())); break;
        case 7: EV(KEY(AC_BACK)); break;
        }
        globe_closed();
        CHECK(menu_lang_get() == ML_EN && g_layout_cfg.menu_language == ML_EN);
        /* at once: a click elsewhere is the game's (test_press_after_close), one on the globe opens it again */
        CHECK(!globe_ev(beside_it) && title_globe_mouse(1) && !title_globe_mouse(0));
        CHECK(globe_ev(on) && g_globe_pressed && !title_globe_mouse(1) && !title_globe_mouse(0));
        g_globe_pressed = 0;
    }
    /* a choice: the menu stays, in that language, the focus on its button; from there everything is as after Esc */
    CHECK(globe_ev(on));
    globe_open(0);
    later();
    ev(click(g_lang_box.entry[ML_ZH]));
    STATE(ON_BUTTON, 0, ML_ZH);
    CHECK(g_menu_open && !g_globe_pressed);
    later();
    ev(click(g_menu_hdr.lang));
    later();
    EV(KEY(ESCAPE));
    STATE(ON_BUTTON, 0, ML_ZH);
    CHECK(g_menu_open);
    EV(KEY(ESCAPE));
    globe_closed();
    /* the window closed over it */
    later();
    CHECK(globe_ev(on));
    globe_open(0);
    EV(CLOSE);
    globe_closed();
    CHECK(g_quit_req);
    g_quit_req = 0;
    /* Esc at the title: the menu as ever, no picker */
    globe_open(1);
    CHECK(g_menu_open && !g_lang_pick && !g_menu_lang_focus);
    EV(KEY(ESCAPE));
    globe_closed();
    /* each way out of the menu itself, opened by its key or left open by a choice; in the game all is as ever */
    for (int k = 0; k < 6 * 3; k++) {
        int chosen = k / 6 == 1;
        title = k / 6 < 2;
        later();
        if (chosen) CHECK(globe_ev(on));
        globe_open(!chosen);
        later();
        if (chosen) ev(click(g_lang_box.entry[ML_EN]));
        CHECK(g_menu_open && !g_lang_pick);
        later();
        switch (k % 6) {
        case 0: EV(KEY(ESCAPE)); break;
        case 1: EV(PAD(EAST)); break;
        case 2: EV(PAD(START)); break;
        case 3: EV(PAD(LEFT_STICK)); break;
        case 4: ev(click(g_menu_wl.close_btn)); break;
        case 5: EV(CLICK(2, 2)); break;   /* beside the menu */
        }
        globe_closed();
    }
    title = 1;
    g_title_globe.hit = at;
    /* after a finger no keys are named. (Desktop: SDL's click for it) */
    later();
    SDL_Event tapped = on;
    tapped.button.which = SDL_TOUCH_MOUSEID;
#ifdef ALBW_ANDROID
    CHECK(!globe_ev((SDL_Event)FINGER_EV(DOWN, 7, 0.5f, 0.5f)));
    tapped = (SDL_Event)FINGER_EV(DOWN, 7, 20.0f / (float)full_w, 700.0f / (float)full_h);
    CHECK(!globe_ev((SDL_Event)FINGER_EV(MOTION, 7, 0.01f, 0.97f)) && !globe_ev((SDL_Event)FINGER_EV(UP, 7, 0.01f, 0.97f)));
#endif
    CHECK(globe_ev(tapped));
    globe_open(0);
    CHECK(g_lang_pick && g_input_hint_kind == 2 && !shown.foot);
#ifdef ALBW_ANDROID   /* the finger that opened it is lifted over an entry: nothing; the game never had it */
    CHECK(vp_nf == 0);
    ev(finger(SDL_EVENT_FINGER_UP, 7, g_lang_box.entry[ML_FR]));
    CHECK(g_lang_pick && g_menu_open && vp_nf == 0);
    later();
    tap(beside());
    globe_closed();
    tapped = finger(SDL_EVENT_FINGER_DOWN, 8, beside());
    CHECK(globe_ev(tapped) && !g_globe_pressed && vp_nf == 0);   /* a double tap's second */
#else
    later();
    EV(KEY(ESCAPE));
    globe_closed();
#endif
    g_title_globe.hit = (UiRect){ 0 };
    title = 0;
    menu_lang_apply(ML_EN);
}

/* what it says beside the name: all that really opens the menu, also the key while a controller is only plugged in */
static void test_globe_key(void) {
    static const struct { const char *menu, *quit, *pad_menu, *pad_quit; int pad; const char *want; } K[] = {
        { "F1", "Escape", "", "", 0, "Esc" }, { "Escape", "", "", "", 0, "Esc" }, { "F1", "Q, Escape", "", "", 0, "Esc" },
        { "F1", "Escape&Q", "", "", 0, "" }, { "F1", "none", "", "", 0, "" }, { "", "", "", "", 0, "" }, { " , ", ",", "", "", 0, "" },
        { "Escape2", "F2,Escape,Q", "", "", 0, "Esc" }, { "F1", "Escape", "leftstick", "", 0, "Esc" },
        { "F1", "Escape", "guide, leftstick", "", 1, "Esc / L3" }, { "F1", "Escape", "guide", "leftstick", 1, "Esc / L3" },
        { "F1", "Q", "leftstick", "", 1, "L3" }, { "F1", "Escape", "guide", "", 1, "Esc" }, { "F1", "Escape", "leftstick&start", "back", 1, "Esc" },
        { "F1", "Escape", NULL, NULL, 1, "Esc" }, { "F1", "Q", "guide", "", 1, "" },
    };
    for (size_t i = 0; i < sizeof K / sizeof *K; i++) {
        active_pad = K[i].pad ? 7 : 0, menu_binding = K[i].menu, quit_binding = K[i].quit;
        pad_menu_binding = K[i].pad_menu, pad_quit_binding = K[i].pad_quit;
        const char *k = menu_open_key(), *want = K[i].want;
#ifdef ALBW_ANDROID
        want = strstr(want, "L3") ? "L3" : "";   /* MENU is on the screen, or a controller is in use */
#endif
        CHECK(!strcmp(k ? k : "", want));
        if (strcmp(k ? k : "", want)) fprintf(stderr, "  case %zu: %s\n", i, k ? k : "nothing");
    }
    active_pad = 0;
}

static void test_menu_language(void) {
    unsetenv("ALBW_LANGUAGE");
    setenv("ALBW_LAYOUT_CFG", cfg_file, 1);
    layout_defaults(&g_layout_cfg);
    ui_atlas_ready = letters;
    g_ui_touch_seen = 0;
    view(1280, 720, 1);
    test_way_to_the_button();
    test_picker();
    test_picker_and_bindings();
    test_language_start();
    test_opened_by();
#ifdef ALBW_ANDROID
    test_picker_fingers();
#endif
    test_title_globe();
    test_press_after_close();
    test_globe_key();
    full = 0;
    unlink(cfg_file);
}

int main(void) {
    /* typed text, also in several frames */
    BOX(EVENTS(TEXT("Zo\xC3\xAB"), KEY(RETURN)), 1, "Zo\xC3\xAB", 0);
    BOX(EVENTS(TEXT("e"), NEXT_FRAME, TEXT(ACUTE), TEXT("a@"), NEXT_FRAME, KEY(BACKSPACE), PAD(START)), 1, "\xC3\xA9", 0);
    BOX(EVENTS(TEXT("a"), KEY(ESCAPE)), 0, "Link", 0);

    /* the first answer stands, whatever the same frame still brings, and the box takes that too */
    BOX(EVENTS(TEXT("e"), KEY(RETURN), TEXT(ACUTE)), 1, "e", 0);
    BOX(EVENTS(TEXT("e"), KEY(RETURN), KEY(BACKSPACE), KEY(DOWN), KEY(ESCAPE)), 1, "e", 0);
    BOX(EVENTS(TEXT("e"), PAD(START), PAD(SOUTH), PAD(EAST), PAD(DPAD_UP), PAD(BACK)), 1, "e", 0);
    BOX(EVENTS(TEXT("a"), KEY(ESCAPE), KEY(RETURN)), 0, "Link", 0);
    BOX(EVENTS(TEXT("a"), PAD(BACK), PAD(START), TEXT("b")), 0, "Link", 0);
    BOX(EVENTS(TEXT("e"), KEY(RETURN), NEXT_FRAME, KEY(ESCAPE)), 1, "e", 1);   /* a later frame: not the box's */

    g_ne_layout = (UiNeLayout){.fb_w = 100, .fb_h = 100, .ok_btn = {50, 50, 50, 50}, .cancel_btn = {0, 50, 50, 50}, .del_btn = {0, 0, 50, 50}};
    BOX(EVENTS(TEXT("e"), FINGER(0.75f, 0.75f), TEXT(ACUTE), FINGER(0.25f, 0.25f), FINGER(0.25f, 0.75f)), 1, "e", 0);
    CHECK(g_ui_touch_seen);
    g_ui_touch_seen = 0;   /* the first touch only after the answer: noted too */
    BOX(EVENTS(TEXT("e"), KEY(RETURN), FINGER(0.25f, 0.25f)), 1, "e", 0);
    CHECK(g_ui_touch_seen);
    BOX(EVENTS(TEXT("e"), CLICK(75, 75), CLICK(25, 25), CLICK(25, 75)), 1, "e", 0);
    BOX(EVENTS(TEXT("e"), CLICK(25, 75), CLICK(75, 75)), 0, "Link", 0);

    /* the bookkeeping goes on after the answer: a key let go and a controller's button (input.c), the window */
    BOX(EVENTS(KEY(RETURN), TEXT("x"), KEY_UP(RETURN), PAD(SOUTH), {.type = SDL_EVENT_WINDOW_MOVED}), 1, "Link", 0);
    CHECK(qol_events == 5 && input_events == 3 && geom_events == 1 && !g_quit_req);

    /* the window closed: under the box, cancelled; after an answer, the answer stands. The game is told both times */
    BOX(EVENTS(TEXT("a"), CLOSE, KEY(RETURN)), 0, "Link", 0);
    CHECK(g_quit_req);
    BOX(EVENTS(TEXT("a"), KEY(RETURN), CLOSE), 1, "a", 0);
    CHECK(g_quit_req);
    BOX(EVENTS(TEXT("a"), KEY(RETURN), {.type = SDL_EVENT_QUIT}), 1, "a", 0);
    CHECK(g_quit_req);

    /* one window per screen: the same loop */
    g_separate = 1;
    drawn = 0;
    BOX(EVENTS(TEXT("a"), NEXT_FRAME, KEY(RETURN), TEXT("b")), 1, "a", 0);
    CHECK(drawn == 2);
    g_separate = 0;

    /* the menu works: Return and South save, Back opens the search's box */
    MENU(EVENTS(KEY(RETURN)), 1, 0, "");
    MENU(EVENTS(PAD(SOUTH)), 1, 0, "");
    MENU(EVENTS(PAD(BACK), NEXT_FRAME, TEXT("vsync"), KEY(RETURN)), 0, 1, "vsync");
    MENU(EVENTS(PAD(BACK), NEXT_FRAME, KEY(ESCAPE), NEXT_FRAME, KEY(RETURN)), 1, 1, "");   /* a later frame's Return */

    /* N1: what comes with the box's answer never reaches the menu */
    MENU(EVENTS(PAD(BACK), NEXT_FRAME, KEY(ESCAPE), KEY(RETURN)), 0, 1, "");
    MENU(EVENTS(PAD(BACK), NEXT_FRAME, PAD(BACK), PAD(SOUTH)), 0, 1, "");
    MENU(EVENTS(PAD(BACK), NEXT_FRAME, TEXT("vsync"), KEY(RETURN), KEY(RETURN), TEXT("x")), 0, 1, "vsync");

    /* N2: the window closed: no box opens any more */
    MENU(EVENTS(PAD(BACK), NEXT_FRAME, CLOSE, PAD(BACK)), 0, 1, "");
    CHECK(g_quit_req);
    MENU(EVENTS(CLOSE, PAD(BACK)), 0, 0, "");
    CHECK(g_quit_req);

    /* what comes in the poll that closed the menu presses nothing in it, and a key or button still held not the game */
    MENU(EVENTS(KEY(ESCAPE), KEY(RETURN)), 0, 0, "");
    CHECK(keys_off == ONE(SDLK_RETURN) && !pads_off);
    MENU(EVENTS(KEY(ESCAPE), KEY(RETURN), KEY_UP(RETURN)), 0, 0, "");
    CHECK(!keys_off);
    MENU(EVENTS(KEY(ESCAPE), KEY(ESCAPE), KEY(KP_ENTER), KEY(SPACE)), 0, 0, "");
    MENU(EVENTS(PAD(EAST), PAD(SOUTH)), 0, 0, "");
    CHECK(pads_off == ONE(SDL_GAMEPAD_BUTTON_SOUTH) && !keys_off && input_events == 2);
    MENU(EVENTS(PAD(START), PAD(SOUTH), PAD_UP(SOUTH)), 0, 0, "");
    CHECK(!pads_off);
    MENU(EVENTS(PAD(EAST), PAD2(SOUTH)), 0, 0, "");   /* another controller's: hidden there only */
    CHECK(pad2_off == ONE(SDL_GAMEPAD_BUTTON_SOUTH) && !pads_off);
    MENU(EVENTS(PAD2(LEFT_STICK)), 0, 0, "");
    CHECK(pad2_off == ONE(SDL_GAMEPAD_BUTTON_LEFT_STICK) && !pads_off);
    MENU(EVENTS(PAD(LEFT_STICK), PAD(SOUTH)), 0, 0, "");
    CHECK(pads_off == (ONE(SDL_GAMEPAD_BUTTON_LEFT_STICK) | ONE(SDL_GAMEPAD_BUTTON_SOUTH)));
    MENU(EVENTS(CLOSE, KEY(RETURN)), 0, 0, "");
    CHECK(g_quit_req);
    MENU(EVENTS({.type = SDL_EVENT_QUIT}, PAD(SOUTH)), 0, 0, "");
    CHECK(g_quit_req);
    MENU(EVENTS(NEXT_FRAME, CLICK(5, 5), CLICK(50, 50)), 0, 0, "");   /* beside the menu, then its row */
    MENU(EVENTS(NEXT_FRAME, KEY(ESCAPE), CLICK(50, 50)), 0, 0, "");
    MENU(EVENTS(KEY(ESCAPE), KEY(UP), KEY(TAB), KEY(LEFT), KEY(BACKSPACE), KEY(DELETE), KEY(F9), KEY(T), KEY(SLASH), TEXT("/")), 0, 0, "");
    CHECK(!moves && !g_search_on);
    MENU(EVENTS(PAD(EAST), PAD(DPAD_DOWN), PAD(DPAD_LEFT), PAD(WEST), PAD(RIGHT_SHOULDER), PAD(BACK), STICK(30000),
                {.type = SDL_EVENT_MOUSE_WHEEL, .wheel = {.windowID = 1, .y = 1}}), 0, 0, "");
    CHECK(!moves);
    MENU(EVENTS(KEY(ESCAPE), {.type = SDL_EVENT_KEY_DOWN, .key = {.key = SDLK_UP, .scancode = SDLK_UP, .repeat = true}}), 0, 0, "");
    CHECK(!moves && !keys_off);   /* a key held since before (Link walks): the game's again */
    /* one press saves once, and what closes the menu still does its work */
    MENU(EVENTS(KEY(RETURN), KEY(RETURN)), 1, 0, "");
    MENU(EVENTS(PAD(SOUTH), PAD(SOUTH)), 1, 0, "");
    MENU(EVENTS(NEXT_FRAME, CLICK(50, 50), CLICK(50, 50)), 1, 0, "");

    /* the bookkeeping goes on: the stick let go, the window, focus, controllers, the window closed */
    MENU(EVENTS(STICK(30000), KEY(ESCAPE), STICK(0)), 0, 0, "");
    MENU(EVENTS(STICK(30000)), 0, 0, "");
    CHECK(moves == 1);
    MENU(EVENTS(STICK(0), KEY(ESCAPE), STICK(30000)), 0, 0, "");   /* let go in the game */
    MENU(EVENTS(STICK(30000), STICK(0)), 0, 0, "");
    CHECK(moves == 1);
    MENU(EVENTS(STICK(30000), KEY(ESCAPE)), 0, 0, "");   /* let go in the game, unseen here */
    MENU(EVENTS(STICK(30000)), 0, 0, "");
    CHECK(moves == 1);
    MENU(EVENTS(STICK(0), STICK(30000), KEY(P)), 0, 0, "");   /* held all through the zoom preview: that was its move */
    stick_held = 1;
    MENU(EVENTS(STICK(29000), STICK(30000)), 0, 0, "");
    CHECK(moves == 0);
    MENU(EVENTS(STICK(0), STICK(30000)), 0, 0, "");
    CHECK(moves == 1);
    stick_held = 0;
    MENU(EVENTS(KEY(ESCAPE), {.type = SDL_EVENT_GAMEPAD_REMOVED}, {.type = SDL_EVENT_GAMEPAD_ADDED}, KEY_UP(ESCAPE),
                {.type = SDL_EVENT_WINDOW_MOVED}, {.type = SDL_EVENT_WINDOW_FOCUS_LOST}), 0, 0, "");
    CHECK(input_events == 5 && geom_events == 1 && focus_events == 1 && !g_quit_req);
    MENU(EVENTS(KEY(ESCAPE), CLOSE), 0, 0, "");
    CHECK(g_quit_req);
    /* the presses it drops too: cursor auto-hide sees each once, the first touch is noted */
    g_ui_touch_seen = 0;
    MENU(EVENTS(KEY(ESCAPE), KEY(RETURN), PAD(SOUTH), CLICK(50, 50), FINGER(0.5f, 0.5f), STICK(0)), 0, 0, "");
    CHECK(qol_events == 6 && g_ui_touch_seen);

    /* the search: closed with the menu, no jump and nothing typed */
    MENU(EVENTS(KEY(SLASH), NEXT_FRAME, TEXT("v"), PAD(START), PAD(SOUTH), TEXT("x"), KEY(RETURN)), 0, 0, "v");

    /* ... the key of its "/": also where that takes Shift (the event has the 7), and the number pad's; held, it is one press */
#define SHIFT_7(r) {.type = SDL_EVENT_KEY_DOWN, .key = {.key = SDLK_7, .scancode = SDLK_7, .mod = SDL_KMOD_SHIFT, .repeat = r}}
    MENU(EVENTS(SHIFT_7(false), TEXT("v")), 0, 0, "v");
    MENU(EVENTS(KEY(KP_DIVIDE), TEXT("v")), 0, 0, "v");
    MENU(EVENTS(SHIFT_7(true), KEY(7), TEXT("v")), 0, 0, "");

    /* ... Backspace deletes, and the query's length cuts, whole characters */
#define Q60 "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    MENU(EVENTS(KEY(SLASH), TEXT("a\xC3\xA9"), KEY(BACKSPACE)), 0, 0, "a");
    MENU(EVENTS(KEY(SLASH), TEXT("a\xE2\x82\xAC"), KEY(BACKSPACE)), 0, 0, "a");
    MENU(EVENTS(KEY(SLASH), TEXT("a\xF0\x9F\x98\x80"), KEY(BACKSPACE), KEY(BACKSPACE), KEY(BACKSPACE)), 0, 0, "");
    CHECK(!g_search_on);   /* the third one, in an empty query, closed the search */
    MENU(EVENTS(KEY(SLASH), TEXT(Q60), TEXT("bcde")), 0, 0, Q60 "bcd");
    MENU(EVENTS(KEY(SLASH), TEXT(Q60), TEXT("b\xE2\x82\xACz")), 0, 0, Q60 "b");
    MENU(EVENTS(KEY(SLASH), TEXT(Q60 "bc\xC3\xA9z")), 0, 0, Q60 "bc");
    MENU(EVENTS(KEY(SLASH), TEXT(Q60), TEXT("\xE2\x82\xAC"), TEXT("z")), 0, 0, Q60 "\xE2\x82\xAC");

    /* ... Tab and Shift+Tab switch the section and leave the search, as the shoulder buttons do; also without a result */
    for (int k = 0; k < 4; k++) {
        const char *query = k & 1 ? "-" : "v";
        int back = k >> 1;
        const SDL_Event tab = {.type = SDL_EVENT_KEY_DOWN, .key = {.key = SDLK_TAB, .mod = back ? SDL_KMOD_SHIFT : 0}};
        const SDL_Event shoulder = {.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN,
                                    .gbutton = {0, back ? SDL_GAMEPAD_BUTTON_LEFT_SHOULDER : SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}};
        for (int by_pad = 0; by_pad < 2; by_pad++) {
            g_menu_cur = UI_SEC_SCREENS;
            MENU(EVENTS(KEY(SLASH), TEXT(query), by_pad ? shoulder : tab), 0, 0, "");
            CHECK(!g_search_on && !text_input && g_menu_cur == (back ? UI_SEC_DISPLAY : UI_SEC_CONTROLS));
        }
    }
    g_menu_cur = 0;
    MENU(EVENTS(KEY(TAB)), 0, 0, "");   /* and outside the search */
    CHECK(g_menu_cur == 1);
    g_menu_cur = 0;

    /* the zoom preview stays up: Escape after P is not the menu's */
    menu_row = MI_ZOOM_PREVIEW, g_menu_cur = UI_SEC_DISPLAY;
    MENU(EVENTS(KEY(P), KEY(ESCAPE)), 0, 0, "");
    CHECK(g_zoom_preview_active);
    MENU(EVENTS(KEY(RETURN), PAD(EAST)), 0, 0, "");
    CHECK(g_zoom_preview_active);
    /* a slider let go by Escape stays where it was */
    menu_row = MI_ZOOM;
    MENU(EVENTS(NEXT_FRAME, CLICK(65, 50), NEXT_FRAME, DRAG(71, 50), KEY(ESCAPE), DRAG(50, 50)), 0, 0, "");
    CHECK(slides == 2 && zoom == 70);
    /* a key binding: the key after the window was closed is not bound */
    menu_row = MI_BIND_BASE, g_menu_cur = UI_SEC_CONTROLS;
    MENU(EVENTS(KEY(RETURN), NEXT_FRAME, KEY(T)), 0, 0, "");
    CHECK(binds == 1);
    MENU(EVENTS(KEY(RETURN), NEXT_FRAME, CLOSE, KEY(T)), 0, 0, "");
    CHECK(!binds && g_quit_req);
    test_bind_wait_ends();
    /* a background pause: a key let go reaches input.c, a mouse button let go the game's next poll, a press nothing */
    BG_PAUSE(EVENTS(KEY(T), KEY_UP(T), NEXT_FRAME, CLICK(50, 50), MOUSE_UP(SDL_BUTTON_LEFT, 50, 50), FOCUS), 2);
    CHECK(input_events == 1);
    BG_PAUSE(EVENTS(CLOSE), 1);
    CHECK(g_quit_req);
#ifdef ALBW_ANDROID
    /* touch: a tap beside the menu closes it while a binding waits: nothing is bound any more */
    MENU(EVENTS(KEY(RETURN), NEXT_FRAME, FINGER_EV(DOWN, 1, 0.05f, 0.05f), FINGER_EV(UP, 1, 0.05f, 0.05f), KEY(T)), 0, 0, "");
    CHECK(!binds);
    MENU(EVENTS(KEY(RETURN), NEXT_FRAME, FINGER_EV(DOWN, 1, 0.05f, 0.05f), FINGER_EV(UP, 1, 0.05f, 0.05f), PAD(SOUTH), PAD_UP(SOUTH)), 0, 0, "");
    CHECK(!binds);
    menu_row = MI_ZOOM, g_menu_cur = UI_SEC_DISPLAY;
    t_ww = t_wh = 100, plat_layout_update();   /* (the menu loop does it before each picture) */
    MENU(EVENTS(NEXT_FRAME, FINGER_EV(DOWN, 1, 0.55f, 0.5f), FINGER_EV(MOTION, 1, 0.65f, 0.5f), NEXT_FRAME, KEY(AC_BACK), FINGER_EV(MOTION, 1, 0.5f, 0.5f)), 0, 0, "");
    CHECK(slides == 1 && zoom == 50);
    MENU(EVENTS(NEXT_FRAME, KEY(AC_BACK), FINGER_EV(DOWN, 1, 0.65f, 0.5f), FINGER_EV(UP, 1, 0.65f, 0.5f)), 0, 0, "");
    CHECK(!slides);
    menu_row = MI_SS_SAVE, g_menu_cur = 0;
    MENU(EVENTS(NEXT_FRAME, FINGER_EV(DOWN, 1, 0.5f, 0.5f), NEXT_FRAME, FINGER_EV(UP, 1, 0.5f, 0.5f)), 1, 0, "");
    MENU(EVENTS(KEY(AC_BACK), KEY(RETURN)), 0, 0, "");
    CHECK(keys_off == ONE(SDLK_RETURN));
    MENU(EVENTS(NEXT_FRAME, FINGER_EV(DOWN, 1, 0.5f, 0.5f), NEXT_FRAME, KEY(AC_BACK), FINGER_EV(UP, 1, 0.5f, 0.5f)), 0, 0, "");
    MENU(EVENTS(NEXT_FRAME, FINGER_EV(DOWN, 1, 0.05f, 0.05f), FINGER_EV(UP, 1, 0.05f, 0.05f),
                FINGER_EV(DOWN, 1, 0.5f, 0.5f), FINGER_EV(UP, 1, 0.5f, 0.5f)), 0, 0, "");
    test_held_fingers();
#endif
    menu_row = MI_SS_SAVE, g_menu_cur = 0;
    snprintf(cfg_file, sizeof cfg_file, "/tmp/albw_name_event_test.%d.cfg", (int)getpid());
    test_menu_language();

    if (fails) return 1;
    puts("name events: typed text, one answer, none of its poll's events left for the menu; none after the menu closed: passed");
    return 0;
}
