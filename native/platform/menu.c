/* Esc menu bar of the SDL backend (#included by platform.c after its layout section).
 *
 * The QUIT binding (Escape by default, input.cfg) opens a menu bar across the top of the window
 * instead of ending the game; closing the window still quits. While it is open the game is paused:
 * plat_end_frame() runs menu_run(), which keeps redrawing the last game frame with the bar on top
 * and handles input until the menu closes (the game thread is blocked like during a vblank wait).
 *
 * Menus:
 *  File   Resume, State slot (1..10), Save state (F6), Load state (F7) - native/runtime/savestate.c,
 *         Reload controls (input.cfg), Quit game
 *  Video  Windows (separate / joined), Layout preset, Swap screens, Filter, Brightness, Contrast, Integer scale,
 *         Resolution (internal render scale 1x..8x), Fullscreen, VSync (auto / on / off, platform.c
 *         plat_apply_vsync), Edit layout (the F3 mouse editor),
 *         Menu style (this menu as a bar across the top or as a centered panel with the same tabs)
 *  Controls  Device (keyboard / controller), one row per input.cfg action (Enter: press the new
 *         key / button, - or Delete: clear), Reset to defaults; saved to input.cfg at once
 *  Help   Copy log to clipboard (header + end of the log file, for GitHub issues), Open log folder,
 *         Report a problem (GitHub), log path
 *  About  Version (from VERSION) and build date / time, update status (Enter: open the release page)
 *         and Check for updates (on / off, layout.cfg update_check; update_ui.c reads what the
 *         launcher found, the game itself never goes online)
 *  Debug  Warp to a room, spawn an enemy of the current room (debugtools.c), Logging (starts a log
 *         file when run from a terminal), Particles, Fog, Show FPS (window title), Speed (25 % ..
 *         unlimited). The retail code has no hidden debug menu to expose (searched: the only
 *         developer leftovers are the course list's E3Field / Test* names, whose course files are
 *         not on the ROM, the Dbg:* heaps and the event flag name cmn_debug_goal_on), so this menu
 *         holds the port's own tools and switches.
 *
 * Keys: Left / Right switch menus, Up / Down select, Enter / Space (or +) changes forward, - (or
 * Shift+Enter) backward, Escape / Backspace close. Gamepad: D-pad, A changes, Y backward, B / Start
 * close. Mouse: click a title to open its menu, click an item (right click: backward), click
 * outside closes. Video changes are saved to layout.cfg as with F2-F5.
 *
 * Text: native/platform/menu_font.h (tools/gen_menu_font.py), one textured-quad program. */
#include "menu_font.h"
#include <sys/stat.h>
/* Update notifier (update_ui.h): compiled into this translation unit like layout.c; the file is guarded,
 * so platform.c may also include it before this one. A build that compiles it separately defines
 * PLAT_UPDATE_UI_SEPARATE. */
#ifndef PLAT_UPDATE_UI_SEPARATE
#include "update_ui.c"
#else
#include "update_ui.h"
#endif
#define SET_MAX 48
static char set_names[SET_MAX][64];   /* save sets (File menu), below */
static int set_n, set_sel, set_scanned;
static void set_scan_once(void);
static int set_armed(void);

/* g_menu_open, g_menu_sel, g_quit_req, g_menu_note: declared at the top of platform.c */
static GLuint menu_prog, menu_vao, menu_vbo, menu_tex;
static int g_menu_scroll, g_menu_max_rows = 1000;   /* long menus (Controls) scroll */
static int g_bind_pad;                               /* Controls: 0 keyboard, 1 controller */
static int g_bind_wait = -1;                         /* Controls: action waiting for a key / button */

static const char *bind_action_label(int a) {
    static const char *const L[IN_ACTION_COUNT] = {
        "A", "B", "X", "Y", "L", "R", "ZL", "ZR", "Start", "Select",
        "D-pad up", "D-pad down", "D-pad left", "D-pad right",
        "Circle pad up", "Circle pad down", "Circle pad left", "Circle pad right",
        "C-stick up", "C-stick down", "C-stick left", "C-stick right",
        "Input menu", "Esc menu", "Other screen"};
    return (unsigned)a < IN_ACTION_COUNT ? L[a] : "?";
}

/* set (or clear: name "") the binding of action a for the current device and save input.cfg */
static void bind_set(int a, const char *name) {
    InputConfig c;
    input_get_config(&c);
    char *dst = g_bind_pad ? c.pad.bind[a] : c.key[a];
    snprintf(dst, IN_BIND_LEN, "%s", name);
    if (input_set_config(&c) == 0 && input_save(NULL) == 0)
        snprintf(g_menu_note, sizeof g_menu_note, name[0] ? "%s = %s (saved)" : "%s cleared (saved)", bind_action_label(a), name);
    else
        snprintf(g_menu_note, sizeof g_menu_note, "Cannot save: %s", input_last_error());
}
static GLint menu_loc_size;

typedef struct { float x, y, u, v, r, g, b, a; } MenuVtx;
#define MENU_MAX_VTX (6 * 2048)
static MenuVtx menu_vtx[MENU_MAX_VTX];
static int menu_nv;

enum { MI_RESUME, MI_WINDOWS, MI_SINGLE, MI_PRESET, MI_SWAP, MI_FILTER, MI_INTEGER, MI_RES, MI_FULLSCREEN, MI_EDIT,
       MI_CONTROLS, MI_QUIT, MI_STYLE, MI_BIND_DEV, MI_BIND_RESET, MI_SS_SLOT, MI_SS_SAVE, MI_SS_LOAD, MI_DBG_EFT, MI_DBG_FOG, MI_DBG_FPS, MI_DBG_SPEED, MI_WIDE, MI_RESET, MI_LOG_COPY, MI_LOG_FOLDER, MI_LOG_PATH, MI_REPORT, MI_DBG_LOG, MI_ABOUT_VER, MI_ABOUT_BUILD, MI_ABOUT_SITE, MI_SET_SEL, MI_SET_LOAD, MI_LANG, MI_WARP_COURSE, MI_WARP_ROOM, MI_WARP_GO, MI_SPAWN_SEL, MI_SPAWN_GO, MI_ZOOM, MI_SS_ITEMS, MI_TOUCH, MI_SCREEN2, MI_BRIGHT, MI_CONTRAST, MI_VSYNC, MI_SHADERS, MI_UPD_INSTALL, MI_UPD_STATUS, MI_UPD_CHECK, MI_RUMBLE, MI_RUMBLE_SUSTAIN, MI_RUMBLE_LOW_HP, MI_COUNT };

typedef struct { const char *title; const int *items; int n; const char *const *notes; } MenuDef;
#define MI_BIND_BASE 200   /* MI_BIND_BASE + InAction: one Controls row per action */
static int menu_controls_items[5 + IN_ACTION_COUNT] = {MI_BIND_DEV, MI_RUMBLE, MI_RUMBLE_SUSTAIN, MI_RUMBLE_LOW_HP, MI_BIND_RESET};   /* rest: menu_gl_init */
static const char *const menu_controls_notes[] = {"Enter: press the new key / button   - or Delete: clear",
                                                  "Several keys: edit input.cfg (\"A, B\" or \"Ctrl&X\")", NULL};
static const int menu_file_items[] = {MI_RESUME, MI_SS_SLOT, MI_SS_SAVE, MI_SS_LOAD, MI_SET_SEL, MI_SET_LOAD, MI_LANG, MI_CONTROLS, MI_RESET, MI_QUIT};
static const int menu_video_items[] = {
#ifdef ALBW_ANDROID
    MI_TOUCH,   /* on-screen controls (platform/vpad.c) */
    MI_SCREEN2, /* bottom screen on a second display (platform/screen2.c) */
#endif
    MI_WINDOWS, MI_FULLSCREEN, MI_RES, MI_SINGLE, MI_SS_ITEMS, MI_WIDE, MI_ZOOM, MI_PRESET, MI_SWAP, MI_FILTER, MI_BRIGHT, MI_CONTRAST, MI_INTEGER, MI_VSYNC, MI_SHADERS, MI_EDIT, MI_STYLE};
static const int menu_help_items[] = {MI_LOG_COPY, MI_LOG_FOLDER, MI_REPORT, MI_LOG_PATH};
static const char *const menu_help_notes[] = {"Copy log, then paste it into the GitHub issue (Ctrl+V)",
                                              "The log holds no ROM data or personal files", NULL};
static int menu_about_items[6] = {MI_ABOUT_VER, MI_ABOUT_BUILD, MI_ABOUT_SITE, MI_UPD_STATUS, MI_UPD_CHECK, 0};
static const char *menu_about_notes[4] = {"Unofficial native port of A Link Between Worlds", "Needs your own ROM; none is included", NULL, NULL};
static const int menu_debug_items[] = {MI_WARP_COURSE, MI_WARP_ROOM, MI_WARP_GO, MI_SPAWN_SEL, MI_SPAWN_GO,
                                       MI_DBG_LOG, MI_DBG_EFT, MI_DBG_FOG, MI_DBG_FPS, MI_DBG_SPEED};
static const char *const menu_debug_notes[] = {"Warp and spawn are test tools: save first (F6)",
                                               "A warp can leave the story in an odd state", NULL};
static int g_warp_course = -1, g_warp_room = 1;   /* Debug > Warp: starts at the current room */
static int g_spawn_sel;
static void warp_init(void) {
    if (g_warp_course >= 0) return;
    int c, r;
    if (dbg_in_game() && dbg_area(&c, &r) && dbg_courses[c].label && r <= dbg_courses[c].rooms) g_warp_course = c, g_warp_room = r;
}
static int warp_course(void) { return g_warp_course >= 0 ? g_warp_course : 0; }
/* the enemy chosen in the list of the current area (NULL: none here) */
static const char *spawn_choice(int *k, int *n) {
    int count;
    dbg_enemy_here(-1, &count);
    if (n) *n = count;
    if (!dbg_in_game() || !count) return NULL;
    int i = g_spawn_sel % count;
    if (k) *k = i;
    return dbg_enemy_here(i, NULL);
}
#define MENU_N(a) ((int)(sizeof(a) / sizeof(a)[0]))
#define MENU_ABOUT_IDX 4
static MenuDef menu_defs[] = {
    {"File", menu_file_items, MENU_N(menu_file_items), NULL},
    {"Video", menu_video_items, MENU_N(menu_video_items), NULL},
    {"Controls", menu_controls_items, MENU_N(menu_controls_items), menu_controls_notes},
    {"Help", menu_help_items, MENU_N(menu_help_items), menu_help_notes},
    {"About", menu_about_items, 5, menu_about_notes},
    {"Debug", menu_debug_items, MENU_N(menu_debug_items), menu_debug_notes},
};
#define MENU_COUNT MENU_N(menu_defs)
static const int menu_speeds[] = {25, 50, 100, 200, 0};   /* Debug > Speed, percent (0 = unlimited) */

static const char *MENU_VS =
    "#version 330 core\n"
    "layout(location=0) in vec2 pos; layout(location=1) in vec2 uv; layout(location=2) in vec4 col;\n"
    "uniform vec4 size; out vec2 v_uv; out vec4 v_col;\n"
    "void main() { gl_Position = vec4(pos.x / size.x * 2.0 - 1.0, 1.0 - pos.y / size.y * 2.0, 0.0, 1.0);\n"
    "  v_uv = uv; v_col = col; }\n";
static const char *MENU_FS =
    "#version 330 core\n"
    "in vec2 v_uv; in vec4 v_col; uniform sampler2D tex; out vec4 o;\n"
    "void main() { o = vec4(v_col.rgb, v_col.a * texture(tex, v_uv).r); }\n";

