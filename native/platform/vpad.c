/* On-screen controls for touch screens (Android). #included by platform.c after menu.c (its quad
 * batch and font draw the controls).
 *
 * Portrait: the top screen above the bottom one across the full width, the controls in the space
 * below. Landscape: both screens in the middle, the controls in the side bars (left: circle pad, L,
 * MENU, Select; right: A B X Y, R, Start, and SCREEN in single-screen mode). Every finger is tracked on
 * its own, so the circle pad can be held while a button or the touch screen is pressed. A finger that lands on the bottom screen is the
 * stylus (SDL's touch-to-mouse emulation is off). layout.cfg touch_controls (Esc > Screens > On-screen controls:
 * on / off / auto = hidden while a controller is connected; GitHub issues 23, 25); ALBW_VPAD=0 hides them
 * always. Hidden, the bottom screen still takes the finger as the stylus and Back opens the menu. */

enum { VP_PAD = 100, VP_STYLUS = 200, VP_MAXF = 10 };
/* what a button does: a game key (VBtn.key), the port's menu, or the SCREEN binding (key 0 for both) */
enum { VP_GAME, VP_MENU, VP_SCREEN };
typedef struct { float x, y, w, h; uint32_t key; const char *label; int round, act; } VBtn;
static VBtn vp_btn[12];
static int vp_nbtn;
static float vp_px, vp_py, vp_pr;   /* circle pad centre / radius (pixels) */
static int vp_portrait;
static int vp_shown = -1;   /* what the last vpad_layout used (vpad_poll: re-layout when it changes) */
static int vp_ww, vp_wh;
/* what: the control under the finger (a button index, VP_PAD, VP_STYLUS, -1); first: what it touched down on.
 * Indexes outlive a re-layout (every poll), so a button that comes and goes (SCREEN) is added last. */
static struct { SDL_FingerID id; int what, first; float x, y; } vp_f[VP_MAXF];
static int vp_nf;
static int vp_menu_tap;   /* the MENU button was touched (taken by vpad_menu_tap) */
static int vp_screen_tap; /* the SCREEN button was touched (taken by vpad_screen_tap) */

static int vp_enabled(void) {
    const char *e = getenv("ALBW_VPAD");
    if (e && !strcmp(e, "0")) return 0;
    switch (g_layout_cfg.touch_controls) {
    case LAYOUT_TOUCH_OFF: return 0;
    case LAYOUT_TOUCH_AUTO: return input_pad_count() == 0;
    default: return 1;
    }
}

/* once a frame: a controller came or went (auto), or the setting changed: lay the screens out again
 * (portrait puts the controls under the screens) */
static void vpad_poll(void) {
    if (vp_enabled() != vp_shown) plat_layout_update();
}

/* 1 when portrait touch controls currently show both screens stacked (overriding single-screen mode) */
static int vpad_portrait_both(void) {
    if (!vp_enabled() || s2_active()) return 0;
    int ww = vp_ww, wh = vp_wh;
    if (win) SDL_GetWindowSizeInPixels(win, &ww, &wh);
    return wh > ww;
}

static void vp_add_act(float cx, float cy, float w, float h, uint32_t key, const char *label, int round, int act) {
    if (vp_nbtn < (int)(sizeof vp_btn / sizeof vp_btn[0]))
        vp_btn[vp_nbtn++] = (VBtn){cx, cy, w, h, key, label, round, act};
}
static void vp_add(float cx, float cy, float w, float h, uint32_t key, const char *label, int round) {
    vp_add_act(cx, cy, w, h, key, label, round, VP_GAME);
}

/* a finger holds A, B, X or Y (the only round buttons) */
static int vp_face_held(void) {
    for (int i = 0; i < vp_nf; i++)
        if (vp_f[i].what >= 0 && vp_f[i].what < vp_nbtn && vp_btn[vp_f[i].what].round) return 1;
    return 0;
}

