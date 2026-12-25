/* Android on-screen controls (platform/vpad.c, #included here the way platform.c does, after a small SDL /
 * platform shim): the SCREEN button of single-screen landscape mode (PR #133, finding A3). Start no longer
 * flips to the bottom screen, so without it a touch-only player could not reach the bottom screen at all.
 *
 * Runs the real vpad_layout / vp_hit / vpad_event / vpad_draw, layout.c's layout_compute and platform.c's
 * ss_screen_flips (ALBW_SSFLIP_BLOCK, extracted by tools/run_host_tests.sh, which also checks that plat_poll
 * hands vpad_screen_tap() to in.screen before that decision). Built with -Inative/platform -I<ssflip_block.inc>. */
#include "vpad_shim.inc"
#include "vpad.c"
#include "ssflip_block.inc"   /* ss_screen_flips */

/* ------------------------------------------------------------------ the test */
static int failures;
static char t_case[96];
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "vpad_test: %s:%d [%s]: %s\n", __FILE__, __LINE__, t_case, #c); failures++; } } while (0)

static int t_title_ui, t_ss_front;
/* plat_poll after the events (Android): the on-screen SCREEN button is the SCREEN binding (in.screen), and in
 * single-screen mode it flips the shown screen when ss_screen_flips says so (plat_single_screen_flip), else it
 * goes on to the bottom menu (albw_menu_input). Returns in.screen as the bottom menu would get it. */
static int poll_screen(void) {
    int screen = 0;
    if (vpad_screen_tap()) screen = 1;
    int ss_active = g_layout_cfg.single_screen && !s2_active() && !vpad_portrait_both();
    if (screen && ss_active && ss_screen_flips(t_title_ui, 0, g_layout_cfg.show_bottom, t_ss_front, t_overlay)) {
        g_layout_cfg.show_bottom ^= 1;
        t_ss_front = 0;
        plat_layout_update();
        if (!t_title_ui) screen = 0;
    }
    return screen;
}

static SDL_FingerID t_finger = 1;
static void finger(uint32_t type, SDL_FingerID id, float x, float y) {
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.tfinger.type = type;
    e.tfinger.fingerID = id;
    e.tfinger.x = x / (float)t_ww;
    e.tfinger.y = y / (float)t_wh;
    CHECK(vpad_event(&e) == 1);
}

static int find_btn(const char *label) {
    for (int i = 0; i < vp_nbtn; i++)
        if (!strcmp(vp_btn[i].label, label)) return i;
    return -1;
}

/* a finger down and up at (x, y), then plat_poll's SCREEN step; *keys: the game keys while it was down */
static int tap(float x, float y, uint32_t *keys, int *menu) {
    SDL_FingerID id = t_finger++;
    finger(SDL_EVENT_FINGER_DOWN, id, x, y);
    *keys = vpad_keys();
    finger(SDL_EVENT_FINGER_UP, id, x, y);
    *menu = vpad_menu_tap();
    return poll_screen();
}

static UiRect btn_rect(const VBtn *b) { return (UiRect){b->x - b->w / 2, b->y - b->h / 2, b->w, b->h}; }
static int rects_apart(UiRect a, UiRect b) {
    return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
}
/* distance from (cx, cy) to the rectangle (0 inside) */
static float rect_dist(UiRect r, float cx, float cy) {
    float dx = fmaxf(fmaxf(r.x - cx, 0), cx - (r.x + r.w)), dy = fmaxf(fmaxf(r.y - cy, 0), cy - (r.y + r.h));
    return hypotf(dx, dy);
}

static void setup(int ww, int wh, int single, int show_bottom) {
    layout_defaults(&g_layout_cfg);
    g_layout_cfg.touch_controls = LAYOUT_TOUCH_ON;
    g_layout_cfg.single_screen = single;
    g_layout_cfg.show_bottom = show_bottom;
    t_pads = t_s2 = t_overlay = 0;
    t_title_ui = t_ss_front = 0;
    t_ww = ww, t_wh = wh;
    vp_nf = 0;
    vpad_screen_tap();
    vpad_menu_tap();
    plat_layout_update();
}

