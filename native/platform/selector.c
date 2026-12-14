/* Single-screen bottom-screen selector (included by platform.c; BOOT_LOG 160ab).
 *
 * In single-screen mode the bottom screen (map, Items, Gear) is shown in place of the top one and
 * there is no mouse on a controller: the D-pad (or a circle-pad flick) moves a selector between the
 * page's touch targets and A taps the one under it. The selector is the user's grid-selector
 * graphic (native/platform/assets/grid-selector.png, embedded by selector_img.h) drawn as an
 * overlay on the bottom screen's image, not a pointer. The page is recognised every frame from pixels
 * of the bottom screen: Gear (red frame), Items (the greige rim of its grid), a dungeon map (blue-grey
 * frame), the world map (orange scroll top left; on both maps the bell button bottom left once Link has
 * the bell: its yellow icon), else another page with
 * controls of its own (the bell's warp menu), where the D-pad and A go to the game. Targets are in 3DS bottom
 * screen pixels (320 x 240, origin top left), measured on the game's pages. */
#include "selector_img.h"

/* the platform blit with a texture sub-rectangle (uvr = u0, v0, du, dv) */
static const char *SEL_VS =
    "#version 330 core\n"
    "uniform vec4 rect; uniform vec4 uvr; out vec2 uv;\n"
    "void main(){ vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1); uv = uvr.xy + p * uvr.zw;\n"
    "  gl_Position = vec4(rect.xy + p * rect.zw, 0, 1); }\n";

typedef struct { int16_t x, y, w, h; uint8_t native; } SelTarget;   /* centre, size; native: the game draws its own cursor there */

static const SelTarget SEL_MAP[] = {
    {22, 20, 40, 40, 0},                        /* + (pins) */
    {22, 72, 40, 40, 0},                        /* Maiamai Map icon (once Link has the map; Mother Maiamai asks for a tap) */
    {22, 142, 36, 40, 0},                       /* pin counter */
    {288, 135, 46, 46, 0},                      /* Y item slot */
    /* Hyrule / Lorule switch (GitHub #72; Gm_FieldMap L_MapSwitch_00). Offered before Lorule too (the game has an
       "Invalid" look for it): the tap point is right of the map's own touch area (B_AreaMap_00, x 53..237), so a
       tap there does nothing to the map */
    {247, 178, 40, 40, 0},
    {80, 226, 156, 26, 0}, {240, 226, 156, 26, 0}, /* Gear / Items tabs */
};
/* the map page once Link has the bell (Irene's weather-vane warp): a bell button bottom left, the
   Gear / Items tabs move right and get narrower */
static const SelTarget SEL_MAP_BELL[] = {
    {22, 20, 40, 40, 0},                        /* + (pins) */
    {22, 72, 40, 40, 0},                        /* Maiamai Map icon (once Link has the map; Mother Maiamai asks for a tap) */
    {22, 142, 36, 40, 0},                       /* pin counter */
    {288, 135, 46, 46, 0},                      /* Y item slot */
    {247, 178, 40, 40, 0},                      /* Hyrule / Lorule switch (GitHub #72) */
    {28, 226, 52, 26, 0},                       /* bell */
    {124, 226, 124, 26, 0}, {255, 226, 128, 26, 0}, /* Gear / Items tabs */
};
/* a dungeon's map: floor buttons on the left instead of the pins, with the scroll arrows above and below
   them (greyed, and a tap does nothing, when there are no more floors that way); wide Gear / Items tabs */
static const SelTarget SEL_DUNGEON[] = {
    {35, 20, 44, 26, 0},                                         /* floor scroll up (GitHub #67) */
    {35, 54, 62, 34, 0}, {35, 97, 62, 34, 0}, {35, 139, 62, 34, 0},   /* floors */
    {35, 180, 44, 26, 0},                                        /* floor scroll down (GitHub #67) */
    {288, 138, 46, 46, 0},                                       /* Y item slot */
    {80, 226, 156, 26, 0}, {240, 226, 156, 26, 0},                  /* Gear / Items tabs */
};
/* a dungeon's map once Link has the bell: the same bell button and narrower tabs as the world map (GitHub #43) */
static const SelTarget SEL_DUNGEON_BELL[] = {
    {35, 20, 44, 26, 0},                                         /* floor scroll up (GitHub #67) */
    {35, 54, 62, 34, 0}, {35, 97, 62, 34, 0}, {35, 139, 62, 34, 0},   /* floors */
    {35, 180, 44, 26, 0},                                        /* floor scroll down (GitHub #67) */
    {288, 138, 46, 46, 0},                                       /* Y item slot */
    {28, 226, 52, 26, 0},                                        /* bell */
    {124, 226, 124, 26, 0}, {255, 226, 128, 26, 0},                 /* Gear / Items tabs */
};
/* a dungeon with two floors (Swamp Palace...): two buttons, no scroll arrows. The game centres its floor buttons
   (43 px apart) on the slide area at y 100 of Gm_MainSystemDungeonMapB, so two sit half a step either side of
   the three-floor middle one (GitHub #92) */