/* the A B X Y diamond around (cx, cy): r = button radius, d = distance from the centre. keep: at the place it has now
 * (vp_btn[3..6] in every layout, not yet written over) */
static void vp_face(float cx, float cy, float r, float d, int keep) {
    if (keep) { vp_nbtn += 4; return; }
    vp_add(cx + d, cy, 2 * r, 2 * r, KEY_A, "A", 1);
    vp_add(cx, cy + d, 2 * r, 2 * r, KEY_B, "B", 1);
    vp_add(cx, cy - d, 2 * r, 2 * r, KEY_X, "X", 1);
    vp_add(cx - d, cy, 2 * r, 2 * r, KEY_Y, "Y", 1);
}

/* the screens' layout and the controls' places for a ww x wh window; replaces *l in portrait */
static void vpad_layout(int ww, int wh, Layout *l) {
    int show = vp_enabled();
    if (show != vp_shown) vp_nf = 0;   /* shown / hidden: fingers on controls that went away */
    vp_shown = show;
    /* another mode in the same window (SCREEN opened by a second finger) does not move the diamond from under a finger
     * that holds one of its buttons: the next movement would press a neighbour. It moves when the last one is up */
    int keep = ww == vp_ww && wh == vp_wh && vp_face_held();
    vp_ww = ww, vp_wh = wh;
    vp_nbtn = 0;
    vp_pr = 0;
    if (!show) return;
    vp_portrait = wh > ww;
    if (vp_portrait && !s2_active()) {   /* (bottom screen on a second display: the window keeps the top one) */
        LayoutConfig d = g_layout_cfg;
        d.single_screen = 0;
        d.show_bottom = 0;
        d.preset = LAYOUT_DEFAULT;
        d.swap = 0;
        int cw, ch;
        layout_canvas_size(&d, &cw, &ch);
        int sh = (int)((float)ww * ch / cw);
        if (sh > wh * 2 / 3) sh = wh * 2 / 3;
        layout_compute(&d, ww, sh, l);
        l->wh = wh;
        float y0 = (float)sh, h = (float)(wh - sh), w = (float)ww;
        float s = fminf(w, 1.25f * h);
        vp_add_act(0.50f * w, y0 + 0.08f * h, 0.16f * w, 0.07f * h, 0, "MENU", 0, VP_MENU);
        vp_add(0.15f * w, y0 + 0.08f * h, 0.24f * w, 0.09f * h, KEY_L, "L", 0);
        vp_add(0.85f * w, y0 + 0.08f * h, 0.24f * w, 0.09f * h, KEY_R, "R", 0);
        vp_px = 0.27f * w, vp_py = y0 + 0.50f * h, vp_pr = 0.15f * s;
        vp_face(0.73f * w, y0 + 0.50f * h, 0.068f * s, 0.12f * s, keep);
        vp_add(0.40f * w, y0 + 0.88f * h, 0.15f * w, 0.06f * h, KEY_SELECT, "SELECT", 0);
        vp_add(0.60f * w, y0 + 0.88f * h, 0.15f * w, 0.06f * h, KEY_START, "START", 0);
        return;
    }
    /* landscape: the side bars beside the screens (at least 1/6 of the width each, over the screens
     * if the bars are narrower) */
    float left = (float)ww, right = 0, w = (float)ww, h = (float)wh;
    for (int i = 0; i < 2; i++) {
        if (!l->visible[i]) continue;
        if (l->r[i].x < left) left = l->r[i].x;
        if (l->r[i].x + l->r[i].w > right) right = l->r[i].x + l->r[i].w;
    }
    float side = fmaxf(fminf(left, w - right), w / 6);
    float s = fminf(side * 1.6f, h * 0.8f);
    vp_add(side * 0.5f, 0.10f * h, side * 0.75f, 0.10f * h, KEY_L, "L", 0);
    vp_add_act(side * 0.5f, 0.22f * h, side * 0.45f, 0.08f * h, 0, "MENU", 0, VP_MENU);
    vp_add(w - side * 0.5f, 0.10f * h, side * 0.75f, 0.10f * h, KEY_R, "R", 0);
    vp_px = side * 0.5f, vp_py = 0.55f * h, vp_pr = 0.30f * s;
    float r = 0.13f * s, d = 0.23f * s, fx = w - side * 0.5f, fy = 0.55f * h;
    vp_face(fx, fy, r, d, keep);
    /* the diamond can be wider than its side bar: moved in then, so that A is whole, unless a button's touch area
     * (1.7 r: vp_hit's forgiving edge) would come onto the bottom screen, where a finger is the stylus. By whole steps
     * of 4 pixels, ui_reach_test's grid: the touch areas it counts for the other buttons do not shrink */
    float in = ceilf((fx + d + r - w) / 4) * 4;
    const LayoutRect *b = &l->r[SCREEN_BOTTOM];
    int move = !keep && in > 0;
    for (int i = vp_nbtn - 4; i < vp_nbtn && move && l->visible[SCREEN_BOTTOM]; i++) {
        float x = vp_btn[i].x - in, y = vp_btn[i].y;   /* to the nearest point of the bottom screen */
        move = hypotf(x - fmaxf(b->x, fminf(x, b->x + b->w)), y - fmaxf(b->y, fminf(y, b->y + b->h))) >= 1.7f * r;
    }
    for (int i = vp_nbtn - 4; i < vp_nbtn && move; i++) vp_btn[i].x -= in;
    vp_add(side * 0.5f, 0.92f * h, side * 0.6f, 0.08f * h, KEY_SELECT, "SELECT", 0);
    vp_add(w - side * 0.5f, 0.92f * h, side * 0.6f, 0.08f * h, KEY_START, "START", 0);
    /* single-screen mode: SCREEN under R (as MENU is under L), sized like Select / Start. Start no longer
     * brings the bottom screen up, so without it a touch-only player could not reach it; it does what the
     * SCREEN binding does (plat_poll). Not in portrait (both screens shown) or with a second display.
     * Last in vp_btn: a held finger keeps its button when SCREEN comes or goes. */
    if (g_layout_cfg.single_screen && !s2_active())
        vp_add_act(w - side * 0.5f, 0.22f * h, side * 0.6f, 0.08f * h, 0, "SCREEN", 0, VP_SCREEN);
}

