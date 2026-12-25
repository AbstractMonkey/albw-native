/* The Esc menu's questions (quit, restart, reset the bindings, switch the save folder, install an update, the game's
 * language): menu.c itself, up to the menu's own loop (tools/run_host_tests.sh cuts off the title hint and Name Entry
 * behind it), with ui_layout.c, layout.c and the text tables. SDL, the GL drawing (it keeps a picture's texts), input.c
 * and platform.c are stand-ins; the save folders are files in a temporary folder. An answer counts only when its question
 * has been on the screen; no question outlives its row's selection, its time, its place in the visible list or the
 * language picker; it is answered in every language, also where its buttons stand below it; a save folder that cannot be
 * copied changes no save. Built a second time with ALBW_ANDROID: the touch bridge, the Back key and the real vpad.c. */
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdio_ext.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "input.h"
#include "layout.h"
#include "pacing.h"
#include "platform.h"
#include "qol.h"
#include "ui_layout.h"
#include "update_ui.h"
#include "../../runtime/savestate.h"

/* name_event_test.c's SDL: the events and their queue (FRAME_END ends a poll). A frame here lasts as long as it says, and
 * says what its window is and whether its picture gets there. An event's timestamp in a test is its age in the poll that
 * finds it (none: 1 ns); pump_stamps: as on X11, where SDL stamps an event when it finds it, not when it was made */
#define SDL_PollEvent queue_poll
#define SDL_GL_SwapWindow swap_queue
#define SDL_RaiseWindow raise_queue
#include "sdl_events_block.inc"
#undef SDL_PollEvent
#undef SDL_GL_SwapWindow
#undef SDL_RaiseWindow
static uint64_t ticks = 1000000000ull;
static int frame_ms, swap_ms, window_flags, swap_fails, pump_stamps, raised;
static bool SDL_GL_SwapWindow(SDL_Window *w) { ticks += (uint64_t)swap_ms * 1000000u; return !(swap_fails & *w); }
static void SDL_RaiseWindow(SDL_Window *w) { raised = *w; }
static void view(float w, float h, float ds);   /* the window's size and the display's scale (on a phone: its text size) */
static void meanwhile(const char *what);   /* what changes without the player's doing */
static bool SDL_PollEvent(SDL_Event *e) {
    static uint64_t cycle;   /* when this poll began; 0: it has ended */
    int any = queued;
    if (!cycle) cycle = ticks;
    if (queue_poll(e)) {
        uint64_t age = e->common.timestamp ? e->common.timestamp : 1;
        e->common.timestamp = pump_stamps ? ticks : age < cycle ? cycle - age : 1;
        return true;
    }
    cycle = 0;
    frame_ms = any ? e->window.windowID : 10;
    if (any) window_flags = e->motion.state, swap_fails = e->display.displayID;
    if (any && e->tfinger.x > 0.0f) view(e->tfinger.x, e->tfinger.y, e->motion.x);
    if (any && e->text.text) meanwhile(e->text.text);
    return false;
}

static int fails, line;
#define FAIL(...) do { fprintf(stderr, "menu_confirm_test.c:%d: ", line); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fails++; } while (0)
#define CHECK(x) do { line = __LINE__; if (!(x)) FAIL("not so: %s", #x); } while (0)

/* ---- the drawing: a picture's texts */
static char picture[8192];

static void drawn(const char *s) {
    size_t n = strlen(picture);
    snprintf(picture + n, sizeof picture - n, "%s\n", s);
}
#ifdef ALBW_ANDROID
#define VPAD_SHIM_MENU
#define ui_begin shim_begin   /* (this file's own below) */
#define input_pad_count shim_pad_count
#include "vpad_shim.inc"
#undef ui_begin
#undef input_pad_count
static void vpad_follow(const SDL_Event *e);
int albw_choose_textures(void) { return 0; }
#else
static LayoutConfig g_layout_cfg;
static Layout g_layout;
static void plat_layout_update(void) {}
typedef struct { float r, g, b, a; } UiCol;
static void ui_end(void) {}
static void ui_circle(float x, float y, float r, UiCol c) { (void)x, (void)y, (void)r, (void)c; }
static void ui_round_rect(UiRect r, float rad, UiCol c) { (void)r, (void)rad, (void)c; }
static void ui_round_rect_outline(UiRect r, float rad, float w, UiCol c) { (void)r, (void)rad, (void)w, (void)c; }
#endif
#include "ui_colors.inc"   /* ui_draw.c's */
int g_ui_touch_seen;
static int no_gl;   /* nothing can be drawn */
static int ui_begin(int w, int h) { (void)w, (void)h; if (no_gl) return 0; picture[0] = 0; return 1; }
static float uid_minf(float a, float b) { return a < b ? a : b; }
static float uid_maxf(float a, float b) { return a > b ? a : b; }
static float uid_clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static UiCol ui_col_alpha(UiCol c, float a) { c.a *= a; return c; }
static void ui_rect(UiRect r, UiCol c) { (void)r, (void)c; }
static void ui_push_scissor(UiRect r) { (void)r; }
static void ui_pop_scissor(void) {}
static int ui_gl_init(void) { return 1; }
static int ui_lang_use(int lang) {
    menu_lang_set(lang);
    ui_text_set_rtl(lang == ML_AR);
    return lang;
}
static int plat_system_languages(char out[][24], int max) { (void)out, (void)max; return 0; }
static void ui_text_drawn(UiRect r, const UiTextLines *t, UiCol c, const char *s) { (void)r, (void)t, (void)c; drawn(s); }
static void ui_text_fitted(UiRect r, float px, float min_px, UiCol c, const char *s) { (void)r, (void)px, (void)min_px, (void)c; drawn(s); }
static void ui_draw_lang_button(const UiHeaderLayout *h, float dp, const char *name, int focus, int hover) { (void)h, (void)dp, (void)name, (void)focus, (void)hover; }
static void ui_draw_lang_picker(const UiLangPicker *p, const UiMetrics *m, const char *const names[ML_COUNT], int tick, int sel,
                                const char *ok, const char *cancel) { (void)p, (void)m, (void)names, (void)tick, (void)sel, (void)ok, (void)cancel; }
static float display = 1.0f;   /* its scale */
static void ui_text_centered_y(UiRect r, int align, float pad, float px, UiCol c, const char *s) { (void)r, (void)align, (void)pad, (void)px, (void)c; drawn(s); }
static void ui_text_sign(UiRect r, float pad, float px, UiCol c, const char *s) { (void)r, (void)pad, (void)px, (void)c; drawn(s); }
static void ui_text_clipped_left(UiRect r, float pad, float px, UiCol c, const char *s) { (void)r, (void)pad, (void)px, (void)c; drawn(s); }
static void ui_draw_wrapped_text(UiRect r, float px, UiCol c, const char *s, float gap) { (void)r, (void)px, (void)c, (void)gap; drawn(s); }
static void ui_draw_live_preview(const UiWorkspaceLayout *wl, int zoom, const char *note, int paused) { (void)wl, (void)zoom, (void)note, (void)paused; }
static void ui_get_menu_metrics(SDL_Window *w, int fb_w, int fb_h, UiMetrics *out) {
    (void)w;
#ifdef ALBW_ANDROID
    int touch = 1;
#else
    int touch = 0;
#endif
    ui_compute_metrics(out, fb_w, fb_h, 1.0f, display, g_layout_cfg.ui_scale, touch, 0, 0, 0, 0, 0);
#ifdef ALBW_ANDROID
    ui_metrics_phone(out, display);
#endif
}
static void ui_osd_toast(const char *name, const char *value, int kind, int ms) { (void)name, (void)value, (void)kind, (void)ms; }
int g_osd_count;

/* ---- platform.c and the game: what a question can start is counted */
static int restarts, installs, state_saves, state_loads, resets;
static int asked_slot, warped, spawned, flips;   /* the slot of the last save or load; course * 100 + room; 1 + the enemy's number */
static int pages;   /* of the releases, opened */
static int window = 1, window2 = 2, context, *win = &window, *win_bottom, *ctx = &context;
static int g_separate, g_gamescope, g_menu_open, g_menu_cur, g_menu_sel, g_quit_req, g_ss_slot;
int g_zoom_preview_active;
int g_dbg_eft_off, g_dbg_fog_off, g_dbg_show_fps, g_dbg_speed = 100, g_fps_env, g_layout_editing;
static char g_menu_note[UI_NOTE_BYTES];
static LayoutEdit g_layout_edit;
static PaceSub g_sub;
static int g_sub_reason, g_sub_force;
static struct { int vsync; } cfg = {1};
#define SS_SLOTS_UI 10
static const struct { const char *label; int rooms; } dbg_courses[] = {{"Lorule", 3}};
#define DBG_COURSES 1
enum { INTERP_CFG_PAUSE, RMB_PAUSE_MENU, GL_RENDERER_ = 0 };
enum { SDL_WINDOW_FULLSCREEN = 1, SDL_WINDOW_OCCLUDED = 4, SDL_WINDOW_HIDDEN = 8, SDL_WINDOW_MINIMIZED = 0x40 };
uint64_t plat_ticks_ns(void) { return ticks; }
static int held, held_then;   /* the game's saves are held (albw_save_hold); they were at the last restart */
static void plat_restart(void) { restarts++, held_then = held, g_menu_open = 0; }   /* (does not return in the game) */
void plat_shutdown(void) {}
static void test_exit(int rc) { installs += rc == ALBW_UPD_EXIT_INSTALL, g_menu_open = 0; }
static int64_t slots[SS_SLOTS_UI];   /* when the state in each was saved; 0: there is none */
static void albw_ss_request_(int op, int slot) { state_saves += op == 1, state_loads += op == 2, asked_slot = slot; }
__attribute__((weak)) void albw_ss_request(int op, int slot);
void albw_ss_request(int op, int slot) { albw_ss_request_(op, slot); }
int albw_ss_slot_when(int slot, int64_t *when, int *older) { *when = slots[slot], *older = 0; return slots[slot] != 0; }
uint32_t albw_ss_note_seq(void) { return 0; }
int albw_ss_note_kind(int *slot, const char **why) { *slot = 0, *why = ""; return 0; }
static SDL_Window *plat_window_of(int s) { return s == SCREEN_BOTTOM && win_bottom ? win_bottom : win; }
static void plat_window_layout(int s, Layout *l) { (void)s; *l = g_layout; }
static void plat_composite(const Layout *l) { (void)l; }
static void plat_layout_changed(void) { plat_layout_update(); }
static void plat_layout_cursor(int w) { (void)w; }
static void plat_layout_event(const SDL_Event *e) { (void)e; }
static void plat_layout_title(void) {}
static void plat_apply_vsync(void) {}
static void plat_apply_render_scale(int s) { (void)s; }
static int render_get_scale(void) { return 1; }
static void plat_check_display_vsync(void) {}
static int plat_frame_rate(void) { return 60; }
static void plat_frame_rate_apply(int again) { (void)again; }
static void plat_fullscreen_set(int on) { (void)on; }
static void plat_fullscreen_toggle(int sc) { (void)sc; }
static void plat_set_windows(int sep, int save) { (void)sep, (void)save; }
static void plat_separate_cycle(int back) { (void)back; }
static void plat_single_screen_flip(void) { flips++, g_layout_cfg.show_bottom ^= 1; }
static void plat_single_screen_set(int on) { g_layout_cfg.single_screen = on; }
static int plat_widescreen_effective(void) { return 0; }
static void plat_widescreen_set(int on) { (void)on; }
static void plat_window_geom_event(int id) { (void)id; }
static void plat_windows_visibility(void) {}
static int plat_zoom_set(int v) { g_layout_cfg.zoom = v; return 0; }
static void plat_qol_bg_sync(void) {}
static void plat_qol_cursor_show(void) {}
static void plat_qol_event(const SDL_Event *e) { (void)e; }
static void plat_qol_report(void) {}
static void plat_rumble_focus_sync(void) {}
static void plat_rumble_pause_set(int why, int on) { (void)why, (void)on; }
static void interp_note_cfg_event(int why) { (void)why; }
static void pace_restart(void) {}
static void pace_to(uint64_t now, int hz);
int cfg_language_forced(void) { return 0; }
static int albw_rom_usa(void) { return 0; }
static int aud_out_list_devices(char (*names)[128], int max) { (void)names, (void)max; return 0; }
static int aud_out_set_device(const char *name) { (void)name; return 0; }
static void aud_out_set_volume(float v) { (void)v; }
static void rumble_set_level(int v) { (void)v; }
static void rumble_set_sustain(float v) { (void)v; }
static int rumble_master_locked(void) { return 0; }
static void rumble_hooks_set_low_hp(int on) { (void)on; }
static int in_game;   /* the tools of the section Advanced have something to do: a room with two enemies */
static int dbg_in_game(void) { return in_game; }
static int dbg_area(int *c, int *r) { (void)c, (void)r; return 0; }
static const char *const enemies[] = {"EnemyRat", "EnemyBat"};
static const char *dbg_enemy_here(int k, int *n) { if (n) *n = in_game * 2; return in_game && k >= 0 && k < 2 ? enemies[k] : NULL; }
static void dbg_request_warp(int c, int r) { warped = c * 100 + r; }
static int dbg_request_spawn(const char *e) { spawned = e == enemies[1] ? 2 : 1; return 1; }
static unsigned SDL_GetWindowFlags(SDL_Window *w) { return *w == 1 ? (unsigned)window_flags : 0; }
static const char *SDL_GetPlatform(void) { return "test"; }
static const char *SDL_GetError(void) { return ""; }
static bool SDL_SetClipboardText(const char *s) { (void)s; return true; }
static bool SDL_OpenURL(const char *s) { (void)s; return true; }
static bool SDL_CreateDirectory(const char *s) { (void)s; return true; }
#define glGetString(e) ((const uint8_t *)"test")

/* ---- the update */
static const char *update = "v9.9.9";
int update_ui_available(char *v, size_t n) { snprintf(v, n, "%s", update); return 1; }
static int notice = ALBW_UPD_NOTICE_NONE, notices;   /* ... put off or skipped */
int update_ui_notice_state(void) { return notice; }
int update_ui_can_install(void) { return 1; }
static const char *update_state = "Checking...";
void update_ui_status_text(char *buf, size_t n) { ui_fmt(buf, n, "%s", update_state); }
int update_ui_write_install_request(void) { return 0; }
const char *update_ui_startup_status(void) { return ""; }
void update_ui_set_enabled(int on) { (void)on; }
int update_ui_poll(void) { return 0; }
int update_ui_open_releases(void) { pages++; return 0; }
const char *update_ui_last_error(void) { return ""; }
int update_ui_later(void) { notices++; return 0; }
int update_ui_skip(int on) { (void)on; notices++; return 0; }

/* ---- input.c: one controller at a time */
static InputConfig input;
static uint32_t active_pad = 1;
void input_get_config(InputConfig *c) { *c = input; }
void input_defaults(InputConfig *c) { memset(c, 0, sizeof *c); }
int input_set_config(const InputConfig *c) { input = *c; return 0; }
int input_save(const char *path) { (void)path; resets++; return 0; }
int input_reload(void) { return 0; }
const char *input_config_path(void) { return "input.cfg"; }
const char *input_last_error(void) { return ""; }
static int walk_speed = IN_WALK_DEFAULT;
int input_walk_speed(void) { return walk_speed; }
void input_set_walk_speed(int v) { walk_speed = v; }
uint32_t input_toggle_actions(void) { return 0; }
void input_set_toggle_actions(uint32_t a) { (void)a; }
void input_toggle_reset(void) {}
uint32_t input_active_pad(char *name, size_t n) { if (name && n) snprintf(name, n, "pad"); return active_pad; }
int input_active_pad_guid(char *guid, size_t n) { snprintf(guid, n, "pad"); return 0; }
int input_active_pad_left(uint32_t armed, uint32_t before, uint32_t after) { return before == armed && after != armed; }
int input_effective_binding(uint32_t id, InAction a, char *out, size_t n) { (void)id, (void)a, (void)out, (void)n; return -1; }
static int own_bind;   /* the controller has a button of its own for the first action */
InputPadProfile *input_edit_profile(InputConfig *c, const char *guid, int field, int *own) {
    (void)guid;
    *own = own_bind && field == 0;
    return *own ? &c->overrides[0] : &c->pad;
}
int input_check_binding(const char *b, int kb, InAction a, char *err, size_t n) { (void)b, (void)kb, (void)a, (void)err, (void)n; return 0; }
void input_pad_reset_arm(InputPadReset *r) { memset(r, 0, sizeof *r); }
int input_pad_reset_apply(const InputPadReset *r, InputConfig *c) { (void)r, (void)c; return 0; }
void input_menu_labels(uint32_t id, InputMenuLabels *L) { (void)id; *L = (InputMenuLabels){"A", "B", "X", "Y"}; }
int input_menu_button(uint32_t id, int b) { (void)id; return b; }
int input_menu_stick(void) { return 0; }
void input_suppress_scancode_until_release(int sc) { (void)sc; }
void input_suppress_pad_button_until_release(uint32_t id, int b) { (void)id, (void)b; }
void input_require_fresh_press(void) {}
void input_suppress_held(void) {}
int albw_title_shown(void) { return 0; }
void input_capture_reset(void) {}
#ifdef ALBW_ANDROID
int input_pad_count(void) { return t_pads; }
#else
int input_pad_count(void) { return 0; }
#endif
int input_capture(char *out, size_t n, uint32_t *id) { (void)out, (void)n, (void)id; return 0; }
#ifdef ALBW_ANDROID
#define input_handle_event(e) ((void)((e)->type == SDL_EVENT_GAMEPAD_REMOVED && (t_pads = 0)))
#else
#define input_handle_event(e) ((void)(e))
#endif