static void menu_gl_init(void) {
    for (int a = 0; a < IN_ACTION_COUNT; a++) menu_controls_items[5 + a] = MI_BIND_BASE + a;
    if (menu_prog) return;
    menu_prog = gl_program(MENU_VS, MENU_FS);
    menu_loc_size = glGetUniformLocation(menu_prog, "size");
    glUseProgram(menu_prog);
    glUniform1i(glGetUniformLocation(menu_prog, "tex"), 0);
    glGenVertexArrays(1, &menu_vao);
    glGenBuffers(1, &menu_vbo);
    glBindVertexArray(menu_vao);
    glBindBuffer(GL_ARRAY_BUFFER, menu_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof menu_vtx, NULL, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(MenuVtx), (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(MenuVtx), (void *)(2 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(MenuVtx), (void *)(4 * sizeof(float)));
    glBindVertexArray(0);
    glGenTextures(1, &menu_tex);
    glBindTexture(GL_TEXTURE_2D, menu_tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, 0x8229 /* GL_R8 */, MENU_FONT_ATLAS_W, MENU_FONT_ATLAS_H, 0, 0x1903 /* GL_RED */,
                 GL_UNSIGNED_BYTE, menu_font_atlas);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

/* one quad: atlas cell `c` (32..127; 127 = solid) stretched over (x, y, w, h) */
static void menu_quad(float x, float y, float w, float h, int c, float r, float g, float b, float a) {
    if (menu_nv + 6 > MENU_MAX_VTX || c < 32 || c > 127) return;
    int i = c - 32;
    float u0 = (float)((i % 16) * MENU_FONT_W) / MENU_FONT_ATLAS_W, v0 = (float)((i / 16) * MENU_FONT_H) / MENU_FONT_ATLAS_H;
    float u1 = u0 + (float)MENU_FONT_W / MENU_FONT_ATLAS_W, v1 = v0 + (float)MENU_FONT_H / MENU_FONT_ATLAS_H;
    if (c == 127) {   /* sample the middle of the solid cell: no filtering at its edges */
        u0 = u1 = (u0 + u1) * 0.5f;
        v0 = v1 = (v0 + v1) * 0.5f;
    }
    MenuVtx q[4] = {{x, y, u0, v0, r, g, b, a}, {x + w, y, u1, v0, r, g, b, a}, {x, y + h, u0, v1, r, g, b, a},
                    {x + w, y + h, u1, v1, r, g, b, a}};
    static const int idx[6] = {0, 1, 2, 2, 1, 3};
    for (int k = 0; k < 6; k++) menu_vtx[menu_nv++] = q[idx[k]];
}

static void menu_rect(float x, float y, float w, float h, float r, float g, float b, float a) {
    menu_quad(x, y, w, h, 127, r, g, b, a);
}

static void menu_text(float x, float y, float s, const char *t, float r, float g, float b, float a) {
    for (; *t; t++, x += MENU_FONT_W * s)
        if (*t != ' ') menu_quad(x, y, MENU_FONT_W * s, MENU_FONT_H * s, (unsigned char)*t, r, g, b, a);
}

/* the window the menu is drawn in: the top window, or the bottom one when only it is shown */
static SDL_Window *menu_window(void) {
    if (g_separate && !layout_separate_visible(&g_layout_cfg, SCREEN_TOP) && win_bottom) return win_bottom;
    return win;
}

static uint64_t g_upd_install_armed_ns;

/* keep About tab items (optional Download and install row) and ALBW_UPDATE_STATUS note in sync.
 * Preserves the selected MI_* item ID across row insertion/removal (clamp only if removed).
 * noinline: menu_run / menu_activate / menu_label are inlined into plat_end_frame */
static __attribute__((noinline)) void menu_about_sync(void) {
    int sel_id = -1;
    if (g_menu_cur == MENU_ABOUT_IDX && g_menu_sel >= 0 && g_menu_sel < menu_defs[MENU_ABOUT_IDX].n)
        sel_id = menu_about_items[g_menu_sel];
    if (update_ui_can_install()) {
        menu_about_items[0] = MI_ABOUT_VER;
        menu_about_items[1] = MI_ABOUT_BUILD;
        menu_about_items[2] = MI_ABOUT_SITE;
        menu_about_items[3] = MI_UPD_INSTALL;
        menu_about_items[4] = MI_UPD_STATUS;
        menu_about_items[5] = MI_UPD_CHECK;
        menu_defs[MENU_ABOUT_IDX].n = 6;
    } else {
        menu_about_items[0] = MI_ABOUT_VER;
        menu_about_items[1] = MI_ABOUT_BUILD;
        menu_about_items[2] = MI_ABOUT_SITE;
        menu_about_items[3] = MI_UPD_STATUS;
        menu_about_items[4] = MI_UPD_CHECK;
        menu_defs[MENU_ABOUT_IDX].n = 5;
        g_upd_install_armed_ns = 0;
    }
    if (g_menu_cur == MENU_ABOUT_IDX) {
        int found = -1;
        if (sel_id >= 0) {
            for (int k = 0; k < menu_defs[MENU_ABOUT_IDX].n; k++) {
                if (menu_about_items[k] == sel_id) { found = k; break; }
            }
        }
        if (found >= 0) g_menu_sel = found;
        else if (g_menu_sel >= menu_defs[MENU_ABOUT_IDX].n) g_menu_sel = menu_defs[MENU_ABOUT_IDX].n - 1;
        else if (g_menu_sel < 0) g_menu_sel = 0;
    }
    const char *st = update_ui_startup_status();
    menu_about_notes[2] = (st && st[0]) ? st : NULL;
}

static __attribute__((noinline)) int menu_upd_install_armed(void) {
    return g_upd_install_armed_ns && plat_ticks_ns() - g_upd_install_armed_ns < 8000000000ull;
}

static __attribute__((noinline)) void menu_upd_install_label(char *buf, size_t n) {
    char v[ALBW_UPD_VER_MAX + 2];
    if (!update_ui_available(v, sizeof v)) snprintf(v, sizeof v, "update");
    if (menu_upd_install_armed())
        snprintf(buf, n, "Install %s: unsaved progress lost - press again", v);
    else
        snprintf(buf, n, "Download and install %s", v);
}

static __attribute__((noinline)) void menu_upd_install_exit(void) {
    if (update_ui_write_install_request() != 0) {
        fprintf(stderr, "update: failed to write one-shot install request token\n");
        snprintf(g_menu_note, sizeof g_menu_note, "Cannot initiate update handoff (token write failed)");
        return;
    }
    fprintf(stderr, "update: handoff to Windows launcher for install (exit %d)\n", ALBW_UPD_EXIT_INSTALL);
    fflush(NULL);
    plat_shutdown();
    fflush(NULL);
    _exit(ALBW_UPD_EXIT_INSTALL);
}

/* the update notifier follows layout.cfg update_check and re-reads update.cache (at most every
 * UPDATE_UI_POLL_SECONDS: a stat), so what a launcher finds after the start shows without a restart */
static __attribute__((noinline)) void menu_update_sync(void) {
    update_ui_set_enabled(g_layout_cfg.update_check);
    if (update_ui_poll()) {
        char v[ALBW_UPD_VER_MAX + 2];
        if (update_ui_available(v, sizeof v)) fprintf(stderr, "update: %s is available (Esc > About)\n", v);
    }
    menu_about_sync();
}

static __attribute__((noinline)) void menu_upd_install_press(void) {
    menu_update_sync();
    if (!update_ui_can_install()) {
        g_upd_install_armed_ns = 0;
        snprintf(g_menu_note, sizeof g_menu_note, "In-app update is not available for this release");
        return;
    }
    if (!menu_upd_install_armed()) {
        g_upd_install_armed_ns = plat_ticks_ns();
        const char *cur = getenv("ALBW_VERSION");
        snprintf(g_menu_note, sizeof g_menu_note,
                 "Unsaved progress will be lost! Old files -> backup-%s/; states convert (ss_convert). Press again",
                 cur && *cur ? cur : "prev");
        return;
    }
    g_upd_install_armed_ns = 0;
    menu_upd_install_exit();
}

static int menu_fullscreen(void) { return (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) != 0; }

static const char *log_file(void) { const char *p = getenv("ALBW_LOG_FILE"); return p && *p ? p : NULL; }
/* Slider rows (Zoom out, Brightness, Contrast): a bar ZOOM_BAR_CHARS wide that starts ZOOM_BAR_AT
 * characters into the row */
#define ZOOM_BAR_AT 15
#define ZOOM_BAR_CHARS 20
static void menu_zoom_set(int percent) {
    if (plat_zoom_set(percent) || !g_menu_note[0])
        snprintf(g_menu_note, sizeof g_menu_note, "Shown when you resume. In game: PageDown / PageUp");
}
static int menu_is_slider(int i) { return i == MI_ZOOM || i == MI_BRIGHT || i == MI_CONTRAST; }
static int *slider_val(int i, int *lo, int *hi) {
    *lo = i == MI_ZOOM ? LAYOUT_ZOOM_MIN : LAYOUT_PIC_MIN;
    *hi = i == MI_ZOOM ? LAYOUT_ZOOM_MAX : LAYOUT_PIC_MAX;
    return i == MI_ZOOM ? &g_layout_cfg.zoom : i == MI_BRIGHT ? &g_layout_cfg.brightness : &g_layout_cfg.contrast;
}
static float slider_share(int i) {
    int lo, hi, v = *slider_val(i, &lo, &hi);
    return (float)(v - lo) / (hi - lo);
}
/* brightness / contrast: shown at once (the paused frame is redrawn with it), saved to layout.cfg */
static void slider_set(int i, int v) {
    if (i == MI_ZOOM) { menu_zoom_set(v); return; }
    int lo, hi, *p = slider_val(i, &lo, &hi);
    v = v < lo ? lo : v > hi ? hi : v;
    if (v == *p) return;
    *p = v;
    plat_layout_changed();
    fprintf(stderr, "layout: %s %d %%\n", i == MI_BRIGHT ? "brightness" : "contrast", v);
    snprintf(g_menu_note, sizeof g_menu_note, "Saved. Enter: back to 100 %%");
}
/* Esc menu: one or two plain sentences on what the highlighted row does (drawn beside it, menu_draw_tip) */
static const char *menu_help(int i) {
    if (i >= MI_BIND_BASE) return "Press Enter, then the new key or button for this action. Delete clears it.";
    switch (i) {
    case MI_RESUME: return "Close the menu and go back to the game.";
    case MI_SS_SLOT: return "Which of the 10 slots Save state and Load state use.";
    case MI_SS_SAVE: return "Save the game exactly as it is now into the chosen slot.";
    case MI_SS_LOAD: return "Jump back to the moment saved in the chosen slot.";
    case MI_SET_SEL: return "Choose a save set: a folder of game save files, kept under save-sets.";
    case MI_SET_LOAD: return "Use the chosen save set's files and restart the game.";
    case MI_LANG: return "Language of the game's text. Used after File > Reset game.";
    case MI_CONTROLS: return "Read input.cfg again after editing it by hand.";
    case MI_RESET: return "Restart from the title screen. Progress since your last save is lost.";
    case MI_QUIT: return "Close the game.";
    case MI_BIND_DEV: return "Show and change the keyboard keys or the controller buttons.";
    case MI_RUMBLE: return "Controller vibration strength (Off, Low, Medium, or High).";
    case MI_RUMBLE_SUSTAIN: return "Sustained tremor & heartbeat intensity (0 to 100%).";
    case MI_RUMBLE_LOW_HP: return "Gentle double-heartbeat rumble pulse when health is low.";
    case MI_BIND_RESET: return "Put every key or button for this device back to the default.";
    case MI_TOUCH: return "On-screen buttons for touch screens. Auto hides them when a controller is connected.";
    case MI_SCREEN2: return "Show the bottom screen on a second display, if one is connected.";
    case MI_WINDOWS: return "Joined: both screens in one window. Separate: one window per screen.";
    case MI_FULLSCREEN: return "Fill the whole display with the game window.";
    case MI_RES: return "How sharp the 3D picture is: 1x is the 3DS's own size. Higher is sharper but slower.";
    case MI_SINGLE: return "Show one screen at a time. Tab (or the button you set) switches to the other.";
    case MI_SS_ITEMS: return "In single-screen mode, show your X / Y / B items in a corner of the top screen.";
    case MI_WIDE: return "Stretch the view to 16:9 to show more of the world at the sides.";
    case MI_ZOOM: return "Pull the camera back to see more around Link. The game's own view is 100 %.";
    case MI_PRESET: return "How the two screens are arranged in the joined window.";
    case MI_SWAP: return "Swap the places of the top and bottom screens.";
    case MI_FILTER: return "Linear: smooth when scaled up. Nearest: sharp, blocky pixels.";
    case MI_BRIGHT: return "Make the picture lighter or darker. Enter sets it back to 100 %.";
    case MI_CONTRAST: return "Make the picture punchier or flatter. Enter sets it back to 100 %.";
    case MI_INTEGER: return "Scale the screens by whole numbers only, for even, crisp pixels.";
    case MI_VSYNC: return "Wait for the display to avoid tearing. Auto uses it only on 60, 120 or 240 Hz displays.";
    case MI_SHADERS: return "At start-up: prepare effects before playing (no stutter later). While playing: start at once.";
    case MI_EDIT: return "Drag and resize the screens in the joined window with the mouse.";
    case MI_STYLE: return "Bar: menus along the top. Centered: one panel in the middle of the window.";
    case MI_LOG_COPY: return "Copy the log, to paste into a bug report.";
    case MI_LOG_FOLDER: return "Open the folder that holds the log files.";
    case MI_REPORT: return "Open the GitHub page where you can report a problem.";
    case MI_LOG_PATH: return "Where this run's log file is.";
    case MI_ABOUT_VER: return "The version of the port you are running.";
    case MI_ABOUT_BUILD: return "When this copy of the port was built.";
    case MI_ABOUT_SITE: return "Open the project's GitHub page.";
    case MI_UPD_INSTALL:
        return menu_upd_install_armed()
                   ? "Unsaved progress will be lost! Old files -> backup-<ver>/; states convert (ss_convert). Press Enter again."
                   : "Download, verify SHA-256 & install. Unsaved progress lost; old files -> backup-<ver>/; states convert (ss_convert).";
    case MI_UPD_STATUS: return "Shows if a newer release is available. Enter opens the releases page.";
    case MI_UPD_CHECK: return "Check once a day at start-up for a newer release (off: never checks).";
    case MI_WARP_COURSE: return "Test tool: the area to warp to.";
    case MI_WARP_ROOM: return "Test tool: the room of that area to warp to.";
    case MI_WARP_GO: return "Test tool: go to the chosen area and room. Save first.";
    case MI_SPAWN_SEL: return "Test tool: an enemy that is loaded in this room.";
    case MI_SPAWN_GO: return "Test tool: make the chosen enemy appear next to Link.";
    case MI_DBG_LOG: return "Write a log file, to help with bug reports.";
    case MI_DBG_EFT: return "Turn particle effects (sparks, dust, smoke) off or on.";
    case MI_DBG_FOG: return "Turn the game's fog off or on.";
    case MI_DBG_FPS: return "Show frames per second in the window's title bar.";
    case MI_DBG_SPEED: return "Game speed. Unlimited runs as fast as your computer can.";
    default: return NULL;
    }
}

static void menu_label(int i, char *buf, size_t n) {
    if (i >= MI_BIND_BASE && i < MI_BIND_BASE + IN_ACTION_COUNT) {
        int a = i - MI_BIND_BASE;
        if (a == g_bind_wait) { snprintf(buf, n, "%-16s ... press a %s (Esc: cancel)", bind_action_label(a), g_bind_pad ? "button" : "key"); return; }
        InputConfig c;
        input_get_config(&c);
        const char *b = g_bind_pad ? c.pad.bind[a] : c.key[a];
        snprintf(buf, n, "%-16s %s", bind_action_label(a), b[0] ? b : "-");
        return;
    }
    switch (i) {
    case MI_RESUME: snprintf(buf, n, "Resume"); break;
    case MI_BIND_DEV: snprintf(buf, n, "Device         < %s >", g_bind_pad ? "Controller" : "Keyboard"); break;
    case MI_RUMBLE: {
        static const char *const nm[4] = {"Off", "Low", "Medium", "High"};
        const char *cur = nm[(unsigned)g_layout_cfg.rumble < 4 ? g_layout_cfg.rumble : LAYOUT_RUMBLE_HIGH];
        if (rumble_master_locked())
            snprintf(buf, n, "Rumble         < %s (ALBW_RUMBLE: %d%%) >", cur, (int)(rumble_get_master() * 100.0f + 0.5f));
        else
            snprintf(buf, n, "Rumble         < %s >", cur);
        break;
    }
    case MI_RUMBLE_SUSTAIN:
        snprintf(buf, n, "Rumble sustain < %d%% >", g_layout_cfg.rumble_sustain);
        break;
    case MI_RUMBLE_LOW_HP:
        snprintf(buf, n, "Low-HP rumble  < %s >", g_layout_cfg.rumble_low_hp ? "On" : "Off");
        break;
    case MI_BIND_RESET: snprintf(buf, n, "Reset %s controls to defaults", g_bind_pad ? "controller" : "keyboard"); break;
    case MI_WINDOWS: snprintf(buf, n, "Windows        < %s >", g_separate ? "Separate" : "Joined"); break;
    case MI_SINGLE: snprintf(buf, n, "Single screen  < %s >", g_layout_cfg.single_screen ? "On (Tab: other screen)" : "Off"); break;
    case MI_SS_ITEMS: snprintf(buf, n, "  Items shown  < %s >", g_layout_cfg.ss_items ? "On (single screen)" : "Off"); break;
    case MI_LANG: {
        static const char *const nm[] = {"Computer's language", "English", "Francais", "Deutsch", "Italiano", "Espanol"};
        snprintf(buf, n, "Language       < %s >", nm[(unsigned)g_layout_cfg.language < 6 ? g_layout_cfg.language : 0]);
        break;
    }
    case MI_ZOOM: snprintf(buf, n, "Zoom out%*s%3d %%", ZOOM_BAR_AT - 8 + ZOOM_BAR_CHARS + 2, "", g_layout_cfg.zoom); break;
    case MI_BRIGHT: snprintf(buf, n, "Brightness%*s%3d %%", ZOOM_BAR_AT - 10 + ZOOM_BAR_CHARS + 2, "", g_layout_cfg.brightness); break;
    case MI_CONTRAST: snprintf(buf, n, "Contrast%*s%3d %%", ZOOM_BAR_AT - 8 + ZOOM_BAR_CHARS + 2, "", g_layout_cfg.contrast); break;
    case MI_TOUCH:
        snprintf(buf, n, "Touch controls < %s >", g_layout_cfg.touch_controls == LAYOUT_TOUCH_OFF ? "Off"
                 : g_layout_cfg.touch_controls == LAYOUT_TOUCH_AUTO ? "Auto (off with a controller)" : "On");
        break;
#ifdef ALBW_ANDROID
    case MI_SCREEN2: {
        int m = g_layout_cfg.second_screen;
        snprintf(buf, n, "Second screen  < %s >", m == LAYOUT_S2_OFF ? "Off" : m == LAYOUT_S2_ON ? (s2_active() ? "On" : "On (none found)")
                 : s2_active() ? "Auto (in use)" : "Auto (none found)");
        break;
    }
#endif
    case MI_WIDE: snprintf(buf, n, "Widescreen (F10)  < %s >", g_layout_cfg.widescreen ? "16:9" : "Off (5:3)"); break;
    case MI_PRESET: snprintf(buf, n, "Layout         < %s >", layout_preset_name(g_layout_cfg.preset)); break;
    case MI_SWAP: snprintf(buf, n, "Swap screens   < %s >", g_layout_cfg.swap ? "On" : "Off"); break;
    case MI_FILTER: snprintf(buf, n, "Filter         < %s >", g_layout_cfg.linear_filter ? "Linear" : "Nearest"); break;
    case MI_INTEGER: snprintf(buf, n, "Integer scale  < %s >", g_layout_cfg.integer_scale ? "On" : "Off"); break;
    case MI_RES: snprintf(buf, n, "Resolution     < %dx (%dx%d) >", render_get_scale(), 400 * render_get_scale(), 240 * render_get_scale()); break;
    case MI_FULLSCREEN: snprintf(buf, n, "Fullscreen     < %s >", menu_fullscreen() ? "On" : "Off"); break;
    case MI_SHADERS: snprintf(buf, n, "Shader loading < %s >", g_layout_cfg.shader_startup ? "At start-up" : "While playing"); break;
    case MI_VSYNC: {   /* the setting, then what it does on this display */
        static const char *const nm[3] = {"Off", "On", "Auto"};
        char st[48] = "";
        if (!cfg.vsync) snprintf(st, sizeof st, " (off: --no-vsync)");
        else if (g_vsync_k > 1) snprintf(st, sizeof st, " (%.0f Hz, every %d)", (double)g_vsync_hz, g_vsync_k);
        else if (g_vsync_k == 1 && g_vsync_hz > 0) snprintf(st, sizeof st, " (%.0f Hz)", (double)g_vsync_hz);
        else if (g_vsync_k == 0 && g_layout_cfg.vsync != LAYOUT_VSYNC_OFF) {   /* not a 60 Hz multiple, or refused */
            if (g_vsync_hz > 0) snprintf(st, sizeof st, " (%.0f Hz: off)", (double)g_vsync_hz);
            else snprintf(st, sizeof st, " (off)");
        }
        snprintf(buf, n, "VSync          < %s%s >", nm[(unsigned)g_layout_cfg.vsync < 3 ? g_layout_cfg.vsync : LAYOUT_VSYNC_AUTO], st);
        break;
    }
    case MI_EDIT: snprintf(buf, n, "Edit layout with the mouse (F3)"); break;
    case MI_CONTROLS: snprintf(buf, n, "Reload controls (input.cfg)"); break;
    case MI_QUIT: snprintf(buf, n, "Quit game"); break;
    case MI_LOG_COPY: snprintf(buf, n, "Copy log to clipboard"); break;
    case MI_LOG_FOLDER: snprintf(buf, n, "Open log folder"); break;
    case MI_REPORT: snprintf(buf, n, "Report a problem (opens GitHub)"); break;
    case MI_LOG_PATH: snprintf(buf, n, "Log: %s", log_file() ? log_file() : "none (terminal)"); break;
    case MI_RESET: snprintf(buf, n, "%s", plat_reset_armed() ? "Reset game: press again to confirm" : "Reset game (unsaved progress is lost)"); break;
    case MI_STYLE: snprintf(buf, n, "Menu style     < %s >", g_layout_cfg.menu_centered ? "Centered" : "Bar"); break;
    case MI_SS_SLOT: {
        char info[64] = "unavailable";
        if (albw_ss_slot_info) albw_ss_slot_info(g_ss_slot, info, sizeof info);
        snprintf(buf, n, "State slot     < %d: %s >", g_ss_slot + 1, info);
        break;
    }
    case MI_SS_SAVE: snprintf(buf, n, "Save state  (F6)"); break;
    case MI_SS_LOAD: snprintf(buf, n, "Load state  (F7)"); break;
    case MI_SET_SEL:
        set_scan_once();
        if (set_n) snprintf(buf, n, "Save set       < %s >", set_names[set_sel]);
        else snprintf(buf, n, "Save set       (none: see note)");
        break;
    case MI_SET_LOAD:
        snprintf(buf, n, "%s", set_armed() ? "Load set: press again to confirm" : "Load this save set (restarts)");
        break;
    case MI_ABOUT_VER: { const char *v = getenv("ALBW_VERSION"); snprintf(buf, n, "Version: %s", v && *v ? v : "(unknown)"); break; }
    case MI_ABOUT_BUILD: snprintf(buf, n, "Built: %s %s", __DATE__, __TIME__); break;
    case MI_ABOUT_SITE: snprintf(buf, n, "github.com/spacestate1/albw-native"); break;
    case MI_UPD_INSTALL: menu_upd_install_label(buf, n); break;
    case MI_UPD_STATUS: update_ui_status_text(buf, n); break;
    case MI_UPD_CHECK:
        snprintf(buf, n, "Check for updates  < %s >", !g_layout_cfg.update_check ? "Off"
                 : albw_upd_env_off(getenv("ALBW_NO_UPDATE_CHECK")) ? "Off (ALBW_NO_UPDATE_CHECK)" : "On (daily, at start)");
        break;
    case MI_WARP_COURSE:
        warp_init();
        snprintf(buf, n, "Warp: area     < %s >", dbg_courses[warp_course()].label);
        break;
    case MI_WARP_ROOM:
        warp_init();
        snprintf(buf, n, "Warp: room     < %d of %d >", g_warp_room, dbg_courses[warp_course()].rooms);
        break;
    case MI_WARP_GO: snprintf(buf, n, "Warp there"); break;
    case MI_SPAWN_SEL: {
        int k = 0, count = 0;
        const char *e = spawn_choice(&k, &count);
        if (e) snprintf(buf, n, "Enemy          < %s > %d/%d", e + (strncmp(e, "Enemy", 5) ? 0 : 5), k + 1, count);
        else snprintf(buf, n, "Enemy          %s", dbg_in_game() ? "(none loaded in this room)" : "(start a game first)");
        break;
    }
    case MI_SPAWN_GO: snprintf(buf, n, "Spawn it next to Link"); break;
    case MI_DBG_LOG: snprintf(buf, n, "Logging        < %s >", log_file() ? "On (Help > Copy log)" : "Off"); break;
    case MI_DBG_EFT: snprintf(buf, n, "Particles      < %s >", g_dbg_eft_off ? "Off" : "On"); break;
    case MI_DBG_FOG: snprintf(buf, n, "Fog            < %s >", g_dbg_fog_off ? "Off" : "On"); break;
    case MI_DBG_FPS: snprintf(buf, n, "Show FPS       < %s >", g_dbg_show_fps ? "On (title bar)" : "Off"); break;
    case MI_DBG_SPEED:
        if (g_dbg_speed) snprintf(buf, n, "Speed          < %d %% >", g_dbg_speed);
        else snprintf(buf, n, "Speed          < Unlimited >");
        break;
    default: buf[0] = 0;
    }
}

/* geometry for a window of ww x wh pixels. Bar style: the tab bar spans the window's top edge
 * and the open menu drops down under its title. Centered style: one panel in the middle, the
 * same tab bar along its top and the open menu filling the panel (sized for the largest menu, so
 * switching tabs does not resize it). */
typedef struct {
    float s, row, bar_h;           /* text scale, item row height, bar height */
    float bx, by, bw;              /* the tab bar */
    float tx[MENU_COUNT + 1];      /* title x positions (tx[m] .. tx[m + 1]) */
    float dx, dy, dw, dh;          /* dropdown of the current menu (centered: the panel body) */
    int nnotes;
} MenuGeom;

/* width (characters) and height (pixels) of menu m's dropdown */
static void menu_size(int m, float row, size_t *chars, float *h, int *nnotes) {
    const MenuDef *d = &menu_defs[m];
    char buf[96];
    size_t longest = 24;
    for (int k = 0; k < d->n; k++) {
        menu_label(d->items[k], buf, sizeof buf);
        if (strlen(buf) > longest) longest = strlen(buf);
    }
    int nn = 0;
    for (const char *const *t = d->notes; t && *t; t++, nn++)
        if (strlen(*t) * 0.75 > longest) longest = (size_t)(strlen(*t) * 0.75) + 1;
    *chars = longest + 3;
    int rows = d->n < g_menu_max_rows ? d->n : g_menu_max_rows;
    *h = rows * row + row * 0.5f + (nn ? (nn + 0.5f) * row * 0.8f : 0);
    *nnotes = nn;
}

static void menu_geom(int ww, int wh, MenuGeom *g) {
    float sc = wh / 540.0f;
    if (sc < 0.6f) sc = 0.6f;
    if (sc > 2.0f) sc = 2.0f;
    g->s = sc;
    g->row = MENU_FONT_H * sc * 1.5f;
    g->bar_h = MENU_FONT_H * sc * 1.7f;
    g_menu_max_rows = (int)((wh - g->bar_h - g->row * 4.5f) / g->row);   /* room for the notes */
    if (g_menu_max_rows < 4) g_menu_max_rows = 4;
    float cw = MENU_FONT_W * sc;
    size_t chars;
    float h;
    menu_size(g_menu_cur, g->row, &chars, &h, &g->nnotes);
    if (!g_layout_cfg.menu_centered) {
        g->bx = 0, g->by = 0, g->bw = (float)ww;
        g->dw = chars * cw;
        g->dh = h;
    } else {
        size_t mc = 0;
        float mh = 0;
        for (int m = 0; m < MENU_COUNT; m++) {
            size_t c; float hh; int nn;
            menu_size(m, g->row, &c, &hh, &nn);
            if (c > mc) mc = c;
            if (hh > mh) mh = hh;
        }
        g->bw = mc * cw;
        if (g->bw > ww - 8) g->bw = (float)(ww - 8);
        g->dh = mh;
        g->bx = (ww - g->bw) * 0.5f;
        g->by = (wh - g->bar_h - mh) * 0.5f;
        if (g->by < 0) g->by = 0;
        g->dw = g->bw;
    }
    float x = g->bx + cw;
    for (int m = 0; m < MENU_COUNT; m++) {
        g->tx[m] = x;
        x += (strlen(menu_defs[m].title) + 3) * cw;
    }
    g->tx[MENU_COUNT] = x;
    if (!g_layout_cfg.menu_centered) {
        if (g->dw > ww - 8) g->dw = (float)(ww - 8);
        g->dx = g->tx[g_menu_cur] - cw * 0.5f;
        if (g->dx + g->dw > ww - 4) g->dx = ww - 4 - g->dw;
        if (g->dx < 4) g->dx = 4;
    } else g->dx = g->bx;
    g->dy = g->by + g->bar_h;
}

/* ---- Help menu: the log (stderr) goes to the file named by ALBW_LOG_FILE (AppRun, the Windows
 * loader); a terminal run has none. Copy puts a header (port version, platform, GPU) and the last
 * part of it on the clipboard, to paste into a GitHub issue. */
#define LOG_COPY_MAX (96 * 1024)
static __attribute__((noinline)) void log_copy(void) {   /* noinline: menu_activate is inlined into plat_end_frame */
    const char *path = log_file();
    if (!path) { snprintf(g_menu_note, sizeof g_menu_note, "No log file: started from a terminal (the output is there)"); return; }
    fflush(stderr);
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(g_menu_note, sizeof g_menu_note, "Cannot read %s", path); return; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f), from = n > LOG_COPY_MAX ? n - LOG_COPY_MAX : 0;
    fseek(f, from, SEEK_SET);
    char *buf = malloc(LOG_COPY_MAX + 512);
    if (!buf) { fclose(f); return; }
    const char *ver = getenv("ALBW_VERSION");
    const char *ren = (const char *)glGetString(GL_RENDERER);
    int h = snprintf(buf, 400, "ALBW native port %s | %s | %s\n%s", ver && *ver ? ver : "(version unknown)", SDL_GetPlatform(),
                     ren ? ren : "(unknown)", from ? "[log start cut off]\n" : "");
    size_t hoff = h < 0 ? 0u : ((size_t)h >= 400u ? 399u : (size_t)h);   /* snprintf returns the untruncated length */
    size_t got = fread(buf + hoff, 1, LOG_COPY_MAX, f);
    fclose(f);
    buf[hoff + got] = 0;
    if (SDL_SetClipboardText(buf)) snprintf(g_menu_note, sizeof g_menu_note, "Log copied (%zu KB): paste it into the issue", (hoff + got + 1023) / 1024);
    else snprintf(g_menu_note, sizeof g_menu_note, "Cannot copy: %s", SDL_GetError());
    free(buf);
}
/* Debug > Logging: a terminal run has no log file; start one now (stderr is redirected to it, so what
 * the game prints from here on is kept and Help > Copy log works). A launcher's log is always on. */
static void log_enable(void) {
    if (log_file()) { snprintf(g_menu_note, sizeof g_menu_note, "Logging is on: %s", log_file()); return; }
    const char *home = getenv("HOME"), *xs = getenv("XDG_STATE_HOME");
    static char path[1024];
    if (xs && *xs) snprintf(path, sizeof path, "%s/albw-port/", xs);   /* portable mode moves it */
    else snprintf(path, sizeof path, "%s/.local/state/albw-port/", home && *home ? home : ".");
    SDL_CreateDirectory(path);
    strncat(path, "last-run.log", sizeof path - strlen(path) - 1);
    if (!freopen(path, "w", stderr)) { snprintf(g_menu_note, sizeof g_menu_note, "Cannot write %s", path); return; }
    setvbuf(stderr, NULL, _IONBF, 0);
    static char env[1100];
    snprintf(env, sizeof env, "ALBW_LOG_FILE=%s", path);
    putenv(env);
    snprintf(g_menu_note, sizeof g_menu_note, "Logging to %s", path);
}
static void log_folder(void) {
    const char *path = log_file();
    if (!path) { snprintf(g_menu_note, sizeof g_menu_note, "No log file: started from a terminal"); return; }
    char dir[1024], url[1100];
    snprintf(dir, sizeof dir, "%s", path);
    for (char *c = dir; *c; c++) if (*c == '\\') *c = '/';
    char *sl = strrchr(dir, '/');
    if (sl) *sl = 0;
    snprintf(url, sizeof url, dir[1] == ':' ? "file:///%s" : "file://%s", dir);
    if (!SDL_OpenURL(url)) snprintf(g_menu_note, sizeof g_menu_note, "Cannot open the folder: %s", dir);
}

/* ---- Save sets (speed runs): folders under <save folder>/../save-sets/<name>/ holding Save_0.bin ..
 * Save_2.bin and SaveCommon.bin (directly, or in a savedata/ subfolder). "Load" backs up the current
 * save files to ../save-backup/<time>/, copies the set over them and restarts the game (a clean boot,
 * like Reset), so every attempt starts from the same files. */
const char *albw_save_root(void);   /* sdk/fs.c */
int albw_list_subdirs(const char *dir, char (*names)[64], int max);
static uint64_t set_armed_ns;
static int set_armed(void) { return set_armed_ns && plat_ticks_ns() - set_armed_ns < 3000000000ull; }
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
static void set_scan(void) {
    char sets[1100], bk[1100];
    set_dirs(sets, sizeof sets, bk, sizeof bk);
    char keep[64] = "";
    if (set_n) snprintf(keep, sizeof keep, "%s", set_names[set_sel]);
    mkdir(sets, 0755);
    set_n = albw_list_subdirs(sets, set_names, SET_MAX);
    qsort(set_names, (size_t)set_n, sizeof set_names[0], set_cmp);
    set_sel = 0;
    for (int k = 0; k < set_n; k++) if (!strcmp(set_names[k], keep)) set_sel = k;
    set_scanned = 1;
}
static void set_scan_once(void) { if (!set_scanned) set_scan(); }
static int copy_file(const char *from, const char *to) {
    FILE *in = fopen(from, "rb");
    if (!in) return -1;
    FILE *out = fopen(to, "wb");
    if (!out) { fclose(in); return -1; }
    char buf[8192];
    size_t k;
    int rc = 0;
    while ((k = fread(buf, 1, sizeof buf, in)) > 0) if (fwrite(buf, 1, k, out) != k) { rc = -1; break; }
    if (ferror(in)) rc = -1;   /* a read error ends the loop like the end of the file */
    fclose(in);
    if (fclose(out) != 0) rc = -1;
    if (rc != 0) remove(to);   /* no partial copy left behind */
    return rc;
}
static int same_file(const char *a, const char *b) {   /* 1 when both exist and have the same bytes */
    FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
    int same = fa && fb;
    while (same) {
        char x[4096], y[4096];
        size_t nx = fread(x, 1, sizeof x, fa), ny = fread(y, 1, sizeof y, fb);
        if (nx != ny || memcmp(x, y, nx)) same = 0;
        else if (nx == 0) break;
    }
    if (fa) fclose(fa);
    if (fb) fclose(fb);
    return same;
}
/* back up the save files there are in dst to bdir (made inside bk): 0 when every existing one was copied.
 * A file that cannot be told missing (fopen fails other than ENOENT), a folder that cannot be made, a
 * backup that is already there (two loads in the same second) or a failed copy: -1, and the caller
 * leaves savedata/ as it is. noinline: set_load is reached from menu_activate (inlined into plat_end_frame) */
static __attribute__((noinline)) int set_load_backup(const char *dst, const char *bdir, const char *bk,
                                                     const char *const *files, size_t nfiles) {
    if (mkdir(bk, 0755) != 0 && errno != EEXIST) return -1;
    if (mkdir(bdir, 0755) != 0) return -1;   /* fresh only: an existing one is a same-second backup (or a file) */
    for (size_t k = 0; k < nfiles; k++) {
        char a[1500], b[1500];
        if (snprintf(a, sizeof a, "%s/%s", dst, files[k]) >= (int)sizeof a) return -1;
        if (snprintf(b, sizeof b, "%s/%s", bdir, files[k]) >= (int)sizeof b) return -1;
        errno = 0;
        FILE *t = fopen(a, "rb");
        if (!t) {
            if (errno == ENOENT) continue;   /* not there: nothing to keep */
            return -1;
        }
        fclose(t);
        t = fopen(b, "rb");
        if (t) { fclose(t); return -1; }   /* never overwrite an earlier backup */
        if (copy_file(a, b) != 0) return -1;
    }
    return 0;
}
static void set_load(void) {
    set_scan();
    if (!set_n) {
        char sets[1100], bk[1100];
        set_dirs(sets, sizeof sets, bk, sizeof bk);
        snprintf(g_menu_note, sizeof g_menu_note, "No save sets: add folders to %s", sets);
        return;
    }
    if (!set_armed()) { set_armed_ns = plat_ticks_ns(); return; }
    set_armed_ns = 0;
    static const char *const files[] = {"Save_0.bin", "Save_1.bin", "Save_2.bin", "SaveCommon.bin"};
    char sets[1100], bk[1100], src[1400], dst[1400], bdir[1300];
    set_dirs(sets, sizeof sets, bk, sizeof bk);
    snprintf(dst, sizeof dst, "%s/savedata", albw_save_root());
    int copied = 0, differs = 0;
    for (size_t k = 0; k < sizeof files / sizeof *files; k++) {   /* does anything here differ from the set? */
        char a[1500], b[1500];
        snprintf(a, sizeof a, "%s/%s", dst, files[k]);
        snprintf(b, sizeof b, "%s/%s/%s", sets, set_names[set_sel], files[k]);
        errno = 0;
        FILE *t = fopen(a, "rb");
        if (!t) {
            if (errno == ENOENT) continue;   /* not there: nothing to compare or keep */
            /* there but unreadable (EACCES, EMFILE, a Windows lock): it cannot be backed up, so leave it */
            snprintf(g_menu_note, sizeof g_menu_note, "Backup failed: save files left unchanged");
            return;
        }
        fclose(t);
        if (!same_file(a, b)) {
            snprintf(b, sizeof b, "%s/%s/savedata/%s", sets, set_names[set_sel], files[k]);
            if (!same_file(a, b)) differs = 1;
        }
    }
    snprintf(bdir, sizeof bdir, "%s/%ld", bk, (long)time(NULL));
    /* back up what is there (not when a reload finds the set's own files: practice runs); a backup that
       fails leaves the save files alone */
    if (differs && set_load_backup(dst, bdir, bk, files, sizeof files / sizeof *files) != 0) {
        snprintf(g_menu_note, sizeof g_menu_note, "Backup failed: save files left unchanged");
        return;
    }
    mkdir(dst, 0755);
    for (size_t k = 0; k < sizeof files / sizeof *files; k++) {
        char b[1500];
        snprintf(src, sizeof src, "%s/%s/%s", sets, set_names[set_sel], files[k]);
        FILE *t = fopen(src, "rb");
        if (!t) { snprintf(src, sizeof src, "%s/%s/savedata/%s", sets, set_names[set_sel], files[k]); t = fopen(src, "rb"); }
        if (!t) continue;
        fclose(t);
        snprintf(b, sizeof b, "%s/%s", dst, files[k]);
        if (copy_file(src, b) == 0) copied++;
    }
    if (!copied) { snprintf(g_menu_note, sizeof g_menu_note, "Set %s has no Save_*.bin files", set_names[set_sel]); return; }
    fprintf(stderr, "menu: save set %s loaded (%d files%s%s)\n", set_names[set_sel], copied, differs ? ", backup in " : ", no backup needed", differs ? bdir : "");
    plat_restart();
}

/* ALBW_ROUTE "saveset <name>" (tests): pick the set and load it (both presses) */
static void route_saveset(const char *name) {
    set_scan();
    for (int k = 0; k < set_n; k++) if (!strcmp(set_names[k], name)) set_sel = k;
    fprintf(stderr, "route: saveset %s (%d sets)\n", set_n ? set_names[set_sel] : "-", set_n);
    set_load();
    set_load();
}

/* Esc > Video > Shader loading. noinline: menu_activate is inlined into plat_end_frame (its stack frame must not
 * change: save states resume inside it) */
static __attribute__((noinline)) void menu_shader_loading_toggle(void) {
    g_layout_cfg.shader_startup = !g_layout_cfg.shader_startup;
    plat_layout_changed();
    snprintf(g_menu_note, sizeof g_menu_note, "Saved; applies from the next start");
}

static __attribute__((noinline)) void menu_rumble_sustain_step(int dir) {
    int s = (g_layout_cfg.rumble_sustain / 10) * 10 + (dir < 0 ? -10 : 10);
    if (s < 0) s = 100;
    if (s > 100) s = 0;
    g_layout_cfg.rumble_sustain = s;
    rumble_set_sustain(s / 100.0f);
    if (layout_save(&g_layout_cfg, NULL))
        snprintf(g_menu_note, sizeof g_menu_note, "Cannot save the rumble sustain setting");
}

static __attribute__((noinline)) void menu_rumble_low_hp_toggle(void) {
    g_layout_cfg.rumble_low_hp = !g_layout_cfg.rumble_low_hp;
    rumble_hooks_set_low_hp(g_layout_cfg.rumble_low_hp);
    if (layout_save(&g_layout_cfg, NULL))
        snprintf(g_menu_note, sizeof g_menu_note, "Cannot save the low-HP rumble setting");
}

static void menu_activate(int i, int dir) {
    g_menu_note[0] = 0;
    if (i >= MI_BIND_BASE && i < MI_BIND_BASE + IN_ACTION_COUNT) {
        if (dir < 0) bind_set(i - MI_BIND_BASE, "");
        else { g_bind_wait = i - MI_BIND_BASE; input_capture_reset(); }
        return;
    }
    switch (i) {
    case MI_BIND_DEV: g_bind_pad ^= 1; break;
    case MI_RUMBLE:
        g_layout_cfg.rumble = (g_layout_cfg.rumble + (dir < 0 ? 3 : 1)) % 4;
        rumble_set_level(g_layout_cfg.rumble);
        if (layout_save(&g_layout_cfg, NULL))
            snprintf(g_menu_note, sizeof g_menu_note, "Cannot save the rumble setting");
        else if (rumble_master_locked())
            snprintf(g_menu_note, sizeof g_menu_note, "Saved; ALBW_RUMBLE overrides it this run");
        break;
    case MI_RUMBLE_SUSTAIN: menu_rumble_sustain_step(dir); break;
    case MI_RUMBLE_LOW_HP: menu_rumble_low_hp_toggle(); break;
    case MI_BIND_RESET: {
        InputConfig c, d;
        input_get_config(&c);
        input_defaults(&d);
        for (int a = 0; a < IN_ACTION_COUNT; a++) {
            if (g_bind_pad) memcpy(c.pad.bind[a], d.pad.bind[a], IN_BIND_LEN);
            else memcpy(c.key[a], d.key[a], IN_BIND_LEN);
        }
        if (input_set_config(&c) == 0 && input_save(NULL) == 0) snprintf(g_menu_note, sizeof g_menu_note, "Defaults restored (saved)");
        else snprintf(g_menu_note, sizeof g_menu_note, "Cannot save: %s", input_last_error());
        break;
    }
    case MI_RESUME: g_menu_open = 0; break;
    case MI_WINDOWS:
        if (g_layout_cfg.single_screen) plat_single_screen_set(0);   /* leaves single-screen mode */
        else plat_set_windows(!g_separate, 1);
        break;
    case MI_PRESET: {
        if (g_separate) { plat_separate_cycle(dir < 0); break; }   /* as F2: both / top only / bottom only */
        int n = LAYOUT_PRESET_COUNT;
        g_layout_cfg.preset = (g_layout_cfg.preset + (dir < 0 ? n - 1 : 1)) % n;
        plat_layout_changed();
        break;
    }
    case MI_SINGLE: plat_single_screen_set(!g_layout_cfg.single_screen); break;
    case MI_SS_ITEMS: g_layout_cfg.ss_items ^= 1; plat_layout_changed(); break;
    case MI_LANG:   /* the text archive loads at start-up: saved now, used after File > Reset game */
        g_layout_cfg.language = (g_layout_cfg.language + (dir < 0 ? 5 : 1)) % 6;
        if (layout_save(&g_layout_cfg, NULL) == 0) snprintf(g_menu_note, sizeof g_menu_note, "Language saved: File > Reset game to use it");
        else snprintf(g_menu_note, sizeof g_menu_note, "Cannot save the language setting");
        break;
    case MI_ZOOM:   /* Enter: a step further out, and from the end back to the game's own view */
        menu_zoom_set(dir > 0 && g_layout_cfg.zoom >= LAYOUT_ZOOM_MAX ? LAYOUT_ZOOM_MIN : g_layout_cfg.zoom + 10 * dir);
        break;
    case MI_BRIGHT:   /* Enter: back to 100 %; Left / Right, +/-, the wheel or the mouse move it */
    case MI_CONTRAST: slider_set(i, 100); break;
    case MI_TOUCH:   /* On -> Auto -> Off (Left: the other way) */
        g_layout_cfg.touch_controls = (g_layout_cfg.touch_controls + (dir < 0 ? 2 : 1)) % 3;
        plat_layout_changed();
        break;
    case MI_SCREEN2:   /* Auto -> On -> Off (Left: the other way); screen2.c tells Java at the next frame */
        g_layout_cfg.second_screen = (g_layout_cfg.second_screen + (dir < 0 ? 1 : 2)) % 3;
        plat_layout_changed();
        break;
    case MI_WIDE: plat_widescreen_set(!g_layout_cfg.widescreen); break;
    case MI_SWAP: g_layout_cfg.swap ^= 1; plat_layout_changed(); break;
    case MI_FILTER: g_layout_cfg.linear_filter ^= 1; plat_layout_changed(); break;
    case MI_INTEGER: g_layout_cfg.integer_scale ^= 1; plat_layout_changed(); break;
    case MI_RES: {
        int r = render_get_scale() + (dir < 0 ? -1 : 1);
        if (r < 1) r = 8;
        if (r > 8) r = 1;
        plat_apply_render_scale(r);   /* renderer surfaces and the screen targets */
        g_layout_cfg.render_scale = render_get_scale();
        plat_layout_changed();
        break;
    }
    case MI_FULLSCREEN: plat_fullscreen_set(!menu_fullscreen()); break;
    case MI_SHADERS: menu_shader_loading_toggle(); break;   /* the next start (render.c startup_prewarm) */
    case MI_VSYNC:   /* Auto -> On -> Off (Left: the other way) */
        g_layout_cfg.vsync = (g_layout_cfg.vsync + (dir < 0 ? 1 : 2)) % 3;
        plat_apply_vsync();
        plat_layout_changed();
        if (!cfg.vsync) snprintf(g_menu_note, sizeof g_menu_note, "Saved; vsync stays off this run (--no-vsync)");
        break;
    case MI_EDIT:   /* as F3: the editor arranges the joined window */
        if (g_separate) plat_set_windows(0, 1);
        g_layout_editing = 1;
        plat_layout_update();
        layout_make_custom(&g_layout_cfg, &g_layout);
        layout_edit_end(&g_layout_edit);
        plat_layout_cursor(0);
        plat_layout_changed();
        g_menu_open = 0;
        break;
    case MI_CONTROLS:
        snprintf(g_menu_note, sizeof g_menu_note, input_reload() == 0 ? "Reloaded %s" : "Cannot read %s (defaults kept)",
                 input_config_path());
        break;
    case MI_QUIT: g_quit_req = 1; g_menu_open = 0; break;
    case MI_LOG_COPY: log_copy(); break;
    case MI_LOG_FOLDER: log_folder(); break;
    case MI_REPORT:
        if (!SDL_OpenURL("https://github.com/spacestate1/albw-native/issues/new"))
            snprintf(g_menu_note, sizeof g_menu_note, "Open github.com/spacestate1/albw-native/issues");
        break;
    case MI_SET_SEL:
        set_scan();
        if (!set_n) { char sets[1100], bk[1100]; set_dirs(sets, sizeof sets, bk, sizeof bk); snprintf(g_menu_note, sizeof g_menu_note, "Put set folders in %s", sets); break; }
        set_sel = (set_sel + (dir < 0 ? set_n - 1 : 1)) % set_n;
        set_armed_ns = 0;
        break;
    case MI_SET_LOAD: set_load(); break;
    case MI_LOG_PATH: case MI_ABOUT_VER: case MI_ABOUT_BUILD: break;
    case MI_ABOUT_SITE: SDL_OpenURL("https://github.com/spacestate1/albw-native"); break;
    case MI_UPD_INSTALL: menu_upd_install_press(); break;
    case MI_UPD_STATUS:   /* the release page (validated: only github.com/spacestate1/albw-native/...) */
        menu_update_sync();
        if (update_ui_open_releases() == 0) snprintf(g_menu_note, sizeof g_menu_note, "Opened the releases page");
        else snprintf(g_menu_note, sizeof g_menu_note, "%s", update_ui_last_error());
        break;
    case MI_UPD_CHECK:
        g_layout_cfg.update_check ^= 1;
        update_ui_set_enabled(g_layout_cfg.update_check);
        menu_about_sync();
        if (layout_save(&g_layout_cfg, NULL))
            snprintf(g_menu_note, sizeof g_menu_note, "Cannot save the update setting");
        else if (g_layout_cfg.update_check && albw_upd_env_off(getenv("ALBW_NO_UPDATE_CHECK")))
            snprintf(g_menu_note, sizeof g_menu_note, "Saved; ALBW_NO_UPDATE_CHECK keeps it off this run");
        else
            snprintf(g_menu_note, sizeof g_menu_note, g_layout_cfg.update_check ? "Saved: the launcher checks once a day at start"
                                                                               : "Saved: no more update checks");
        break;
    case MI_RESET: plat_reset_press(); break;
    case MI_STYLE: g_layout_cfg.menu_centered ^= 1; plat_layout_changed(); break;
    case MI_SS_SLOT: g_ss_slot = (g_ss_slot + (dir < 0 ? SS_SLOTS_UI - 1 : 1)) % SS_SLOTS_UI; break;
    case MI_SS_SAVE:
    case MI_SS_LOAD:   /* runs at the next frame end (the game continues from here) */
        if (!albw_ss_request) { snprintf(g_menu_note, sizeof g_menu_note, "Save states are not available here"); break; }
        albw_ss_request(i == MI_SS_SAVE ? 1 : 2, g_ss_slot);
        g_menu_open = 0;
        break;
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
        if (!dbg_in_game()) { snprintf(g_menu_note, sizeof g_menu_note, "Start a game first"); break; }
        dbg_request_warp(warp_course(), g_warp_room);
        g_menu_open = 0;
        break;
    case MI_SPAWN_SEL: {
        int count = 0, k = 0;
        if (spawn_choice(&k, &count)) g_spawn_sel = (k + (dir < 0 ? count - 1 : 1)) % count;
        break;
    }
    case MI_SPAWN_GO: {
        const char *e = spawn_choice(NULL, NULL);
        if (!e) snprintf(g_menu_note, sizeof g_menu_note, dbg_in_game() ? "No enemy is loaded in this room" : "Start a game first");
        else if (!dbg_request_spawn(e)) snprintf(g_menu_note, sizeof g_menu_note, "%s is not loaded in this room", e);
        else g_menu_open = 0;
        break;
    }
    case MI_DBG_LOG: log_enable(); break;
    case MI_DBG_EFT:
        g_dbg_eft_off ^= 1;
        snprintf(g_menu_note, sizeof g_menu_note, "Particles %s from the next frame", g_dbg_eft_off ? "off" : "on");
        break;
    case MI_DBG_FOG: g_dbg_fog_off ^= 1; break;
    case MI_DBG_FPS: g_dbg_show_fps ^= 1; break;
    case MI_DBG_SPEED: {
        int n = MENU_N(menu_speeds), k = 0;
        while (k < n && menu_speeds[k] != g_dbg_speed) k++;
        if (k == n) k = 2;
        g_dbg_speed = menu_speeds[(k + (dir < 0 ? n - 1 : 1)) % n];
        break;
    }
    }
}

static void menu_move(int d) {
    int n = menu_defs[g_menu_cur].n;
    g_menu_sel = (g_menu_sel + d + n) % n;
    g_upd_install_armed_ns = 0;
}
static void menu_switch(int d) {
    g_menu_cur = (g_menu_cur + d + MENU_COUNT) % MENU_COUNT;
    g_menu_sel = 0;
    g_menu_scroll = 0;
    g_menu_note[0] = 0;
    g_upd_install_armed_ns = 0;
}
static void menu_do(int dir) { menu_activate(menu_defs[g_menu_cur].items[g_menu_sel], dir); }
/* the selected row when it is a slider, else 0 */
static int menu_on_slider(void) {
    int i = menu_defs[g_menu_cur].items[g_menu_sel];
    return menu_is_slider(i) ? i : 0;
}
static void slider_step(int i, int d) {   /* Left / Right, + / -, the wheel: zoom 10 %, picture 5 % */
    int lo, hi, v = *slider_val(i, &lo, &hi);
    slider_set(i, v + (i == MI_ZOOM ? 10 : 5) * d);
}
/* Left / Right: the slider when it is selected, else the next menu */
static void menu_sideways(int d) {
    if (menu_on_slider()) slider_step(menu_on_slider(), d);
    else menu_switch(d);
}
/* a click or drag at mouse x (window points) on the selected slider row: set it from the bar; 0 = beside the bar */
static int menu_zoom_point(float mx, int dragging) {
    SDL_Window *mw = menu_window();
    int ww, wh;
    SDL_GetWindowSizeInPixels(mw, &ww, &wh);
    MenuGeom g;
    menu_geom(ww, wh, &g);
    float cw = MENU_FONT_W * g.s;
    float from = g.dx + cw + ZOOM_BAR_AT * cw, wide = ZOOM_BAR_CHARS * cw;
    float x = mx * SDL_GetWindowPixelDensity(mw);
    if (!dragging && (x < from - cw || x > from + wide + cw)) return 0;
    float share = (x - from) / wide;
    share = share < 0 ? 0 : share > 1 ? 1 : share;
    int item = menu_on_slider(), lo, hi;
    if (!item) return 0;
    slider_val(item, &lo, &hi);
    slider_set(item, lo + (int)(share * (hi - lo) / 5.0f + 0.5f) * 5);
    return 1;
}
static int g_zoom_dragging;

/* the list's scroll bar: a track at the right edge of the rows, the thumb showing which part is in view
 * (replaces the "^ more" / "v more" markers of BOOT_LOG 219) */
static void menu_scrollbar_rect(const MenuGeom *g, int rows, float *x, float *y, float *w, float *h) {
    *w = 6 * g->s;
    *x = g->dx + g->dw - *w - 4 * g->s;
    *y = g->dy + g->row * 0.25f;
    *h = rows * g->row;
}
static __attribute__((noinline)) void menu_draw_scrollbar(const MenuGeom *g, int rows, int n) {
    if (n <= rows) return;
    float x, y, w, h;
    menu_scrollbar_rect(g, rows, &x, &y, &w, &h);
    menu_rect(x, y, w, h, 1, 1, 1, 0.12f);                                   /* track */
    float th = h * rows / n, minh = 2.5f * w;
    if (th < minh) th = minh;
    float ty = y + (h - th) * g_menu_scroll / (float)(n - rows);
    menu_rect(x, ty, w, th, 0.85f, 0.70f, 0.25f, 0.9f);                     /* thumb */
}
/* mouse y on the track -> the list's first row (drag / click on the scroll bar) */
static void menu_scroll_to(const MenuGeom *g, int rows, int n, float my) {
    float x, y, w, h;
    menu_scrollbar_rect(g, rows, &x, &y, &w, &h);
    float f = (my - y) / h;
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    int sc = (int)(f * (n - rows) + 0.5f);
    g_menu_scroll = sc;
    if (g_menu_sel < sc) g_menu_sel = sc;                    /* keep the highlight in view */
    if (g_menu_sel >= sc + rows) g_menu_sel = sc + rows - 1;
}

/* mouse position (window pixels of the menu window) -> 0..n-1 item of the open menu, 1000 + m the
 * title of menu m, -1 on the bar / dropdown but not on an item, -2 outside both, -3 the scroll bar */
static int menu_hit(float mx, float my) {
    SDL_Window *mw = menu_window();
    float pd = SDL_GetWindowPixelDensity(mw);
    int ww, wh;
    SDL_GetWindowSizeInPixels(mw, &ww, &wh);
    MenuGeom g;
    menu_geom(ww, wh, &g);
    mx *= pd, my *= pd;
    if (my >= g.by && my < g.by + g.bar_h && mx >= g.bx && mx < g.bx + g.bw) {
        for (int m = 0; m < MENU_COUNT; m++)
            if (mx >= g.tx[m] - MENU_FONT_W * g.s * 0.5f && mx < g.tx[m + 1] - MENU_FONT_W * g.s * 0.5f) return 1000 + m;
        return -1;
    }
    if (mx < g.dx || mx > g.dx + g.dw || my < g.dy || my > g.dy + g.dh) return -2;
    {   /* the scroll bar (a long list): -3; the grab area is wider than the bar */
        int n = menu_defs[g_menu_cur].n, rows = n < g_menu_max_rows ? n : g_menu_max_rows;
        float x, y, w, h;
        menu_scrollbar_rect(&g, rows, &x, &y, &w, &h);
        if (n > rows && mx >= x - 6 * g.s && my >= y && my < y + h) return -3;
    }
    int i = (int)((my - (g.dy + g.row * 0.25f)) / g.row);
    if (i < 0 || i >= g_menu_max_rows) return -1;
    i += g_menu_scroll;
    return i < menu_defs[g_menu_cur].n ? i : -1;
}

static int g_scroll_dragging;   /* the left button went down on the list's scroll bar */
/* the open list's rows in view for the menu window's current size */
static int menu_rows_in_view(MenuGeom *g) {
    SDL_Window *mw = menu_window();
    int ww, wh;
    SDL_GetWindowSizeInPixels(mw, &ww, &wh);
    menu_geom(ww, wh, g);
    int n = menu_defs[g_menu_cur].n;
    return n < g_menu_max_rows ? n : g_menu_max_rows;
}
static __attribute__((noinline)) void menu_scroll_point(float my) {
    MenuGeom g;
    int rows = menu_rows_in_view(&g), n = menu_defs[g_menu_cur].n;
    if (n > rows) menu_scroll_to(&g, rows, n, my * SDL_GetWindowPixelDensity(menu_window()));
}
static __attribute__((noinline)) void menu_wheel_scroll(int by) {
    MenuGeom g;
    int rows = menu_rows_in_view(&g), n = menu_defs[g_menu_cur].n;
    if (n <= rows) return;
    int sc = g_menu_scroll + by;
    if (sc > n - rows) sc = n - rows;
    if (sc < 0) sc = 0;
    g_menu_scroll = sc;
    if (g_menu_sel < sc) g_menu_sel = sc;                    /* keep the highlight in view */
    if (g_menu_sel >= sc + rows) g_menu_sel = sc + rows - 1;
}

#ifdef ALBW_ANDROID
static int vpad_menu_event(const SDL_Event *e);
#endif
static void menu_event(const SDL_Event *e) {
#ifdef ALBW_ANDROID
    if (vpad_menu_event(e)) return;   /* fingers act as the mouse */
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.key == SDLK_AC_BACK) { g_menu_open = 0; return; }   /* Back closes */
#endif
    if (e->type == SDL_EVENT_WINDOW_FOCUS_LOST || e->type == SDL_EVENT_WINDOW_FOCUS_GAINED ||
        e->type == SDL_EVENT_WINDOW_MINIMIZED || e->type == SDL_EVENT_WINDOW_RESTORED)
        plat_rumble_focus_sync();
    if (g_bind_wait >= 0) {   /* Controls: waiting for the new key / button */
        if (e->type == SDL_EVENT_QUIT || e->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) { g_bind_wait = -1; g_quit_req = 1; g_menu_open = 0; return; }
        if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat && e->key.key == SDLK_ESCAPE) { g_bind_wait = -1; return; }
        if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat && e->key.key == SDLK_DELETE) { bind_set(g_bind_wait, ""); g_bind_wait = -1; return; }
        input_handle_event(e);
        char nm[48];
        uint32_t id;
        if (input_capture(nm, sizeof nm, &id)) {
            char err[160];
            if (input_check_binding(nm, !g_bind_pad, (InAction)g_bind_wait, err, sizeof err) == 0) {
                bind_set(g_bind_wait, nm);
                g_bind_wait = -1;
            }   /* a key while binding the controller (or the reverse): keep waiting */
        }
        return;
    }
    switch (e->type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED: g_quit_req = 1; g_menu_open = 0; return;
    case SDL_EVENT_KEY_DOWN: {
        SDL_Keycode k = e->key.key;
        int back = (e->key.mod & SDL_KMOD_SHIFT) != 0;
        if (k == SDLK_ESCAPE || k == SDLK_BACKSPACE) { if (!e->key.repeat) g_menu_open = 0; }
        else if (k == SDLK_UP) menu_move(-1);
        else if (k == SDLK_DOWN) menu_move(1);
        else if (k == SDLK_LEFT) menu_sideways(-1);
        else if (k == SDLK_RIGHT) menu_sideways(1);
        else if (k == SDLK_TAB) menu_switch(back ? -1 : 1);
        else if ((k == SDLK_MINUS || k == SDLK_KP_MINUS) && menu_on_slider()) slider_step(menu_on_slider(), -1);
        else if ((k == SDLK_PLUS || k == SDLK_EQUALS || k == SDLK_KP_PLUS) && menu_on_slider()) slider_step(menu_on_slider(), 1);
        else if (k == SDLK_MINUS || k == SDLK_KP_MINUS || k == SDLK_DELETE) menu_do(-1);
        else if (k == SDLK_PLUS || k == SDLK_EQUALS || k == SDLK_KP_PLUS) menu_do(1);
        else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) && !e->key.repeat) menu_do(back ? -1 : 1);
        return;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        switch (e->gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: menu_move(-1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: menu_move(1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: menu_sideways(-1); break;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: menu_switch(-1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: menu_sideways(1); break;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: menu_switch(1); break;
        case SDL_GAMEPAD_BUTTON_SOUTH: menu_do(1); break;
        case SDL_GAMEPAD_BUTTON_NORTH: menu_do(-1); break;
        case SDL_GAMEPAD_BUTTON_EAST:
        case SDL_GAMEPAD_BUTTON_START: g_menu_open = 0; break;
        default: break;
        }
        return;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        g_zoom_dragging = 0;
        g_scroll_dragging = 0;
        return;
    case SDL_EVENT_MOUSE_WHEEL:
        if (menu_on_slider() && e->wheel.y != 0) {
            int item = menu_on_slider(), lo, hi, v = *slider_val(item, &lo, &hi);
            slider_set(item, v + (e->wheel.y < 0 ? -5 : 5));
        } else if (e->wheel.y != 0) menu_wheel_scroll(e->wheel.y > 0 ? -3 : 3);   /* a long list scrolls */
        return;
    case SDL_EVENT_MOUSE_MOTION:
        if (g_zoom_dragging && (e->motion.state & SDL_BUTTON_LMASK)) { menu_zoom_point(e->motion.x, 1); return; }
        g_zoom_dragging = 0;
        if (g_scroll_dragging && (e->motion.state & SDL_BUTTON_LMASK)) { menu_scroll_point(e->motion.y); return; }
        g_scroll_dragging = 0;
        if (e->motion.windowID == SDL_GetWindowID(menu_window())) {
            int i = menu_hit(e->motion.x, e->motion.y);
            if (i >= 1000 && i - 1000 != g_menu_cur) { g_menu_cur = i - 1000; g_menu_sel = 0; }   /* hover switches */
            else if (i >= 0 && i < 1000) g_menu_sel = i;
        }
        return;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if ((e->button.button == SDL_BUTTON_LEFT || e->button.button == SDL_BUTTON_RIGHT) &&
            e->button.windowID == SDL_GetWindowID(menu_window())) {
            int i = menu_hit(e->button.x, e->button.y);
            if (i >= 1000) { g_menu_cur = i - 1000; g_menu_sel = 0; }
            else if (i == -3) { if (e->button.button == SDL_BUTTON_LEFT) { g_scroll_dragging = 1; menu_scroll_point(e->button.y); } }
            else if (i >= 0) {
                g_menu_sel = i;
                if (!menu_on_slider()) menu_do(e->button.button == SDL_BUTTON_RIGHT ? -1 : 1);
                else if (e->button.button == SDL_BUTTON_LEFT) g_zoom_dragging = menu_zoom_point(e->button.x, 0);
            }
            else if (i == -2) g_menu_open = 0;
        }
        return;
    default:
        input_handle_event(e);   /* controller hotplug etc. */
        if (e->type == SDL_EVENT_WINDOW_MOVED || e->type == SDL_EVENT_WINDOW_RESIZED) plat_window_geom_event(e->window.windowID);
        if (e->type == SDL_EVENT_WINDOW_DISPLAY_CHANGED || e->type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED) plat_check_display_vsync();
        return;
    }
}

static void menu_flush(int ww, int wh) {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, ww, wh);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(menu_prog);
    glUniform4fv(menu_loc_size, 1, (float[4]){(float)ww, (float)wh, 0, 0});
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, menu_tex);
    glBindVertexArray(menu_vao);
    glBindBuffer(GL_ARRAY_BUFFER, menu_vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(menu_nv * sizeof(MenuVtx)), menu_vtx);
    glDrawArrays(GL_TRIANGLES, 0, menu_nv);
    glBindVertexArray(0);
    glDisable(GL_BLEND);
}