static const SelTarget SEL_DUNGEON2[] = {
    {35, 76, 62, 34, 0}, {35, 118, 62, 34, 0},                    /* floors */
    {288, 138, 46, 46, 0},                                       /* Y item slot */
    {80, 226, 156, 26, 0}, {240, 226, 156, 26, 0},                  /* Gear / Items tabs */
};
static const SelTarget SEL_DUNGEON2_BELL[] = {
    {35, 76, 62, 34, 0}, {35, 118, 62, 34, 0},                    /* floors */
    {288, 138, 46, 46, 0},                                       /* Y item slot */
    {28, 226, 52, 26, 0},                                        /* bell */
    {124, 226, 124, 26, 0}, {255, 226, 128, 26, 0},                 /* Gear / Items tabs */
};
/* a dungeon map with a single floor button, centred on the slide area */
static const SelTarget SEL_DUNGEON1[] = {
    {35, 97, 62, 34, 0},                                         /* floor */
    {288, 138, 46, 46, 0},                                       /* Y item slot */
    {80, 226, 156, 26, 0}, {240, 226, 156, 26, 0},                  /* Gear / Items tabs */
};
static const SelTarget SEL_DUNGEON1_BELL[] = {
    {35, 97, 62, 34, 0},                                         /* floor */
    {288, 138, 46, 46, 0},                                       /* Y item slot */
    {28, 226, 52, 26, 0},                                        /* bell */
    {124, 226, 124, 26, 0}, {255, 226, 128, 26, 0},                 /* Gear / Items tabs */
};
static const SelTarget SEL_ITEMS[] = {
    {33, 27, 46, 44, 1}, {80, 27, 46, 44, 1}, {127, 27, 46, 44, 1}, {174, 27, 46, 44, 1}, {221, 27, 46, 44, 1},
    {33, 72, 46, 44, 1}, {80, 72, 46, 44, 1}, {127, 72, 46, 44, 1}, {174, 72, 46, 44, 1}, {221, 72, 46, 44, 1},
    {33, 117, 46, 44, 1}, {80, 117, 46, 44, 1}, {127, 117, 46, 44, 1}, {174, 117, 46, 44, 1}, {221, 117, 46, 44, 1},
    {33, 162, 46, 44, 1}, {80, 162, 46, 44, 1}, {127, 162, 46, 44, 1}, {174, 162, 46, 44, 1}, {221, 162, 46, 44, 1},
    {285, 135, 50, 50, 0},                      /* Y item slot */
    {160, 226, 300, 26, 0},                     /* Close */
};
static const SelTarget SEL_GEAR[] = {
    {37, 40, 40, 40, 0}, {82, 40, 40, 40, 0}, {125, 40, 40, 40, 0},                       /* sword, tunic, - */
    {37, 92, 40, 40, 0}, {80, 92, 40, 40, 0}, {122, 92, 40, 40, 0},                       /* rings */
    {37, 133, 40, 40, 0}, {80, 133, 40, 40, 0}, {122, 133, 40, 40, 0},
    {232, 26, 30, 32, 0}, {185, 40, 30, 32, 0}, {285, 40, 30, 32, 0}, {232, 63, 30, 30, 0},  /* pendants etc. */
    {169, 95, 28, 32, 0}, {208, 101, 30, 30, 0}, {256, 101, 30, 30, 0}, {298, 95, 28, 32, 0},
    {202, 140, 30, 32, 0}, {262, 140, 30, 32, 0},
    {33, 178, 40, 36, 0},                                                            /* heart */
    {85, 178, 40, 24, 0}, {127, 178, 40, 24, 0}, {165, 178, 40, 24, 0}, {205, 178, 40, 24, 0}, {245, 178, 40, 24, 0}, {285, 178, 40, 24, 0},
    {160, 226, 300, 26, 0},                                                          /* Close */
};
/* the world map dimmed by a cutscene with only the Maiamai Map icon lit (Mother Maiamai: "tap the Maiamai
   Map icon on your Touch Screen"): that icon is the one target */
static const SelTarget SEL_MAIAMAI[] = {
    {22, 72, 40, 40, 0},
};
enum { SEL_PAGE_MAP, SEL_PAGE_ITEMS, SEL_PAGE_GEAR, SEL_PAGE_MAP_BELL, SEL_PAGE_DUNGEON, SEL_PAGE_MAIAMAI, SEL_PAGE_DUNGEON_BELL,
       SEL_PAGE_DUNGEON2, SEL_PAGE_DUNGEON2_BELL, SEL_PAGE_DUNGEON1, SEL_PAGE_DUNGEON1_BELL,
       SEL_PAGE_OTHER /* a page with controls of its own (the bell's warp menu): input passes through */ };