/* the control under (x, y): a button index, VP_PAD, VP_STYLUS or -1 */
static int vp_hit(float x, float y, int allow_stylus) {
    if (allow_stylus && g_layout.visible[SCREEN_BOTTOM]) {
        const LayoutRect *b = &g_layout.r[SCREEN_BOTTOM];
        if (x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h) return VP_STYLUS;
    }
    if (vp_pr > 0 && hypotf(x - vp_px, y - vp_py) < vp_pr * 1.35f) return VP_PAD;
    int best = -1;
    float bd = 1e9f;
    for (int i = 0; i < vp_nbtn; i++) {
        const VBtn *b = &vp_btn[i];
        float dx = fmaxf(fabsf(x - b->x) - b->w / 2, 0), dy = fmaxf(fabsf(y - b->y) - b->h / 2, 0);
        float d = b->round ? hypotf(x - b->x, y - b->y) - b->w / 2 : hypotf(dx, dy);
        float slack = (b->round ? b->w : fminf(b->w, b->h)) * 0.35f;   /* forgiving edges */
        if (d < slack && d < bd) { bd = d; best = i; }
    }
    return best;
}

/* SDL finger events: returns 1 if the event was a finger event */
static int vpad_event(const SDL_Event *e) {
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.key == SDLK_AC_BACK) {   /* Back: the menu; held, not again */
        if (!e->key.repeat) vp_menu_tap = 1;
        return 1;
    }
    if (e->type != SDL_EVENT_FINGER_DOWN && e->type != SDL_EVENT_FINGER_MOTION && e->type != SDL_EVENT_FINGER_UP &&
        e->type != SDL_EVENT_FINGER_CANCELED)
        return 0;
    float x = e->tfinger.x * vp_ww, y = e->tfinger.y * vp_wh;
    int k = 0;
    while (k < vp_nf && vp_f[k].id != e->tfinger.fingerID) k++;
    if (e->type == SDL_EVENT_FINGER_DOWN) {
        if (k == vp_nf) {
            if (vp_nf == VP_MAXF) return 1;
            vp_nf++;
        }
        vp_f[k].id = e->tfinger.fingerID;
        vp_f[k].what = vp_f[k].first = vp_hit(x, y, 1);
        if (vp_f[k].what >= 0 && vp_f[k].what < vp_nbtn) {   /* on touching it, not on sliding onto it */
            if (vp_btn[vp_f[k].what].act == VP_MENU) vp_menu_tap = 1;
            if (vp_btn[vp_f[k].what].act == VP_SCREEN) vp_screen_tap = 1;
        }
    } else if (k == vp_nf) {
        return 1;
    } else if (e->type != SDL_EVENT_FINGER_MOTION) {
        vp_f[k] = vp_f[--vp_nf];
        return 1;
    } else if (vp_f[k].what >= 0 && vp_f[k].what < VP_PAD) {
        int h = vp_hit(x, y, 0);   /* a finger slides from button to button (A to B, ...) */
        if (h >= 0 && h < VP_PAD) vp_f[k].what = h;
    }
    vp_f[k].x = x, vp_f[k].y = y;
    return 1;
}