/* the slider: a track, the filled part, and a knob; (x, y) = its left end, middle height */
static void menu_zoom_bar(float x, float y, float w, float s, float share) {
    float at = x + w * share;
    menu_rect(x, y - 2.5f * s, w, 5 * s, 0.35f, 0.38f, 0.42f, 1);
    menu_rect(x, y - 2.5f * s, at - x, 5 * s, 0.85f, 0.70f, 0.25f, 1);
    menu_rect(at - 3 * s, y - 8 * s, 6 * s, 16 * s, 1.0f, 0.92f, 0.65f, 1);
}
/* the highlighted row's description, in a box beside the list (left of it if there is no room on the
 * right, under it if neither side has room): word-wrapped to about 34 characters */
static __attribute__((noinline)) void menu_draw_tip(const MenuGeom *g, int ww, int wh, int item, float row_y) {
    const char *t = menu_help(item);
    if (!t) return;
    float hs = g->s * 0.8f, cw = MENU_FONT_W * hs, lh = MENU_FONT_H * hs * 1.35f, pad = 6 * g->s;
    enum { MAXC = 34, MAXL = 4 };
    char line[MAXL][MAXC + 1];
    int nl = 0, longest = 0;
    const char *p = t;
    while (*p && nl < MAXL) {
        while (*p == ' ') p++;
        int len = (int)strlen(p), take = len;
        if (len > MAXC) {   /* break at the last space that fits */
            take = MAXC;
            while (take > 0 && p[take] != ' ') take--;
            if (take == 0) take = MAXC;
        }
        memcpy(line[nl], p, (size_t)take);
        line[nl][take] = 0;
        if (take > longest) longest = take;
        nl++;
        p += take;
    }
    float bw = longest * cw + 2 * pad, bh = nl * lh + 2 * pad - (lh - MENU_FONT_H * hs);
    float x = g->dx + g->dw + pad, y = row_y;
    if (x + bw > ww) x = g->dx - pad - bw;                   /* no room on the right: on the left */
    if (x < 0) { x = g->dx + pad; y = g->dy + g->dh + pad; } /* nor there: under the list */
    if (y + bh > wh) y = wh - bh;
    if (y < 0) y = 0;
    menu_rect(x, y, bw, bh, 0.05f, 0.06f, 0.08f, 0.95f);
    menu_rect(x, y, 2 * g->s, bh, 0.85f, 0.70f, 0.25f, 1);   /* gold edge */
    for (int k = 0; k < nl; k++) menu_text(x + pad, y + pad + k * lh, hs, line[k], 0.92f, 0.92f, 0.88f, 1);
}