/* the SCREEN button where it applies: inside the window, clear of every other control and of the bottom
 * screen (a finger there is the stylus, which vp_hit tries first), and each control's own centre still
 * reaches that control */
static void check_place(void) {
    int s = find_btn("SCREEN");
    CHECK(s >= 0);
    if (s < 0) return;
    const VBtn *b = &vp_btn[s];
    UiRect r = btn_rect(b);
    CHECK(r.x >= 0 && r.y >= 0 && r.x + r.w <= t_ww && r.y + r.h <= t_wh);
    CHECK(r.w >= 0.04f * t_ww && r.h >= 0.06f * t_wh);   /* a target a thumb can find */
    for (int i = 0; i < vp_nbtn; i++) {
        if (i == s) continue;
        const VBtn *o = &vp_btn[i];
        if (o->round) CHECK(rect_dist(r, o->x, o->y) > o->w / 2);
        else CHECK(rects_apart(r, btn_rect(o)));
        CHECK(vp_hit(o->x, o->y, 1) == i);
    }
    CHECK(vp_pr > 0 && rect_dist(r, vp_px, vp_py) > vp_pr * 1.35f);   /* the circle pad's touch area */
    if (g_layout.visible[SCREEN_BOTTOM]) {
        const LayoutRect *bt = &g_layout.r[SCREEN_BOTTOM];
        CHECK(rects_apart(r, (UiRect){bt->x, bt->y, bt->w, bt->h}));
    }
    CHECK(vp_hit(b->x, b->y, 1) == s);
}

/* SCREEN drawn like the other buttons: a rounded box with the idle alpha of L / R / SELECT / START (lit like
 * them while a finger holds it) and its label at a size no smaller than SELECT's */
static void check_draw(void) {
    int s = find_btn("SCREEN"), sel = find_btn("SELECT");
    if (s < 0 || sel < 0) { CHECK(s >= 0 && sel >= 0); return; }
    float idle = -1, held = -1, sel_a = -1, scr_px = -1, sel_px = -1;
    vpad_draw();
    for (int i = 0; i < t_nbox; i++) {
        if (fabsf(t_box[i].r.x - btn_rect(&vp_btn[s]).x) < 0.01f && fabsf(t_box[i].r.y - btn_rect(&vp_btn[s]).y) < 0.01f) idle = t_box[i].a;
        if (fabsf(t_box[i].r.x - btn_rect(&vp_btn[sel]).x) < 0.01f && fabsf(t_box[i].r.y - btn_rect(&vp_btn[sel]).y) < 0.01f) sel_a = t_box[i].a;
    }
    for (int i = 0; i < t_ntext; i++) {
        if (!strcmp(t_text[i].s, "SCREEN")) scr_px = t_text[i].px;
        if (!strcmp(t_text[i].s, "SELECT")) sel_px = t_text[i].px;
    }
    CHECK(idle > 0 && idle == sel_a);
    CHECK(scr_px > 0 && scr_px >= sel_px - 0.01f);
    SDL_FingerID id = t_finger++;
    finger(SDL_EVENT_FINGER_DOWN, id, vp_btn[s].x, vp_btn[s].y);
    vpad_draw();
    for (int i = 0; i < t_nbox; i++)
        if (fabsf(t_box[i].r.x - btn_rect(&vp_btn[s]).x) < 0.01f && fabsf(t_box[i].r.y - btn_rect(&vp_btn[s]).y) < 0.01f) held = t_box[i].a;
    CHECK(held > idle);
    finger(SDL_EVENT_FINGER_UP, id, vp_btn[s].x, vp_btn[s].y);
    vpad_screen_tap();
}