/* ---- the save folders: DIR/save the game's, DIR/save-sets/NAME a set, DIR/save-backup */
static char dir[64], save_root[80];
static int saving;   /* the game is saving */
int albw_save_hold(void) { if (!saving) held = 1; return !saving; }
void albw_save_release(void) { held = 0; }
static int scan_ms;   /* a slow disk: how long the list of the folders takes */
const char *albw_save_root(void) { return save_root; }
int albw_list_subdirs(const char *d, char (*names)[64], int max) {
    int n = 0;
    ticks += (uint64_t)scan_ms * 1000000u;
    DIR *h = opendir(d);
    for (struct dirent *e; h && n < max && (e = readdir(h));) {
        struct stat st;
        char p[400];
        snprintf(p, sizeof p, "%s/%s", d, e->d_name);
        if (e->d_name[0] != '.' && !stat(p, &st) && S_ISDIR(st.st_mode)) snprintf(names[n++], 64, "%.63s", e->d_name);
    }
    if (h) closedir(h);
    return n;
}
/* what menu.c asks of the disk; the fault_at-th call of the kind fault_op fails (fault_stays: and all after it) */
enum { F_NONE, F_FOPEN, F_OPEN, F_FDOPEN, F_FREAD, F_FWRITE, F_FFLUSH, F_FSYNC, F_FCLOSE, F_RENAME, F_MKDIR, F_STAT, F_LSTAT, F_REMOVE, F_READLINK, F_KINDS };
static int fault_op, fault_at, fault_stays, faults;
static FILE *fault_file;   /* the one whose read has failed */
static void fault(int op, int at, int stays) { fault_op = op, fault_at = at, fault_stays = stays, faults = 0; }
static int hit(int op) {
    if (op != fault_op || !fault_at || --fault_at) return 0;
    fault_at = fault_stays, faults++;
    errno = op == F_FSYNC || op == F_FREAD ? EIO : EACCES;
    return 1;
}
static void changes(void) { if (!held) FAIL("a save folder's files change, and the game could save meanwhile"); }
static FILE *test_fopen(const char *p, const char *mode) { return hit(F_FOPEN) ? NULL : fopen(p, mode); }
static int test_open(const char *p, int flags, int mode) { changes(); return hit(F_OPEN) ? -1 : open(p, flags, mode); }
static FILE *test_fdopen(int fd, const char *mode) { return hit(F_FDOPEN) ? NULL : fdopen(fd, mode); }
static size_t test_fread(void *b, size_t n, size_t k, FILE *f) { if (!hit(F_FREAD)) return fread(b, n, k, f); fault_file = f; return 0; }
static int test_ferror(FILE *f) { return f == fault_file || ferror(f); }
static size_t test_fwrite(const void *b, size_t n, size_t k, FILE *f) { return hit(F_FWRITE) ? 0 : fwrite(b, n, k, f); }
static int test_fflush(FILE *f) { if (!hit(F_FFLUSH)) return fflush(f); __fpurge(f); return EOF; }   /* what it held is lost */
static const char *vanishes;   /* a file that another program removes while the second copy is written */
static int vanish_at;
static int test_fsync(int fd) { if (vanishes && !--vanish_at) unlink(vanishes); return hit(F_FSYNC) ? -1 : fsync(fd); }
static int test_fclose(FILE *f) { if (f == fault_file) fault_file = NULL; int rc = fclose(f); return hit(F_FCLOSE) ? EOF : rc; }
static const char *at(const char *fmt, ...);
static int repoints;   /* another program makes the link savedata lead to synced2 once the first copy has a save's place */
static int test_rename(const char *a, const char *b) {
    changes();
    if (hit(F_RENAME) || rename(a, b)) return -1;
    if (repoints) {
        repoints = 0;
        CHECK(!remove(at("save/savedata")) && !symlink("../synced2", at("save/savedata")));
    }
    return 0;
}
static ssize_t test_readlink(const char *p, char *b, size_t n) { return hit(F_READLINK) ? -1 : readlink(p, b, n); }
static int test_mkdir(const char *p, int mode) { return hit(F_MKDIR) ? -1 : mkdir(p, (mode_t)mode); }
static int big_inodes;   /* what is there has an inode number that the 32-bit program's stat cannot report */
static int too_big(int rc) { if (rc || !big_inodes) return rc; errno = EOVERFLOW; return -1; }
static int test_stat(const char *p, struct stat *st) { return hit(F_STAT) ? -1 : too_big(stat(p, st)); }
static int test_lstat(const char *p, struct stat *st) { return hit(F_LSTAT) ? -1 : too_big(lstat(p, st)); }
static int no_remove;
static int test_remove(const char *p) { changes(); return hit(F_REMOVE) || no_remove ? -1 : remove(p); }
static char said[4096];   /* what menu.c wrote to stderr since it was emptied */
static int test_fprintf(FILE *f, const char *fmt, ...) {
    size_t n = strlen(said);
    va_list v;
    va_start(v, fmt);
    vsnprintf(said + n, sizeof said - n, fmt, v);
    va_end(v);
    return fputs(said + n, f);
}

#define PLAT_UPDATE_UI_SEPARATE
#define _exit test_exit
#define fopen(...) test_fopen(__VA_ARGS__)
#define open(...) test_open(__VA_ARGS__)
#define fdopen(...) test_fdopen(__VA_ARGS__)
#define fread(...) test_fread(__VA_ARGS__)
#define ferror(...) test_ferror(__VA_ARGS__)
#define fwrite(...) test_fwrite(__VA_ARGS__)
#define fflush(...) test_fflush(__VA_ARGS__)
#define fsync(...) test_fsync(__VA_ARGS__)
#define fclose(...) test_fclose(__VA_ARGS__)
#define rename(...) test_rename(__VA_ARGS__)
#define mkdir(...) test_mkdir(__VA_ARGS__)
#define stat(...) test_stat(__VA_ARGS__)
#define lstat(...) test_lstat(__VA_ARGS__)
#define remove(...) test_remove(__VA_ARGS__)
#define readlink(...) test_readlink(__VA_ARGS__)
#define fprintf(...) test_fprintf(__VA_ARGS__)
int plat_text_entry(const char *initial, char *out, size_t n, unsigned max_len);
#include "menu_open_block.inc"
#undef fopen
#undef open
#undef fdopen
#undef fread
#undef ferror
#undef fwrite
#undef fflush
#undef fsync
#undef fclose
#undef rename
#undef mkdir
#undef stat
#undef lstat
#undef remove
#undef readlink
#undef fprintf
#undef _exit
int plat_text_entry(const char *initial, char *out, size_t n, unsigned max_len) { (void)initial, (void)max_len; snprintf(out, n, "%s", ""); return 0; }
static char *ne_last(char *s) { return s + strlen(s) - 1; }
static void plat_qol_slot_preview(const UiWorkspaceLayout *wl, int slot, int row) { (void)wl, (void)slot, (void)row; }
static void plat_qol_menu_drawn(int fb_w, int fb_h) { (void)fb_w, (void)fb_h; }
#ifdef ALBW_ANDROID
#include "vpad.c"
#endif

/* ---- the menu over some events */
static int ended;      /* the events are over and the menu is still open */
static int question;   /* ... with this row's question */
static int binding;    /* ... and a binding that waits */
static int picking;    /* ... and the open language picker */
static int shown;      /* ... the last picture has a Confirm button, inside the visible list */
static int next_h;     /* the window's height from the second picture on */
static int tiny;       /* a window that has no place for the question */
static const int usual[][2] = {{320, 240}, {400, 240}, {240, 320}, {480, 272}, {640, 360}, {360, 640}, {800, 480}, {1280, 720}, {1280, 800}, {1080, 2400}, {3840, 2160}};
static void size(int w, int h) {
    g_layout.ww = w, g_layout.wh = h;
#ifdef ALBW_ANDROID
    t_ww = w, t_wh = h;
#endif
}
static void view(float w, float h, float ds) { size((int)w, (int)h), display = ds; }
static void meanwhile(const char *what) {
    if (!strcmp(what, "a state is saved")) slots[g_ss_slot]++;
    else if (!strcmp(what, "a newer update")) update = "v9.9.10";
    else if (!strcmp(what, "the check is over")) update_state = "Up to date";
    else if (!strcmp(what, "another controller")) active_pad = 2;
    else if (!strcmp(what, "another shared button")) strcpy(input.pad.bind[0], "y");
    else if (!strcmp(what, "the other screen")) g_layout_cfg.show_bottom ^= 1;
    else abort();
}
static void pace_to(uint64_t now, int hz) {
    (void)now, (void)hz;
    ticks += (uint64_t)frame_ms * 1000000u;
    if (next_h) size(g_layout.ww, next_h), next_h = 0;
    if (queued) return;
    ended = 1, question = g_confirm_mi, binding = g_bind_wait >= 0, picking = g_lang_pick, shown = 0;
    for (int i = 0; i < g_menu_wl.row_count; i++) {
        UiRect b = g_menu_wl.rows[i].confirm_btn, c = g_menu_wl.body_clip;
        if (b.w <= 0.0f || tiny) continue;
        if (b.y < c.y || b.y + b.h > c.y + c.h) FAIL("a question outside the visible list");
        shown++;
    }
    if (shown != (question >= 0) && !tiny) FAIL("%d question(s) in the picture, row %d's asked", shown, question);
    g_menu_open = 0;
}
static int row_of(int mi) {
    int s, r;
    if (!menu_find_item(mi, &s, &r)) { FAIL("no row %d", mi); return 0; }
    g_menu_cur = s;
    return r;
}
#define FRAME(ms) {.type = FRAME_END, .window = {ms}}
#define FRAME_IS(ms, flags) {.type = FRAME_END, .window = {ms}, .motion = {.state = SDL_WINDOW_##flags}}
#define FRAME_LOST(ms, windows) {.type = FRAME_END, .window = {ms}, .display = {windows}}   /* their swaps fail */
#define FRAME_WHEN(ms, what) {.type = FRAME_END, .window = {ms}, .text = {what}}   /* meanwhile() before its picture */
#define FRAME_VIEW(ms, w, h, ds) {.type = FRAME_END, .window = {ms}, .tfinger = {.x = w, .y = h}, .motion = {.x = ds}}   /* drawn like this from now on */
/* the menu opened with the row mi selected, and drawn unless the first events are there already, then the events */
static int undrawn;
static void run(int mi, const SDL_Event *e, int n) {
    g_menu_open = 1;
    g_menu_scroll_y = 0.0f;
    g_menu_sel = row_of(mi);
    set_scanned = 0;
    queue[0] = (SDL_Event)FRAME(10);
    memcpy(queue + !undrawn, e, (size_t)n * sizeof *e);
    queued = n + !undrawn;
    raised = window_flags = swap_fails = ended = binding = picking = shown = restarts = installs = state_saves = state_loads = resets = g_quit_req = 0;
    asked_slot = -1, warped = spawned = flips = pages = notices = 0;
    question = -1;
    picture[0] = 0;
    menu_run();
    if (!ended && !g_quit_req && !restarts && !installs && !state_saves && queued) queued = 0;
    if (held) FAIL("the menu is over and the game's saves are still held");
    held = 0;
}
#define EVENTS(...) (const SDL_Event[]){__VA_ARGS__}, (int)(sizeof((const SDL_Event[]){__VA_ARGS__}) / sizeof(SDL_Event))
#define RUN line = __LINE__, run
#define KEY(k) {.type = SDL_EVENT_KEY_DOWN, .key = {.key = SDLK_##k, .scancode = SDLK_##k}}
#define KEY_AGO(k, ms) {.type = SDL_EVENT_KEY_DOWN, .common = {ms * 1000000ull}, .key = {.key = SDLK_##k, .scancode = SDLK_##k}}
#define KEY_IN(k, w) {.type = SDL_EVENT_KEY_DOWN, .key = {.key = SDLK_##k, .scancode = SDLK_##k, .windowID = w}}
#define WINDOW(what) {.type = SDL_EVENT_WINDOW_##what, .window = {1}}
#define KEY_REPEAT(k) {.type = SDL_EVENT_KEY_DOWN, .key = {.key = SDLK_##k, .scancode = SDLK_##k, .repeat = true}}
#define PAD(b) {.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN, .gbutton = {1, SDL_GAMEPAD_BUTTON_##b}}
#define AT(r) .x = (r).x + (r).w * 0.5f, .y = (r).y + (r).h * 0.5f
#define CLICK(r) {.type = SDL_EVENT_MOUSE_BUTTON_DOWN, .button = {.button = SDL_BUTTON_LEFT, .windowID = 1, AT(r)}}
#define HOVER(r) {.type = SDL_EVENT_MOUSE_MOTION, .motion = {.windowID = 1, AT(r)}}
#define DRAG(px, py) {.type = SDL_EVENT_MOUSE_MOTION, .motion = {.windowID = 1, .state = SDL_BUTTON_LMASK, .x = px, .y = py}}
#define WHEEL(d) {.type = SDL_EVENT_MOUSE_WHEEL, .wheel = {.windowID = 1, .y = d}}
#define FINGER(what, r) {.type = SDL_EVENT_FINGER_##what, .tfinger = {.x = ((r).x + (r).w * 0.5f) / g_layout.ww, .y = ((r).y + (r).h * 0.5f) / g_layout.wh}}
#define TAP(r) FINGER(DOWN, r), FINGER(UP, r)
#ifdef ALBW_ANDROID
#define PRESS TAP
#else
#define PRESS CLICK
#endif

/* a row's place, and its Confirm button's while its question is open, in the menu as it opens on it */
static UiRect place(int mi) { run(mi, NULL, 0); return g_menu_wl.rows[g_menu_sel].row; }
static UiRect row_place(int open_on, int mi) { run(open_on, NULL, 0); return g_menu_wl.rows[row_of(mi)].row; }
static UiRect confirm_place(int mi) {
    run(mi, EVENTS(KEY(RETURN)));
    if (question != mi) FAIL("row %d asks nothing", mi);
    return g_menu_wl.rows[g_menu_sel].confirm_btn;
}

/* ---- the save folders' files */
static char at_[4][400];
static const char *at(const char *fmt, ...) {
    static int k;
    char *p = at_[k++ & 3];
    int n = snprintf(p, sizeof *at_, "%s/", dir);
    va_list v;
    va_start(v, fmt);
    vsnprintf(p + n, sizeof *at_ - (size_t)n, fmt, v);
    va_end(v);
    return p;
}
static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fputs(text, f);
    fclose(f);
}
static int holds(const char *path, const char *text) {
    char b[64] = "";
    FILE *f = fopen(path, "rb");
    if (!f) return !text;
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    return text && n == strlen(text) && !memcmp(b, text, n);
}
static int files_in(const char *path) {
    int n = 0;
    DIR *h = opendir(path);
    for (struct dirent *e; h && (e = readdir(h));) n += e->d_name[0] != '.';
    if (h) closedir(h);
    return n;
}
/* the game's saves "live0", "live1", "common" and the sets: a (files a0, a1), b (b0, in savedata/) and empty */
static void saves(void) {
    char cmd[200];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'/*", dir);
    if (system(cmd)) exit(1);
    snprintf(save_root, sizeof save_root, "%s/save", dir);
    const char *const dirs[] = {"save", "save/savedata", "save-sets", "save-sets/a", "save-sets/b", "save-sets/b/savedata", "save-sets/empty"};
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; i++) mkdir(at("%s", dirs[i]), 0755);
    put(at("save/savedata/Save_0.bin"), "live0");
    put(at("save/savedata/Save_1.bin"), "live1");
    put(at("save/savedata/SaveCommon.bin"), "common");
    put(at("save-sets/a/Save_0.bin"), "a0");
    put(at("save-sets/a/Save_1.bin"), "a1");
    put(at("save-sets/b/savedata/Save_0.bin"), "b0");
    set_n = set_sel = 0;
}
static void choose(const char *set) {
    set_scan();
    for (int i = 0; i < set_n; i++) if (!strcmp(set_names[i], set)) set_sel = i;
    CHECK(set_n && !strcmp(set_names[set_sel], set));
}
#define LIVE(a, b, c) (holds(at("save/savedata/Save_0.bin"), a) && holds(at("save/savedata/Save_1.bin"), b) && \
                       holds(at("save/savedata/SaveCommon.bin"), c) && files_in(at("save/savedata")) == !!(a) + !!(b) + !!(c))

/* a question answered once: what it starts, and nothing else */
static int acted(int mi) {
    int n = mi == MI_QUIT ? g_quit_req : mi == MI_UPD_INSTALL ? installs : mi == MI_BIND_RESET ? resets : restarts;
    int all = g_quit_req + installs + resets + restarts + state_saves + state_loads;
    if (all != n) FAIL("row %d started something else", mi);
    return n;
}

/* Q1: two presses in one poll, or before anyone can have read the question, ask; one after that answers */
static void test_seen(void) {
    static const int rows[] = {MI_QUIT, MI_RESET, MI_BIND_RESET, MI_SET_LOAD, MI_UPD_INSTALL, MI_LANG};
    const SDL_Event press[3] = {KEY(RETURN), PAD(SOUTH), KEY(SPACE)};
    for (size_t i = 0; i < sizeof rows / sizeof *rows; i++)
        for (int p = 0; p < 3; p++) {
            int mi = rows[i];
            saves();
            choose("a");
            RUN(mi, EVENTS(press[p], press[p]));
            if (acted(mi) || question != mi) FAIL("row %d, press %d: two presses in one poll answered a question never shown", mi, p);
            RUN(mi, EVENTS(press[p], FRAME(10), press[p]));
            if (acted(mi) || question != mi) FAIL("row %d, press %d: answered 10 ms after the question", mi, p);
            saves();
            RUN(mi, EVENTS(press[p], FRAME(10), FRAME(400), press[p]));
            if (acted(mi) != 1) FAIL("row %d, press %d: the answer after 400 ms did nothing", mi, p);
            saves();   /* (its backup folder is named by the second) */
            RUN(mi, EVENTS(press[p], FRAME(10), FRAME(100), FRAME(100), FRAME(100), FRAME(100), press[p]));
            if (acted(mi) != 1) FAIL("row %d, press %d: the answer after four pictures of 100 ms did nothing", mi, p);
            saves();
            RUN(mi, EVENTS(press[p], FRAME(340), press[p]));
            if (acted(mi) || question != mi) FAIL("row %d, press %d: answered 340 ms after the question", mi, p);
            RUN(mi, EVENTS(press[p], FRAME(360), press[p]));
            if (acted(mi) != 1) FAIL("row %d, press %d: the answer after 360 ms did nothing", mi, p);
            saves();
            /* the picture reaches the screen late: a press made before that is no answer */
            swap_ms = 400;
            RUN(mi, EVENTS(press[p], FRAME(10), press[p]));
            swap_ms = 0;
            if (acted(mi) || question != mi) FAIL("row %d, press %d: answered while its picture was on the way", mi, p);
            saves();
            /* a slow frame: the question's time starts with its picture */
            RUN(mi, EVENTS(FRAME(10), press[p], FRAME(400), press[p]));
            if (acted(mi) != 1) FAIL("row %d, press %d: the answer to a picture of 400 ms did nothing", mi, p);
        }
    /* no picture: no answer, however late, also when the last picture there was asks something */
    for (int asked = 0; asked < 2; asked++) {
        run(MI_QUIT, EVENTS(KEY(RETURN)));
        if (!asked) run(MI_QUIT, NULL, 0);
        no_gl = 1;
        RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(1000), FRAME(1000), KEY(RETURN)));
        CHECK(!g_quit_req && question == MI_QUIT);
        no_gl = 0;
    }
    /* another language is another question */
    RUN(MI_LANG, EVENTS(KEY(RIGHT), FRAME(10), FRAME(400), KEY(RIGHT), KEY(RETURN)));
    CHECK(!restarts && question == MI_LANG);
#ifndef ALBW_ANDROID   /* (there a finger, test_touch) */
    /* the mouse */
    UiRect row = place(MI_QUIT), yes = confirm_place(MI_QUIT);
    RUN(MI_QUIT, EVENTS(CLICK(row), CLICK(yes), FRAME(10), CLICK(yes)));
    CHECK(!g_quit_req && question == MI_QUIT);
    RUN(MI_QUIT, EVENTS(CLICK(row), FRAME(10), FRAME(400), CLICK(yes)));
    CHECK(g_quit_req);
#endif
}