static void menu_draw(int ww, int wh) {
    MenuGeom g;
    menu_geom(ww, wh, &g);
    float s = g.s, cw = MENU_FONT_W * s, th = MENU_FONT_H * s;
    const MenuDef *d = &menu_defs[g_menu_cur];
    menu_nv = 0;
    menu_rect(0, 0, (float)ww, (float)wh, 0, 0, 0, g_layout_cfg.menu_centered ? 0.45f : 0.30f);   /* dim the game */
    menu_rect(g.bx, g.by, g.bw, g.bar_h, 0.08f, 0.10f, 0.12f, 0.96f);                    /* bar */
    menu_rect(g.bx, g.by + g.bar_h - 2 * s, g.bw, 2 * s, 0.85f, 0.70f, 0.25f, 1);        /* gold rule */
    for (int m = 0; m < MENU_COUNT; m++) {
        if (m == g_menu_cur)
            menu_rect(g.tx[m] - cw * 0.5f, g.by, g.tx[m + 1] - g.tx[m], g.bar_h - 2 * s, 0.85f, 0.70f, 0.25f, 0.35f);
        float c = m == g_menu_cur ? 1.0f : 0.8f;
        menu_text(g.tx[m] + cw, g.by + (g.bar_h - th) * 0.5f, s, menu_defs[m].title, c, c * (m == g_menu_cur ? 0.9f : 1), c * (m == g_menu_cur ? 0.6f : 1), 1);
    }
    {   /* a note from the last action, else the keys: bar style on the bar's right, centered style
         * under the panel */
        const char *hint = g_menu_note[0] ? g_menu_note : "Paused   Left/Right menus   Enter change   Esc resume";
        float hs = s * 0.75f, w = strlen(hint) * MENU_FONT_W * hs;
        if (!g_layout_cfg.menu_centered) {
            float x = ww - w - cw;
            if (x > g.tx[MENU_COUNT] + cw) menu_text(x, (g.bar_h - MENU_FONT_H * hs) * 0.5f, hs, hint, 0.7f, 0.7f, 0.7f, 1);
        } else {
            float y = g.dy + g.dh + g.row * 0.3f;
            menu_rect(g.bx, y - g.row * 0.15f, g.bw, MENU_FONT_H * hs + g.row * 0.3f, 0.08f, 0.10f, 0.12f, 0.85f);
            menu_text(g.bx + (g.bw - w) * 0.5f > g.bx ? g.bx + (g.bw - w) * 0.5f : g.bx, y, hs, hint, 0.7f, 0.7f, 0.7f, 1);
        }
    }
    menu_rect(g.dx, g.dy, g.dw, g.dh, 0.08f, 0.10f, 0.12f, 0.94f);                       /* dropdown */
    char buf[96];
    int rows = d->n < g_menu_max_rows ? d->n : g_menu_max_rows;
    if (g_menu_sel < g_menu_scroll) g_menu_scroll = g_menu_sel;
    if (g_menu_sel >= g_menu_scroll + rows) g_menu_scroll = g_menu_sel - rows + 1;
    if (g_menu_scroll > d->n - rows) g_menu_scroll = d->n - rows;
    if (g_menu_scroll < 0) g_menu_scroll = 0;
    for (int k = g_menu_scroll; k < g_menu_scroll + rows; k++) {
        int i = d->items[k];
        float y = g.dy + g.row * 0.25f + (k - g_menu_scroll) * g.row;
        if (k == g_menu_sel) menu_rect(g.dx + 4 * s, y, g.dw - 8 * s, g.row, 0.85f, 0.70f, 0.25f, 0.25f);
        menu_label(i, buf, sizeof buf);
        float c = i == MI_SWAP && g_separate ? 0.5f : 1.0f;   /* swap only arranges the joined window */
        menu_text(g.dx + cw, y + (g.row - th) * 0.5f, s, buf, c, c, c, 1);
        if (menu_is_slider(i)) menu_zoom_bar(g.dx + cw + ZOOM_BAR_AT * cw, y + g.row * 0.5f, ZOOM_BAR_CHARS * cw, s, slider_share(i));
    }
    /* a list taller than the window scrolls: a scroll bar at its right edge (issue 50: Fullscreen was below the
     * bottom of a short window's Video list, with nothing showing the list went on) */
    menu_draw_scrollbar(&g, rows, d->n);
    for (int k = 0; k < g.nnotes; k++) {
        float hs = s * 0.75f;
        float y = g.dy + g.row * 0.25f + rows * g.row + g.row * 0.3f + k * g.row * 0.8f;
        menu_text(g.dx + cw, y, hs, d->notes[k], 0.55f, 0.55f, 0.55f, 1);
    }

    if (g_menu_sel >= g_menu_scroll && g_menu_sel < g_menu_scroll + rows && g_bind_wait < 0)
        menu_draw_tip(&g, ww, wh, d->items[g_menu_sel], g.dy + g.row * 0.25f + (g_menu_sel - g_menu_scroll) * g.row);
    menu_flush(ww, wh);
}