/* a finger that slides onto SCREEN from another button neither fires it nor lights it (review nit 2) */
static void check_slide(void) {
    int s = find_btn("SCREEN"), r = find_btn("R");
    if (s < 0 || r < 0) { CHECK(s >= 0 && r >= 0); return; }
    SDL_FingerID id = t_finger++;
    finger(SDL_EVENT_FINGER_DOWN, id, vp_btn[r].x, vp_btn[r].y);
    CHECK(vpad_keys() == KEY_R);
    finger(SDL_EVENT_FINGER_MOTION, id, vp_btn[s].x, vp_btn[s].y);
    CHECK(vpad_keys() == 0);
    float lit = -1, idle = -1;
    vpad_draw();
    for (int i = 0; i < t_nbox; i++) {
        UiRect br = btn_rect(&vp_btn[s]), bl = btn_rect(&vp_btn[find_btn("L")]);
        if (fabsf(t_box[i].r.x - br.x) < 0.01f && fabsf(t_box[i].r.y - br.y) < 0.01f) lit = t_box[i].a;
        if (fabsf(t_box[i].r.x - bl.x) < 0.01f && fabsf(t_box[i].r.y - bl.y) < 0.01f) idle = t_box[i].a;
    }
    CHECK(lit > 0 && lit == idle);
    finger(SDL_EVENT_FINGER_UP, id, vp_btn[s].x, vp_btn[s].y);
    CHECK(vpad_screen_tap() == 0);
}

/* a held button stays the same button when SCREEN comes or goes under it (the layout is redone every poll,
 * fingers keep a button index): a second display connecting or going, single-screen mode turned on (review
 * nit 1) */
static void check_held_across(int single0, int s2_0, int single1, int s2_1) {
    static const char *const names[] = {"L", "R", "A", "B", "X", "Y", "SELECT", "START", "MENU"};
    for (size_t n = 0; n < sizeof names / sizeof names[0]; n++) {
        g_layout_cfg.single_screen = single0;
        t_s2 = s2_0;
        vp_nf = 0;
        plat_layout_update();
        int b = find_btn(names[n]);
        CHECK(b >= 0);
        if (b < 0) continue;
        uint32_t key = vp_btn[b].key;
        SDL_FingerID id = t_finger++;
        finger(SDL_EVENT_FINGER_DOWN, id, vp_btn[b].x, vp_btn[b].y);
        CHECK(vpad_keys() == key);
        g_layout_cfg.single_screen = single1;
        t_s2 = s2_1;
        plat_layout_update();
        CHECK(vpad_keys() == key);
        CHECK(vp_f[0].what >= 0 && vp_f[0].what < vp_nbtn && !strcmp(vp_btn[vp_f[0].what].label, names[n]));
        finger(SDL_EVENT_FINGER_UP, id, 0, 0);
        vpad_menu_tap();
        vpad_screen_tap();
    }
    t_s2 = 0;
}

static int tap_screen(uint32_t *keys, int *menu) {
    int s = find_btn("SCREEN");
    CHECK(s >= 0);
    if (s < 0) return -1;
    return tap(vp_btn[s].x, vp_btn[s].y, keys, menu);
}

/* the modes a held A B X Y button is taken through in one window size: single-screen with the top screen up, the
 * bottom one, the bottom menu open, a second display, and two screens */
enum { M_TOP, M_BOTTOM, M_MENU, M_S2, M_TWO, M_COUNT };
static void set_mode(int m) {
    g_layout_cfg.single_screen = m != M_TWO;
    g_layout_cfg.show_bottom = m == M_BOTTOM;
    t_overlay = m == M_MENU;
    t_s2 = m == M_S2;
    plat_layout_update();
}
static void face_places(float p[8]) {
    static const char *const names[] = {"A", "B", "X", "Y"};
    for (int i = 0; i < 4; i++) {
        int b = find_btn(names[i]);
        CHECK(b >= 0);
        p[2 * i] = b < 0 ? 0 : vp_btn[b].x, p[2 * i + 1] = b < 0 ? 0 : vp_btn[b].y;
    }
}
static int same_places(const float a[8], const float b[8]) {
    for (int i = 0; i < 8; i++)
        if (fabsf(a[i] - b[i]) > 0.01f) return 0;
    return 1;
}
/* the A B X Y buttons as vpad_draw draws them: a lit one lies under (x, y) */
static int lit_under(float x, float y) {
    float idle = 1e9f;
    vpad_draw();
    for (int i = 2; i < t_ncircle; i++) idle = fminf(idle, t_circle[i].a);   /* 0, 1: the circle pad and its knob */
    for (int i = 2; i < t_ncircle; i++)
        if (t_circle[i].a > idle && hypotf(x - t_circle[i].x, y - t_circle[i].y) <= t_circle[i].r) return 1;
    return 0;
}