/* an answer's time is when it was made: before it was found, before a slow disk's list of the save folders */
static void test_time(void) {
    static const int rows[] = {MI_QUIT, MI_SET_LOAD, MI_UPD_INSTALL, MI_LANG};
    for (size_t i = 0; i < sizeof rows / sizeof *rows; i++) {
        int mi = rows[i];
        saves();
        choose("a");
        scan_ms = 400;
        RUN(mi, EVENTS(KEY(RETURN), FRAME(10), KEY(RETURN)));
        if (acted(mi) || question != mi) FAIL("row %d: answered 10 ms after the question, the list of the folders took 400 ms", mi);
        RUN(mi, EVENTS(KEY(RETURN), KEY(RETURN), FRAME(10), KEY(RETURN)));
        if (acted(mi) || question != mi) FAIL("row %d: answered 10 ms after the question, found during a list of the folders", mi);
        RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), KEY(RETURN)));
        if (acted(mi) != 1) FAIL("row %d: the answer after 400 ms did nothing on a slow disk", mi);
        scan_ms = 0;
        saves();
        choose("a");
        /* a slow picture: pressed 20 ms after the question, found after 410 ms; then 360 ms after it */
        RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), KEY_AGO(RETURN, 390)));
        if (acted(mi) || question != mi) FAIL("row %d: a press 20 ms after the question answered it, found late", mi);
        RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), KEY_AGO(RETURN, 50)));
        if (acted(mi) != 1) FAIL("row %d: a press 360 ms after the question did nothing, found late", mi);
        saves();
        choose("a");
        /* a press that came late, after a poll that did not have it yet: 20 ms after the question, then 360 ms */
        RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), FRAME(10), KEY_AGO(RETURN, 400)));
        if (acted(mi) || question != mi) FAIL("row %d: a press 20 ms after the question answered it, found one poll late", mi);
        RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), FRAME(10), KEY_AGO(RETURN, 60)));
        if (acted(mi) != 1) FAIL("row %d: a press 360 ms after the question did nothing, found one poll late", mi);
        /* SDL says only when it found the press: it can be as old as the poll before */
        saves();
        choose("a");
        pump_stamps = 1;
        RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), KEY(RETURN)));
        if (acted(mi) || question != mi) FAIL("row %d: a press of unknown age answered", mi);
        RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), FRAME(10), KEY(RETURN)));
        if (acted(mi) != 1) FAIL("row %d: a press at least 400 ms after the question did nothing", mi);
        saves();
        choose("a");
        /* ... and the menu's usual pictures cost it nothing */
        SDL_Event e[22] = {KEY(RETURN)};
        for (int k = 1; k < 21; k++) e[k] = (SDL_Event)FRAME(20);
        e[21] = (SDL_Event)KEY(RETURN);
        RUN(mi, e, 22);
        if (acted(mi) != 1) FAIL("row %d: the answer after 400 ms of pictures did nothing", mi);
        pump_stamps = 0;
        saves();
        choose("a");
        /* a timestamp that cannot be right (another clock): no answer is lost for it */
        RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(200), FRAME(200), FRAME(10), KEY_AGO(RETURN, 1000000)));
        if (acted(mi) != 1) FAIL("row %d: an answer with a wrong timestamp did nothing", mi);
        /* ... nor for good, however slow that clock is: each question has a time when it can be answered */
        for (int slow = 100; slow < 4000; slow += 100) {
            int answered = 0;
            for (int wait = 360; wait < 3000 && !answered; wait += 100) {
                saves();
                choose("a");
                RUN(mi, EVENTS(KEY(RETURN), FRAME(wait), FRAME(10), KEY_AGO(RETURN, (uint64_t)slow)));
                answered = acted(mi);
            }
            if (!answered) FAIL("row %d: no answer possible with a clock %d ms slow", mi, slow);
        }
        saves();
        choose("a");
    }
    /* its end too: pressed 2.9 s after the question, found after 3.1 s */
    RUN(MI_SET_LOAD, EVENTS(KEY(RETURN), FRAME(10), FRAME(3100), KEY_AGO(RETURN, 210)));
    CHECK(restarts == 1);
    saves();
    choose("a");
    RUN(MI_SET_LOAD, EVENTS(KEY(RETURN), FRAME(10), FRAME(3100), KEY_AGO(RETURN, 90)));
    CHECK(!restarts && question < 0);
}

/* seen: its picture has reached a window that is on the screen, the button in it, and the player is at it; the time starts
 * again after any break. But no window manager and no driver can keep an answer away for ever */
static void test_presented(void) {
    static const SDL_Event press[] = {KEY(RETURN), PAD(SOUTH)};
    for (int i = 0; i < 2; i++) {
        const SDL_Event p = press[i];
        const struct { const char *what; SDL_Event e[8]; } none[] = {
            {"every swap failed", {p, FRAME_LOST(10, 1), FRAME_LOST(400, 1), FRAME_LOST(1000, 1), p}},
            {"every swap failed since the question", {p, FRAME_LOST(10, 1), FRAME_LOST(4000, 1), FRAME_LOST(4000, 1), p}},
            {"a failed swap 10 ms ago", {p, FRAME(10), FRAME(400), FRAME_LOST(10, 1), FRAME(10), p}},
            {"minimized before its first picture", {p, FRAME_IS(10, MINIMIZED), FRAME_IS(400, MINIMIZED), FRAME(10), p}},
            {"minimized", {p, FRAME_IS(10, MINIMIZED), FRAME_IS(400, MINIMIZED), FRAME_IS(400, MINIMIZED), p, p}},
            {"hidden", {p, FRAME_IS(10, HIDDEN), FRAME_IS(400, HIDDEN), FRAME(10), p}},
            {"wholly covered", {p, FRAME_IS(10, OCCLUDED), FRAME_IS(400, OCCLUDED), FRAME(10), p}},
            {"minimized and back between two pictures", {p, FRAME(10), FRAME(400), WINDOW(MINIMIZED), WINDOW(RESTORED), FRAME(10), p}},
            {"no focus after 10 ms", {p, FRAME(10), WINDOW(FOCUS_LOST), FRAME(400), FRAME(400), p}},
            {"no focus after 10 ms, then back", {p, FRAME(10), WINDOW(FOCUS_LOST), FRAME(400), FRAME(400), WINDOW(FOCUS_GAINED), p}},
            {"the focus came back 10 ms ago", {p, FRAME(10), WINDOW(FOCUS_LOST), FRAME(400), WINDOW(FOCUS_GAINED), FRAME(10), p}},
            {"the focus went and came back between two pictures", {p, FRAME(10), FRAME(400), WINDOW(FOCUS_LOST), WINDOW(FOCUS_GAINED), p}},
            {"the focus went, the press came all the same", {p, FRAME(10), FRAME(400), WINDOW(FOCUS_LOST), p}},
            {"the focus came only now", {p, FRAME(10), FRAME(400), WINDOW(FOCUS_GAINED), p}},
            {"in the background", {p, FRAME(10), {.type = SDL_EVENT_DID_ENTER_BACKGROUND}, FRAME(400), {.type = SDL_EVENT_DID_ENTER_FOREGROUND}, FRAME(10), p}},
        };
        for (size_t k = 0; k < sizeof none / sizeof *none; k++) {
            int n = 8;
            while (n > 1 && !none[k].e[n - 1].type && !none[k].e[n - 1].window.windowID) n--;
            undrawn = !k;   /* (no swap has worked since the menu opened) */
            RUN(MI_QUIT, none[k].e, n);
            undrawn = 0;
            if (g_quit_req || question != MI_QUIT) FAIL("press %d: answered: %s", i, none[k].what);
        }
        /* ... and 400 ms after the break it is answered */
        RUN(MI_QUIT, EVENTS(p, FRAME_IS(400, MINIMIZED), FRAME(10), FRAME(400), p));
        CHECK(g_quit_req);
        RUN(MI_QUIT, EVENTS(p, FRAME(10), WINDOW(FOCUS_LOST), FRAME(400), WINDOW(FOCUS_GAINED), FRAME(10), FRAME(400), p));
        CHECK(g_quit_req);
        RUN(MI_QUIT, EVENTS(p, FRAME_LOST(400, 1), FRAME(10), FRAME(400), p));
        CHECK(g_quit_req);
        /* the focus never comes back, though the presses do (a controller in the background, a window manager without
         * focus): the first press shows that someone is there, the next one answers */
        RUN(MI_QUIT, EVENTS(p, FRAME(10), WINDOW(FOCUS_LOST), FRAME(400), p, FRAME(10), FRAME(400), p));
        CHECK(g_quit_req);
        RUN(MI_QUIT, EVENTS(WINDOW(FOCUS_LOST), FRAME(400), p, FRAME(10), FRAME(400), p));   /* asked without it */
        CHECK(g_quit_req);
        /* a swap that has never worked, it says: its word is not enough to keep the answer away, only longer */
        undrawn = 1;
        RUN(MI_QUIT, EVENTS(p, FRAME_LOST(10, 1), FRAME_LOST(2400, 1), p));
        CHECK(g_quit_req);
        /* ... but the first one that works starts the usual time: an answer 20 ms later is none, one after 400 ms is */
        RUN(MI_QUIT, EVENTS(p, FRAME_LOST(2340, 1), FRAME(20), p));
        CHECK(!g_quit_req && question == MI_QUIT);
        RUN(MI_QUIT, EVENTS(p, FRAME_LOST(4000, 1), FRAME(20), p));
        CHECK(!g_quit_req && question == MI_QUIT);
        for (int elsewhere = 0; elsewhere < 2; elsewhere++) {   /* also where the last question had its buttons in another place */
            if (elsewhere) undrawn = 0, confirm_place(MI_RESET), undrawn = 1;
            RUN(MI_QUIT, EVENTS(p, FRAME_LOST(10, 1), FRAME(400), p));
            CHECK(g_quit_req);
        }
        undrawn = 0;
    }
    CHECK(!raised);
    UiRect yes = confirm_place(MI_QUIT);   /* ... also a click or a finger */
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), WINDOW(FOCUS_LOST), FRAME(400), PRESS(yes)));
    CHECK(!g_quit_req && question == MI_QUIT);
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), WINDOW(FOCUS_LOST), FRAME(400), PRESS(yes), FRAME(10), FRAME(400), PRESS(yes)));
    CHECK(g_quit_req);
    /* a window without a place for its button, or for its words */
    tiny = 1;
    static const struct { int w, h, lang; } small[] = {{100, 60, ML_EN}, {60, 200, ML_EN}, {400, 80, ML_EN},
                                                       {100, 200, ML_AR}};   /* (there they begin at the right: outside) */
    for (int k = 0; k < 4; k++) {
        size(small[k].w, small[k].h);
        ui_lang_use(small[k].lang);
        RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), KEY(RETURN)));
        if (g_quit_req || question != MI_QUIT) FAIL("%d x %d: answered", small[k].w, small[k].h);
        /* ... it is asked all the same: an Enter for it does nothing else once it is over */
        RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), KEY(DOWN), KEY(RETURN)));
        if (state_saves || g_quit_req || question >= 0) FAIL("%d x %d: Enter for the question before", small[k].w, small[k].h);
    }
    size(100, 200);   /* in English they are in this one, and the buttons below them */
    ui_lang_use(ML_EN);
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), KEY(RETURN)));
    CHECK(g_quit_req);
    size(1280, 720);
    undrawn = 1, next_h = -1;   /* the window has no size after the question's first picture */
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), KEY(RETURN)));
    CHECK(!g_quit_req && question == MI_QUIT);
    undrawn = 0;
    size(1280, 720);
    tiny = 0;
    /* a size that a window or a phone has: there is one */
    for (size_t k = 0; k < sizeof usual / sizeof *usual; k++) {
        size(usual[k][0], usual[k][1]);
        RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), KEY(RETURN)));
        if (!g_quit_req) FAIL("%d x %d: no answer possible", usual[k][0], usual[k][1]);
    }
    size(1280, 720);
#ifndef ALBW_ANDROID
    /* separate windows: a key pressed in the one without the menu moves in it but answers nothing: the menu's comes to the
     * front instead */
    g_separate = 1, win_bottom = &window2;
    RUN(MI_QUIT, EVENTS(KEY_IN(RETURN, 2), FRAME(10), FRAME(400), KEY_IN(RETURN, 2)));
    CHECK(!g_quit_req && question == MI_QUIT && raised == 1);
    /* ... if the window manager does not move the focus: the next one, once the question has been seen again */
    RUN(MI_QUIT, EVENTS(KEY_IN(RETURN, 2), FRAME(10), FRAME(400), KEY_IN(RETURN, 2), FRAME(10), FRAME(300), KEY_IN(RETURN, 2)));
    CHECK(!g_quit_req && question == MI_QUIT);
    RUN(MI_QUIT, EVENTS(KEY_IN(RETURN, 2), KEY_IN(RETURN, 2), FRAME(10), FRAME(400), KEY_IN(RETURN, 2)));
    CHECK(!g_quit_req && question == MI_QUIT);   /* (a press before the question was seen is none) */
    RUN(MI_QUIT, EVENTS(KEY_IN(RETURN, 2), FRAME(10), FRAME(400), KEY_IN(RETURN, 2), FRAME(10), FRAME(400), KEY_IN(RETURN, 2)));
    CHECK(g_quit_req);
    RUN(MI_QUIT, EVENTS(KEY_IN(RETURN, 2), WINDOW(FOCUS_LOST), WINDOW(FOCUS_GAINED), FRAME(10), FRAME(400), KEY_IN(RETURN, 1)));
    CHECK(g_quit_req);
    /* ... only if it does not: after the focus has moved, a key in the other window is a first one again */
    RUN(MI_QUIT, EVENTS(KEY_IN(RETURN, 2), FRAME(10), FRAME(400), KEY_IN(RETURN, 2), WINDOW(FOCUS_LOST), WINDOW(FOCUS_GAINED), FRAME(10), FRAME(400),
                        WINDOW(FOCUS_LOST), WINDOW(FOCUS_GAINED), FRAME(10), FRAME(400), KEY_IN(RETURN, 2)));
    CHECK(!g_quit_req && question == MI_QUIT);
    RUN(MI_QUIT, EVENTS(KEY_IN(ESCAPE, 2)));
    CHECK(!ended && !raised);
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME_LOST(10, 2), FRAME_LOST(400, 2), PAD(SOUTH)));   /* the other window's swap */
    CHECK(g_quit_req);
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME_LOST(10, 1), FRAME_LOST(400, 1), KEY(RETURN)));
    CHECK(!g_quit_req);
    g_separate = 0, win_bottom = NULL;
#endif
    /* a question answered with No, and the menu closed, in one poll: the next menu starts without it */
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), KEY(ESCAPE), KEY(ESCAPE)));
    CHECK(!ended);
    undrawn = 1;
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10)));
    CHECK(question == MI_QUIT);
    undrawn = 0;
}

/* Q2: the question goes with its row's selection, however that moves; what was pressed for it does nothing else. The
 * pointer selects no row while a question is open: on its way to Confirm it passes over others */
static void test_selection(void) {
    UiRect save = row_place(MI_QUIT, MI_SS_SAVE);
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), HOVER(save), FRAME(10)));
    CHECK(question == MI_QUIT && strstr(picture, "Quit ALBW now?"));
    const SDL_Event press[] = {KEY(RETURN), PAD(SOUTH)};
    for (int i = 0; i < 2; i++) {
        RUN(MI_QUIT, EVENTS(press[i], FRAME(10), FRAME(400), HOVER(save), press[i]));
        CHECK(!state_saves && g_quit_req);
        RUN(MI_QUIT, EVENTS(press[i], FRAME(10), FRAME(400), HOVER(save), FRAME(10), press[i]));
        CHECK(!state_saves && g_quit_req);
    }
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), KEY(ESCAPE), FRAME(10), HOVER(save), KEY(RETURN)));   /* no question: it selects */
    CHECK(state_saves == 1 && !g_quit_req);
#ifndef ALBW_ANDROID
    static const int rows[] = {MI_QUIT, MI_RESET, MI_BIND_RESET, MI_SET_LOAD, MI_UPD_INSTALL, MI_LANG};
    for (size_t i = 0; i < sizeof rows / sizeof *rows; i++)
        for (int bow = -100; bow <= 100; bow += 25) {   /* a click on its label, then to Confirm, not in a straight line */
            int mi = rows[i], n = 0;
            saves();
            choose("a");
            UiRect yes = confirm_place(mi), row = place(mi);
            float x0 = row.x + 60.0f, y0 = row.y + row.h * 0.5f, dx = yes.x + yes.w * 0.5f - x0, dy = yes.y + yes.h * 0.5f - y0;
            SDL_Event e[32];
            e[n++] = mi == MI_LANG ? (SDL_Event)KEY(RIGHT)
                   : (SDL_Event){.type = SDL_EVENT_MOUSE_BUTTON_DOWN, .button = {.button = SDL_BUTTON_LEFT, .windowID = 1, .x = x0, .y = y0}};
            e[n++] = (SDL_Event)FRAME(200);
            for (int k = 1; k <= 12; k++) {
                float t = (float)k / 12.0f;
                e[n++] = (SDL_Event){.type = SDL_EVENT_MOUSE_MOTION, .motion = {.windowID = 1, .x = x0 + dx * t, .y = y0 + dy * t + (float)bow * 4.0f * t * (1.0f - t)}};
                e[n++] = (SDL_Event)FRAME(20);
            }
            e[n++] = (SDL_Event)CLICK(yes);
            RUN(mi, e, n);
            if (acted(mi) != 1) FAIL("row %d: its Confirm did nothing: the pointer had passed %d px beside the row", mi, bow);
        }
    saves();
#endif
    /* a press on another row ends it */
    UiRect slot = row_place(MI_QUIT, MI_SS_SLOT);
    slot.w *= 0.2f;
#ifdef ALBW_ANDROID
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), TAP(slot), FRAME(10)));
#else
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), CLICK(slot), FRAME(10)));
#endif
    CHECK(ended && question < 0 && !strstr(picture, "Quit ALBW now?"));
    /* the pointer moves and clicks in one poll: the click is the other row's */
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), HOVER(save), CLICK(save)));
    CHECK(state_saves == 1 && !g_quit_req);
    /* the keys: another row, another section, the search */
    static const SDL_Event leave[] = {KEY(UP), KEY(DOWN), KEY(PAGEUP), KEY(TAB), KEY(SLASH), PAD(DPAD_UP), PAD(RIGHT_SHOULDER)};
    for (size_t i = 0; i < sizeof leave / sizeof *leave; i++) {
        RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), leave[i], KEY(RETURN)));
        if (question >= 0 || !ended || state_saves || g_quit_req) FAIL("leave %d: question %d", (int)i, question);
        if (g_search_on) menu_search_open(0);
    }
    /* the language's reset button pressed while another row is selected: its question stays */
    g_layout_cfg.language = 3;
    run(MI_QUIT, NULL, 0);
    UiRect reset = g_menu_wl.rows[row_of(MI_LANG)].reset_btn;
    CHECK(reset.w > 0.0f);
#ifdef ALBW_ANDROID
    RUN(MI_QUIT, EVENTS(TAP(reset), FRAME(10), FRAME(10)));
#else
    RUN(MI_QUIT, EVENTS(CLICK(reset), FRAME(10), FRAME(10)));
#endif
    CHECK(question == MI_LANG);
    RUN(MI_LANG, EVENTS(KEY(BACKSPACE), FRAME(10), FRAME(10)));
    CHECK(question == MI_LANG);
}

/* a double press on the language button: the second one does nothing in the picker that came under it, nor in the menu once
 * that has closed, however late it is found (a slow picture) */
static void press_ago(int mi, const SDL_Event *before, int n, UiRect r, int ms) {
    SDL_Event e[12];
    const SDL_Event press[] = {PRESS(r)};
    int k = (int)(sizeof press / sizeof *press);
    memcpy(e, before, (size_t)n * sizeof *e);
    memcpy(e + n, press, sizeof press);
    for (int i = 0; i < k; i++) e[n + i].common.timestamp = (uint64_t)ms * 1000000u;
    ticks += 1000000000ull;   /* the last menu's picker is long gone */
    run(mi, e, n + k);
}
#define PRESS_AGO line = __LINE__, press_ago
static void test_picker_double(void) {
    int was = g_layout_cfg.menu_language;
    UiRect globe = (place(MI_QUIT), g_menu_hdr.lang_hit);
    RUN(MI_QUIT, EVENTS(PRESS(globe), FRAME(10)));
    CHECK(picking);
    UiRect beside = {g_lang_box.panel.x - 8.0f, g_lang_box.panel.y, 4.0f, 4.0f}, on[] = {beside, g_lang_box.close, g_lang_box.entry[ML_FR]};
    for (int k = 0; k < 3; k++) {   /* the picker came 410 ms ago: pressed 100 ms after that, then 370 ms */
        PRESS_AGO(MI_QUIT, EVENTS(PRESS(globe), FRAME(10), FRAME(400)), on[k], 310);
        if (!picking || menu_lang_get() != ML_EN) FAIL("press %d, 100 ms after the picker came, found late: it is over", k);
        PRESS_AGO(MI_QUIT, EVENTS(PRESS(globe), FRAME(10), FRAME(400), FRAME(10)), on[k], 320);
        if (!picking || menu_lang_get() != ML_EN) FAIL("press %d, 100 ms after the picker came, found one poll late: it is over", k);
        PRESS_AGO(MI_QUIT, EVENTS(PRESS(globe), FRAME(10), FRAME(400)), on[k], 40);
        if (picking || (k == 2) != (menu_lang_get() == ML_FR)) FAIL("press %d, 370 ms after the picker came, did nothing", k);
        g_layout_cfg.menu_language = was;
        ui_lang_use(ML_EN);
    }
    PRESS_AGO(MI_QUIT, EVENTS(PRESS(globe), FRAME(10), KEY(ESCAPE), FRAME(10), FRAME(400)), globe, 310);
    CHECK(ended && !picking);
    PRESS_AGO(MI_QUIT, EVENTS(PRESS(globe), FRAME(10), KEY(ESCAPE), FRAME(10), FRAME(400)), globe, 40);
    CHECK(ended && picking);
}