static const struct { const SelTarget *t; int n; } SEL_PAGES[SEL_PAGE_OTHER] = {
    {SEL_MAP, (int)(sizeof SEL_MAP / sizeof *SEL_MAP)},
    {SEL_ITEMS, (int)(sizeof SEL_ITEMS / sizeof *SEL_ITEMS)},
    {SEL_GEAR, (int)(sizeof SEL_GEAR / sizeof *SEL_GEAR)},
    {SEL_MAP_BELL, (int)(sizeof SEL_MAP_BELL / sizeof *SEL_MAP_BELL)},
    {SEL_DUNGEON, (int)(sizeof SEL_DUNGEON / sizeof *SEL_DUNGEON)},
    {SEL_MAIAMAI, (int)(sizeof SEL_MAIAMAI / sizeof *SEL_MAIAMAI)},
    {SEL_DUNGEON_BELL, (int)(sizeof SEL_DUNGEON_BELL / sizeof *SEL_DUNGEON_BELL)},
    {SEL_DUNGEON2, (int)(sizeof SEL_DUNGEON2 / sizeof *SEL_DUNGEON2)},
    {SEL_DUNGEON2_BELL, (int)(sizeof SEL_DUNGEON2_BELL / sizeof *SEL_DUNGEON2_BELL)},
    {SEL_DUNGEON1, (int)(sizeof SEL_DUNGEON1 / sizeof *SEL_DUNGEON1)},
    {SEL_DUNGEON1_BELL, (int)(sizeof SEL_DUNGEON1_BELL / sizeof *SEL_DUNGEON1_BELL)},
};
/* the dungeon map's floor layout (3 = three or more floors with scroll arrows, 2, 1): the reading that is used,
   and a new one waiting to be seen on SEL_FLOORS_HOLD readings in a row before it replaces it (the page fading
   in has little contrast anywhere, which reads as fewer floors for a frame or two) */
#define SEL_FLOORS_HOLD 3
static int g_sel_floors = 3, g_sel_floors_new, g_sel_floors_seen;

static int g_sel_page, g_sel_idx, g_sel_on;
static int g_sel_warp, g_sel_warp_ok;      /* the bell's warp map is up / its "A OK" button is offered */
static int g_sel_close_in;                 /* frames until the bottom screen is put away (warp confirmed) */
static int g_sel_x = 160, g_sel_y = 120;   /* last selected centre (kept across pages) */
static int g_sel_touch;                    /* A held: touch at the target */
static int g_sel_autotap;                  /* frames of a tap when moving onto a native-cursor target */
static int g_sel_arrive;                   /* frames until the Items page, just opened, gets that tap */
static uint32_t g_sel_prev;
static GLuint g_sel_tex;
static int g_sel_fresh;                    /* the page was recognised since the bottom screen came up (sel_composite) */
static uint32_t g_sel_cell_tag;            /* the Items cell whose bracket corner was last read (SEL_CELL_TAG), 0 = none */
static int g_sel_cell_lit;                 /* ... and the game's bracket was drawn there */
static int g_sel_bell, g_sel_wood_frames;
#define SEL_CELL_TAG(page, idx) (0x80000000u | (uint32_t)(page) << 16 | (uint32_t)(idx))

static void sel_ss_loaded(void) {
    g_sel_fresh = 0;
    g_sel_on = 0;
    g_sel_warp = g_sel_warp_ok = 0;
    g_sel_close_in = 0;
    g_sel_touch = g_sel_autotap = g_sel_arrive = 0;
    g_sel_cell_tag = 0;
    g_sel_cell_lit = 0;
    g_sel_bell = 0;
    g_sel_wood_frames = 0;
    g_sel_floors = 3;
    g_sel_floors_new = g_sel_floors_seen = 0;
}

static int sel_active(void) { return plat_single_screen_active() && g_layout_cfg.show_bottom && !g_ss_front; }

static int sel_nearest(int page, int x, int y) {
    const SelTarget *t = SEL_PAGES[page].t;
    int best = 0;
    long bd = -1;
    for (int i = 0; i < SEL_PAGES[page].n; i++) {
        long dx = t[i].x - x, dy = t[i].y - y, d = dx * dx + dy * dy;
        if (bd < 0 || d < bd) { bd = d; best = i; }
    }
    return best;
}