/* a finger that holds A, B, X or Y keeps it when the mode changes under it (another finger opens SCREEN): the
 * next movement of a pixel does not press a neighbour, the button is drawn where it is touched, slides go where
 * they went, and the diamond takes the new mode's place once no finger holds one of the four */
static void check_face_held(int ww, int wh) {
    static const char *const names[] = {"A", "B", "X", "Y"};
    float fresh[M_COUNT][8], now[8];
    setup(ww, wh, 1, 0);
    for (int m = 0; m < M_COUNT; m++) set_mode(m), face_places(fresh[m]);
    for (int m = 0; m < M_COUNT; m++)
        for (int to = 0; to < M_COUNT; to++) {
            if (to == m) continue;
            for (int n = 0; n < 4; n++) {
                int bad = 0;
                for (int k = 0; k < 16; k++) {   /* just inside the drawn edge, all round */
                    setup(ww, wh, 1, 0);
                    set_mode(m);
                    const VBtn b = vp_btn[find_btn(names[n])];
                    float dx = cosf(k * 0.3927f), dy = sinf(k * 0.3927f), x = b.x + dx * b.w * 0.49f, y = b.y + dy * b.w * 0.49f;
                    if (x >= ww - 1 || vp_hit(x, y, 1) != find_btn(names[n])) continue;   /* cut off, or the stylus */
                    SDL_FingerID id = t_finger++;
                    finger(SDL_EVENT_FINGER_DOWN, id, x, y);
                    set_mode(to);
                    bad |= vpad_keys() != b.key || !lit_under(x, y);
                    finger(SDL_EVENT_FINGER_MOTION, id, x - dx, y - dy);   /* a pixel, towards its middle */
                    bad |= vpad_keys() != b.key;
                    for (int o = 0; o < vp_nbtn; o++)   /* the other controls' centres are still theirs */
                        bad |= !vp_btn[o].round && vp_hit(vp_btn[o].x, vp_btn[o].y, 1) != o;
                    finger(SDL_EVENT_FINGER_MOTION, id, x, y);
                    set_mode(m);   /* ... and back */
                    finger(SDL_EVENT_FINGER_MOTION, id, x - dx, y - dy);   /* a pixel, towards its middle */
                    bad |= vpad_keys() != b.key;
                    set_mode(to);
                    finger(SDL_EVENT_FINGER_UP, id, x, y);
                    plat_layout_update();
                    face_places(now);
                    bad |= !same_places(now, fresh[to]);
                }
                if (bad) {
                    fprintf(stderr, "vpad_test: [%s]: %s held from mode %d to mode %d does not stay\n", t_case, names[n], m, to);
                    failures++;
                }
            }
        }
}