/* the question and the language picker: never both */
static void test_picker(void) {
    UiRect yes = confirm_place(MI_QUIT), globe = g_menu_hdr.lang_hit, row = row_place(MI_QUIT, MI_MENU_LANG);
    CHECK(globe.w > 0.0f);
    row.w *= 0.2f;
    /* the button, or the row in File, opens the picker and ends the question; what was pressed for it does nothing */
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), PRESS(globe), PRESS(yes)));
    CHECK(ended && picking && question < 0 && !strstr(picture, "Quit ALBW now?"));
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), PRESS(row), PRESS(yes)));
    CHECK(ended && picking && question < 0);
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), PRESS(globe), FRAME(10), KEY(ESCAPE), FRAME(10), PRESS(yes)));
    CHECK(ended && !picking && question < 0);
    /* the pointer over the button is on its way */
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), HOVER(globe), FRAME(10), KEY(RETURN)));
    CHECK(g_quit_req);
    /* from the first row the keys lead to the button: the update's question ends */
    RUN(MI_UPD_INSTALL, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), KEY(UP), FRAME(10), KEY(RETURN), FRAME(400), KEY(RETURN)));
    CHECK(ended && !installs && question < 0);
    /* a language picked with a question asked before: the next question is asked in it, and answered */
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), PRESS(globe), FRAME(400), KEY(DOWN), KEY(DOWN), KEY(RETURN), FRAME(10)));
    CHECK(ended && !picking && question < 0 && menu_lang_get() == ML_FR);
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10)));
    CHECK(question == MI_QUIT && !strstr(picture, "Quit ALBW now?") && strstr(picture, TR(LABEL, "Quit ALBW now?")));
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), KEY(RETURN)));
    CHECK(g_quit_req);
    g_layout_cfg.menu_language = 0;
    ui_lang_use(ML_EN);
}

/* every question in every language, in a large window and in small ones, where it takes the row's width and its buttons
 * stand below it: in view, its Confirm answers it, a press on its words does neither that nor end it */
static void test_languages(void) {
    static const int rows[] = {MI_QUIT, MI_RESET, MI_BIND_RESET, MI_SET_LOAD, MI_UPD_INSTALL, MI_LANG};
    static const struct { int w, h; float display; } win[] = {{1280, 720, 1.0f}, {640, 480, 1.0f}, {640, 480, 1.5f}, {400, 240, 1.0f}};
    for (int w = 0; w < 4; w++) {
        int below = 0;
        size(win[w].w, win[w].h);
        display = win[w].display;
        for (int lang = ML_EN; lang < ML_COUNT; lang++)
            for (size_t i = 0; i < sizeof rows / sizeof *rows; i++) {
                int mi = rows[i];
                ui_lang_use(lang);
                saves();
                choose("a");
                RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(10), FRAME(400)));
                if (question != mi || shown != 1) FAIL("%s, window %d, row %d: its question does not stay", menu_lang_key(lang), w, mi);
                const UiRowLayout *r = &g_menu_wl.rows[g_menu_sel];
                UiRect yes = r->confirm_btn, text = r->label;
                if (yes.y >= text.y + text.h) below++;
                text.w *= 0.2f, text.h *= 0.5f;
                RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), PRESS(text), FRAME(10)));
                if (question != mi || acted(mi)) FAIL("%s, window %d, row %d: a press on the question's words", menu_lang_key(lang), w, mi);
                RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), PRESS(yes)));
                if (acted(mi) != 1) FAIL("%s, window %d, row %d: its Confirm did nothing", menu_lang_key(lang), w, mi);
            }
        if (w == 0 ? below > 0 : w >= 2 && !below) FAIL("window %d: %d questions with their buttons below", w, below);
    }
    display = 1.0f;
    /* ... and in every size that a window or a phone has it can be seen (menu_confirm_visible), so that an answer counts */
    for (size_t k = 0; k < sizeof usual / sizeof *usual; k++) {
        size(usual[k][0], usual[k][1]);
        for (int lang = ML_EN; lang < ML_COUNT; lang++)
            for (size_t i = 0; i < sizeof rows / sizeof *rows; i++) {
                ui_lang_use(lang);
                saves();
                choose("a");
                RUN(rows[i], EVENTS(KEY(RETURN), FRAME(10), FRAME(400), KEY(RETURN)));
                if (acted(rows[i]) != 1) FAIL("%s, %d x %d, row %d: no answer possible", menu_lang_key(lang), usual[k][0], usual[k][1], rows[i]);
            }
    }
    size(1280, 720);
    ui_lang_use(ML_EN);
    saves();
}

/* Enter on a search result shows its section: a click in the same poll was aimed at the results */
static void test_search(void) {
    const SDL_Event a = {.type = SDL_EVENT_TEXT_INPUT, .text = {"a"}};
    int save = row_of(MI_SS_SAVE);
    run(MI_QUIT, EVENTS(KEY(SLASH), a, FRAME(10), FRAME(10)));
    CHECK(g_menu_wl.row_count > save);
    UiRect r = g_menu_wl.rows[save].row;
    r.w *= 0.2f;
    menu_search_open(0);
    /* the first result is one of the section with "Save state" */
#ifdef ALBW_ANDROID
    RUN(MI_QUIT, EVENTS(KEY(SLASH), a, FRAME(10), KEY(RETURN), TAP(r)));
#else
    RUN(MI_QUIT, EVENTS(KEY(SLASH), a, FRAME(10), KEY(RETURN), CLICK(r)));
#endif
    CHECK(ended && !g_search_on && g_menu_cur == UI_SEC_FILE && !state_saves);
}

/* ... and stays in the visible list: the wheel, the scroll bar and a finger end it, a smaller window moves the list */
static void test_visible(void) {
    size(1280, 420);
    int far = MI_QUIT, near = MI_SS_SAVE;
    run(far, NULL, 0);
    CHECK(g_menu_wl.max_scroll_y > 60.0f);
    UiRect bar = g_menu_wl.scrollbar_track;
    RUN(far, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), WHEEL(1.0f)));
    CHECK(question < 0);
    RUN(far, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), WHEEL(1.0f), KEY(RETURN)));
    CHECK(ended && !g_quit_req && question < 0);
    RUN(near, EVENTS(FRAME(10), CLICK(bar), DRAG(bar.x + 1, bar.y + 1), FRAME(10)));
    RUN(far, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), {.type = SDL_EVENT_MOUSE_BUTTON_DOWN, .button = {.button = SDL_BUTTON_LEFT, .windowID = 1, .x = bar.x + 2, .y = bar.y + 1}}));
    CHECK(question < 0);
    /* the selected row scrolled away, then pressed: the question comes into view */
    RUN(far, EVENTS(WHEEL(1.0f), WHEEL(1.0f), WHEEL(1.0f), WHEEL(1.0f), FRAME(10), KEY(RETURN)));
    CHECK(question == far && shown == 1);
    /* a smaller window */
    size(1280, 720);
    next_h = 420;
    RUN(far, EVENTS(KEY(RETURN), FRAME(10), FRAME(10)));
    CHECK(question == far && shown == 1);
    size(1280, 720);
}

/* Q3: a question whose time is over is gone: its row asks again, its Confirm does nothing */
static void test_expiry(void) {
    static const struct { int mi, ms; } T[] = {{MI_SET_LOAD, 3000}, {MI_UPD_INSTALL, 8000}};
    for (int i = 0; i < 2; i++) {
        int mi = T[i].mi, ms = T[i].ms;
        saves();
        choose("a");
        UiRect yes = confirm_place(mi), row = place(mi);
        row.w *= 0.2f;   /* its label: Confirm is not there */
        RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(ms - 100), FRAME(10)));
        CHECK(question == mi);
        RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(ms), FRAME(10)));
        CHECK(question < 0);
        RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(ms), KEY(RETURN)));   /* meant for the question */
        CHECK(!acted(mi) && question < 0);
#ifdef ALBW_ANDROID
        const SDL_Event again[2] = {FINGER(DOWN, row), FINGER(UP, row)}, late[2] = {FINGER(DOWN, yes), FINGER(UP, yes)};
#else
        const SDL_Event again[2] = {CLICK(row)}, late[2] = {CLICK(yes)};
#endif
        RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(ms), FRAME(10), again[0], again[1]));
        if (question != mi) FAIL("row %d: a press after its question's time does nothing", mi);
        RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(ms), late[0], late[1]));
        CHECK(!acted(mi) && question < 0);
        RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(20000), KEY(RETURN)));   /* (this one waits) */
        CHECK(g_quit_req);
    }
}

#ifdef ALBW_ANDROID
/* a finger; Q4: a held Back is one Back */
static void test_touch(void) {
    UiRect row = place(MI_QUIT), yes = confirm_place(MI_QUIT);
    row.w *= 0.2f;
    RUN(MI_QUIT, EVENTS(TAP(row), TAP(yes), FRAME(10), TAP(yes)));
    CHECK(!g_quit_req && question == MI_QUIT);
    RUN(MI_QUIT, EVENTS(TAP(row), FRAME(10), FRAME(400), TAP(yes)));
    CHECK(g_quit_req);
    /* a tap's time is the finger's down */
    RUN(MI_QUIT, EVENTS(TAP(row), FRAME(10), FRAME(300), FINGER(DOWN, yes), FRAME(100), FINGER(UP, yes)));
    CHECK(!g_quit_req && question == MI_QUIT);
    size(1280, 420);
    row = place(MI_QUIT);
    UiRect low = row;
    low.y += 60.0f;
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), FINGER(DOWN, row), FINGER(MOTION, low), FINGER(UP, low)));
    CHECK(question < 0);
    size(1280, 720);

    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), KEY(AC_BACK), KEY_REPEAT(AC_BACK), FRAME(10), KEY_REPEAT(AC_BACK)));
    CHECK(ended && question < 0);
    RUN(MI_QUIT, EVENTS(KEY_REPEAT(AC_BACK)));   /* held since the game */
    CHECK(ended);
    RUN(MI_BIND_BASE, EVENTS(KEY(RETURN), FRAME(10), KEY_REPEAT(AC_BACK)));
    CHECK(ended && binding);
    RUN(MI_BIND_BASE, EVENTS(KEY(RETURN), FRAME(10), KEY(AC_BACK), KEY_REPEAT(AC_BACK)));
    CHECK(ended && !binding);
    RUN(MI_QUIT, EVENTS(KEY(AC_BACK)));
    CHECK(!ended);
    /* ... nor does it open the menu again that it has closed */
    const SDL_Event back = KEY(AC_BACK), held = KEY_REPEAT(AC_BACK);
    CHECK(vpad_event(&back) == 1 && vpad_menu_tap());
    CHECK(vpad_event(&held) == 1 && !vpad_menu_tap());
}
#endif

/* ---- the menu changes under a finger or a held mouse button, or just before a press */
typedef struct { float w, h, ds; } View;
static const View PHONE_TEXT[2] = {{1008, 2077, 2.93f}, {1008, 2077, 2.25f}};   /* a phone whose font size goes from 1.3 to 1 */
static void set_view(View v) { view(v.w, v.h, v.ds); }
#define VIEW(ms, v) FRAME_VIEW(ms, (v).w, (v).h, (v).ds)
#define HOLDS(r, px, py) ((px) >= (r).x && (px) < (r).x + (r).w && (py) >= (r).y && (py) < (r).y + (r).h)

/* what a press can change */
typedef struct {
    int quit, restarts, installs, saves, loads, resets, question, picking, binding, ended, cur, sel, search, lang, preview;
    int asked_slot, warped, spawned, flips, pages, notices, slot, set, room, enemy, bind_pad, asked_lang, walk;
    LayoutConfig cfg;
} Did;
static Did did(void) {
    Did d;
    memset(&d, 0, sizeof d);
    d.quit = g_quit_req, d.restarts = restarts, d.installs = installs, d.saves = state_saves, d.resets = resets, d.question = question;
    d.picking = picking, d.binding = binding, d.ended = ended, d.cur = g_menu_cur, d.sel = g_menu_sel, d.search = g_search_on;
    d.lang = menu_lang_get(), d.preview = g_zoom_preview_active, d.loads = state_loads;
    d.asked_slot = asked_slot, d.warped = warped, d.spawned = spawned, d.flips = flips, d.pages = pages, d.notices = notices;
    d.slot = g_ss_slot, d.set = set_sel, d.room = g_warp_room, d.enemy = g_spawn_sel, d.bind_pad = g_bind_pad, d.walk = walk_speed;
    d.asked_lang = question == MI_LANG ? pending_language : 0;
    memcpy(&d.cfg, &g_layout_cfg, sizeof d.cfg);
    return d;
}
/* one run from the same settings, and all it did */
static Did run_from(const LayoutConfig *cfg, int mi, const SDL_Event *e, int n) {
    memcpy(&g_layout_cfg, cfg, sizeof *cfg);
    plat_layout_update();
    ui_lang_use(ML_EN);
    if (g_search_on) menu_search_open(0);
    g_zoom_preview_active = g_bind_pad = 0;
    g_ss_slot = set_sel = g_spawn_sel = 0, g_warp_room = active_pad = 1, update = "v9.9.9", update_state = "Checking...", walk_speed = IN_WALK_DEFAULT;
    for (int k = 0; k < SS_SLOTS_UI; k++) slots[k] = 1797948300 + k * 60;
    ticks += 1000000000ull;
    run(mi, e, n);
    return did();
}

/* a question whose buttons have just moved (the text size, a turned phone, a smaller window): Confirm is where Cancel was.
 * A press aimed at the old picture answers nothing; one that has seen the new one does */
static void test_moved_question(void) {
#ifdef ALBW_ANDROID
    const View pairs[][2] = {{PHONE_TEXT[0], PHONE_TEXT[1]}, {{2400, 1080, 2.625f}, {1200, 1080, 2.625f}}};
#else
    const View pairs[][2] = {{{1280, 720, 1.0f}, {1370, 720, 1.0f}}, {{1280, 720, 1.0f}, {1280, 640, 1.0f}}};
#endif
    for (int k = 0; k < 2; k++) {
        const View *v = pairs[k];
        set_view(v[1]);
        UiRect yes = confirm_place(MI_QUIT);
        set_view(v[0]);
        confirm_place(MI_QUIT);
        UiRect no = g_menu_wl.rows[g_menu_sel].cancel_btn;
        float x0 = uid_maxf(yes.x, no.x), x1 = uid_minf(yes.x + yes.w, no.x + no.w), y = yes.y + yes.h * 0.5f;
        UiRect at = {x0, y, x1 - x0, 0.0f};
        if (k == 0 && (x1 <= x0 || !HOLDS(no, x0, y))) FAIL("pair %d: Confirm is not where Cancel was", k);
        if (x1 <= x0) at = yes;
        set_view(v[1]);
        const SDL_Event press[] = {PRESS(at)};
        const int n = (int)(sizeof press / sizeof *press);
        for (int late = 0; late < 2; late++) {
            SDL_Event e[8] = {KEY(RETURN), FRAME(10), FRAME(400), VIEW(20, v[1]), FRAME(late ? 400 : 10)};
            memcpy(e + 5, press, sizeof press);
            set_view(v[0]);
            RUN(MI_QUIT, e, 5 + n);
            if (g_quit_req != late) FAIL("pair %d: a press %s after the question's buttons moved: %s", k, late ? "400 ms" : "20 ms", g_quit_req ? "answered" : "did nothing");
            if (!late && question != MI_QUIT) FAIL("pair %d: the question is gone", k);
        }
        set_view(v[0]);   /* ... nor does a key held ready for the old one */
        RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), FRAME(400), KEY(RETURN)));   /* nothing moved: at once */
        CHECK(g_quit_req);
        /* it gets no more time by it: its end is counted from the first picture of it, however often it moves */
        static const struct { int mi, ms; } T[] = {{MI_SET_LOAD, 3000}, {MI_UPD_INSTALL, 8000}};
        for (int i = 0; i < 2; i++) {
            int mi = T[i].mi, ms = T[i].ms;
            for (int after = 0; after < 2; after++) {   /* moved 500 ms before its end; answered 500 ms after that, or 60 ms before */
                saves();
                choose("a");
                set_view(v[0]);
                RUN(mi, EVENTS(KEY(RETURN), FRAME(ms - 500), VIEW(440, v[1]), FRAME(after ? 560 : 1), KEY(RETURN)));
                if (acted(mi) != !after || (after && question >= 0)) FAIL("pair %d, row %d: a question that moved, answered %s its time was over: %s", k, mi, after ? "after" : "before", acted(mi) ? "it did it" : "nothing");
            }
            saves();
            choose("a");
            SDL_Event e[31] = {KEY(RETURN), FRAME(10)};
            int n_ = 2;
            for (int spent = 0; spent < ms + 400; spent += 400) e[n_] = (SDL_Event)VIEW(400, v[n_ % 2 ? 0 : 1]), n_++;
            set_view(v[0]);
            RUN(mi, e, n_);
            if (question >= 0) FAIL("pair %d, row %d: a question that moves again and again is not over", k, mi);
            /* after a break it is asked anew, as before: nobody may have seen it (SPEC 6.4) */
            saves();
            choose("a");
            set_view(v[0]);
            RUN(mi, EVENTS(KEY(RETURN), FRAME(ms - 500), WINDOW(FOCUS_LOST), FRAME(1000), WINDOW(FOCUS_GAINED), FRAME(ms - 500), KEY(RETURN)));
            CHECK(acted(mi) == 1);
        }
    }
    saves();
    display = 1.0f, size(1280, 720);
}

/* new sizes (the text size, the menu size, a turned phone): the selected row stays in view if it was, and the list about where
 * it was; nothing brings the selection back that a finger or the wheel has scrolled away */
