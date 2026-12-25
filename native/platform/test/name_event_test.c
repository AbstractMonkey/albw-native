/* Name Entry's events (menu.c ALBW_NE_EVENT_BLOCK, the box's own loop included, with ALBW_NE_EDIT_BLOCK) and the Esc
 * menu around it (ALBW_MENU_EVENT_BLOCK: menu_event, menu_search_pad and menu_run's loop), extracted by
 * tools/run_host_tests.sh. Typed text reaches the name; the box's first answer stands; the box takes all events of a
 * poll, so the menu it was opened from never acts on what came with the answer; the menu acts on nothing after the event
 * that closed it. SDL, the window, the drawing and the menu's rows are stand-ins; its queue is a list of frames, as
 * SDL_PollEvent ends one poll at the events pumped for it. Built a second time with ALBW_ANDROID: the touch bridge and
 * the real vpad.c with it, and what the game's fingers hold after the box, the menu or a background pause
 * (qol_plat.c ALBW_BG_PAUSE_BLOCK). */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "name_chars.h"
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
enum { SCREEN_TOP, SCREEN_BOTTOM };
typedef struct { int ww, wh; } Layout;
static Layout g_layout;
static struct { int single_screen, bg_pause; } g_layout_cfg;
static void plat_layout_update(void) {}
static int layout_separate_visible(const void *cfg, int s) { (void)cfg, (void)s; return 1; }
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
static void plat_fullscreen_toggle(int sc) { (void)sc; }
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
static int input_menu_button(int which, int button) { (void)which; return button; }
static void input_require_fresh_press(void) { fresh_press++; }
static void input_capture_reset(void) { captured = 0; }
uint64_t plat_ticks_ns(void) { return 0; }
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
 * none */
enum { MI_SS_SAVE, MI_ZOOM, MI_ZOOM_PREVIEW, MI_LANG, MI_BIND_BASE };
typedef enum { IN_ACTION_COUNT = 1 } InAction;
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
static UiRect g_search_pill;
static int menu_row, saves, found, moves, slides, binds;
static int line, fails;
static void menu_disarm_confirm(void) { g_confirm_mi = -1; }
static void menu_confirm_poll(void) {}   /* (the questions: menu_confirm_test.c) */
static void menu_confirm_event(const SDL_Event *e) { g_input_ns = e->common.timestamp; }
static void menu_confirm_shown(bool swapped) { (void)swapped; }
static void menu_confirm_reset(void) {}
static void menu_confirm_check(uint64_t now) { (void)now; }
static void menu_update_sync(void) {}
/* 100 x 100 pixels: the menu with the row in its middle, a slider in the row's right half for MI_ZOOM */
static void menu_draw(int ww, int wh) {
    (void)ww, (void)wh;
    g_menu_wl = (UiWorkspaceLayout){.m = {.fb_w = 100, .fb_h = 100}, .outer = {10, 10, 80, 80}, .body_clip = {10, 10, 80, 80}, .row_count = 1};
    g_menu_wl.rows[0].active = 1;
    g_menu_wl.rows[0].row = (UiRect){20, 40, 60, 20};
    if (menu_row == MI_ZOOM) g_menu_wl.rows[0].slider_track = (UiRect){50, 40, 30, 20};
    g_menu_wl_valid = 1;
}
static uint32_t input_active_pad(char *name, size_t n) { (void)name, (void)n; return 0; }
static int menu_collect_items(int sec, int *out, int max_n) { (void)sec, (void)max_n; out[0] = menu_row; return g_search_on && !strcmp(g_search_q, "-") ? 0 : 1; }
static int menu_find_item(int mi, int *sec, int *row) { (void)mi; *sec = *row = 0; found++; return 1; }
static void bind_wait_begin(int a);
static void menu_enter_zoom_preview(void) { g_zoom_preview_active = 1, g_menu_open = 0; }
static void menu_activate(int mi, int dir) {
    (void)dir;
    if (mi == MI_SS_SAVE) saves++, g_menu_open = 0;
    if (mi == MI_ZOOM_PREVIEW) menu_enter_zoom_preview();
    if (mi == MI_BIND_BASE) bind_wait_begin(0);
}
static void menu_accept(int mi, int dir) { menu_activate(mi, dir); }
static void menu_move(int d) { (void)d; moves++; }
static int zoom = 50;
static int *slider_ptr(int i, int *lo, int *hi, int *step) { *lo = 0, *hi = 100, *step = 1; return i == MI_ZOOM ? &zoom : NULL; }
static void menu_slider_set(int i, int v) { (void)i; zoom = v, slides++; }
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
#define menu_set_note UNEXPECTED
#define input_active_pad_left UNEXPECTED
#define input_toggle_actions UNEXPECTED
#define input_set_toggle_actions UNEXPECTED
#define input_toggle_reset UNEXPECTED
#define input_save UNEXPECTED
#define ui_osd_toast UNEXPECTED
#define plat_layout_event UNEXPECTED
#define plat_single_screen_flip UNEXPECTED
static const char *bind_action_label(int a) { (void)a; UNEXPECTED(); return ""; }
static const char *input_last_error(void) { UNEXPECTED(); return ""; }
static void menu_search_open(int on);
static void menu_search_jump(int mi);
static void menu_search_pad(void);
#include "menu_event_block.inc"
#ifdef ALBW_ANDROID
#include "vpad.c"
#endif

#define ACUTE "\xCC\x81"   /* U+0301 */
#define KEY(k) {.type = SDL_EVENT_KEY_DOWN, .key = {.key = SDLK_##k, .scancode = SDLK_##k}}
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
    g_zoom_preview_active = moves = slides = binds = qol_events = input_events = geom_events = focus_events = 0;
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
    MENU(EVENTS(NEXT_FRAME, FINGER_EV(DOWN, 1, 0.65f, 0.5f), PAD(BACK), NEXT_FRAME, FINGER_EV(UP, 1, 0.65f, 0.5f), KEY(ESCAPE),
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
    MENU(EVENTS(NEXT_FRAME, FINGER_EV(DOWN, 1, 0.65f, 0.5f), NEXT_FRAME, KEY(AC_BACK), FINGER_EV(MOTION, 1, 0.5f, 0.5f)), 0, 0, "");
    CHECK(slides == 1 && zoom == 50);
    MENU(EVENTS(NEXT_FRAME, KEY(AC_BACK), FINGER_EV(DOWN, 1, 0.65f, 0.5f)), 0, 0, "");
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

    if (fails) return 1;
    puts("name events: typed text, one answer, none of its poll's events left for the menu; none after the menu closed: passed");
    return 0;
}