/* the same with several fingers, a cancelled one, the stylus, a resize, and the controls hidden meanwhile */
static void check_face_fingers(void) {
    float top[8], menu[8], now[8];
    snprintf(t_case, sizeof t_case, "16:9 held A B X Y, several fingers");
    setup(1920, 1080, 1, 0);
    face_places(top);
    set_mode(M_MENU);
    face_places(menu);
    CHECK(!same_places(top, menu));   /* else this checks nothing */
    set_mode(M_TOP);
    finger(SDL_EVENT_FINGER_DOWN, 901, 1802, 638);   /* inside A, near B */
    CHECK(vpad_keys() == KEY_A);
    uint32_t keys;
    int m;
    CHECK(tap_screen(&keys, &m) == 1);   /* SCREEN: the bottom menu opens */
    set_mode(M_MENU);
    finger(SDL_EVENT_FINGER_MOTION, 901, 1801, 638);
    CHECK(vpad_keys() == KEY_A);
    finger(SDL_EVENT_FINGER_MOTION, 901, top[2], top[3]);   /* the slide to B, and on to Y */
    CHECK(vpad_keys() == KEY_B);
    finger(SDL_EVENT_FINGER_MOTION, 901, top[6], top[7]);
    CHECK(vpad_keys() == KEY_Y);
    /* a new finger on the bottom screen is the stylus, wherever the diamond is */
    const LayoutRect *bt = &g_layout.r[SCREEN_BOTTOM];
    int tx, ty;
    finger(SDL_EVENT_FINGER_DOWN, 902, bt->x + bt->w - 1, top[7]);
    CHECK(vpad_touch(&tx, &ty) == 1 && tx > 300 && vpad_keys() == KEY_Y);
    /* a second one on X, where it is drawn: the diamond stays until both are gone, one lifted and one cancelled */
    finger(SDL_EVENT_FINGER_DOWN, 903, top[4], top[5]);
    CHECK(vpad_keys() == (KEY_Y | KEY_X));
    finger(SDL_EVENT_FINGER_UP, 901, top[6], top[7]);
    plat_layout_update();
    face_places(now);
    CHECK(vpad_keys() == KEY_X && same_places(now, top));
    finger(SDL_EVENT_FINGER_CANCELED, 903, top[4], top[5]);
    plat_layout_update();
    face_places(now);
    CHECK(vpad_keys() == 0 && same_places(now, menu));   /* the stylus alone does not hold it */
    CHECK(vpad_touch(&tx, &ty) == 1);
    finger(SDL_EVENT_FINGER_UP, 902, 0, 0);
    /* a finger on another control does not hold it */
    int r = find_btn("R");
    finger(SDL_EVENT_FINGER_DOWN, 904, vp_btn[r].x, vp_btn[r].y);
    set_mode(M_TOP);
    face_places(now);
    CHECK(vpad_keys() == KEY_R && same_places(now, top));
    finger(SDL_EVENT_FINGER_UP, 904, 0, 0);
    /* another window size (a resize, a rotation): laid out anew, the button still held */
    static const int size[][2] = {{2400, 1080}, {1080, 1920}};
    for (int i = 0; i < 2; i++) {
        float want[8];
        setup(size[i][0], size[i][1], 1, 0);
        face_places(want);
        setup(1920, 1080, 1, 0);
        finger(SDL_EVENT_FINGER_DOWN, 905, 1802, 638);
        t_ww = size[i][0], t_wh = size[i][1];
        plat_layout_update();
        face_places(now);
        CHECK(vpad_keys() == KEY_A && same_places(now, want));
        finger(SDL_EVENT_FINGER_UP, 905, 0, 0);
    }
    /* the controls switched off, or hidden by a controller, while A is held: let go, and back at the mode's place */
    for (int how = 0; how < 2; how++) {
        setup(1920, 1080, 1, 0);
        finger(SDL_EVENT_FINGER_DOWN, 906, 1802, 638);
        g_layout_cfg.touch_controls = how ? LAYOUT_TOUCH_AUTO : LAYOUT_TOUCH_OFF;
        t_pads = how;
        set_mode(M_MENU);
        CHECK(vp_nbtn == 0 && vpad_keys() == 0);
        finger(SDL_EVENT_FINGER_MOTION, 906, 1801, 638);
        g_layout_cfg.touch_controls = LAYOUT_TOUCH_ON;
        plat_layout_update();
        face_places(now);
        CHECK(vpad_keys() == 0 && same_places(now, menu));
        finger(SDL_EVENT_FINGER_UP, 906, 0, 0);
    }
}