static int first_row(void) {
    UiRect c = g_menu_wl.body_clip;
    for (int i = 0; i < g_menu_wl.row_count; i++) if (g_menu_wl.rows[i].row.y + g_menu_wl.rows[i].row.h > c.y + 1.0f) return i;
    return -1;
}
static int sel_in_view(void) {
    UiRect r = g_menu_wl.rows[g_menu_sel].row, c = g_menu_wl.body_clip;
    return r.y >= c.y - 0.5f && r.y + r.h <= c.y + c.h + 0.5f;
}
static void test_new_sizes(void) {
#ifdef ALBW_ANDROID
    static const View v[][2] = {{{1008, 2077, 1.91f}, {1008, 2077, 2.25f}}, {{1008, 2077, 2.25f}, {1008, 2077, 1.91f}}, {{1008, 2077, 2.25f}, {2244, 900, 2.25f}},
                                {{2244, 900, 2.25f}, {1008, 2077, 2.25f}}, {{2400, 954, 2.625f}, {2400, 700, 2.625f}}};
#else
    static const View v[][2] = {{{1280, 720, 1.0f}, {1280, 420, 1.0f}}, {{1280, 420, 1.0f}, {1280, 720, 1.0f}}, {{640, 480, 1.0f}, {640, 480, 1.5f}},
                                {{1920, 1080, 1.0f}, {800, 480, 1.0f}}, {{800, 480, 1.0f}, {640, 700, 1.0f}}};
#endif
    static const int rows[] = {MI_UI_SCALE, MI_STYLE, MI_CONTRAST, MI_RES, MI_BIND_RESET, MI_QUIT, MI_BIND_BASE + 20};
    for (int k = 0; k < 5; k++)
        for (int i = 0; i < 7; i++) {
            set_view(v[k][0]);
            RUN(rows[i], NULL, 0);
            CHECK(sel_in_view());
            RUN(rows[i], EVENTS(FRAME(10), VIEW(10, v[k][1]), FRAME(10)));
            if (!sel_in_view()) FAIL("sizes %d, row %d: the selected row is at %.0f..%.0f, the list from %.0f to %.0f", k, rows[i],
                                     (double)g_menu_wl.rows[g_menu_sel].row.y, (double)(g_menu_wl.rows[g_menu_sel].row.y + g_menu_wl.rows[g_menu_sel].row.h),
                                     (double)g_menu_wl.body_clip.y, (double)(g_menu_wl.body_clip.y + g_menu_wl.body_clip.h));
        }
    /* the menu size changed by its own row */
    for (int i = 0; i < 2; i++) {
        set_view(v[0][0]);
        g_layout_cfg.ui_scale = i ? 150 : 80;
        SDL_Event e[30];
        for (int s = 0; s < 14; s++) e[2 * s] = i ? (SDL_Event)KEY(LEFT) : (SDL_Event)KEY(RIGHT), e[2 * s + 1] = (SDL_Event)FRAME(10);
        RUN(MI_UI_SCALE, e, 28);
        CHECK(g_layout_cfg.ui_scale == (i ? 80 : 150) && sel_in_view());
    }
    g_layout_cfg.ui_scale = 100;
    /* scrolled away from the selected first row by a finger or the wheel: there it stays, also when the sizes change */
    for (int k = 0; k < 5; k++) {
        set_view(v[k][0]);
        RUN(MI_VOLUME, NULL, 0);
        UiRect c = g_menu_wl.body_clip, a = {c.x + 20.0f, c.y + c.h * 0.95f, 0, 0}, b = {c.x + 20.0f, c.y + c.h * 0.05f, 0, 0};
#ifdef ALBW_ANDROID
#define SWIPE FINGER(DOWN, a), FINGER(MOTION, b), FINGER(UP, b)
#else
        (void)a, (void)b;
#define SWIPE WHEEL(-1.0f), WHEEL(-1.0f), WHEEL(-1.0f), WHEEL(-1.0f), WHEEL(-1.0f), WHEEL(-1.0f)
#endif
        RUN(MI_VOLUME, EVENTS(SWIPE, FRAME(10), SWIPE, FRAME(10)));
        float scroll = g_menu_scroll_y;
        int top = first_row();
        CHECK(top >= 2 && !sel_in_view());
        RUN(MI_VOLUME, EVENTS(SWIPE, FRAME(10), SWIPE, FRAME(10), FRAME(400), FRAME(1000), FRAME(1000)));
        CHECK(g_menu_scroll_y == scroll);
        RUN(MI_VOLUME, EVENTS(SWIPE, FRAME(10), SWIPE, FRAME(10), VIEW(10, v[k][1]), FRAME(10)));
        if (first_row() < top - 1 || (first_row() > top + 1)) FAIL("sizes %d: the list began with row %d, now with row %d", k, top, first_row());
    }
    display = 1.0f, size(1280, 720);
}

/* the width alone: the row of the menu's language gets a second line, others stay as high as they were. From each row, in its
 * section's list wherever that stands, in every language: in view before, in view after, and back again; not a pixel of a jump
 * where nothing changes */
static void test_new_widths(void) {
    static const struct { int w0, w1, h; float ds; } at_[] = {
#ifdef ALBW_ANDROID
        {1008, 700, 1200, 2.25f}, {1200, 900, 720, 2.25f}, {2244, 1100, 900, 2.25f}, {600, 480, 800, 1.5f}, {1280, 1100, 480, 1.0f},
#else
        {560, 240, 240, 1.0f}, {640, 480, 300, 1.0f}, {1280, 700, 360, 1.0f}, {800, 560, 420, 1.0f}, {480, 320, 400, 1.0f},
#endif
    };
    int higher = 0, scrolled = 0;
    LayoutConfig keep = g_layout_cfg;
    for (size_t k = 0; k < sizeof at_ / sizeof *at_; k++)
        for (int lang = ML_EN; lang < ML_COUNT; lang++) {
            ui_lang_use(lang);
            static const int secs[] = {MI_RESUME, MI_VOLUME, MI_BG_PAUSE};
            for (int s = 0; s < 3; s++) {
                view((float)at_[k].w0, (float)at_[k].h, at_[k].ds);
                RUN(secs[s], NULL, 0);
                int rows[UI_MAX_VISIBLE_ROWS], n = menu_collect_section(g_menu_cur, rows, UI_MAX_VISIBLE_ROWS);
                for (int i = 0; i < n; i++) {
                    const SDL_Event wide = FRAME_VIEW(10, (float)at_[k].w0, (float)at_[k].h, at_[k].ds), slim = FRAME_VIEW(10, (float)at_[k].w1, (float)at_[k].h, at_[k].ds);
                    view((float)at_[k].w0, (float)at_[k].h, at_[k].ds);
                    RUN(rows[i], EVENTS(FRAME(10)));
                    if (!sel_in_view()) continue;   /* (higher than the list) */
                    float high = g_menu_wl.total_content_h, was = g_menu_scroll_y;
                    RUN(rows[i], EVENTS(FRAME(10), FRAME(10), FRAME(10)));
                    CHECK(g_menu_scroll_y == was);
                    for (int back = 0; back < 2; back++) {
                        view((float)at_[k].w0, (float)at_[k].h, at_[k].ds);
                        if (back) RUN(rows[i], EVENTS(slim, FRAME(10), wide, FRAME(10)));
                        else RUN(rows[i], EVENTS(slim, FRAME(10)));
                        const UiRect r = g_menu_wl.rows[g_menu_sel].row, c = g_menu_wl.body_clip;
                        if (!back) higher += g_menu_wl.total_content_h != high, scrolled += g_menu_scroll_y != was;
                        if (!sel_in_view() && r.h < c.h)
                            FAIL("%s, %d%s x %d, row %d: selected at %.1f..%.1f, the list from %.1f to %.1f", menu_lang_key(lang), at_[k].w1, back ? " and back" : "", at_[k].h, rows[i],
                                 (double)r.y, (double)(r.y + r.h), (double)c.y, (double)(c.y + c.h));
                    }
                }
            }
        }
    CHECK(higher > 0 && scrolled > 0);
    /* a selected row that the scroll bar has partly moved out stays like that in a window that is only a little wider */
    ui_lang_use(ML_EN);
    view(1280, 420, 1.0f);
    RUN(MI_SS_SLOT, NULL, 0);
    UiRect bar = g_menu_wl.scrollbar_track, on = {bar.x + 2.0f, bar.y, 0, 0};
    int cut = 0;
    float was;
    for (; on.y < bar.y + bar.h; on.y += 2.0f) {
        RUN(MI_SS_SLOT, EVENTS(CLICK(on), FRAME(10)));
        UiRect r = g_menu_wl.rows[g_menu_sel].row, c = g_menu_wl.body_clip;
        if (r.y > c.y - 4.0f || r.y + r.h * 0.5f < c.y + 4.0f) continue;
        was = g_menu_scroll_y;
        RUN(MI_SS_SLOT, EVENTS(CLICK(on), FRAME(10), FRAME_VIEW(10, 1284, 420, 1.0f), FRAME(10), FRAME(10)));
        CHECK(g_menu_scroll_y == was);
        cut++;
        view(1280, 420, 1.0f);
    }
    CHECK(cut > 0);
    /* the wheel ends a question and moves the list as far as ever, though its row gets lower by that */
    static const int asks[] = {MI_SET_LOAD, MI_LANG, MI_RESET, MI_QUIT};
    int moved = 0;
    saves();
    choose("a");
    for (int lang = ML_EN; lang < ML_COUNT; lang++)
        for (int k = 0; k < 4 * 5; k++)
            for (int by = -3; by <= 3; by++) {   /* so many steps between two pictures */
                const SDL_Event step = WHEEL(by < 0 ? 1.0f : -1.0f), no = {.type = SDL_EVENT_GAMEPAD_AXIS_MOTION};
                int mi = asks[k % 4], far = by < 0 ? -by : by;
                ui_lang_use(lang);
                view(640 - (float)(k / 4) * 60, 480, 1.5f);
                RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(400)));
                was = g_menu_scroll_y;
                float room = g_menu_wl.max_scroll_y;
                RUN(mi, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), far > 0 ? step : no, far > 1 ? step : no, far > 2 ? step : no, FRAME(10), FRAME(10)));
                float want = uid_clampf(uid_clampf(was + 42.0f * (float)by, 0.0f, room), 0.0f, g_menu_wl.max_scroll_y);
                if (g_menu_scroll_y < want - 0.5f || g_menu_scroll_y > want + 0.5f)
                    FAIL("%s, %d wide, row %d: the wheel moved the list from %.1f to %.1f, not to %.1f", menu_lang_key(lang), g_layout.ww, mi, (double)was, (double)g_menu_scroll_y, (double)want);
                moved += question < 0;
            }
    CHECK(moved > 20);
    ui_lang_use(ML_EN);
    g_layout_cfg = keep;
    display = 1.0f, size(1280, 720);
}

/* a list that is lower than the selected row (a window made very low in one go, and again), then a window with room for it:
 * the row is all there again. Not one that the player has scrolled away meanwhile */
static void test_low_and_back(void) {
    static const View large[] = {
#ifdef ALBW_ANDROID
        {1008, 2077, 2.25f}, {2244, 900, 2.25f}, {2560, 1600, 2.0f},
#else
        {1280, 800, 1.5f}, {1280, 720, 1.0f}, {640, 480, 1.0f},
#endif
    };
    static const int secs[] = {MI_SS_SLOT, MI_CONTRAST, MI_PRESET, MI_VOLUME, MI_BG_PAUSE}, sizes_[] = {100, 150};
    LayoutConfig keep = g_layout_cfg;
    int none = 0, bad = 0;   /* no room for the row */
    for (size_t k = 0; k < sizeof large / sizeof *large; k++)
        for (int s = 0; s < 2 * 5; s++) {
            const View v = large[k];
            g_layout_cfg = keep, g_layout_cfg.ui_scale = sizes_[s & 1];
            set_view(v);
            RUN(secs[s >> 1], NULL, 0);
            int rows[UI_MAX_VISIBLE_ROWS], n = menu_collect_section(g_menu_cur, rows, UI_MAX_VISIBLE_ROWS);
            for (int i = 0; i < n; i++)
                for (int low = 10; low <= 240; low += 10) {
                    const SDL_Event to_low = FRAME_VIEW(10, v.w, (float)low, v.ds), lower = FRAME_VIEW(10, v.w, (float)low * 0.8f, v.ds), back = VIEW(10, v);
                    set_view(v);
                    RUN(rows[i], EVENTS(to_low, FRAME(10)));
                    none += g_menu_wl.rows[g_menu_sel].row.h > g_menu_wl.body_clip.h;
                    for (int twice = 0; twice < 2; twice++) {
                        set_view(v);
                        RUN(rows[i], EVENTS(to_low, twice ? lower : (SDL_Event)FRAME(10), FRAME(10), back, FRAME(10)));
                        if (!sel_in_view() && bad++ < 8)
                            FAIL("%d x %d, menu %d%%, row %d: after a height of %d it is at %.1f..%.1f, the list from %.1f to %.1f", (int)v.w, (int)v.h, sizes_[s & 1], rows[i], low,
                                 (double)g_menu_wl.rows[g_menu_sel].row.y, (double)(g_menu_wl.rows[g_menu_sel].row.y + g_menu_wl.rows[g_menu_sel].row.h),
                                 (double)g_menu_wl.body_clip.y, (double)(g_menu_wl.body_clip.y + g_menu_wl.body_clip.h));
                    }
                }
        }
    if (bad > 8) FAIL("... and %d more", bad - 8);
    CHECK(none > 100);
    /* in the low list the wheel moves it away from the row: there it stays, picture after picture, and in the large window */
    g_layout_cfg = keep;
    view(1280, 100, 1.0f);
    const SDL_Event down = WHEEL(-1.0f);
    RUN(MI_SS_SLOT, EVENTS(down, down, down, FRAME(10)));
    float was = g_menu_scroll_y;
    RUN(MI_SS_SLOT, EVENTS(down, down, down, FRAME(10), FRAME(10), FRAME(10)));
    CHECK(g_menu_scroll_y == was && !sel_in_view());
    RUN(MI_SS_SLOT, EVENTS(down, down, down, FRAME(10), FRAME_VIEW(10, 1280, 420, 1.0f), FRAME(10)));
    CHECK(!sel_in_view());
    g_layout_cfg = keep;
    display = 1.0f, size(1280, 720);
}

