/* On-screen controls for touch screens (Android). #included by platform.c after menu.c (its quad
 * batch and font draw the controls).
 *
 * Portrait: the top screen above the bottom one across the full width, the controls in the space
 * below. Landscape: both screens in the middle, the controls in the side bars (left: circle pad, L,
 * Select; right: A B X Y, R, Start). Every finger is tracked on its own, so the circle pad can be held
 * while a button or the touch screen is pressed. A finger that lands on the bottom screen is the
 * stylus (SDL's touch-to-mouse emulation is off). layout.cfg touch_controls (Esc > Video > Touch controls:
 * on / off / auto = hidden while a controller is connected; GitHub issues 23, 25); ALBW_VPAD=0 hides them
 * always. Hidden, the bottom screen still takes the finger as the stylus and Back opens the menu. */

enum { VP_PAD = 100, VP_STYLUS = 200, VP_MAXF = 10 };
typedef struct { float x, y, w, h; uint32_t key; const char *label; int round; } VBtn;
static VBtn vp_btn[12];
static int vp_nbtn;
static float vp_px, vp_py, vp_pr;   /* circle pad centre / radius (pixels) */
static int vp_portrait;
static int vp_shown = -1;   /* what the last vpad_layout used (vpad_poll: re-layout when it changes) */
static int vp_ww, vp_wh;
static struct { SDL_FingerID id; int what; float x, y; } vp_f[VP_MAXF];
static int vp_nf;
static int vp_menu_tap;   /* the MENU button was touched (taken by vpad_menu_tap) */
#define VP_MENU_KEY 0u    /* MENU: no game key; opens the port's menu */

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

static void vp_add(float cx, float cy, float w, float h, uint32_t key, const char *label, int round) {
    if (vp_nbtn < (int)(sizeof vp_btn / sizeof vp_btn[0]))
        vp_btn[vp_nbtn++] = (VBtn){cx, cy, w, h, key, label, round};
}

/* the A B X Y diamond around (cx, cy): r = button radius, d = distance from the centre */
static void vp_face(float cx, float cy, float r, float d) {
    vp_add(cx + d, cy, 2 * r, 2 * r, KEY_A, "A", 1);
    vp_add(cx, cy + d, 2 * r, 2 * r, KEY_B, "B", 1);
    vp_add(cx, cy - d, 2 * r, 2 * r, KEY_X, "X", 1);
    vp_add(cx - d, cy, 2 * r, 2 * r, KEY_Y, "Y", 1);
}