/* a finger touching down anywhere in A, B, X or Y (its forgiving edge too) gets a button, not the stylus */
static int face_clear(void) {
    for (int i = 0; i < vp_nbtn; i++) {
        const VBtn *b = &vp_btn[i];
        if (!b->round) continue;
        for (float y = floorf(b->y - b->w * 0.85f); y <= b->y + b->w * 0.85f; y++)
            for (float x = floorf(b->x - b->w * 0.85f); x <= b->x + b->w * 0.85f; x++)
                if (hypotf(x - b->x, y - b->y) < b->w * 0.85f && vp_hit(x, y, 1) == VP_STYLUS) return 0;
    }
    return 1;
}

/* a Custom layout with the bottom screen near the diamond's corners: the diamond is moved in, so that A is whole,
 * exactly when no button's touch area comes onto the bottom screen there */
static void check_face_custom(void) {
    static const struct { float x, y, w, h; int moved; const char *what; } bt[] = {
        {1220, 210, 320, 240, 1, "up and left, between X and Y"},
        {1220, 280, 320, 240, 0, "the same, 70 lower: on Y's touch area"},
        {1220, 740, 320, 240, 1, "down and left, between B and Y"},
        {1220, 670, 320, 240, 0, "the same, 70 higher: on Y's touch area"},
        {1460, 660, 80, 60, 0, "a small one inside the diamond's corner, on Y's and B's"},
        {1300, 480, 320, 240, 0, "over Y"},
        {1580, 0, 320, 240, 1, "above X"},
    };
    for (size_t n = 0; n < sizeof bt / sizeof bt[0]; n++) {
        snprintf(t_case, sizeof t_case, "1920x1080 Custom, bottom screen %s", bt[n].what);
        setup(1920, 1080, 0, 0);
        g_layout_cfg.preset = LAYOUT_CUSTOM;
        g_layout_cfg.custom[SCREEN_TOP] = (LayoutRect){0, 0, 1, 1};
        g_layout_cfg.custom[SCREEN_BOTTOM] = (LayoutRect){bt[n].x / 1920, bt[n].y / 1080, bt[n].w / 1920, bt[n].h / 1080};
        plat_layout_update();
        int a = find_btn("A");
        CHECK(a >= 0);
        if (a < 0) continue;
        int moved = vp_btn[a].x + vp_btn[a].w / 2 <= 1920;
        CHECK(moved == bt[n].moved);
        if (moved) CHECK(face_clear());
        else {   /* moved in, it would not be clear */
            for (int i = 0; i < vp_nbtn; i++)
                if (vp_btn[i].round) vp_btn[i].x -= 28;
            CHECK(!face_clear());
        }
    }
}