#ifdef ALBW_ANDROID
static SDL_Event finger_at(int type, float nx, float ny) { return (SDL_Event){.type = type, .tfinger = {.x = nx, .y = ny}}; }
/* the words and the value a row shows, the slot that the rows below it save to and load from, the screens that the editor takes */
static uint32_t words(int mi) {
    char s[UI_LABEL_BYTES + UI_VALUE_BYTES + 200], val[UI_VALUE_BYTES];
    UiRowSpec spec;
    menu_describe_row(mi, s, UI_LABEL_BYTES, val, sizeof val, &spec);
    size_t n = strlen(s);
    snprintf(s + n, sizeof s - n, "|%s|%d", val, mi == MI_SS_SAVE || mi == MI_SS_LOAD ? g_ss_slot : 0);
    n = strlen(s);
    const LayoutRect *a = &g_layout.r[0], *b = &g_layout.r[1];
    if (mi == MI_EDIT) snprintf(s + n, sizeof s - n, "|%.0f %.0f %.0f %.0f, %.0f %.0f %.0f %.0f|%d", (double)a->x, (double)a->y, (double)a->w, (double)a->h, (double)b->x, (double)b->y, (double)b->w, (double)b->h, g_layout.order[1]);
    uint32_t h = 2166136261u;
    for (const char *c = s; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u;
    return h;
}
/* what is under a point of the picture as it is: the item, and what a tap does there */
typedef struct { int kind, id, asks; uint32_t words; } Under;
static Under under(float nx, float ny) {
    float mx = nx * (float)g_menu_wl.m.fb_w, my = ny * (float)g_menu_wl.m.fb_h;
    if (menu_hit_lang(mx, my)) return (Under){100, 0, 0, 0};
    if (menu_hit_search_pill(mx, my)) return (Under){101, 0, g_search_on, 0};
    UiHitResult r = ui_workspace_hit(&g_menu_wl, mx, my);
    int items[UI_MAX_VISIBLE_ROWS], n = menu_collect_items(g_menu_cur, items, UI_MAX_VISIBLE_ROWS);
    if (r.kind == UI_HIT_SECTION) return (Under){r.kind, r.index, 0, 0};
    if (r.kind == UI_HIT_PREVIEW) {   /* the zoom's row is selected; else one of two screens is shown */
        int zoom = !g_search_on && (items[g_menu_sel] == MI_ZOOM || items[g_menu_sel] == MI_ZOOM_PREVIEW);
        return (Under){r.kind, -1, g_slot_preview_shown ? 0 : zoom ? 1 : g_layout_cfg.single_screen ? 2 + g_layout_cfg.show_bottom : 0, 0};
    }
    if (r.index < 0 || r.index >= n) return (Under){r.kind, -1, 0, 0};
    return (Under){r.kind == UI_HIT_ROW_VALUE ? UI_HIT_ROW : r.kind, items[r.index], g_search_on ? 2 : question == items[r.index],
                   g_search_on ? 0 : words(items[r.index])};
}
/* A finger goes down, something changes, it is lifted at the same place of the window: over a grid of places. In another view it
 * does what a cancelled touch does: nothing. In the same one it does what a tap does now where the same thing is under it as
 * before, and nothing elsewhere */
static void test_held_finger(void) {
    static const View views[][2] = {
        {{1008, 2077, 2.93f}, {1008, 2077, 2.25f}},   /* the text size */
        {{1008, 2077, 2.25f}, {2244, 900, 2.25f}},    /* turned */
        {{2400, 954, 2.625f}, {1080, 2274, 2.625f}},
        {{1080, 2400, 2.625f}, {1080, 1200, 2.625f}}, /* split screen */
        {{1280, 720, 1.0f}, {1600, 720, 1.0f}},
    };
    LayoutConfig cfg;
    layout_defaults(&cfg);
    int moved = 0, quits = 0;
    for (int k = 0; k < 5; k++)
        for (int asked = 0; asked < 2; asked++)
            for (int y = 0; y < 40; y++)
                for (int x = 0; x < 12; x++) {
                    float nx = ((float)x + 0.5f) / 12.0f, ny = ((float)y + 0.5f) / 40.0f;
                    SDL_Event e[] = {asked ? (SDL_Event)KEY(RETURN) : (SDL_Event)FRAME(10), FRAME(10), FRAME(400), finger_at(SDL_EVENT_FINGER_DOWN, nx, ny), FRAME(10),
                                     VIEW(10, views[k][1]), FRAME(400), finger_at(SDL_EVENT_FINGER_UP, nx, ny)};
                    line = __LINE__;
                    set_view(views[k][0]);
                    Did up = run_from(&cfg, MI_QUIT, e, 8);
                    e[7].type = SDL_EVENT_FINGER_CANCELED;
                    set_view(views[k][0]);
                    Did none = run_from(&cfg, MI_QUIT, e, 8);
                    quits += up.quit;
                    if (memcmp(&up, &none, sizeof up)) {
                        if (moved++ < 8) FAIL("view %d%s, a finger at %.2f %.2f: lifted after the change it did something (quit %d, question %d, section %d, row %d)", k,
                                              asked ? " with a question" : "", (double)nx, (double)ny, up.quit, up.question, up.cur, up.sel);
                    }
                }
    if (moved > 8) FAIL("... and %d more; %d of them quit the game", moved - 8, quits);
    /* the reviewed case itself: Cancel, then Confirm under a finger that has not moved */
    set_view(PHONE_TEXT[1]);
    UiRect yes = confirm_place(MI_QUIT);
    set_view(PHONE_TEXT[0]);
    confirm_place(MI_QUIT);
    CHECK(HOLDS(g_menu_wl.rows[g_menu_sel].cancel_btn, 647, 1541) && HOLDS(yes, 647, 1541));
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), finger_at(SDL_EVENT_FINGER_DOWN, 647.0f / 1008.0f, 1541.0f / 2077.0f), FRAME(10), VIEW(400, PHONE_TEXT[1]),
                        FRAME(10), finger_at(SDL_EVENT_FINGER_UP, 647.0f / 1008.0f, 1541.0f / 2077.0f)));
    CHECK(!g_quit_req && question == MI_QUIT);

    /* the same view; what a controller or a clock changes meanwhile */
    const struct { const char *what; int mi; SDL_Event before[2], change[4]; } other[] = {
        {"the list scrolls", MI_STYLE, {FRAME(10), FRAME(400)}, {PAD(DPAD_DOWN), PAD(DPAD_DOWN), FRAME(10), FRAME(10)}},   /* over the end: the first row */
        {"another section", MI_VOLUME, {FRAME(10), FRAME(400)}, {PAD(RIGHT_SHOULDER), FRAME(10), FRAME(10), FRAME(10)}},
        {"a question appears", MI_QUIT, {FRAME(10), FRAME(400)}, {PAD(SOUTH), FRAME(10), FRAME(400), FRAME(10)}},
        {"a question goes", MI_QUIT, {PAD(SOUTH), FRAME(400)}, {PAD(EAST), FRAME(10), FRAME(400), FRAME(10)}},
        {"a question's time is over", MI_UPD_INSTALL, {PAD(SOUTH), FRAME(400)}, {FRAME(8100), FRAME(10), FRAME(10), FRAME(10)}},
        {"a question goes and comes again", MI_QUIT, {PAD(SOUTH), FRAME(400)}, {PAD(EAST), FRAME(10), PAD(SOUTH), FRAME(400)}},
        {"a value changes the row's shape", MI_PRESET, {FRAME(10), FRAME(400)}, {PAD(DPAD_RIGHT), FRAME(10), FRAME(400), FRAME(10)}},
        {"rows appear", MI_SINGLE, {FRAME(10), FRAME(400)}, {PAD(SOUTH), FRAME(10), FRAME(400), FRAME(10)}},
        {"search results", MI_QUIT, {FRAME(10), FRAME(400)}, {KEY(SLASH), {.type = SDL_EVENT_TEXT_INPUT, .text = {"a"}}, FRAME(400), FRAME(10)}},
        {"the slot of the save states", MI_SS_SLOT, {FRAME(10), FRAME(400)}, {PAD(DPAD_RIGHT), FRAME(10), FRAME(400), FRAME(10)}},
        {"the menu size", MI_UI_SCALE, {FRAME(10), FRAME(400)}, {PAD(DPAD_RIGHT), PAD(DPAD_RIGHT), FRAME(400), FRAME(10)}},
    };
    static const View one[] = {{1008, 2077, 2.25f}, {2244, 900, 2.25f}};
    for (size_t k = 0; k < sizeof other / sizeof *other; k++) {
        int same = 0, other_one = 0, bad = 0;
        for (int v = 0; v < 2; v++)
            for (int y = 0; y < 40; y++)
                for (int x = 0; x < 12; x++) {
                    float nx = ((float)x + 0.5f) / 12.0f, ny = ((float)y + 0.5f) / 40.0f;
                    const SDL_Event *b = other[k].before, *c = other[k].change;
                    set_view(one[v]);
                    line = __LINE__;
                    run_from(&cfg, other[k].mi, EVENTS(b[0], b[1]));
                    Under was = under(nx, ny);
                    const SDL_Event down = finger_at(SDL_EVENT_FINGER_DOWN, nx, ny), up = finger_at(SDL_EVENT_FINGER_UP, nx, ny), off = finger_at(SDL_EVENT_FINGER_CANCELED, nx, ny);
                    Did none = run_from(&cfg, other[k].mi, EVENTS(b[0], b[1], down, c[0], c[1], c[2], c[3], off));
                    Under now = under(nx, ny);
                    Did got = run_from(&cfg, other[k].mi, EVENTS(b[0], b[1], down, c[0], c[1], c[2], c[3], up));
                    Did want = none;
                    if (!memcmp(&was, &now, sizeof was) && !(k == 5 && now.kind == UI_HIT_ROW_CONFIRM))
                        want = run_from(&cfg, other[k].mi, EVENTS(b[0], b[1], c[0], c[1], c[2], c[3], down, up)), same++;
                    else other_one++;
                    if (memcmp(&got, &want, sizeof got) && bad++ < 4)
                        FAIL("%s, view %d, a finger at %.2f %.2f, on %d/%d then on %d/%d: quit %d, question %d, section %d, row %d, picking %d, ended %d", other[k].what, v, (double)nx, (double)ny,
                             was.kind, was.id, now.kind, now.id, got.quit, got.question, got.cur, got.sel, got.picking, got.ended);
                }
        if (bad > 4) FAIL("%s: ... and %d more", other[k].what, bad - 4);
        if (!same || !other_one) FAIL("%s: %d places with the same thing under them, %d with another", other[k].what, same, other_one);
    }
    memcpy(&g_layout_cfg, &cfg, sizeof cfg);
    if (g_search_on) menu_search_open(0);

    /* a finger that slides from one button to another, or off it, presses neither */
    set_view(one[0]);
    yes = confirm_place(MI_QUIT);
    UiRect no = g_menu_wl.rows[g_menu_sel].cancel_btn, close = g_menu_wl.close_btn;
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), FINGER(DOWN, no), FINGER(MOTION, yes), FINGER(UP, yes)));
    CHECK(!g_quit_req && question == MI_QUIT);
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), FINGER(DOWN, yes), FINGER(UP, close)));
    CHECK(!g_quit_req && ended);
    RUN(MI_QUIT, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), TAP(no)));
    CHECK(!g_quit_req && ended && question < 0);
    RUN(MI_QUIT, EVENTS(TAP(close)));   /* (the menu closes) */
    CHECK(!ended);

    memcpy(&g_layout_cfg, &cfg, sizeof cfg);
    /* two taps in one poll, the first of which brings new rows: the second one was aimed at the old ones */
    RUN(MI_PRESET, NULL, 0);
    UiRect single = g_menu_wl.rows[row_of(MI_SINGLE)].label, preset = g_menu_wl.rows[row_of(MI_PRESET)].label;
    Did both = run_from(&cfg, MI_PRESET, EVENTS(TAP(single), TAP(preset))), alone = run_from(&cfg, MI_PRESET, EVENTS(TAP(single)));
    CHECK(alone.cfg.single_screen && !memcmp(&both, &alone, sizeof both));

    memcpy(&g_layout_cfg, &cfg, sizeof cfg);
    /* a slider follows its finger while the rows move, also the menu's own size; not another row that takes its place, and not
     * into a view in which the finger's place means another value */
    RUN(MI_UI_SCALE, NULL, 0);
    UiRect track = g_menu_wl.rows[g_menu_sel].slider_track, left = track, right = track;
    left.w = right.w = 2.0f, left.x += 1.0f, right.x += track.w - 3.0f;
    RUN(MI_UI_SCALE, EVENTS(FINGER(DOWN, left), FRAME(10), FINGER(MOTION, right), FRAME(10), FINGER(MOTION, right), FRAME(10), FINGER(UP, right)));
    CHECK(g_layout_cfg.ui_scale >= 145);
    memcpy(&g_layout_cfg, &cfg, sizeof cfg);
    int across = 0;   /* sliders of the picture that have one of the controls at their place in the list */
    static const int sliders[] = {MI_ZOOM, MI_BRIGHT, MI_CONTRAST};
    for (int k = 0; k < 3; k++) {
        int mi = sliders[k], lo, hi, step, ids[UI_MAX_VISIBLE_ROWS], n = menu_collect_section(UI_SEC_CONTROLS, ids, UI_MAX_VISIBLE_ROWS), was = *slider_ptr(mi, &lo, &hi, &step);
        RUN(mi, NULL, 0);
        track = g_menu_wl.rows[g_menu_sel].slider_track, left = right = track;
        left.w = right.w = 2.0f, left.x += track.w * 0.4f, right.x += track.w * 0.9f;
        UiRect mid = left;
        mid.x = track.x + track.w * 0.7f;
        across += g_menu_sel < n && slider_ptr(ids[g_menu_sel], &lo, &hi, &step);
        RUN(mi, EVENTS(FINGER(DOWN, left), FRAME(10), FINGER(MOTION, right), FINGER(UP, right)));
        CHECK(*slider_ptr(mi, &lo, &hi, &step) > was);
        Did down = run_from(&cfg, mi, EVENTS(FINGER(DOWN, left), FINGER(MOTION, mid), PAD(RIGHT_SHOULDER), PAD(RIGHT_SHOULDER), FRAME(10)));
        Did moved_on = run_from(&cfg, mi, EVENTS(FINGER(DOWN, left), FINGER(MOTION, mid), PAD(RIGHT_SHOULDER), PAD(RIGHT_SHOULDER), FRAME(10), FINGER(MOTION, right), FINGER(UP, right)));
        CHECK(memcmp(&down.cfg, &cfg, sizeof cfg));
        CHECK(down.cur == UI_SEC_CONTROLS && !memcmp(&down, &moved_on, sizeof down));
    }
    CHECK(across > 0);
    Did held, dragged;
    for (int turned = 0; turned < 2; turned++) {
        const SDL_Event resized = {.type = SDL_EVENT_WINDOW_RESIZED, .window = {1}}, drawn_new = VIEW(10, one[1]);
        set_view(one[0]);
        held = run_from(&cfg, MI_CONTRAST, EVENTS(FINGER(DOWN, left), FINGER(MOTION, right)));
        CHECK(held.cfg.contrast > cfg.contrast);
        set_view(one[0]);   /* moved after the new picture, or before it, when SDL has said so already */
        dragged = run_from(&cfg, MI_CONTRAST, EVENTS(FINGER(DOWN, left), FINGER(MOTION, right), turned ? resized : drawn_new, finger_at(SDL_EVENT_FINGER_MOTION, 0.05f, 0.5f), finger_at(SDL_EVENT_FINGER_UP, 0.05f, 0.5f)));
        CHECK(held.cfg.contrast == dragged.cfg.contrast);
        if (held.cfg.contrast != dragged.cfg.contrast) FAIL("turned %d: contrast %d, then %d", turned, held.cfg.contrast, dragged.cfg.contrast);
    }
    /* a swipe scrolls the list, and presses nothing where it ends; not further once the phone is turned */
    set_view(one[0]);
    RUN(MI_VOLUME, NULL, 0);
    UiRect c = g_menu_wl.body_clip, a = {c.x + 20.0f, c.y + c.h * 0.9f, 0, 0}, b = {c.x + 20.0f, c.y + c.h * 0.3f, 0, 0};
    RUN(MI_VOLUME, EVENTS(FINGER(DOWN, a), FRAME(10), FINGER(MOTION, b), FRAME(10), FINGER(UP, b), FRAME(10)));
    CHECK(ended && g_menu_scroll_y > c.h * 0.5f && g_menu_sel == 0 && !binding);
    set_view(one[0]);
    RUN(MI_VOLUME, EVENTS(FINGER(DOWN, a), FRAME(10), FINGER(MOTION, b), FRAME(10), VIEW(10, one[1]), FRAME(10)));
    float scroll = g_menu_scroll_y;
    set_view(one[0]);
    RUN(MI_VOLUME, EVENTS(FINGER(DOWN, a), FRAME(10), FINGER(MOTION, b), FRAME(10), VIEW(10, one[1]), finger_at(SDL_EVENT_FINGER_MOTION, 0.5f, 0.9f), FRAME(10),
                          finger_at(SDL_EVENT_FINGER_UP, 0.5f, 0.9f), FRAME(10)));
    CHECK(g_menu_scroll_y == scroll && ended);
    memcpy(&g_layout_cfg, &cfg, sizeof cfg);
    display = 1.0f, size(1280, 720);
}

/* a finger on a slider's track, as in Android's own lists: it changes nothing yet. Mostly up or down it scrolls the list and the
 * slider keeps its value; mostly sideways, or lifted without that, the slider follows. Neither becomes the other one later */
static int slider_at_x(int mi, UiRect track, float nx) {
    int lo, hi, step;
    slider_ptr(mi, &lo, &hi, &step);
    return lo + (int)((float)(hi - lo) * uid_clampf((nx * (float)g_menu_wl.m.fb_w - track.x) / track.w, 0.0f, 1.0f) + 0.5f);
}
static void test_slider_or_swipe(void) {
    static const View views[] = {{1008, 2244, 2.25f}, {2244, 900, 2.25f}, {720, 1504, 2.0f}, {2560, 1600, 2.0f}, {1600, 2560, 1.0f}};
    static const int sliders[] = {MI_BRIGHT, MI_CONTRAST, MI_ZOOM, MI_UI_SCALE, MI_VOLUME, MI_RUMBLE_SUSTAIN, MI_WALK_SPEED};
    LayoutConfig cfg;
    layout_defaults(&cfg);
    int scrolled = 0, whole = 0, next_row = 0;   /* sliders in a list that a swipe scrolls; in one that shows every row; taps lifted on the row beside */
    for (size_t v = 0; v < sizeof views / sizeof *views; v++)
        for (size_t k = 0; k < sizeof sliders / sizeof *sliders; k++) {
            int mi = sliders[k], lo, hi, step;
            float W = views[v].w, H = views[v].h, slop = 0.018f * H;
            set_view(views[v]);
            line = __LINE__;
            const Did none = run_from(&cfg, mi, EVENTS(FRAME(10)));
            const int was = *slider_ptr(mi, &lo, &hi, &step);
            UiRect track = g_menu_wl.rows[g_menu_sel].slider_track;
            const float scroll = g_menu_scroll_y, most = g_menu_wl.max_scroll_y, y = (track.y + track.h * 0.5f) / H, d = track.w * 0.3f / W;
            float x = (track.x + track.w * 0.15f) / W;
            if (abs(slider_at_x(mi, track, x) - was) < 3) x = (track.x + track.w * 0.65f) / W;   /* (its value there is another one) */
            if (track.w * 0.3f < slop + 3.0f) FAIL("%.0fx%.0f, slider %d: only %.0f pixels wide", (double)W, (double)H, mi, (double)track.w);
#define F(what, px, py) finger_at(SDL_EVENT_FINGER_##what, px, py)
#define NOTHING(what, ...) do { Did a_ = run_from(&cfg, mi, EVENTS(__VA_ARGS__)); \
            if (memcmp(&a_, &none, sizeof a_)) FAIL("%.0fx%.0f, slider %d, %s: %d%% became %d%%", (double)W, (double)H, mi, what, was, *slider_ptr(mi, &lo, &hi, &step)); } while (0)
#define FOLLOWS(what, at, ...) do { run_from(&cfg, mi, EVENTS(__VA_ARGS__)); int is_ = *slider_ptr(mi, &lo, &hi, &step), want_ = slider_at_x(mi, track, at); \
            if (is_ != want_ || (mi != MI_UI_SCALE && g_menu_scroll_y != scroll)) FAIL("%.0fx%.0f, slider %d, %s: %d%%, not %d%%; the list from %.0f to %.0f", (double)W, (double)H, mi, what, is_, want_, (double)scroll, (double)g_menu_scroll_y); } while (0)
            NOTHING("a finger goes down", F(DOWN, x, y), FRAME(400), FRAME(1000));
            NOTHING("... and is cancelled", F(DOWN, x, y), FRAME(10), F(CANCELED, x, y));
            for (int up = 0; up < 2; up++) {
                float to = y + (up ? -0.2f : 0.2f), want = uid_clampf(scroll + (y - to) * H, 0.0f, most);
                NOTHING("a swipe", F(DOWN, x, y), FRAME(10), F(MOTION, x, (y + to) * 0.5f), FRAME(10), F(MOTION, x, to), FRAME(10), F(UP, x, to));
                if (g_menu_scroll_y < want - 1.0f || g_menu_scroll_y > want + 1.0f) FAIL("%.0fx%.0f, slider %d: a swipe scrolls to %.0f, not %.0f", (double)W, (double)H, mi, (double)g_menu_scroll_y, (double)want);
                scrolled += want != scroll, whole += most <= 0.0f;
                NOTHING("a swipe that ends sideways", F(DOWN, x, y), F(MOTION, x, to), F(MOTION, x + d, to), FRAME(10), F(MOTION, x + d, y), F(UP, x + d, y));
                NOTHING("a swipe back to its start", F(DOWN, x, y), F(MOTION, x, to), F(MOTION, x, y), F(UP, x, y));
                NOTHING("a slanting swipe", F(DOWN, x, y), F(MOTION, x + (slop + 2.0f) / W, y + (up ? -1.0f : 1.0f) * (slop + 6.0f) / H), F(MOTION, x + d, y), F(UP, x + d, y));
                FOLLOWS("a slanting drag", x + d, F(DOWN, x, y), F(MOTION, x + (slop + 6.0f) / W, y + (up ? -1.0f : 1.0f) * (slop + 2.0f) / H), F(MOTION, x + d, to), F(UP, x + d, to));
                FOLLOWS("a drag that ends up or down", x + d, F(DOWN, x, y), F(MOTION, x + d * 0.8f, y), F(MOTION, x + d, to), F(UP, x + d, to));
            }
            FOLLOWS("a drag", x + d, F(DOWN, x, y), F(MOTION, x + d, y));
            FOLLOWS("a drag back to its start", x, F(DOWN, x, y), F(MOTION, x + d, y), F(MOTION, x, y), F(UP, x, y));
            FOLLOWS("a tap", x, F(DOWN, x, y), FRAME(10), F(UP, x, y));
            const float little = uid_minf(slop, track.h * 0.5f) - 2.0f;   /* still on the track */
            FOLLOWS("a tap that moves a little", x + (slop - 2.0f) / W, F(DOWN, x, y), F(MOTION, x + (slop - 2.0f) / W, y + little / H), F(UP, x + (slop - 2.0f) / W, y + little / H));
            for (int up = 0; up < 2; up++) {   /* the same from the track's edge: lifted beside it, or on the next row */
                float from = up ? track.y + 2.0f : track.y + track.h - 2.0f, to = from + (up ? 2.0f - slop : slop - 2.0f);
                NOTHING("a tap that leaves the track", F(DOWN, x, from / H), FRAME(10), F(UP, x, to / H));
                NOTHING("a tap that moves off the track", F(DOWN, x, from / H), F(MOTION, x, to / H), FRAME(10), F(UP, x, to / H));
                UiHitResult at = ui_workspace_hit(&g_menu_wl, x * W, to);
                next_row += at.kind >= UI_HIT_ROW && at.kind <= UI_HIT_ROW_CANCEL && at.index != g_menu_sel;
            }
            NOTHING("a flick whose only other place is where it ends", F(DOWN, x, y), F(UP, x, y - 0.1f));
            NOTHING("a small move", F(DOWN, x, y), F(MOTION, x + (slop - 2.0f) / W, y), F(MOTION, x, y - (slop - 2.0f) / H), FRAME(10));
            FOLLOWS("just far enough", x + (slop + 2.0f) / W, F(DOWN, x, y), F(MOTION, x + (slop + 2.0f) / W, y));
            /* undecided when the window or the text size changes: let go, whatever comes */
            for (int up = 0; up < 2; up++) {
                View other = {views[v].w, views[v].h * 0.8f, views[v].ds};
                set_view(views[v]);
                NOTHING("a new view", F(DOWN, x, y), FRAME(10), VIEW(10, other), F(MOTION, up ? x : x + d, y), F(UP, up ? x : x + d, y));
                set_view(views[v]);
            }
            /* ... or when a controller changes the value meanwhile, or the section: a tap for the slider as it was */
            const SDL_Event other = was < hi ? (SDL_Event)PAD(DPAD_RIGHT) : (SDL_Event)PAD(DPAD_LEFT);
            Did pad = run_from(&cfg, mi, EVENTS(FRAME(10), other, FRAME(10))), both = run_from(&cfg, mi, EVENTS(F(DOWN, x, y), FRAME(10), other, FRAME(10), F(UP, x, y)));
            CHECK(memcmp(&pad, &none, sizeof pad));
            if (memcmp(&pad, &both, sizeof pad)) FAIL("%.0fx%.0f, slider %d: the tap took what the controller had just chosen", (double)W, (double)H, mi);
            pad = run_from(&cfg, mi, EVENTS(FRAME(10), PAD(RIGHT_SHOULDER), FRAME(10))), both = run_from(&cfg, mi, EVENTS(F(DOWN, x, y), FRAME(10), PAD(RIGHT_SHOULDER), FRAME(10), F(MOTION, x + d, y), F(UP, x + d, y)));
            CHECK(!memcmp(&pad, &both, sizeof pad));
#undef F
#undef NOTHING
#undef FOLLOWS
        }
    if (scrolled < 10 || whole < 4) FAIL("%d swipes scrolled, %d had nothing to scroll", scrolled, whole);
    if (!next_row) FAIL("no tap was lifted on the next row (%d)", next_row);
    memcpy(&g_layout_cfg, &cfg, sizeof cfg);
    walk_speed = IN_WALK_DEFAULT;
    display = 1.0f, size(1280, 720);
}

/* A row whose action is about something that is shown elsewhere, or that starts from a value: lifted, the finger does what it
 * would have done as it went down, or nothing. It is the row's again when that is as before */