/* the Esc menu or Name Entry is open, or a background pause: a finger that was down before is still followed, so that
 * lifted there it does not keep its button, the circle pad or the stylus held in the game. One that goes down there is
 * theirs, not the game's */
static void vpad_follow(const SDL_Event *e) {
    if (e->type == SDL_EVENT_FINGER_MOTION || e->type == SDL_EVENT_FINGER_UP || e->type == SDL_EVENT_FINGER_CANCELED)
        vpad_event(e);
}

static int vpad_menu_tap(void) {
    int t = vp_menu_tap;
    vp_menu_tap = 0;
    return t;
}

/* the SCREEN button was touched since the last call: plat_poll treats it as the SCREEN binding (in.screen) */
static int vpad_screen_tap(void) {
    int t = vp_screen_tap;
    vp_screen_tap = 0;
    return t;
}

/* the open menu: tap-on-release, vertical swipe scrolling, and horizontal slider drag. On a slider's track the first move
 * beyond VP_M_SLOP decides, for the rest of the touch: mostly sideways it is a drag, else a swipe. A menu in another window or
 * text size ends all three (menu.c menu_let_go) */
#define VP_M_SLOP 0.018f   /* of the window's height, sideways too */
static SDL_FingerID vp_m_fid;
static int vp_m_active, vp_m_slider = -1, vp_m_dragging, vp_m_scrolling;   /* vp_m_slider: whose slider (MI_*): its row can move */
static uint64_t vp_m_down_ns;   /* when it went down: a tap's time */
static float vp_m_start_x, vp_m_start_y, vp_m_last_y;

static void vpad_menu_reset(void) {
    vp_m_active = 0;
    vp_m_slider = -1;
    vp_m_dragging = 0;
    vp_m_scrolling = 0;
}

static int vpad_menu_finger(void) { return vp_m_active; }   /* one is down that the menu follows */