/* single-screen mode at the title: the game's "Press A" prompt is on the bottom screen, which is not shown, so
 * say it on the top screen (platform.c title_composite). (rx, ry, rw, rh) = the top screen in the window. */
static void menu_title_hint(int ww, int wh, float rx, float ry, float rw, float rh) {
    static const char *const txt = "Press A or Enter to start";
    menu_gl_init();
    float s = rw / (MENU_FONT_W * 44.0f);
    if (s < 1.0f) s = 1.0f;
    float w = (float)strlen(txt) * MENU_FONT_W * s, h = MENU_FONT_H * s;
    float x = rx + (rw - w) * 0.5f, y = ry + rh * 0.80f;
    menu_nv = 0;
    menu_rect(x - 8 * s, y - 5 * s, w + 16 * s, h + 10 * s, 0.0f, 0.0f, 0.0f, 0.55f);
    menu_text(x, y, s, txt, 1.0f, 0.85f, 0.45f, 1.0f);
    menu_flush(ww, wh);
}

/* "Update available: vX.Y.Z  (Esc > About)" along the top of the top screen, at the title only (no player
 * yet), for the window (fbo 0) and not under the Esc menu. platform.c calls it from plat_composite_to
 * next to title_composite; noinline like that one, so the composite's stack frame stays small. */