enum { ON_ROW, ON_INC, ON_RESET, ON_PREVIEW };
static UiRect part_place(int open_on, int mi, int part) {
    LayoutConfig cfg = g_layout_cfg;
    run_from(&cfg, open_on, NULL, 0);
    const UiRowLayout *l = &g_menu_wl.rows[row_of(mi)];
    UiRect r = part == ON_PREVIEW ? g_menu_wl.preview_card : part == ON_INC ? l->inc_btn : part == ON_RESET ? l->reset_btn : l->row, c = g_menu_wl.body_clip;
    if (part == ON_ROW) r.w *= 0.2f;
    if (r.w <= 0.0f || (part != ON_PREVIEW && (r.y < c.y || r.y + r.h > c.y + c.h))) FAIL("row %d, part %d: not in the picture", mi, part);
    return r;
}
static void test_held_action(void) {
    static const struct { const char *what; int open_on, mi, part; SDL_Event change, back; } at_[] = {
        {"save, another slot", MI_SS_SLOT, MI_SS_SAVE, ON_ROW, PAD(DPAD_RIGHT), PAD(DPAD_LEFT)},
        {"load, another slot", MI_SS_SLOT, MI_SS_LOAD, ON_ROW, PAD(DPAD_RIGHT), PAD(DPAD_LEFT)},
        {"save, another state in the slot", MI_QUIT, MI_SS_SAVE, ON_ROW, FRAME_WHEN(10, "a state is saved"), {0}},
        {"load, another state in the slot", MI_QUIT, MI_SS_LOAD, ON_ROW, FRAME_WHEN(10, "a state is saved"), {0}},
        {"the slot itself", MI_SS_SLOT, MI_SS_SLOT, ON_INC, PAD(DPAD_RIGHT), PAD(DPAD_LEFT)},
        {"switch, another save folder", MI_SET_SEL, MI_SET_LOAD, ON_ROW, PAD(DPAD_RIGHT), PAD(DPAD_LEFT)},
        {"the save folder itself", MI_SET_SEL, MI_SET_SEL, ON_INC, PAD(DPAD_RIGHT), PAD(DPAD_LEFT)},
        {"install, another update", MI_UPD_STATUS, MI_UPD_INSTALL, ON_ROW, FRAME_WHEN(10, "a newer update"), {0}},
        {"remind me later, another update", MI_UPD_STATUS, MI_UPD_LATER, ON_ROW, FRAME_WHEN(10, "a newer update"), {0}},
        {"skip, another update", MI_UPD_STATUS, MI_UPD_SKIP, ON_ROW, FRAME_WHEN(10, "a newer update"), {0}},
        {"the game's language", MI_LANG, MI_LANG, ON_INC, PAD(DPAD_RIGHT), PAD(EAST)},
        {"a binding, the keyboard's or the controller's", MI_BIND_DEV, MI_BIND_BASE, ON_ROW, PAD(DPAD_RIGHT), PAD(DPAD_LEFT)},
        {"reset the bindings, the keyboard's or the controller's", MI_BIND_DEV, MI_BIND_RESET, ON_ROW, PAD(DPAD_RIGHT), PAD(DPAD_LEFT)},
        {"the button layout, another controller's", MI_BIND_DEV, MI_PAD_LAYOUT, ON_ROW, FRAME_WHEN(10, "another controller"), {0}},
        {"a setting's default, another value", MI_CONTRAST, MI_CONTRAST, ON_RESET, PAD(DPAD_RIGHT), PAD(DPAD_LEFT)},
        {"a switch that is on already", MI_LED, MI_LED, ON_ROW, PAD(SOUTH), PAD(SOUTH)},
        {"one of several values", MI_CVD, MI_CVD, ON_INC, PAD(DPAD_RIGHT), PAD(DPAD_LEFT)},
        {"warp, another room", MI_WARP_ROOM, MI_WARP_GO, ON_ROW, PAD(DPAD_RIGHT), PAD(DPAD_LEFT)},
        {"spawn, another enemy", MI_SPAWN_SEL, MI_SPAWN_GO, ON_ROW, PAD(DPAD_RIGHT), PAD(DPAD_LEFT)},
        {"edit the screen layout, another one than the player's own", MI_PRESET, MI_EDIT, ON_ROW, PAD(DPAD_RIGHT), PAD(DPAD_LEFT)},
        {"edit the screen layout, the screens swapped", MI_SWAP, MI_EDIT, ON_ROW, PAD(DPAD_RIGHT), PAD(DPAD_LEFT)},
        {"the preview, the other screen", MI_VOLUME, MI_VOLUME, ON_PREVIEW, FRAME_WHEN(10, "the other screen"), FRAME_WHEN(10, "the other screen")},
    };
    LayoutConfig keep = g_layout_cfg, cfg;
    layout_defaults(&cfg);
    cfg.contrast = 120, cfg.touch_controls = LAYOUT_TOUCH_OFF;   /* (upright, those keep the screens where they are) */
    for (int s = 0; s < 2; s++) cfg.custom_visible[s] = 1, cfg.custom[s] = (LayoutRect){0.11f, 0.22f + 0.3f * (float)s, 0.33f, 0.25f};
    in_game = 1, notice = ALBW_UPD_NOTICE_SHOW;
    saves();
    for (size_t k = 0; k < sizeof at_ / sizeof *at_; k++) {
        const SDL_Event c = at_[k].change, b = at_[k].back;
        int on = at_[k].open_on;
        set_view(at_[k].part == ON_PREVIEW ? (View){1280, 720, 1.0f} : (View){1280, 1600, 1.0f});   /* (all the rows, or two panes) */
        cfg.single_screen = at_[k].part == ON_PREVIEW, cfg.preset = on == MI_PRESET ? LAYOUT_CUSTOM : LAYOUT_DEFAULT;
        memcpy(&g_layout_cfg, &cfg, sizeof cfg);
        line = __LINE__;
        UiRect r = part_place(on, at_[k].mi, at_[k].part);
        Did still = run_from(&cfg, on, EVENTS(FINGER(DOWN, r), FRAME(10), FRAME(10), FINGER(UP, r)));
        Did off = run_from(&cfg, on, EVENTS(FINGER(DOWN, r), FRAME(10), FRAME(10), FINGER(CANCELED, r)));
        if (!memcmp(&still, &off, sizeof off)) FAIL("%s: a tap does nothing", at_[k].what);
        Did none = run_from(&cfg, on, EVENTS(FINGER(DOWN, r), c, FRAME(10), FINGER(CANCELED, r)));
        Did got = run_from(&cfg, on, EVENTS(FINGER(DOWN, r), c, FRAME(10), FINGER(UP, r)));
        if (memcmp(&got, &none, sizeof got))
            FAIL("%s: the finger did something else than it went down for (saved %d, loaded %d, slot %d; question %d, binding %d, warped %d, spawned %d, flips %d)", at_[k].what,
                 got.saves, got.loads, got.asked_slot, got.question, got.binding, got.warped, got.spawned, got.flips);
        Did then = run_from(&cfg, on, EVENTS(c, FRAME(10), TAP(r)));
        if (!memcmp(&then, &none, sizeof then)) FAIL("%s: a tap after that does nothing", at_[k].what);
        if (!b.type && !b.text.text) continue;
        Did again = run_from(&cfg, on, EVENTS(FINGER(DOWN, r), c, FRAME(10), b, FRAME(10), FINGER(UP, r)));
        Did want = run_from(&cfg, on, EVENTS(c, FRAME(10), b, FRAME(10), TAP(r)));
        if (memcmp(&again, &want, sizeof want)) FAIL("%s: there and back: the finger does nothing", at_[k].what);
    }
    /* the player's own screen layout is what it was, and the editor is not open; a tap that nothing disturbs opens it */
    set_view((View){1280, 1600, 1.0f});
    cfg.single_screen = 0, cfg.preset = LAYOUT_CUSTOM;
    memcpy(&g_layout_cfg, &cfg, sizeof cfg);
    UiRect edit = part_place(MI_PRESET, MI_EDIT, ON_ROW);
    for (int change = 0; change < 2; change++) {
        g_layout_editing = 0;
        Did e = run_from(&cfg, MI_PRESET, EVENTS(FINGER(DOWN, edit), FRAME(10), change ? (SDL_Event)PAD(DPAD_RIGHT) : (SDL_Event)FRAME(10), FRAME(10), FINGER(UP, edit)));
        CHECK(!memcmp(e.cfg.custom, cfg.custom, sizeof cfg.custom) && g_layout_editing == !change);
    }
    g_layout_editing = 0;
    /* a controller that goes, in the same poll as the finger: it had hidden the on-screen controls, which upright have their
     * own places for the screens */
    set_view((View){1280, 1600, 1.0f});
    cfg.preset = LAYOUT_SIDE_BY_SIDE, cfg.touch_controls = LAYOUT_TOUCH_AUTO;
    t_pads = 1;
    memcpy(&g_layout_cfg, &cfg, sizeof cfg);
    edit = part_place(MI_PRESET, MI_EDIT, ON_ROW);
    for (int gone = 0; gone < 2; gone++) {
        const SDL_Event left = {.type = SDL_EVENT_GAMEPAD_REMOVED, .gdevice = {.which = 1}};
        t_pads = 1;
        Did e = run_from(&cfg, MI_PRESET, EVENTS(FINGER(DOWN, edit), FRAME(10), gone ? left : (SDL_Event)HOVER(edit), FINGER(UP, edit)));
        if (g_layout_editing != !gone || (gone && memcmp(e.cfg.custom, cfg.custom, sizeof cfg.custom))) FAIL("controller gone %d: editing %d", gone, g_layout_editing);
        g_layout_editing = 0;
    }
    t_pads = 0;
    cfg.preset = LAYOUT_CUSTOM, cfg.touch_controls = LAYOUT_TOUCH_OFF;
    /* the reset of a controller's own button gives back the button that all share, which the row does not name */
    InputConfig were = input;
    own_bind = 1;
    strcpy(input.overrides[0].bind[0], "x"), strcpy(input.pad.bind[0], "b");
    memcpy(&g_layout_cfg, &cfg, sizeof cfg);
    run_from(&cfg, MI_BIND_DEV, EVENTS(PAD(DPAD_RIGHT), FRAME(10)));
    UiRect back = g_menu_wl.rows[row_of(MI_BIND_BASE)].reset_btn;
    CHECK(back.w > 0.0f);
    for (int other = 0; other < 2; other++) {
        input = were;
        strcpy(input.overrides[0].bind[0], "x"), strcpy(input.pad.bind[0], "b");
        run_from(&cfg, MI_BIND_DEV, EVENTS(PAD(DPAD_RIGHT), FRAME(10), FINGER(DOWN, back), FRAME(10), other ? (SDL_Event)FRAME_WHEN(10, "another shared button") : (SDL_Event)FRAME(10), FINGER(UP, back)));
        if (!input.overrides[0].bind[0][0] != !other) FAIL("another shared button %d: the controller's own is \"%s\"", other, input.overrides[0].bind[0]);
    }
    input = were, own_bind = 0;
    /* the slot that a tap means */
    set_view((View){1280, 1600, 1.0f});
    memcpy(&g_layout_cfg, &cfg, sizeof cfg);
    UiRect save = part_place(MI_SS_SLOT, MI_SS_SAVE, ON_ROW), load = part_place(MI_SS_SLOT, MI_SS_LOAD, ON_ROW);
    Did d = run_from(&cfg, MI_SS_SLOT, EVENTS(PAD(DPAD_RIGHT), FRAME(10), TAP(save)));
    CHECK(d.saves == 1 && d.asked_slot == 1);
    d = run_from(&cfg, MI_SS_SLOT, EVENTS(PAD(DPAD_LEFT), FRAME(10), TAP(load)));
    CHECK(d.loads == 1 && d.asked_slot == SS_SLOTS_UI - 1);
    d = run_from(&cfg, MI_SS_SLOT, EVENTS(FINGER(DOWN, save), PAD(DPAD_RIGHT), FINGER(UP, save)));   /* also in one poll */
    CHECK(!d.saves && d.ended && d.slot == 1);
    /* Confirm, and the update that the question names is another one */
    UiRect yes = confirm_place(MI_UPD_INSTALL);
    d = run_from(&cfg, MI_UPD_INSTALL, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), FINGER(DOWN, yes), FRAME_WHEN(10, "a newer update"), FRAME(10), FINGER(UP, yes)));
    CHECK(!d.installs && d.question == MI_UPD_INSTALL);
    d = run_from(&cfg, MI_UPD_INSTALL, EVENTS(KEY(RETURN), FRAME(10), FRAME(400), FINGER(DOWN, yes), FRAME(10), FRAME(10), FINGER(UP, yes)));
    CHECK(d.installs == 1);
    /* what a row only tells is not what it is for: the state of the update, whose page opens all the same */
    memcpy(&g_layout_cfg, &cfg, sizeof cfg);
    UiRect state = part_place(MI_UPD_STATUS, MI_UPD_STATUS, ON_ROW);
    d = run_from(&cfg, MI_UPD_STATUS, EVENTS(FINGER(DOWN, state), FRAME_WHEN(10, "the check is over"), FRAME(10), FINGER(UP, state)));
    CHECK(d.pages == 1);
    memcpy(&g_layout_cfg, &keep, sizeof keep);
    in_game = 0, notice = ALBW_UPD_NOTICE_NONE;
    display = 1.0f, size(1280, 720);
}
#else
/* the mouse acts as its button goes down, on what is drawn there; what goes on while it is held is a slider's or the scroll
 * bar's: for their own row, and until the window has another size */
static void test_held_button(void) {
    LayoutConfig cfg;
    layout_defaults(&cfg);
    memcpy(&g_layout_cfg, &cfg, sizeof cfg);
    RUN(MI_PRESET, NULL, 0);
    UiRect single = g_menu_wl.rows[row_of(MI_SINGLE)].label, preset = g_menu_wl.rows[row_of(MI_PRESET)].label;
    Did both = run_from(&cfg, MI_PRESET, EVENTS(CLICK(single), CLICK(preset))), alone = run_from(&cfg, MI_PRESET, EVENTS(CLICK(single)));
    CHECK(alone.cfg.single_screen && !memcmp(&both, &alone, sizeof both));

    RUN(MI_CONTRAST, NULL, 0);
    UiRect track = g_menu_wl.rows[g_menu_sel].slider_track;
    UiRect left = {track.x + track.w * 0.4f, track.y + track.h * 0.5f, 0, 0};
    float rx = track.x + track.w * 0.9f, y = left.y;
    Did held = run_from(&cfg, MI_CONTRAST, EVENTS(CLICK(left)));
    Did dragged = run_from(&cfg, MI_CONTRAST, EVENTS(CLICK(left), FRAME(10), DRAG(rx, y)));
    CHECK(dragged.cfg.contrast > held.cfg.contrast);
    const SDL_Event resized = {.type = SDL_EVENT_WINDOW_RESIZED, .window = {1}}, drawn_new = FRAME_VIEW(10, 1920, 1080, 1.0f);
    for (int k = 0; k < 2; k++) {
        size(1280, 720);
        dragged = run_from(&cfg, MI_CONTRAST, EVENTS(CLICK(left), k ? resized : drawn_new, DRAG(rx, y)));
        CHECK(dragged.cfg.contrast == held.cfg.contrast);
    }
    size(1280, 420);
    RUN(MI_VOLUME, NULL, 0);
    UiRect bar = g_menu_wl.scrollbar_track, top = {bar.x + 2.0f, bar.y + 1.0f, 0, 0};
    CHECK(bar.h > 0.0f);
    RUN(MI_VOLUME, EVENTS(CLICK(top), FRAME(10), DRAG(top.x, bar.y + bar.h * 0.6f), FRAME(10)));
    CHECK(g_menu_scroll_y > 0.0f);
    size(1280, 420);
    RUN(MI_VOLUME, EVENTS(CLICK(top), FRAME_VIEW(10, 1280, 440, 1.0f), DRAG(top.x, bar.y + bar.h * 0.6f), FRAME(10)));
    CHECK(g_menu_scroll_y < bar.h * 0.1f);
    /* separate windows: the other one gets another size, whose place and pixels are not the menu's; the scroll bar too */
    g_separate = 1, win_bottom = &window2;
    size(1280, 720);
    static const int types[] = {SDL_EVENT_WINDOW_RESIZED, SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED};
    for (int k = 0; k < 4; k++) {
        const SDL_Event sized = {.type = types[k & 1], .window = {k < 2 ? 2 : 1}};
        dragged = run_from(&cfg, MI_CONTRAST, EVENTS(CLICK(left), sized, DRAG(rx, y)));
        if ((dragged.cfg.contrast > held.cfg.contrast) != (k < 2)) FAIL("window %d has another size: the menu's slider goes from %d to %d", k < 2 ? 2 : 1, held.cfg.contrast, dragged.cfg.contrast);
        size(1280, 420);
        RUN(MI_VOLUME, EVENTS(CLICK(top), sized, DRAG(top.x, bar.y + bar.h * 0.6f), FRAME(10)));
        CHECK((g_menu_scroll_y > bar.h * 0.1f) == (k < 2));
        size(1280, 720);
    }
    g_separate = 0, win_bottom = NULL;
    /* the menu's own size by its slider: the button holds it while everything moves */
    size(1280, 720);
    RUN(MI_UI_SCALE, NULL, 0);
    track = g_menu_wl.rows[g_menu_sel].slider_track;
    UiRect low = {track.x + 1.0f, track.y + track.h * 0.5f, 0, 0};
    dragged = run_from(&cfg, MI_UI_SCALE, EVENTS(CLICK(low), FRAME(10), DRAG(track.x + track.w + 60.0f, low.y), FRAME(10), DRAG(track.x + track.w + 200.0f, low.y), FRAME(10)));
    CHECK(dragged.cfg.ui_scale == LAYOUT_UI_SCALE_MAX);
    memcpy(&g_layout_cfg, &cfg, sizeof cfg);
    display = 1.0f, size(1280, 720);
}
#endif