int main(void) {
    /* landscape phones (16:9, 19.5:9, 20:9, also at low resolutions) and tablets (4:3, 16:10) */
    static const struct { int w, h; const char *name; } sizes[] = {
        {1920, 1080, "16:9"}, {1280, 720, "16:9 720p"}, {2340, 1080, "19.5:9"}, {1560, 720, "19.5:9 720p"},
        {2400, 1080, "20:9"}, {1600, 720, "20:9 720p"}, {2048, 1536, "4:3"}, {1024, 768, "4:3 small"},
        {2560, 1600, "16:10"},
    };
    uint32_t keys;
    int menu, screen;
    unsetenv("ALBW_VPAD");
    for (size_t n = 0; n < sizeof sizes / sizeof sizes[0]; n++) {
        int ww = sizes[n].w, wh = sizes[n].h;

        /* placement, with the top screen up, a bottom screen up, and the R3 bottom menu open */
        for (int bottom = 0; bottom < 2; bottom++) {
            snprintf(t_case, sizeof t_case, "%s single-screen, %s screen up", sizes[n].name, bottom ? "bottom" : "top");
            setup(ww, wh, 1, bottom);
            check_place();
            check_draw();
            check_slide();
        }
        snprintf(t_case, sizeof t_case, "%s held button, SCREEN comes and goes", sizes[n].name);
        setup(ww, wh, 1, 0);
        check_held_across(1, 0, 1, 1);   /* a second display connects: SCREEN goes */
        check_held_across(1, 1, 1, 0);   /* ... and goes: SCREEN comes */
        check_held_across(0, 0, 1, 0);   /* single-screen mode turned on */
        check_held_across(1, 0, 0, 0);   /* ... and off */
        snprintf(t_case, sizeof t_case, "%s single-screen, bottom menu open", sizes[n].name);
        setup(ww, wh, 1, 0);
        t_overlay = 1;
        plat_layout_update();
        check_place();

        /* title / file select: a tap flips to the bottom screen and the next one back, pressing no game key */
        snprintf(t_case, sizeof t_case, "%s title: tap SCREEN twice", sizes[n].name);
        setup(ww, wh, 1, 0);
        t_title_ui = 1;
        screen = tap_screen(&keys, &menu);
        CHECK(g_layout_cfg.show_bottom == 1);
        CHECK(keys == 0 && menu == 0);
        CHECK(screen == 1);   /* as the binding's: at the title the bottom menu drops it (albw_menu_input) */
        check_place();        /* still in reach with the bottom screen up */
        screen = tap_screen(&keys, &menu);
        CHECK(g_layout_cfg.show_bottom == 0);
        CHECK(keys == 0 && menu == 0);

        /* field: a bottom screen shown by hand (Tab at the title, the Esc menu's preview) goes back to the top */
        snprintf(t_case, sizeof t_case, "%s field: bottom screen shown by hand", sizes[n].name);
        setup(ww, wh, 1, 1);
        screen = tap_screen(&keys, &menu);
        CHECK(g_layout_cfg.show_bottom == 0);
        CHECK(screen == 0);   /* consumed: it does not also open the bottom menu */
        CHECK(keys == 0 && menu == 0);

        /* field, top screen up: SCREEN opens the bottom menu, and with it open, closes it, as the binding does */
        snprintf(t_case, sizeof t_case, "%s field: bottom menu", sizes[n].name);
        setup(ww, wh, 1, 0);
        screen = tap_screen(&keys, &menu);
        CHECK(screen == 1 && g_layout_cfg.show_bottom == 0);
        t_overlay = 1;   /* albw_menu_input opened it */
        plat_layout_update();
        screen = tap_screen(&keys, &menu);
        CHECK(screen == 1 && g_layout_cfg.show_bottom == 0);
        CHECK(keys == 0 && menu == 0);

        /* the file-select switch owns the bottom screen: SCREEN leaves it to the game, as the binding does */
        snprintf(t_case, sizeof t_case, "%s field: file-select switch", sizes[n].name);
        setup(ww, wh, 1, 1);
        t_ss_front = 1;
        screen = tap_screen(&keys, &menu);
        CHECK(g_layout_cfg.show_bottom == 1 && screen == 1);

        /* MENU is still MENU (the two share no game key) */
        snprintf(t_case, sizeof t_case, "%s MENU", sizes[n].name);
        setup(ww, wh, 1, 0);
        int m = find_btn("MENU");
        CHECK(m >= 0);
        if (m >= 0) {
            screen = tap(vp_btn[m].x, vp_btn[m].y, &keys, &menu);
            CHECK(menu == 1 && screen == 0 && keys == 0 && g_layout_cfg.show_bottom == 0);
        }

        /* not where it does not apply: both screens shown (two-screen mode; a second display) */
        snprintf(t_case, sizeof t_case, "%s two screens", sizes[n].name);
        setup(ww, wh, 0, 0);
        CHECK(vp_nbtn > 0 && find_btn("SCREEN") < 0);
        snprintf(t_case, sizeof t_case, "%s single-screen, second display", sizes[n].name);
        setup(ww, wh, 1, 0);
        t_s2 = 1;
        plat_layout_update();
        CHECK(vp_nbtn > 0 && find_btn("SCREEN") < 0);
        /* the on-screen controls hidden (Off; Auto with a controller): nothing, and no tap flips */
        snprintf(t_case, sizeof t_case, "%s controls hidden", sizes[n].name);
        setup(ww, wh, 1, 0);
        int s = find_btn("SCREEN");
        float sx = s >= 0 ? vp_btn[s].x : 0, sy = s >= 0 ? vp_btn[s].y : 0;
        g_layout_cfg.touch_controls = LAYOUT_TOUCH_AUTO;
        t_pads = 1;
        plat_layout_update();
        CHECK(vp_nbtn == 0 && find_btn("SCREEN") < 0);
        screen = tap(sx, sy, &keys, &menu);
        CHECK(screen == 0 && g_layout_cfg.show_bottom == 0);
        g_layout_cfg.touch_controls = LAYOUT_TOUCH_OFF;
        t_pads = 0;
        plat_layout_update();
        CHECK(vp_nbtn == 0);
        setenv("ALBW_VPAD", "0", 1);
        g_layout_cfg.touch_controls = LAYOUT_TOUCH_ON;
        plat_layout_update();
        CHECK(vp_nbtn == 0);
        unsetenv("ALBW_VPAD");
    }
    /* every button whole in the window of a 20:9 phone (2244x1008) with its bars and camera cut-out taken off,
     * where a side bar is too narrow for the A B X Y diamond. Not at every size: ui_reach_test's known gap K3 */
    static const char *const whole[] = {"top screen up", "bottom screen up", "bottom menu open", "second display", "Top only"};
    for (int st = 0; st < 5; st++) {
        snprintf(t_case, sizeof t_case, "2131x891 %s%s", st < 4 ? "single-screen, " : "", whole[st]);
        setup(2131, 891, st < 4, st == 1);
        t_overlay = st == 2;
        t_s2 = st == 3;
        if (st == 4) g_layout_cfg.preset = LAYOUT_TOP_ONLY;
        plat_layout_update();
        CHECK(vp_nbtn >= 9);
        for (int i = 0; i < vp_nbtn; i++) {
            UiRect r = btn_rect(&vp_btn[i]);
            if (r.x >= 0 && r.y >= 0 && r.x + r.w <= t_ww && r.y + r.h <= t_wh) continue;
            fprintf(stderr, "vpad_test: [%s]: %s is cut off by the window's edge (%.1f,%.1f %.1fx%.1f)\n", t_case,
                    vp_btn[i].label, r.x, r.y, r.w, r.h);
            failures++;
        }
    }
    /* A B X Y held while the mode changes, landscape and portrait */
    for (size_t n = 0; n < sizeof sizes / sizeof sizes[0]; n++)
        for (int turn = 0; turn < 2; turn++) {
            int ww = turn ? sizes[n].h : sizes[n].w, wh = turn ? sizes[n].w : sizes[n].h;
            snprintf(t_case, sizeof t_case, "%s %dx%d held A B X Y", sizes[n].name, ww, wh);
            check_face_held(ww, wh);
        }
    check_face_fingers();
    check_face_custom();
    /* portrait: both screens stacked under the controls' area overrides single-screen mode */
    static const int portrait[][2] = {{1080, 1920}, {1080, 2400}, {1536, 2048}};
    for (size_t n = 0; n < sizeof portrait / sizeof portrait[0]; n++) {
        snprintf(t_case, sizeof t_case, "portrait %dx%d single-screen", portrait[n][0], portrait[n][1]);
        setup(portrait[n][0], portrait[n][1], 1, 0);
        CHECK(vp_nbtn > 0 && find_btn("SCREEN") < 0);
        CHECK(vpad_portrait_both());
    }
    CHECK(g_ui_touch_seen == 0);   /* no event went to the Esc menu's touch handling */
    if (failures) {
        fprintf(stderr, "vpad_test: %d failed\n", failures);
        return 1;
    }
    puts("vpad_test: ok");
    return 0;
}