/* the target nearest in direction (dx, dy): ahead along that axis, the side offset counted double */
static int sel_step(int page, int cur, int dx, int dy) {
    const SelTarget *t = SEL_PAGES[page].t;
    int best = cur;
    long bs = -1;
    for (int i = 0; i < SEL_PAGES[page].n; i++) {
        if (i == cur) continue;
        long ax = t[i].x - t[cur].x, ay = t[i].y - t[cur].y;
        long along = ax * dx + ay * dy, side = dx ? ay : ax;
        if (along <= 4 || along * 17 < (side < 0 ? -side : side) * 10) continue;   /* ~60 degree cone */
        long s = along + 2 * (side < 0 ? -side : side);
        if (bs < 0 || s < bs) { bs = s; best = i; }
    }
    return best;
}

/* plat_poll: D-pad / circle-pad flicks move, A taps (both taken from the game while active) */
static void sel_input(PlatInput *pin) {
    if (!sel_active() || !g_sel_fresh) {
        g_sel_on = 0;
        g_sel_touch = 0;
        g_sel_prev = pin->held;
        return;
    }
    if (g_sel_close_in > 0 && --g_sel_close_in == 0 && g_layout_cfg.show_bottom) {
        g_sel_warp = g_sel_warp_ok = 0;
        plat_single_screen_flip();   /* the warp was confirmed: show the scene (Irene arriving) */
        g_sel_prev = pin->held;
        return;
    }
    if (g_sel_page == SEL_PAGE_OTHER) {   /* the game's own menu (bell warp list): D-pad and A are its */
        /* the warp map with a destination picked: A (or a tap on "A OK") confirms the warp; the game keeps
         * the warp map on the bottom screen while Irene flies in, so put the panel away after it (user) */
        uint32_t edge = pin->held & ~g_sel_prev;
        int tap_ok = pin->touch && pin->touch_x >= 200 && pin->touch_y >= 212;
        if (g_sel_warp && g_sel_warp_ok && ((edge & KEY_A) || tap_ok) && !g_sel_close_in) {
            g_sel_close_in = 3;
            if (getenv("ALBW_SEL_TRACE")) fprintf(stderr, "selector: f=%ld warp confirmed: bottom screen closes\n", g_plat_frames);
        }
        g_sel_on = 0;
        g_sel_touch = 0;
        g_sel_prev = pin->held;
        return;
    }
    if (!g_sel_on) { g_sel_on = 1; g_sel_idx = sel_nearest(g_sel_page, g_sel_x, g_sel_y); }
    const uint32_t up = KEY_DUP | KEY_CPAD_UP, down = KEY_DDOWN | KEY_CPAD_DOWN;
    const uint32_t left = KEY_DLEFT | KEY_CPAD_LEFT, right = KEY_DRIGHT | KEY_CPAD_RIGHT;
    uint32_t held = pin->held, edge = held & ~g_sel_prev;
    g_sel_prev = held;
    int n = SEL_PAGES[g_sel_page].n;
    if (g_sel_idx >= n) g_sel_idx = n - 1;
    int dx = (edge & right) ? 1 : (edge & left) ? -1 : 0;
    int dy = (edge & down) ? 1 : (edge & up) ? -1 : 0;
    int was = g_sel_idx;
    if (dx) g_sel_idx = sel_step(g_sel_page, g_sel_idx, dx, 0);
    if (dy) g_sel_idx = sel_step(g_sel_page, g_sel_idx, 0, dy);
    /* the game draws its own cursor on these (Items grid): select by a short tap so it follows */
    if (g_sel_idx != was && SEL_PAGES[g_sel_page].t[g_sel_idx].native) g_sel_autotap = 4;
    /* the Items page has just opened with the game's cursor elsewhere: the same tap, once the page has
       faded in, brings it here (two cursors were shown). A move or A meanwhile makes it unnecessary. */
    if (g_sel_arrive > 0) {
        if (g_sel_page != SEL_PAGE_ITEMS || g_sel_idx != was || (held & KEY_A)) g_sel_arrive = 0;
        else if (--g_sel_arrive == 0 && SEL_PAGES[g_sel_page].t[g_sel_idx].native) g_sel_autotap = 4;
    }
    const SelTarget *t = &SEL_PAGES[g_sel_page].t[g_sel_idx];
    g_sel_x = t->x;
    g_sel_y = t->y;
    {   /* ALBW_SEL_TRACE=1: page / target changes and taps */
        static int lp = -1, li = -1, la;
        int tap = (held & KEY_A) != 0;
        if ((lp != g_sel_page || li != g_sel_idx || la != tap) && getenv("ALBW_SEL_TRACE"))
            fprintf(stderr, "selector: page %s target %d at %d,%d%s\n", g_sel_page == SEL_PAGE_GEAR ? "gear" : g_sel_page == SEL_PAGE_ITEMS ? "items" : g_sel_page == SEL_PAGE_DUNGEON ? "dungeon" : g_sel_page == SEL_PAGE_DUNGEON_BELL ? "dungeon+bell" : g_sel_page == SEL_PAGE_DUNGEON2 ? "dungeon2" : g_sel_page == SEL_PAGE_DUNGEON2_BELL ? "dungeon2+bell" : g_sel_page == SEL_PAGE_DUNGEON1 ? "dungeon1" : g_sel_page == SEL_PAGE_DUNGEON1_BELL ? "dungeon1+bell" : g_sel_page == SEL_PAGE_MAP_BELL ? "map+bell" : g_sel_page == SEL_PAGE_MAIAMAI ? "maiamai" : "map",
                    g_sel_idx, t->x, t->y, tap ? " TAP" : "");
        lp = g_sel_page; li = g_sel_idx; la = tap;
    }
    g_sel_touch = (held & KEY_A) != 0;
    if (g_sel_autotap > 0) g_sel_autotap--;
    if (g_sel_touch || g_sel_autotap > 0) {
        pin->touch = 1;
        pin->touch_x = t->x;
        pin->touch_y = t->y;
        held |= KEY_TOUCH;
    }
    pin->held = held & ~(up | down | left | right | KEY_A);
    pin->cpad_x = pin->cpad_y = 0;
}