static __attribute__((noinline, unused)) void menu_update_banner(GLuint fbo, const Layout *l) {
    char txt[96];
    if (fbo != 0) return;
    update_ui_confirm_boot();
    if (g_menu_open || !l->visible[SCREEN_TOP]) return;
    menu_update_sync();
    if (!update_ui_banner_text(txt, sizeof txt) || !at_title()) return;
    menu_gl_init();
    float rx = l->r[SCREEN_TOP].x, ry = l->r[SCREEN_TOP].y, rw = l->r[SCREEN_TOP].w, rh = l->r[SCREEN_TOP].h;
    float s = rw / (MENU_FONT_W * 60.0f);
    if (s < 0.8f) s = 0.8f;
    float w = (float)strlen(txt) * MENU_FONT_W * s, h = MENU_FONT_H * s;
    float x = rx + (rw - w) * 0.5f, y = ry + rh * 0.03f;
    if (x < rx) x = rx;
    menu_nv = 0;
    menu_rect(x - 6 * s, y - 4 * s, w + 12 * s, h + 8 * s, 0.0f, 0.0f, 0.0f, 0.60f);
    menu_text(x, y, s, txt, 1.0f, 0.85f, 0.45f, 1.0f);
    menu_flush(l->ww, l->wh);
}

/* the zoom bar over the running game, for a moment after PageDown / PageUp / Ctrl + wheel */
static void menu_zoom_overlay(int ww, int wh, float rx, float ry, float rw, float rh) {
    menu_gl_init();
    float s = rw / (MENU_FONT_W * 50.0f);
    if (s < 0.8f) s = 0.8f;
    float cw = MENU_FONT_W * s, th = MENU_FONT_H * s, w = (ZOOM_BAR_AT + ZOOM_BAR_CHARS + 7) * cw;
    float x = rx + (rw - w) * 0.5f, y = ry + rh * 0.06f;   /* the top: the hearts are at the bottom */
    char buf[96];
    menu_label(MI_ZOOM, buf, sizeof buf);
    menu_nv = 0;
    menu_rect(x - cw, y - 6 * s, w + 2 * cw, th + 12 * s, 0.0f, 0.0f, 0.0f, 0.65f);
    menu_text(x, y, s, buf, 1.0f, 0.95f, 0.85f, 1.0f);
    menu_zoom_bar(x + ZOOM_BAR_AT * cw, y + th * 0.5f, ZOOM_BAR_CHARS * cw, s, slider_share(MI_ZOOM));
    menu_flush(ww, wh);
}