/* the screens' layout and the controls' places for a ww x wh window; replaces *l in portrait */
static void vpad_layout(int ww, int wh, Layout *l) {
    vp_ww = ww, vp_wh = wh;
    vp_nbtn = 0;
    vp_pr = 0;
    int show = vp_enabled();
    if (show != vp_shown) vp_nf = 0;   /* shown / hidden: fingers on controls that went away */
    vp_shown = show;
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
        vp_add(0.50f * w, y0 + 0.08f * h, 0.16f * w, 0.07f * h, VP_MENU_KEY, "MENU", 0);
        vp_add(0.15f * w, y0 + 0.08f * h, 0.24f * w, 0.09f * h, KEY_L, "L", 0);
        vp_add(0.85f * w, y0 + 0.08f * h, 0.24f * w, 0.09f * h, KEY_R, "R", 0);
        vp_px = 0.27f * w, vp_py = y0 + 0.50f * h, vp_pr = 0.15f * s;
        vp_face(0.73f * w, y0 + 0.50f * h, 0.068f * s, 0.12f * s);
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
    vp_add(side * 0.5f, 0.22f * h, side * 0.45f, 0.08f * h, VP_MENU_KEY, "MENU", 0);
    vp_add(w - side * 0.5f, 0.10f * h, side * 0.75f, 0.10f * h, KEY_R, "R", 0);
    vp_px = side * 0.5f, vp_py = 0.55f * h, vp_pr = 0.30f * s;
    vp_face(w - side * 0.5f, 0.55f * h, 0.13f * s, 0.23f * s);
    vp_add(side * 0.5f, 0.92f * h, side * 0.6f, 0.08f * h, KEY_SELECT, "SELECT", 0);
    vp_add(w - side * 0.5f, 0.92f * h, side * 0.6f, 0.08f * h, KEY_START, "START", 0);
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
    if (e->type == SDL_EVENT_KEY_DOWN && e->key.key == SDLK_AC_BACK) { vp_menu_tap = 1; return 1; }   /* Back: the menu */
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
        vp_f[k].what = vp_hit(x, y, 1);
        if (vp_f[k].what >= 0 && vp_f[k].what < vp_nbtn && vp_btn[vp_f[k].what].key == VP_MENU_KEY) vp_menu_tap = 1;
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

static int vpad_menu_tap(void) {
    int t = vp_menu_tap;
    vp_menu_tap = 0;
    return t;
}

/* the open menu: a finger is the mouse (tap = click, drag = the zoom slider) */
static int vpad_menu_event(const SDL_Event *e) {
    if (e->type != SDL_EVENT_FINGER_DOWN && e->type != SDL_EVENT_FINGER_MOTION && e->type != SDL_EVENT_FINGER_UP) return 0;
    int pw, ph;
    SDL_GetWindowSize(win, &pw, &ph);
    SDL_Event m;
    SDL_zero(m);
    float x = e->tfinger.x * pw, y = e->tfinger.y * ph;
    if (e->type == SDL_EVENT_FINGER_MOTION) {
        m.type = SDL_EVENT_MOUSE_MOTION;
        m.motion.windowID = SDL_GetWindowID(win);
        m.motion.x = x, m.motion.y = y;
        m.motion.state = SDL_BUTTON_LMASK;
    } else {
        m.type = e->type == SDL_EVENT_FINGER_DOWN ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        m.button.windowID = SDL_GetWindowID(win);
        m.button.button = SDL_BUTTON_LEFT;
        m.button.down = e->type == SDL_EVENT_FINGER_DOWN;
        m.button.x = x, m.button.y = y;
    }
    menu_event(&m);
    return 1;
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

/* filled circle as a triangle fan in the menu batch (the font's solid cell) */
static void vp_circle(float cx, float cy, float r, float cr, float cg, float cb, float ca) {
    enum { SEG = 40 };
    if (menu_nv + SEG * 3 > MENU_MAX_VTX) return;
    int i = 127 - 32;
    float u = ((float)((i % 16) * MENU_FONT_W) + MENU_FONT_W * 0.5f) / MENU_FONT_ATLAS_W;
    float v = ((float)((i / 16) * MENU_FONT_H) + MENU_FONT_H * 0.5f) / MENU_FONT_ATLAS_H;
    for (int k = 0; k < SEG; k++) {
        float a0 = k * 6.2831853f / SEG, a1 = (k + 1) * 6.2831853f / SEG;
        menu_vtx[menu_nv++] = (MenuVtx){cx, cy, u, v, cr, cg, cb, ca};
        menu_vtx[menu_nv++] = (MenuVtx){cx + r * cosf(a0), cy + r * sinf(a0), u, v, cr, cg, cb, ca};
        menu_vtx[menu_nv++] = (MenuVtx){cx + r * cosf(a1), cy + r * sinf(a1), u, v, cr, cg, cb, ca};
    }
}

static void vp_label(float cx, float cy, float size, const char *t, float a) {
    float s = size / MENU_FONT_H;
    float w = (float)strlen(t) * MENU_FONT_W * s;
    menu_text(cx - w / 2, cy - size / 2, s, t, 1, 1, 1, a);
}

static void vpad_draw(void) {
    if (!vp_shown || vp_nbtn == 0) return;
    menu_gl_init();
    menu_nv = 0;
    uint32_t held = vpad_keys();
    float a = vp_portrait ? 0.30f : 0.22f;
    /* circle pad: the base, and the knob where the finger holds it */
    vp_circle(vp_px, vp_py, vp_pr, 1, 1, 1, a * 0.6f);
    int16_t sx = 0, sy = 0;
    int held_pad = vpad_stick(&sx, &sy);
    vp_circle(vp_px + sx / 156.0f * vp_pr * 0.6f, vp_py - sy / 156.0f * vp_pr * 0.6f, vp_pr * 0.45f, 1, 1, 1,
              held_pad ? a * 2.2f : a * 1.5f);
    for (int i = 0; i < vp_nbtn; i++) {
        const VBtn *b = &vp_btn[i];
        float ba = (held & b->key) ? a * 2.4f : a;
        if (b->round) vp_circle(b->x, b->y, b->w / 2, 1, 1, 1, ba);
        else menu_rect(b->x - b->w / 2, b->y - b->h / 2, b->w, b->h, 1, 1, 1, ba);
        vp_label(b->x, b->y, fminf(b->h * (b->round ? 0.55f : 0.5f), b->w / (strlen(b->label) * 0.55f)), b->label, 0.85f);
    }
    menu_flush(vp_ww, vp_wh);
    menu_nv = 0;
}