static int vpad_menu_event(const SDL_Event *e) {
    if (e->type != SDL_EVENT_FINGER_DOWN && e->type != SDL_EVENT_FINGER_MOTION &&
        e->type != SDL_EVENT_FINGER_UP && e->type != SDL_EVENT_FINGER_CANCELED)
        return 0;
    float x = e->tfinger.x, y = e->tfinger.y;
    if (e->type == SDL_EVENT_FINGER_DOWN) {
        g_ui_touch_seen = 1;
        if (!vp_m_active && !menu_lang_click_early()) {   /* the second tap of a double tap does nothing, also when lifted later */
            vp_m_active = 1;
            vp_m_fid = e->tfinger.fingerID;
            vp_m_down_ns = g_input_ns;
            vp_m_start_x = x;
            vp_m_start_y = y;
            vp_m_last_y = y;
            vp_m_dragging = 0;
            vp_m_scrolling = 0;
            menu_touch_hit_norm(x, y, &vp_m_slider);
        }
        return 1;
    }
    if (!vp_m_active || e->tfinger.fingerID != vp_m_fid) return 1;
    float dy = fabsf(y - vp_m_start_y);
    float dx = vp_m_slider >= 0 ? fabsf(x - vp_m_start_x) * (float)vp_ww / (float)vp_wh : 0.0f;   /* as part of the height */
    if (e->type == SDL_EVENT_FINGER_MOTION) {
        if (!vp_m_dragging && !vp_m_scrolling) {
            if (dx > VP_M_SLOP && dx >= dy) vp_m_dragging = 1;
            else if (dy > VP_M_SLOP) vp_m_scrolling = 1;
        }
        if (vp_m_dragging) {
            menu_touch_slider_norm(vp_m_slider, x);
        } else if (vp_m_scrolling) {
            menu_touch_scroll_px(-(y - vp_m_last_y));
            vp_m_last_y = y;
        }
        return 1;
    }
    if (e->type == SDL_EVENT_FINGER_CANCELED) {
        vpad_menu_reset();
        return 1;
    }
    /* SDL_EVENT_FINGER_UP */
    if (!vp_m_dragging && !vp_m_scrolling) {
        g_input_ns = vp_m_down_ns;
        if (vp_m_slider < 0) menu_touch_click_norm(x, y, 0);
        else if (dy <= VP_M_SLOP || dx >= dy) menu_touch_slider_tap_norm(x, y);   /* (else a flick: no motion came) */
    }
    vpad_menu_reset();
    return 1;
}

/* the title screen's globe: clear of what a finger gets here (vp_hit). In portrait it stays beside the top screen's
 * picture or in it: the bottom screen is the stylus's, the room below it the controls' */
static void vpad_title_view(UiTitleView *v) {
    if (!vp_shown) return;
    if (vp_portrait && !s2_active()) v->area = (UiRect){ 0, v->top.y, (float)vp_ww, v->top.h };
    for (int i = 0; i < vp_nbtn && v->ctl_n < UI_TITLE_CTL; i++) {
        const VBtn *b = &vp_btn[i];
        float s = (b->round ? b->w : fminf(b->w, b->h)) * 0.35f;
        v->ctl[v->ctl_n++] = (UiRect){ b->x - b->w / 2 - s, b->y - b->h / 2 - s, b->w + 2 * s, b->h + 2 * s };
    }
    float r = vp_pr * 1.35f;
    if (r > 0 && v->ctl_n < UI_TITLE_CTL) v->ctl[v->ctl_n++] = (UiRect){ vp_px - r, vp_py - r, 2 * r, 2 * r };
}

static uint32_t vpad_keys(void) {
    uint32_t k = 0;
    for (int i = 0; i < vp_nf; i++)
        if (vp_f[i].what >= 0 && vp_f[i].what < vp_nbtn) k |= vp_btn[vp_f[i].what].key;
    return k;
}

/* circle pad from the finger holding it: -156..156, +y up; 0 if none */
static int vpad_stick(int16_t *sx, int16_t *sy) {
    for (int i = 0; i < vp_nf; i++) {
        if (vp_f[i].what != VP_PAD) continue;
        /* full deflection at 60 % of the way to the rim, where the knob is drawn at full tilt: a short thumb
         * movement walks at full speed (the rim needed too much travel, user report) */
        float r = vp_pr * 0.6f;
        float dx = (vp_f[i].x - vp_px) / r, dy = (vp_py - vp_f[i].y) / r, m = hypotf(dx, dy);
        if (m > 1) dx /= m, dy /= m;
        if (m < 0.15f) dx = dy = 0;   /* dead zone (9 % of the radius) */
        *sx = (int16_t)lrintf(dx * 156), *sy = (int16_t)lrintf(dy * 156);
        return 1;
    }
    return 0;
}