/* modal loop: the last game frame + the menu until it closes (game paused) */
static void menu_run(void) {
    plat_rumble_pause_set(RMB_PAUSE_MENU, 1);
    menu_gl_init();
    g_upd_install_armed_ns = 0;
    menu_update_sync();
    while (g_menu_open) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) menu_event(&e);
        if (!g_menu_open) break;
        menu_update_sync();
        if (!g_separate) {
            plat_layout_update();
            SDL_GL_MakeCurrent(win, ctx);
            plat_composite(&g_layout);
            menu_draw(g_layout.ww, g_layout.wh);
            SDL_GL_SwapWindow(win);
        } else {
            SDL_Window *mw = menu_window();
            for (int s = SCREEN_BOTTOM; s >= SCREEN_TOP; s--) {
                if (!layout_separate_visible(&g_layout_cfg, s)) continue;
                Layout l;
                SDL_GL_MakeCurrent(plat_window_of(s), ctx);
                plat_window_layout(s, &l);
                plat_composite(&l);
                if (plat_window_of(s) == mw) menu_draw(l.ww, l.wh);
                SDL_GL_SwapWindow(plat_window_of(s));
            }
            SDL_GL_MakeCurrent(win, ctx);
        }
        pace_to(plat_ticks_ns(), 100);   /* 60 fps: the rest of the 16.667 ms frame (none while the swap paces) */
    }
    plat_rumble_pause_set(RMB_PAUSE_MENU, 0);
    pace_restart();   /* no catch-up burst after the pause, and no false "fast frame" for the vsync lock */
}