/* Q5: a save folder that cannot be copied is not an empty one, and changes no save */
#define SWITCH EVENTS(KEY(RETURN), FRAME(10), FRAME(400), KEY(RETURN))
static void test_save_sets(void) {
    char big[6000];
    memset(big, 'x', sizeof big - 1), big[sizeof big - 1] = 0;
    saves();
    choose("empty");
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(!restarts && !strcmp(g_menu_note, "Set empty has no Save_*.bin files") && LIVE("live0", "live1", "common"));

    saves();
    choose("a");
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(restarts == 1 && LIVE("a0", "a1", "common") && files_in(at("save-backup")) == 1);
    char bk[1][64];
    CHECK(albw_list_subdirs(at("save-backup"), bk, 1) == 1 && holds(at("save-backup/%s/Save_0.bin", bk[0]), "live0") &&
          holds(at("save-backup/%s/Save_1.bin", bk[0]), "live1") && holds(at("save-backup/%s/SaveCommon.bin", bk[0]), "common"));
    saves();
    choose("b");   /* its files are in savedata/ */
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(restarts == 1 && LIVE("b0", "live1", "common"));
    saves();
    choose("b");   /* ... which the 32-bit stat cannot describe */
    big_inodes = 1;
    RUN(MI_SET_LOAD, SWITCH);
    big_inodes = 0;
    CHECK(restarts == 1 && LIVE("b0", "live1", "common"));

    /* a save that is a link: to a file elsewhere (a synced folder), to another slot (both would be the one save), to a file
     * that is gone, to itself, to one with a very long path. No save folder is loaded over it; nothing is written, also
     * beside it, and a file with a copy's name stays, whatever happens to the link's target meanwhile */
    char deep[2000];
    for (int kind = 0; kind < 5; kind++)
        for (int slot = 1; slot < 3; slot++)   /* (2: the set does not have it) */
            for (int big = 0; big < 2; big++) {
                saves();
                size_t n = (size_t)snprintf(deep, sizeof deep, "%s", at("synced"));
                CHECK(!mkdir(deep, 0755));
                for (int k = 0; kind == 4 && k < 8; k++) {
                    n += (size_t)snprintf(deep + n, sizeof deep - n, "/%0200d", k);
                    CHECK(!mkdir(deep, 0755));
                }
                snprintf(deep + n, sizeof deep - n, "/s");
                if (kind == 0 || kind == 4) put(deep, "synced");
                const char *const live = at("save/savedata/Save_%d.bin", slot), *const to = kind == 1 ? "Save_0.bin" : kind == 3 ? strrchr(live, '/') + 1 : deep;
                remove(live);
                CHECK(!symlink(to, live));
                put(at("save/savedata/Save_%d.bin.new", slot), "other");
                choose("a");
                vanishes = kind == 0 ? deep : NULL, vanish_at = 2;
                big_inodes = big;
                RUN(MI_SET_LOAD, SWITCH);
                big_inodes = 0, vanishes = NULL;
                char want[40], is[2000] = "";
                snprintf(want, sizeof want, "Cannot write Save_%d.bin", slot);
                if (restarts || strcmp(g_menu_note, want)) FAIL("link %d, slot %d: note \"%s\"", kind, slot, g_menu_note);
                if (readlink(at("save/savedata/Save_%d.bin", slot), is, sizeof is - 1) < 0 || strcmp(is, to)) FAIL("link %d, slot %d: it has changed", kind, slot);
                if (!holds(at("save/savedata/Save_%d.bin.new", slot), "other")) FAIL("link %d, slot %d: another file is gone", kind, slot);
                if (!holds(at("save/savedata/Save_0.bin"), "live0") || files_in(at("save/savedata")) != 5 - (slot == 1) || files_in(at("save-backup")) ||
                    ((kind == 0 || kind == 4) && !holds(deep, "synced")))
                    FAIL("link %d, slot %d: something was written", kind, slot);
            }
    saves();   /* ... two slots that are one file: the switch must not fill both */
    CHECK(!remove(at("save/savedata/Save_1.bin")) && !symlink("Save_0.bin", at("save/savedata/Save_1.bin")));
    choose("a");
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(!restarts && holds(at("save/savedata/Save_0.bin"), "live0") && holds(at("save/savedata/Save_1.bin"), "live0"));
    saves();   /* ... but the folder savedata may be one, and stays it */
    struct stat dir_st;
    CHECK(!rename(at("save/savedata"), at("synced")) && !symlink("../synced", at("save/savedata")));
    choose("a");
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(restarts == 1 && LIVE("a0", "a1", "common") && holds(at("synced/Save_0.bin"), "a0") && files_in(at("save-backup")) == 1);
    CHECK(!lstat(at("save/savedata"), &dir_st) && S_ISLNK(dir_st.st_mode));
    saves();   /* ... and leads to another folder in the middle of a switch that fails: the switch stays in the one it began in */
    CHECK(!rename(at("save/savedata"), at("synced")) && !symlink("../synced", at("save/savedata")) && !mkdir(at("synced2"), 0755));
    put(at("synced2/Save_0.bin"), "other0");
    choose("a");
    repoints = 1;
    fault(F_RENAME, 2, 0);
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(faults && !repoints && !restarts && !strcmp(g_menu_note, "Cannot write Save_1.bin"));
    fault(0, 0, 0);
    CHECK(holds(at("synced2/Save_0.bin"), "other0") && files_in(at("synced2")) == 1);
    CHECK(holds(at("synced/Save_0.bin"), "live0") && holds(at("synced/Save_1.bin"), "live1") && files_in(at("synced")) == 3);
    saves();   /* a save of which nobody can say whether it is a link */
    CHECK(!remove(at("save/savedata/Save_1.bin")) && !symlink("../../synced", at("save/savedata/Save_1.bin")));
    put(at("synced"), "synced");
    choose("a");
    fault(F_READLINK, 2, 0);
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(faults && !restarts && !strcmp(g_menu_note, "Cannot write Save_1.bin") && holds(at("synced"), "synced") && files_in(at("save/savedata")) == 3);
    fault(0, 0, 0);

    /* a file that is there and cannot be read (a folder of that name: also for root) */
    saves();
    remove(at("save-sets/a/Save_1.bin"));
    mkdir(at("save-sets/a/Save_1.bin"), 0755);
    choose("a");
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(!restarts && LIVE("live0", "live1", "common"));
    if (strcmp(g_menu_note, "Cannot read a/Save_1.bin")) FAIL("note \"%s\"", g_menu_note);
    remove(at("save-sets/a/Save_0.bin"));
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(!restarts && LIVE("live0", "live1", "common"));
    if (strcmp(g_menu_note, "Cannot read a/Save_1.bin")) FAIL("note \"%s\"", g_menu_note);

    /* ... or a link that leads nowhere (ELOOP) */
    saves();
    remove(at("save-sets/a/Save_1.bin"));
    CHECK(!symlink("Save_1.bin", at("save-sets/a/Save_1.bin")));
    choose("a");
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(!restarts && LIVE("live0", "live1", "common") && !strcmp(g_menu_note, "Cannot read a/Save_1.bin"));

    /* ... or to a file that is gone, also the folder savedata: not "the set has none" */
    for (int k = 0; k < 2; k++) {
        saves();
        if (k) remove(at("save-sets/b/savedata/Save_0.bin")), remove(at("save-sets/b/savedata"));
        remove(at("save-sets/a/Save_1.bin"));
        CHECK(!symlink("../gone", at(k ? "save-sets/b/savedata" : "save-sets/a/Save_1.bin")));
        choose(k ? "b" : "a");
        RUN(MI_SET_LOAD, SWITCH);
        CHECK(!restarts && LIVE("live0", "live1", "common") && files_in(at("save-backup")) == 0);
        if (strcmp(g_menu_note, k ? "Cannot read b/savedata" : "Cannot read a/Save_1.bin")) FAIL("note \"%s\"", g_menu_note);
    }
    saves();   /* the game's own that cannot be read, though the set has all the others, unchanged */
    put(at("save-sets/a/Save_0.bin"), "live0"), put(at("save-sets/a/Save_1.bin"), "live1");
    CHECK(!remove(at("save/savedata/SaveCommon.bin")) && !mkdir(at("save/savedata/SaveCommon.bin"), 0755));
    choose("a");
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(!restarts && !strcmp(g_menu_note, "Backup failed: save files left unchanged") && files_in(at("save/savedata")) == 3);

    /* a save that cannot be read to its end is not the same as the set's shorter one: no switch without a backup */
    big[4096] = 0;
    saves();
    remove(at("save/savedata/Save_1.bin")), remove(at("save/savedata/SaveCommon.bin")), remove(at("save-sets/a/Save_1.bin"));
    put(at("save-sets/a/Save_0.bin"), big);
    big[4096] = 'x';
    put(at("save/savedata/Save_0.bin"), big);
    choose("a");
    fault(F_FREAD, 5, 0);   /* the set's: 1 and 2 (its end); the comparison: 3 and 4 the same, 5 the live one's rest */
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(faults && !restarts && !strcmp(g_menu_note, "Backup failed: save files left unchanged"));
    fault(0, 0, 0);
    struct stat old;
    CHECK(!stat(at("save/savedata/Save_0.bin"), &old) && old.st_size == (off_t)strlen(big) && files_in(at("save/savedata")) == 1);

    /* a game that has no saves yet, nor their folder */
    saves();
    CHECK(!remove(at("save/savedata/Save_0.bin")) && !remove(at("save/savedata/Save_1.bin")) &&
          !remove(at("save/savedata/SaveCommon.bin")) && !remove(at("save/savedata")));
    choose("a");
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(restarts == 1 && LIVE("a0", "a1", NULL));

    /* the name a copy would have is somebody else's: a folder, a hard link to the live save, a symbolic one, one that leads
     * nowhere. It is neither written to nor removed, whether the switch works, fails before the saves are touched (the
     * second fsync) or has to be undone (the second rename) */
    for (int kind = 0; kind < 4; kind++)
        for (int fails_at = 0; fails_at < 3; fails_at++) {
            saves();
            const char *const other = at("save/savedata/Save_%d.bin.new", kind ? 0 : 1);
            if (kind == 0) { CHECK(!mkdir(other, 0755)); }
            else if (kind == 1) { CHECK(!link(at("save/savedata/Save_0.bin"), other)); }
            else CHECK(!symlink(kind == 2 ? "Save_0.bin" : "../elsewhere", other));
            choose("a");
            if (fails_at) fault(fails_at == 1 ? F_FSYNC : F_RENAME, 2, 0);
            RUN(MI_SET_LOAD, SWITCH);
            if (fails_at && !faults) FAIL("the fault was not reached");
            fault(0, 0, 0);
            struct stat st;
            char bk[1][64] = {""}, to[32] = "";
            const char *const now = at("save/savedata/Save_%d.bin.new", kind ? 0 : 1);
            int there = !lstat(now, &st) && (kind == 0 ? S_ISDIR(st.st_mode) : kind == 1 ? holds(now, "live0") : S_ISLNK(st.st_mode));
            if (kind >= 2) there = there && readlink(now, to, sizeof to - 1) > 0 && !strcmp(to, kind == 2 ? "Save_0.bin" : "../elsewhere");
            if (!there) FAIL("a name taken by %d, fault %d: it has changed", kind, fails_at);
            if (!lstat(at("save/elsewhere"), &st)) FAIL("a name taken by %d, fault %d: written through the link", kind, fails_at);
            int ok = !lstat(at("save/savedata/Save_0.bin"), &st) && S_ISREG(st.st_mode) && files_in(at("save/savedata")) == 4 &&
                     holds(at("save/savedata/Save_0.bin"), fails_at ? "live0" : "a0") && holds(at("save/savedata/Save_1.bin"), fails_at ? "live1" : "a1");
            if (!ok || restarts != !fails_at) FAIL("a name taken by %d, fault %d: the saves are wrong (%d restarts)", kind, fails_at, restarts);
            if (!fails_at && (albw_list_subdirs(at("save-backup"), bk, 1) != 1 || !holds(at("save-backup/%s/Save_0.bin", bk[0]), "live0")))
                FAIL("a name taken by %d: no backup of the old save", kind);
        }

    /* a file that cannot be written whole: no space */
    saves();
    put(at("save-sets/a/Save_1.bin"), big);
    choose("a");
    struct rlimit was, small;
    getrlimit(RLIMIT_FSIZE, &was);
    small = was, small.rlim_cur = 1000;
    setrlimit(RLIMIT_FSIZE, &small);
    RUN(MI_SET_LOAD, SWITCH);
    setrlimit(RLIMIT_FSIZE, &was);
    CHECK(!restarts && LIVE("live0", "live1", "common"));
    if (strcmp(g_menu_note, "Cannot write Save_1.bin")) FAIL("note \"%s\"", g_menu_note);

    /* ... which may show only when it is flushed to the disk: the set's two files, then the backup's three */
    for (int nth = 1; nth <= 5; nth++) {
        saves();
        choose("a");
        fault(F_FSYNC, nth, 0);
        RUN(MI_SET_LOAD, SWITCH);
        if (!faults) FAIL("fsync %d not reached", nth);
        fault(0, 0, 0);
        if (restarts || !LIVE("live0", "live1", "common")) FAIL("fsync %d failed: the saves have changed", nth);
        if (strcmp(g_menu_note, nth == 1 ? "Cannot write Save_0.bin" : nth == 2 ? "Cannot write Save_1.bin" : "Backup failed: save files left unchanged"))
            FAIL("fsync %d: note \"%s\"", nth, g_menu_note);
    }

    /* the game's thread that saves is still at it: a file that is replaced under it would lose what it writes */
    saves();
    choose("a");
    saving = 1;
    RUN(MI_SET_LOAD, SWITCH);
    saving = 0;
    CHECK(!restarts && LIVE("live0", "live1", "common") && !strcmp(g_menu_note, "Backup failed: save files left unchanged"));
    RUN(MI_SET_LOAD, SWITCH);   /* ... and it does not begin until the program is another one */
    CHECK(restarts == 1 && held_then && LIVE("a0", "a1", "common"));

    /* no backup, no change */
    saves();
    put(at("save-backup"), "a file");
    choose("a");
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(!restarts && LIVE("live0", "live1", "common") && !strcmp(g_menu_note, "Backup failed: save files left unchanged"));

    /* a save that another program holds: the ones before it get their own content back, or go if there was none */
    for (int nth = 1; nth <= 3; nth++)
        for (int fresh = 0; fresh < 2; fresh++) {
            saves();
            put(at("save-sets/a/SaveCommon.bin"), "ac");
            if (fresh) remove(at("save/savedata/Save_0.bin"));
            choose("a");
            fault(F_RENAME, nth, 0);
            RUN(MI_SET_LOAD, SWITCH);
            if (!faults) FAIL("rename %d not reached", nth);
            fault(0, 0, 0);
            if (restarts || !LIVE(fresh ? NULL : "live0", "live1", "common")) FAIL("rename %d failed: the saves have changed", nth);
        }

    /* ... and if their own content cannot be put back either, the note says where it is */
    saves();
    choose("a");
    fault(F_RENAME, 2, 1);
    RUN(MI_SET_LOAD, SWITCH);
    fault(0, 0, 0);
    CHECK(!restarts && LIVE("a0", "live1", "common") && albw_list_subdirs(at("save-backup"), bk, 1) == 1 &&
          holds(at("save-backup/%s/Save_0.bin", bk[0]), "live0"));
    char want[160];
    snprintf(want, sizeof want, "Only some saves were replaced; the old ones are in save-backup/%s", bk[0]);
    if (strcmp(g_menu_note, want)) FAIL("note \"%s\"", g_menu_note);

    /* ... or removed, where there was none: with a backup of the others the note says that; without one (there were no saves)
     * the log says what is left */
    for (int none = 0; none < 2; none++) {
        saves();
        remove(at("save/savedata/Save_0.bin"));
        if (none) remove(at("save/savedata/Save_1.bin")), remove(at("save/savedata/SaveCommon.bin"));
        choose("a");
        fault(F_RENAME, 2, 0), no_remove = 1, said[0] = 0;
        RUN(MI_SET_LOAD, SWITCH);
        fault(0, 0, 0), no_remove = 0;
        CHECK(!restarts && holds(at("save/savedata/Save_0.bin"), "a0") && holds(at("save/savedata/Save_1.bin"), none ? NULL : "live1"));
        CHECK(none ? !strcmp(g_menu_note, "Cannot write Save_1.bin") : !strncmp(g_menu_note, "Only some saves were replaced", 29));
        snprintf(want, sizeof want, "cannot remove %s", at("save/savedata/Save_0.bin"));
        if (!strstr(said, want)) FAIL("no word of the file that is left: \"%s\"", said);
    }

    /* every call for the disk fails once, or from there on: the switch is whole, with a backup, or has not happened, or the
     * note says that it is not whole; the old saves are always there */
    for (int op = F_NONE + 1; op < F_KINDS; op++)
        for (int stays = 0; stays < 2; stays++)
            for (int nth = 1, reached = 1; reached; nth++) {
                saves();
                put(at("save-sets/a/SaveCommon.bin"), "ac");
                choose("a");
                fault(op, nth, stays);
                RUN(MI_SET_LOAD, SWITCH);
                reached = faults;
                fault(0, 0, 0);
                char b[2][64] = {"", ""};
                int kept = albw_list_subdirs(at("save-backup"), b, 2) == 1 && holds(at("save-backup/%s/Save_0.bin", b[0]), "live0") &&
                           holds(at("save-backup/%s/Save_1.bin", b[0]), "live1") && holds(at("save-backup/%s/SaveCommon.bin", b[0]), "common");
                int same = holds(at("save/savedata/Save_0.bin"), "live0") && holds(at("save/savedata/Save_1.bin"), "live1") && holds(at("save/savedata/SaveCommon.bin"), "common");
                int all = holds(at("save/savedata/Save_0.bin"), "a0") && holds(at("save/savedata/Save_1.bin"), "a1") && holds(at("save/savedata/SaveCommon.bin"), "ac");
                if (restarts ? !all || !kept : !same && (!kept || strncmp(g_menu_note, "Only some saves were replaced", 29)))
                    FAIL("fault %d, call %d%s: %d restart(s), backup %d, note \"%s\"", op, nth, stays ? " on" : "", restarts, kept, g_menu_note);
                if (op != F_REMOVE && files_in(at("save/savedata")) != 3) FAIL("fault %d, call %d%s: a copy is left", op, nth, stays ? " on" : "");
            }

    /* a set's file that is the game's own (a hard link) */
    saves();
    remove(at("save-sets/a/Save_0.bin"));
    CHECK(!link(at("save/savedata/Save_0.bin"), at("save-sets/a/Save_0.bin")));
    choose("a");
    RUN(MI_SET_LOAD, SWITCH);
    CHECK(restarts == 1 && LIVE("live0", "a1", "common") && holds(at("save-sets/a/Save_0.bin"), "live0"));

    /* the folder that was asked about is gone: another one is not loaded in its place */
    saves();
    choose("b");
    set_load();
    CHECK(g_confirm_mi == MI_SET_LOAD);
    CHECK(!remove(at("save-sets/b/savedata/Save_0.bin")) && !remove(at("save-sets/b/savedata")) && !remove(at("save-sets/b")));
    restarts = 0;
    set_load();
    CHECK(!restarts && LIVE("live0", "live1", "common"));
    menu_disarm_confirm();

    /* a route's "saveset NAME": no menu, no question */
    saves();
    restarts = 0;
    route_saveset("a");
    CHECK(restarts == 1 && LIVE("a0", "a1", "common"));
}

/* A low window and a large menu: the question's row is as high as the list. The list stands still then, or the question's time
 * would begin again with each picture */
static void test_low_window(void) {
    static const struct { int w, h; float ds; int scale, lang, mi; } at_low[] = {
        {640, 278, 1.25f, 150, ML_EN, MI_QUIT}, {640, 270, 1.25f, 145, ML_EN, MI_RESET}, {640, 228, 1.25f, 150, ML_EN, MI_RESET},
        {1280, 256, 1.25f, 150, ML_FR, MI_QUIT}, {1920, 276, 1.5f, 150, ML_DE, MI_QUIT}, {1280, 240, 1.0f, 150, ML_EN, MI_QUIT}};
    LayoutConfig keep = g_layout_cfg;
    for (size_t i = 0; i < sizeof at_low / sizeof *at_low; i++) {
        int mi = at_low[i].mi;
        g_layout_cfg.ui_scale = at_low[i].scale;
        menu_lang_set(at_low[i].lang);
        view((float)at_low[i].w, (float)at_low[i].h, at_low[i].ds);
        RUN(mi, EVENTS(KEY(RETURN), FRAME(100), FRAME(100), FRAME(100), FRAME(100), FRAME(100), KEY(RETURN)));
        if (acted(mi) != 1) FAIL("%dx%d at %.2f, menu size %d%%: the answer to row %d did nothing", at_low[i].w, at_low[i].h,
                                 (double)at_low[i].ds, at_low[i].scale, mi);
    }
    g_layout_cfg = keep;
    menu_lang_set(ML_EN);
    view(1280, 720, 1.0f);
}

int main(void) {
    signal(SIGXFSZ, SIG_IGN);
    snprintf(dir, sizeof dir, "/tmp/menu_confirm_test.XXXXXX");
    if (!mkdtemp(dir)) return 1;
    setenv("XDG_CONFIG_HOME", dir, 1);   /* layout.cfg (the language's row) */
    setenv("HOME", dir, 1);
    layout_defaults(&g_layout_cfg);
    menu_lang_set(ML_EN);
    size(1280, 720);
    saves();
    test_seen();
    test_time();
    test_presented();
    test_selection();
    test_picker();
    test_picker_double();
    test_languages();
    test_search();
    test_visible();
    test_expiry();
#ifdef ALBW_ANDROID
    test_touch();
    test_held_finger();
    test_slider_or_swipe();
    test_held_action();
#else
    test_held_button();
#endif
    test_moved_question();
    test_low_window();
    test_new_sizes();
    test_new_widths();
    test_low_and_back();
    test_save_sets();
    char cmd[100];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd)) return 1;
    if (fails) return fprintf(stderr, "menu_confirm_test: %d failure(s)\n", fails), 1;
    puts("menu questions: answered once seen, gone with their row and their time; a save folder copied whole or not at all: passed");
    return 0;
}