/* the stylus finger on the bottom screen: its position clamped to the screen */
static int vpad_touch(int *tx, int *ty) {
    for (int i = 0; i < vp_nf; i++) {
        if (vp_f[i].what != VP_STYLUS) continue;
        const LayoutRect *b = &g_layout.r[SCREEN_BOTTOM];
        if (b->w <= 0 || b->h <= 0) return 0;
        float u = (vp_f[i].x - b->x) / b->w, v = (vp_f[i].y - b->y) / b->h;
        u = u < 0 ? 0 : u > 0.999f ? 0.999f : u;
        v = v < 0 ? 0 : v > 0.999f ? 0.999f : v;
        *tx = (int)(u * BOTTOM_W), *ty = (int)(v * SCREEN_H);
        return 1;
    }
    return 0;
}

static inline float vp_minf(float a, float b) { return a < b ? a : b; }

static void vp_label(float cx, float cy, float px, const char *t, float a) {
    if (!t || !*t) return;
    float w = ui_text_width(t, px);
    float baseline = cy + ui_font_cap_height_em() * 0.5f * px;
    UiCol col = { 1.0f, 1.0f, 1.0f, a };
    ui_text_halo(cx - w * 0.5f, baseline, px, col, t);
}

static void vpad_draw(void) {
    if (!vp_shown || vp_nbtn == 0 || vp_ww <= 0 || vp_wh <= 0) return;
    if (!ui_begin(vp_ww, vp_wh)) return;
    uint32_t held = vpad_keys();
    float a = vp_portrait ? 0.30f : 0.22f;
    UiCol pad_base = { 1.0f, 1.0f, 1.0f, a * 0.55f };
    UiCol pad_ring = { 1.0f, 1.0f, 1.0f, a * 1.15f };
    ui_circle(vp_px, vp_py, vp_pr, pad_base);
    ui_circle_ring(vp_px, vp_py, vp_pr, 1.5f, pad_ring);
    int16_t sx = 0, sy = 0;
    int held_pad = vpad_stick(&sx, &sy);
    UiCol pad_knob = { 1.0f, 1.0f, 1.0f, held_pad ? a * 2.2f : a * 1.5f };
    ui_circle(vp_px + sx / 156.0f * vp_pr * 0.6f, vp_py - sy / 156.0f * vp_pr * 0.6f, vp_pr * 0.45f, pad_knob);

    for (int i = 0; i < vp_nbtn; i++) {
        const VBtn *b = &vp_btn[i];
        int down = (held & b->key) != 0;
        for (int f = 0; f < vp_nf && b->act == VP_SCREEN; f++)   /* lit while the finger that pressed it holds it */
            down |= vp_f[f].what == i && vp_f[f].first == i;
        float ba = down ? a * 2.4f : a;
        UiCol bg = { 1.0f, 1.0f, 1.0f, ba };
        UiCol bd = { 1.0f, 1.0f, 1.0f, down ? 0.65f : a * 1.3f };
        if (b->round) {
            ui_circle(b->x, b->y, b->w * 0.5f, bg);
            ui_circle_ring(b->x, b->y, b->w * 0.5f, 1.5f, bd);
        } else {
            UiRect box = { b->x - b->w * 0.5f, b->y - b->h * 0.5f, b->w, b->h };
            float rad = b->h * 0.25f;
            ui_round_rect(box, rad, bg);
            ui_round_rect_outline(box, rad, 1.5f, bd);
        }
        float nch = (float)strlen(b->label);
        float px = vp_minf(b->h * (b->round ? 0.50f : 0.48f), b->w / ((nch > 0.0f ? nch : 1.0f) * 0.65f));
        if (px < 11.0f) px = 11.0f;
        vp_label(b->x, b->y, px, b->label, 0.92f);
    }
    ui_end();
}