/* the greige of the Items panel's rim (about 178, 155, 114): the dungeon map there is blue-grey, the world
   map orange, the Gear page red */
static int sel_is_items_rim(const uint8_t *p) { return p[0] > 150 && p[0] < 210 && p[1] > 130 && p[1] < 185 && p[2] > 85 && p[2] < 145; }

/* plat_composite (the screens were just drawn into the window): recognise the page from the bottom
 * screen's target, draw the selector over the bottom screen's place in the window.
 * Not in render_scanout / plat_end_frame: save states resume inside those (their code must stay). */
static __attribute__((noinline)) void sel_composite(const Layout *l, GLuint restore_fbo) {
    Readback *rb = &g_rb[RB_SEL];
    if (!sel_active() || !l->visible[SCREEN_BOTTOM]) { rb_cancel(rb); g_sel_fresh = 0; return; }
    const Target *bt = &screens[SCREEN_BOTTOM];
    int w = bt->w, h = bt->h;
    if (w <= 0 || h <= 0) { rb_cancel(rb); g_sel_fresh = 0; return; }
    {   /* every frame: the screen has just come up, or its page has just changed, and the selector takes that
           page's place and size within a few frames (looking every 10th frame left the old page's size on
           screen). The pixels are read into a Readback (platform.c) and judged when they arrive, 1-3 frames
           later: [0] a, [4..12] b, [16] c, [20] d, [24] mi, [28] ws[0], [32] ws[1], [36] wood_ref,
           two bell-gap rows, the "A OK" block, then the selected Items cell's bracket corner (tagged with that cell) */
        /* FL: a column of the dungeon map's floor strip above the first floor button (x 35, y 12..48 every 4): the
           up arrow and a button frame (three or more floors), or plain panel (two floors). Contrast, not colour:
           texture packs repaint both (the 4K pack's panel reads about 103..131 there, Tower of Hera's 74..206) */
        /* FL2: the same column at y 56..72, where the two-floor layout's first button begins (its frame's dark top
           edge at about y 62) and the one-floor layout has plain panel down to its button at y 80 */
        enum { SEL_P_A = 0, SEL_P_B = 1, SEL_P_C = 4, SEL_P_D = 5, SEL_P_MI = 6, SEL_P_WS = 7, SEL_P_WD = 9, SEL_P_FL = 10,
               SEL_P_FL_N = 10, SEL_P_FL2 = SEL_P_FL + SEL_P_FL_N, SEL_P_FL2_N = 5, SEL_P_N = SEL_P_FL2 + SEL_P_FL2_N };
        int gx0 = 57 * w / 320, gw = 61 * w / 320 - gx0;
        if (gw < 1) gw = 1;
        if (gw > 64) gw = 64;
        size_t gap0_off = SEL_P_N * 4;
        size_t gap1_off = gap0_off + (size_t)gw * 4;
        /* the "A OK" label: a block over it (x 244..263, y 221..230), dark letters counted (only wood otherwise) */
        int bx = 244 * w / 320, by = h - 1 - 230 * h / 240, bw = 20 * w / 320, bh = 10 * h / 240;
        if (bw > 64) bw = 64;
        if (bh > 32) bh = 32;
        size_t blk_off = gap1_off + (size_t)gw * 4, cell_off = blk_off + (bw > 0 && bh > 0 ? (size_t)bw * bh * 4 : 0);
        const SelTarget *ct = NULL;   /* the selected target, when the game draws its own cursor there */
        uint32_t ctag = 0;
        if (g_sel_page != SEL_PAGE_OTHER) {
            int ci = g_sel_idx < SEL_PAGES[g_sel_page].n ? g_sel_idx : 0;
            if (SEL_PAGES[g_sel_page].t[ci].native) ct = &SEL_PAGES[g_sel_page].t[ci], ctag = SEL_CELL_TAG(g_sel_page, ci);
        }
        if (rb_begin(rb, cell_off + (ct ? 4 : 0), ctag)) {
            static const int x[3] = {80, 130, 176};
            glBindFramebuffer(0x8CA8 /* GL_READ_FRAMEBUFFER */, bt->fbo);
            rb_px(rb, SEL_P_A * 4, 300 * w / 320, h - 1 - 60 * h / 240, 1, 1);
            for (int i = 0; i < 3; i++) rb_px(rb, (SEL_P_B + i) * 4, x[i] * w / 320, h - 1 - 196 * h / 240, 1, 1);
            rb_px(rb, SEL_P_C * 4, 28 * w / 320, h - 1 - 226 * h / 240, 1, 1);
            rb_px(rb, SEL_P_D * 4, 5 * w / 320, h - 1 - 5 * h / 240, 1, 1);
            rb_px(rb, SEL_P_MI * 4, 22 * w / 320, h - 1 - 72 * h / 240, 1, 1);
            rb_px(rb, SEL_P_WS * 4, 40 * w / 320, h - 1 - 120 * h / 240, 1, 1);
            rb_px(rb, (SEL_P_WS + 1) * 4, 25 * w / 320, h - 1 - 120 * h / 240, 1, 1);
            rb_px(rb, SEL_P_WD * 4, 75 * w / 320, h - 1 - 238 * h / 240, 1, 1);
            for (int i = 0; i < SEL_P_FL_N; i++) rb_px(rb, (SEL_P_FL + i) * 4, 35 * w / 320, h - 1 - (12 + 4 * i) * h / 240, 1, 1);
            for (int i = 0; i < SEL_P_FL2_N; i++) rb_px(rb, (SEL_P_FL2 + i) * 4, 35 * w / 320, h - 1 - (56 + 4 * i) * h / 240, 1, 1);
            rb_px(rb, gap0_off, gx0, h - 1 - 216 * h / 240, gw, 1);
            rb_px(rb, gap1_off, gx0, h - 1 - 238 * h / 240, gw, 1);
            rb_px(rb, blk_off, bx, by, bw, bh);
            /* the game's bracket marks the selected Items cell (only cells holding an item): its bottom-right
               corner is light just outside the cell (x + 27, y + 19) */
            if (ct) rb_px(rb, cell_off, (ct->x + 27) * w / 320, h - 1 - (ct->y + 19) * h / 240, 1, 1);
            glBindFramebuffer(GL_FRAMEBUFFER, restore_fbo);
            rb_end(rb);
        }
        uint32_t rtag = 0;
        const uint8_t *px = rb_poll(rb, &rtag);
        if (px) {   /* something new arrived (else the page stays as last recognised) */
            g_sel_fresh = 1;
            g_sel_cell_tag = rtag;
            g_sel_cell_lit = rtag && px[cell_off] > 210 && px[cell_off + 2] > 155;
            const uint8_t *a = px + SEL_P_A * 4, *c = px + SEL_P_C * 4, *d = px + SEL_P_D * 4;   /* d: top-left corner */
            /* the Items grid's panel, its rim below the last row: no item is drawn there (the middle of the grid,
               checked before, is a bottle's cell in some games: the page was not recognised). The X / Y bubble of
               the game's cursor reaches the rim, so two of three spots count */
            int rim = 0;
            for (int i = 0; i < 3; i++) rim += sel_is_items_rim(px + (SEL_P_B + i) * 4);
            /* c: bell icon, pure yellow; d: map frame colour; mi: the Maiamai Map icon's gold (about 230, 146, 3 lit) */
            const uint8_t *mi = px + SEL_P_MI * 4;
            /* the bell's warp map: the scroll rolled at x 40, dark wood left of it */
            const uint8_t *ws[2] = {px + SEL_P_WS * 4, px + (SEL_P_WS + 1) * 4};
            /* the gap between the bell button and the Gear tab (3DS x 57..60, dark in both rows below) against the
               wood of the tab at x 75 (row 238 is below the tab labels). Without the bell the Gear tab covers it. The
               layout, not a texture: texture packs draw the bell in other colours (GitHub #43 / #55, HD pack: bell
               about (181, 112, 9), as orange as the wood), so its icon's yellow alone missed it */
            int gap_min[2] = {255, 255}, wood_ref = px[SEL_P_WD * 4];
            for (int i = 0; i < gw; i++) {
                if (px[gap0_off + (size_t)i * 4] < gap_min[0]) gap_min[0] = px[gap0_off + (size_t)i * 4];
                if (px[gap1_off + (size_t)i * 4] < gap_min[1]) gap_min[1] = px[gap1_off + (size_t)i * 4];
            }
            int ok_dark = 0;
            if (bw > 0 && bh > 0)
                for (int i = 0; i < bw * bh; i++) ok_dark += px[blk_off + (size_t)i * 4] < 120;
            int world_map = d[0] > 200 && d[1] > 140 && d[2] < 110;   /* the orange scroll top left */
            int dungeon = d[2] > 140 && d[2] > d[0] + 10;              /* the blue-grey dungeon frame */
            int floors = g_sel_floors;
            /* contrast in each column (plain panel = no arrow / button there), read only with the page at full
               brightness (the Gear tab's wood, as for the bell below: about 170 lit, the 4K pack included) */
            if (dungeon && wood_ref > 130) {
                int r[2];
                for (int c = 0; c < 2; c++) {
                    int lo = 255 * 3, hi = 0, base = c ? SEL_P_FL2 : SEL_P_FL, nn = c ? SEL_P_FL2_N : SEL_P_FL_N;
                    for (int i = 0; i < nn; i++) {
                        const uint8_t *q = px + (base + i) * 4;
                        int v = q[0] + q[1] + q[2];
                        if (v < lo) lo = v;
                        if (v > hi) hi = v;
                    }
                    r[c] = hi - lo;
                }
                int now = r[0] >= 3 * 45 ? 3 : r[1] >= 3 * 45 ? 2 : 1;
                if (now == g_sel_floors) g_sel_floors_seen = 0;
                else if (now != g_sel_floors_new) g_sel_floors_new = now, g_sel_floors_seen = 1;
                else if (++g_sel_floors_seen >= SEL_FLOORS_HOLD) g_sel_floors = now, g_sel_floors_seen = 0;
                floors = g_sel_floors;
            }
            int map_page = world_map || dungeon;                       /* both have the bell button once Link has it */
            /* the map's bell button: its yellow icon (original textures) or the gap left of the Gear tab means it is there.
               It is taken to be gone only when the Gear tab's wood stays in its place for half a second; anything else
               (the buttons fading in as the page opens, a button held down, the warp menu's Cancel bar passing) leaves
               the map with the layout it had */
            int lit = wood_ref > 130;                                   /* the tabs at full brightness */
            int gap = lit && gap_min[0] * 10 < wood_ref * 6 && gap_min[1] * 10 < wood_ref * 6;
            if (map_page && ((c[0] > 230 && c[1] > 190 && c[2] < 60) || gap)) g_sel_bell = 1, g_sel_wood_frames = 0;
            else if (!map_page || !lit) g_sel_wood_frames = 0;
            else if (++g_sel_wood_frames >= 30) g_sel_bell = 0;
            int page = (a[0] > 90 && a[1] < 45) ? SEL_PAGE_GEAR
                     : rim >= 2 ? SEL_PAGE_ITEMS
                     : dungeon ? (floors == 1 ? (g_sel_bell ? SEL_PAGE_DUNGEON1_BELL : SEL_PAGE_DUNGEON1)
                                  : floors == 2 ? (g_sel_bell ? SEL_PAGE_DUNGEON2_BELL : SEL_PAGE_DUNGEON2)
                                                : (g_sel_bell ? SEL_PAGE_DUNGEON_BELL : SEL_PAGE_DUNGEON))
                     : !world_map && d[0] > 70 && d[0] < 170 && d[1] > 45 && d[1] < 125 && d[2] < 60 &&
                       mi[0] > 190 && mi[1] > 100 && mi[1] < 185 && mi[2] < 50 ? SEL_PAGE_MAIAMAI   /* dimmed map scroll (about 108, 82, 29), icon lit */
                     : !world_map ? SEL_PAGE_OTHER                                    /* no orange map scroll: warp menu */
                     : g_sel_bell ? SEL_PAGE_MAP_BELL : SEL_PAGE_MAP;
            {   /* warp map: dark wood top left (about 72, 47, 19) and left of the scroll, the scroll's orange at x 40 */
                int dark = d[0] > 50 && d[0] < 100 && d[1] > 30 && d[1] < 65 && d[2] < 35 && ws[1][0] < 100 && ws[1][2] < 35;
                int warp = page == SEL_PAGE_OTHER && dark && ws[0][0] > 200 && ws[0][1] > 140 && ws[0][1] < 210 && ws[0][2] < 100;
                int ok = warp && ok_dark >= 4;   /* dark letters of "A OK" (wood there otherwise: about 181) */
                if ((warp != g_sel_warp || ok != g_sel_warp_ok) && getenv("ALBW_SEL_TRACE"))
                    fprintf(stderr, "selector: f=%ld warp map %d, OK offered %d\n", g_plat_frames, warp, ok);
                g_sel_warp = warp;
                g_sel_warp_ok = ok;
            }
            if (page != g_sel_page && getenv("ALBW_SEL_TRACE")) {
                extern long g_plat_frames;
                fprintf(stderr, "selector: f=%ld sees page %d (was %d)\n", g_plat_frames, page, g_sel_page);
            }
            if (page != g_sel_page && page == SEL_PAGE_OTHER) {
                g_sel_page = page;
            } else if (page != g_sel_page) {
                g_sel_page = page;
                g_sel_idx = sel_nearest(page, g_sel_x, g_sel_y);
                const SelTarget *t = &SEL_PAGES[page].t[g_sel_idx];
                g_sel_x = t->x;
                g_sel_y = t->y;
                g_sel_arrive = page == SEL_PAGE_ITEMS ? 20 : 0;
            }
            if (rb->sync && page != SEL_PAGE_OTHER) {
                int ci = g_sel_idx < SEL_PAGES[page].n ? g_sel_idx : 0;
                const SelTarget *nt = &SEL_PAGES[page].t[ci];
                uint32_t want_tag = SEL_CELL_TAG(page, ci);
                if (nt->native && g_sel_cell_tag != want_tag) {
                    uint8_t cpx[4] = {0};
                    glBindFramebuffer(0x8CA8 /* GL_READ_FRAMEBUFFER */, bt->fbo);
                    glReadPixels((nt->x + 27) * w / 320, h - 1 - (nt->y + 19) * h / 240, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, cpx);
                    glBindFramebuffer(GL_FRAMEBUFFER, restore_fbo);
                    g_sel_cell_tag = want_tag;
                    g_sel_cell_lit = cpx[0] > 210 && cpx[2] > 155;
                }
            }
        }
    }
    if (!g_sel_fresh) return;   /* warm-up: no page recognised since the bottom screen came up (1-3 frames) */
    if (g_sel_page == SEL_PAGE_OTHER) return;   /* the game's own menu: no selector */
    if (!g_sel_tex) {
        glGenTextures(1, &g_sel_tex);
        glBindTexture(GL_TEXTURE_2D, g_sel_tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, SELECTOR_W, SELECTOR_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, SELECTOR_RGBA);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    int ti = g_sel_idx < SEL_PAGES[g_sel_page].n ? g_sel_idx : 0;
    const SelTarget *t = &SEL_PAGES[g_sel_page].t[ti];
    /* the game's bracket marks the selected Items cell (read with the page above, for the cell selected
     * then): shown -> no selector of ours; an empty cell, or no reading of this cell yet -> ours */
    if (t->native && g_sel_cell_tag == SEL_CELL_TAG(g_sel_page, ti) && g_sel_cell_lit) return;
    static GLuint prog;
    if (!prog) prog = gl_program(SEL_VS, BLIT_FS);
    float pad = g_sel_touch ? 2.0f : 5.0f;   /* closes in a little while A is held */
    float x0 = t->x - t->w * 0.5f - pad, y0 = t->y - t->h * 0.5f - pad;
    float rw = t->w + 2 * pad, rh = t->h + 2 * pad;
    /* four corners of the graphic at a fixed size (not stretched with the target's shape) */
    float cs = 14.0f;
    if (cs > rw * 0.5f) cs = rw * 0.5f;
    if (cs > rh * 0.5f) cs = rh * 0.5f;
    float sr[4];
    layout_rect_ndc(l, SCREEN_BOTTOM, sr);   /* x, y (bottom left), w, h of the bottom screen */
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(prog);
    GLint lr = glGetUniformLocation(prog, "rect"), lu = glGetUniformLocation(prog, "uvr");
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_sel_tex);
    glBindVertexArray(blit_vao);
    for (int qy = 0; qy < 2; qy++)          /* 0 bottom, 1 top (window up) */
        for (int qx = 0; qx < 2; qx++) {
            float px = qx ? x0 + rw - cs : x0;                 /* 3DS pixels, y down */
            float py = qy ? y0 : y0 + rh - cs;
            const float r4[4] = {sr[0] + px / 320.0f * sr[2], sr[1] + (1.0f - (py + cs) / 240.0f) * sr[3],
                                 cs / 320.0f * sr[2], cs / 240.0f * sr[3]};
            /* image quadrant (texture rows top first): u from qx, v from bottom (1) or top (0.5) */
            const float uv[4] = {qx * 0.5f, qy ? 0.5f : 1.0f, 0.5f, -0.5f};
            glUniform4fv(lr, 1, r4);
            glUniform4fv(lu, 1, uv);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
    glDisable(GL_BLEND);
}