/* ---------------------------------------------------------------------------------------------
 * Name entry: the 3DS software keyboard (sdk/services.c func_003E426C, e.g. Rename on the file
 * select; GitHub #39). A box over the paused game, like the Esc menu: type on the keyboard (on
 * Android the system's on-screen keyboard opens), or with a controller: D-pad Up / Down change the
 * last letter, Right or A adds one, Left or B deletes, Start confirms, Select / Back cancels
 * (= keep the old text). The old text is shown; the first letter typed replaces it. The game thread that asked waits; another thread presents meanwhile. */
static char g_ne_text[64], g_ne_old[64];
static unsigned g_ne_max;
static volatile int g_ne_state;   /* 0 idle, 1 asked, 2 running, 3 done */
static int g_ne_ok, g_ne_fresh;   /* fresh: the old text is shown; the first letter replaces it */
static SDL_Mutex *g_ne_mu;
static SDL_Condition *g_ne_cv;
static const char ne_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 .-'!?";

static void ne_add(char c) {
    if (g_ne_fresh) g_ne_text[0] = 0, g_ne_fresh = 0;
    size_t n = strlen(g_ne_text);
    if (n < g_ne_max && n + 1 < sizeof g_ne_text && c >= 0x20 && c < 0x7F) g_ne_text[n] = c, g_ne_text[n + 1] = 0;
}
static void ne_del(void) {
    if (g_ne_fresh) { g_ne_text[0] = 0, g_ne_fresh = 0; return; }
    size_t n = strlen(g_ne_text);
    if (n) g_ne_text[n - 1] = 0;
}
static void ne_cycle(int d) {   /* the last letter through ne_chars */
    g_ne_fresh = 0;
    size_t n = strlen(g_ne_text);
    if (!n) { ne_add(d > 0 ? 'A' : '!'); return; }
    const char *p = strchr(ne_chars, g_ne_text[n - 1]);
    int k = p ? (int)(p - ne_chars) : 0, m = (int)sizeof ne_chars - 1;
    g_ne_text[n - 1] = ne_chars[((k + d) % m + m) % m];
}
static int g_ne_open;
static void ne_finish(int ok) {
    g_ne_ok = ok;
    if (!ok) snprintf(g_ne_text, sizeof g_ne_text, "%s", g_ne_old);
    g_ne_open = 0;
}
static void ne_event(const SDL_Event *e) {
    switch (e->type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED: g_quit_req = 1; ne_finish(0); return;
    case SDL_EVENT_TEXT_INPUT:
        for (const char *t = e->text.text; *t; t++) ne_add(*t);   /* ASCII only (the game's name font) */
        return;
    case SDL_EVENT_KEY_DOWN:
        switch (e->key.key) {
        case SDLK_RETURN: case SDLK_KP_ENTER: ne_finish(1); break;
        case SDLK_ESCAPE: case SDLK_AC_BACK: ne_finish(0); break;
        case SDLK_BACKSPACE: ne_del(); break;
        case SDLK_UP: ne_cycle(-1); break;
        case SDLK_DOWN: ne_cycle(1); break;
        default: break;
        }
        return;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        switch (e->gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: ne_cycle(-1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: ne_cycle(1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: case SDL_GAMEPAD_BUTTON_SOUTH: ne_add('A'); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: case SDL_GAMEPAD_BUTTON_EAST: ne_del(); break;
        case SDL_GAMEPAD_BUTTON_START: ne_finish(1); break;
        case SDL_GAMEPAD_BUTTON_BACK: ne_finish(0); break;
        default: break;
        }
        return;
    default:
        input_handle_event(e);   /* controller hotplug etc. */
        if (e->type == SDL_EVENT_WINDOW_MOVED || e->type == SDL_EVENT_WINDOW_RESIZED) plat_window_geom_event(e->window.windowID);
        if (e->type == SDL_EVENT_WINDOW_DISPLAY_CHANGED || e->type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED) plat_check_display_vsync();
        if (e->type == SDL_EVENT_WINDOW_FOCUS_LOST || e->type == SDL_EVENT_WINDOW_FOCUS_GAINED ||
            e->type == SDL_EVENT_WINDOW_MINIMIZED || e->type == SDL_EVENT_WINDOW_RESTORED)
            plat_rumble_focus_sync();
        return;
    }
}
static void ne_draw(int ww, int wh) {
    float s = ww / (MENU_FONT_W * 46.0f);
    if (s < 1.0f) s = 1.0f;
    if (s > 3.0f) s = 3.0f;
    float cw = MENU_FONT_W * s, th = MENU_FONT_H * s, row = th * 1.8f;
    static const char *const hint1 = "Type a name, Enter to confirm, Esc to cancel";
    static const char *const hint2 = "Pad: Up/Down letter  Right/A add  Left/B delete  Start OK";
    float pw = 60 * cw * 0.8f;
    if (pw > ww - 2 * cw) pw = ww - 2 * cw;
    float px = (ww - pw) * 0.5f, py = wh * 0.12f, ph = row * 4.2f;
    char box[80];
    snprintf(box, sizeof box, "%s%s", g_ne_text, (SDL_GetTicks() / 500) % 2 ? "_" : " ");
    menu_nv = 0;
    menu_rect(0, 0, (float)ww, (float)wh, 0, 0, 0, 0.45f);
    menu_rect(px, py, pw, ph, 0.08f, 0.10f, 0.12f, 0.96f);
    menu_rect(px, py, pw, 2 * s, 0.85f, 0.70f, 0.25f, 1);
    menu_text(px + cw, py + row * 0.4f, s, "Name", 1.0f, 0.9f, 0.6f, 1);
    menu_rect(px + cw, py + row * 1.3f, pw - 2 * cw, row, 0.0f, 0.0f, 0.0f, 0.8f);
    float tc = g_ne_fresh ? 0.6f : 1.0f;   /* the old text, until the first letter replaces it */
    menu_text(px + cw * 1.5f, py + row * 1.3f + (row - th) * 0.5f, s, box, tc, tc, tc, 1);
    float hs = s * 0.7f;
    menu_text(px + cw, py + row * 2.6f, hs, hint1, 0.65f, 0.65f, 0.65f, 1);
    menu_text(px + cw, py + row * 3.3f, hs, hint2, 0.65f, 0.65f, 0.65f, 1);
    menu_flush(ww, wh);
}
static void ne_run(void) {
    plat_rumble_pause_set(RMB_PAUSE_NE, 1);
    menu_gl_init();
    SDL_Window *tw = g_separate ? plat_window_of(SCREEN_TOP) : win;
    SDL_StartTextInput(tw);
    g_ne_open = 1;
    while (g_ne_open) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) ne_event(&e);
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
        pace_to(plat_ticks_ns(), 100);   /* 60 fps: the rest of the 16.667 ms frame (none while the swap paces) */
    }
    SDL_StopTextInput(tw);
    plat_rumble_pause_set(RMB_PAUSE_NE, 0);
    pace_restart();   /* no catch-up burst after the pause, and no false "fast frame" for the vsync lock */
}
/* plat_end_frame: a name entry asked from another thread */
static void ne_service(void) {
    if (g_ne_state != 1) return;
    g_ne_state = 2;
    ne_run();
    SDL_LockMutex(g_ne_mu);
    g_ne_state = 3;
    SDL_BroadcastCondition(g_ne_cv);
    SDL_UnlockMutex(g_ne_mu);
}
/* (initial text, out, out size, max letters) -> 1 entered, 0 cancelled (out = initial), -1 no window */
int plat_text_entry(const char *initial, char *out, size_t n, unsigned max_len) {
    if (!win || !ctx || !n) return -1;
    if (!g_ne_mu) { g_ne_mu = SDL_CreateMutex(); g_ne_cv = SDL_CreateCondition(); }
    if (!g_ne_mu || !g_ne_cv) return -1;
    g_ne_max = max_len && max_len < sizeof g_ne_text - 1 ? max_len : sizeof g_ne_text - 1;
    snprintf(g_ne_old, sizeof g_ne_old, "%s", initial ? initial : "");
    snprintf(g_ne_text, sizeof g_ne_text, "%s", g_ne_old);
    g_ne_fresh = 1;
    fprintf(stderr, "name entry: open (\"%s\", up to %u letters)\n", g_ne_old, g_ne_max);
    if (SDL_GL_GetCurrentContext() == ctx) {   /* the presenting thread itself */
        ne_run();
    } else {
        SDL_LockMutex(g_ne_mu);
        g_ne_state = 1;
        albw_sched_block_begin();   /* let the other game threads (and the presenter) run */
        while (g_ne_state != 3) SDL_WaitCondition(g_ne_cv, g_ne_mu);
        g_ne_state = 0;
        SDL_UnlockMutex(g_ne_mu);
        albw_sched_block_end();
    }
    snprintf(out, n, "%s", g_ne_text);
    return g_ne_ok;
}
