/* Every text of the menu fits the place it is drawn in, in every language (docs/specs/SPEC-menu-language.md 6.3, 8): the
 * rows as the menu makes them (menu.c ALBW_MENU_ROWS_BLOCK, through menu_rows_test.c) with their real translations in many
 * settings, and the other texts of the lists that tools/gen_menu_lang.py fit-list writes, with their examples filled in.
 * The boxes and sizes are the ones the menu is drawn with (ui_layout.c). Windows: desktop, handheld, small ones, phones both
 * ways round, both menu styles. With -DALBW_ANDROID the rows of a phone, and its text size (ui_metrics_phone) in more phone and
 * tablet windows, at two system font sizes and four menu sizes. At a menu size of 150% what must always be readable.
 * In the smallest windows (`small`) the questions with their buttons, the warning and the two language rows: there the
 * English rows are cut too.
 *   menu_fit_test fr FILE de FILE ...     (FIT_ALL=1: every fault, not the first 60) */
#include <math.h>
#include "menu_lang.h"

/* which marked texts the rows showed: the lookups of the code that is included below write them down */
static const char *seen(const char *key);
static const char *seen_ctx(const char *key);
static const char *seen_format(const char *key) __attribute__((format_arg(1)));
#undef TR
#undef TRF
#undef TRC
#undef TRV
#undef TRFV
#define TR(slot, en)       seen(en)
#define TRF(slot, en)      seen_format(en)
#define TRC(slot, ctx, en) seen_ctx(ctx "\004" en)
#define TRV(p)             seen_ctx(p)
#define TRFV(p)            seen_format(p)
#define main rows_main
#include "menu_rows_test.c"
#undef main

#define LEN(a) ((int)(sizeof(a) / sizeof *(a)))
typedef struct { const char *slots, *key, *en, *tr; int seen; } Text;   /* en, tr: with the examples filled in */
static Text *texts[ML_COUNT];
static int n_texts[ML_COUNT];

static Text *noting;   /* the list whose texts are written down, or NULL */
static int n_noting;
static const char *note_key(const char *key, const char *shown) {
    for (int i = 0; noting && i < n_noting; i++)
        if (!noting[i].seen && !strcmp(noting[i].key, key)) noting[i].seen = 1;
    return shown;
}
static const char *seen(const char *key) { return note_key(key, albw_tr(key)); }
static const char *seen_ctx(const char *key) { return note_key(key, albw_trc(key)); }
static const char *seen_format(const char *key) { return note_key(key, albw_trf(key)); }

static int bad;
#ifdef ALBW_ANDROID
#define PHONE 1
#else
#define PHONE 0
#endif
static const struct { int w, h; float ds; int touch, handheld, small, cut, bar; } WIN[] = {   /* cut: a camera's, at the top or left; bar: below */
    { 1920, 1080, 1.0f, 0, 0, 0, 0, 0 }, { 1280, 720, 1.0f, 0, 0, 0, 0, 0 }, { 1280, 800, 1.0f, 0, 1, 0, 0, 0 }, { 800, 480, 1.0f, 0, 0, 0, 0, 0 },
    { 640, 480, 1.0f, 0, 0, 0, 0, 0 },   { 1080, 2400, 2.625f, 1, 0, 0, 0, 0 }, { 2400, 1080, 2.625f, 1, 0, 0, 0, 0 }, { 720, 1600, 2.0f, 1, 0, 0, 0, 0 },
    { 1600, 720, 2.0f, 1, 0, 0, 0, 0 },  { 400, 240, 1.0f, 0, 0, 1, 0, 0 }, { 640, 480, 1.5f, 0, 0, 1, 0, 0 },
#if PHONE
    { 1008, 2077, 2.25f, 1, 0, 0, 0, 0 },          { 1008, 2077, 2.25f, 1, 0, 0, 108, 54 }, { 2244, 1008, 2.25f, 1, 0, 0, 108, 54 },
    { 2244, 900, 2.25f, 1, 0, 0, 0, 0 },           { 2244, 900, 2.25f, 1, 0, 0, 108, 54 },  { 1344, 2992, 3.0f, 1, 0, 0, 144, 72 },
    { 2992, 1344, 3.0f, 1, 0, 0, 144, 72 },  { 1080, 2088, 2.75f, 1, 0, 0, 0, 0 },          { 1080, 2220, 2.75f, 1, 0, 0, 132, 66 },
    { 2220, 948, 2.75f, 1, 0, 0, 132, 66 },  { 1600, 624, 2.0f, 1, 0, 0, 0, 0 },            { 1600, 624, 2.0f, 1, 0, 0, 96, 48 },
    { 1600, 720, 2.0f, 1, 0, 0, 96, 48 },    { 1600, 2560, 2.0f, 1, 0, 0, 0, 0 },           { 2560, 1600, 2.0f, 1, 0, 0, 0, 0 },
    { 1920, 1080, 2.5f, 1, 0, 0, 0, 0 },           { 1840, 2208, 2.625f, 1, 0, 0, 0, 0 },         { 2208, 1840, 2.625f, 1, 0, 0, 0, 0 },
    { 1008, 1000, 2.25f, 1, 0, 0, 108, 54 }, { 1000, 1008, 2.25f, 1, 0, 0, 108, 54 }, { 1008, 1000, 2.25f, 1, 0, 0, 0, 0 },
    /* a part of the screen, wide and low: at the size it had before; two panes on 750 and 650 dp cut some texts */
    { 900, 720, 2.25f, 1, 0, 0, 0, 0 },      { 780, 640, 2.0f, 1, 0, 0, 0, 0 },
#endif
};
static struct { int lang, win, compact, scale; float font; } at;
static UiMetrics over_game;   /* what is drawn over the game's picture, not in the menu */
static void fault(const char *what, const char *s, float is, float room) {
    static int all = -1;
    if (all < 0) all = getenv("FIT_ALL") != NULL;
    if (bad++ >= 60 && !all) return;
    if (at.win < 0) fprintf(stderr, "%s: %s: %.2f in %.2f: \"%s\"\n", menu_lang_key(at.lang), what, is, room, s);   /* s names the window */
    else fprintf(stderr, "%s, %dx%d%s%s%s at %d%%: %s: %.2f in %.2f: \"%s\"\n", menu_lang_key(at.lang), WIN[at.win].w, WIN[at.win].h,
                 WIN[at.win].cut ? " with a cut-out" : "", at.font > 1.0f ? ", large font" : "", at.compact ? " compact" : "", at.scale, what, is, room, s);
}
static int fits(const char *what, const char *s, float px, float room) {
    float w = ui_text_width(s, px);
    if (w <= room + 0.02f) return 1;
    fault(what, s, w, room);
    return 0;
}

static void lang(int l) {
    menu_lang_set(l);
    ui_text_set_rtl(l == ML_AR);
}
static void phone_metrics(UiMetrics *m, float sp_px) {   /* ui_draw.c ui_get_menu_metrics */
    if (PHONE && m->has_touch) ui_metrics_phone(m, sp_px);
}
static void metrics(UiMetrics *m) {
    int side = WIN[at.win].w > WIN[at.win].h, cut = WIN[at.win].cut;
    ui_compute_metrics(m, WIN[at.win].w, WIN[at.win].h, 1.0f, WIN[at.win].ds, at.scale, WIN[at.win].touch, WIN[at.win].handheld,
                       side ? cut : 0, side ? 0 : cut, 0, WIN[at.win].bar);
    over_game = *m;
    phone_metrics(m, WIN[at.win].ds * (at.font > 1.0f ? at.font : 1.0f));
    if (at.compact && m->bp == UI_BP_DESKTOP) m->bp = UI_BP_HANDHELD;   /* Pause menu layout: Compact */
    for (int s = 0; s < UI_SEC_COUNT; s++) m->tab_label_em = fmaxf(m->tab_label_em, ui_text_width(TRV(UI_SEC_NAMES[s]), 1.0f));
}

/* ---- the rows, in settings that show each of their values, questions and names */
#define STATES 31
static void bind_all(char (*bind)[IN_BIND_LEN], const char *name) {
    for (int a = 0; a < IN_ACTION_COUNT; a++) snprintf(bind[a], IN_BIND_LEN, "%s", name);
}
static void state(int k, int l) {
    static const int ask[] = { MI_SET_LOAD, MI_LANG, MI_RESET, MI_QUIT, MI_UPD_INSTALL, MI_BIND_RESET, MI_BIND_RESET, MI_BIND_RESET, MI_UPD_INSTALL };
    LayoutConfig *c = &g_layout_cfg;
    reset();
    unsetenv("ALBW_NO_UPDATE_CHECK");
    slot_has = slot_older = upd_notice = upd_install = in_game = 0;
    upd_version = NULL, upd_status = "-";
    pad_name = "Xbox Controller";
    g_ss_slot = 9;
    g_bind_wait = -1;
    g_sub.active = 0;
    bind_all(input.key, "Left Shift");
    g_menu_lang_auto = ML_PT;   /* the longest name */
    if (k >= 1 && k <= 8) {   /* a value of each setting; each language */
        int odd = k & 1;
        c->language = c->menu_language = k, c->preset = (k - 1) % 7, c->rumble = k % 4, c->vsync = k % 3, c->cvd = k % 4, c->fps_mode = k % 3;
        if (k == 8) c->preset = 3;   /* (4 has two windows) */
        input.pad.layout = k == 1 ? IN_LAYOUT_LABELS : k == 2 ? IN_LAYOUT_XBOX : IN_LAYOUT_POSITIONAL;
        c->ui_scale = c->zoom = c->brightness = 150, c->volume = c->contrast = 50, c->rumble_sustain = 100;
        c->integer_scale = fullscreen = c->widescreen = c->ss_items = c->rumble_low_hp = c->bg_pause = c->bg_mute = c->bg_input = odd;
        c->linear_filter = c->shader_startup = c->update_check = !odd;
        if (k == 7) setenv("ALBW_NO_UPDATE_CHECK", "1", 1), c->update_check = 1;
        c->gamepad_led = c->ss_start = (short)odd;
        c->swap = c->custom_front = c->menu_centered = g_dbg_eft_off = g_dbg_fog_off = odd;
        c->single_screen = k == 1 || k == 2;
        g_separate = k == 4 || k == 5;
        g_dbg_speed = k == 3 ? 0 : k == 1 ? 100 : 50;
        c->frame_rate = odd ? 120 : 60;
        g_sub.active = g_sub.lost = k == 1;
        if (odd) input.toggle = ~0u;
        if (k == 6) bind_all(input.key, "");
        slot_has = k == 1 || k == 2 ? 1 : k == 3 ? -1 : k == 4 ? -2 : 0;
        slot_older = k == 2;
        upd_version = k == 1 ? NULL : "v0.8.0", upd_notice = k % 4, upd_install = k == 3;
        in_game = k == 5;
        c->touch_controls = c->second_screen = k % 3;
    } else if (k >= 9 && k <= 10) {   /* a controller with bindings of its own; one with a layout of its own only */
        g_bind_pad = 1;
        bind_all(input.pad.bind, "lefttrigger");
        input.n_overrides = 1;
        snprintf(input.overrides[0].guid, sizeof input.overrides[0].guid, "pad");
        if (k == 9) bind_all(input.overrides[0].bind, "righttrigger");
        c->preset = LAYOUT_CUSTOM, c->custom_front = k & 1;
    } else if (k >= 11 && k <= 14) {   /* a row that waits; no controller, one without a name */
        g_bind_pad = k > 11;
        g_bind_wait = k < 13 ? IN_A : -1;
        pad_name = k == 13 ? NULL : "";
        c->language = k - 6;   /* with the American ROM */
        rom_usa = 1;
        g_separate = 1, c->separate = 1, c->preset = k == 11 ? LAYOUT_TOP_ONLY : k == 12 ? LAYOUT_BOTTOM_ONLY : LAYOUT_DEFAULT;
    } else if (k >= 15 && k <= 23) {   /* the questions */
        int mi = ask[k - 15];
        g_bind_pad = k == 21 || k == 22;
        input.n_overrides = k == 22;
        upd_version = k == 23 ? NULL : "v0.8.0", upd_install = 1;
        menu_arm_confirm(mi);
        if (mi == MI_LANG) pending_language = 7;
    } else if (k == 24 || k == 25) {   /* an update whose version is not known */
        upd_version = NULL, upd_notice = k == 24 ? ALBW_UPD_NOTICE_SKIPPED : ALBW_UPD_NOTICE_SHOW;
        c->preset = LAYOUT_TOP_ONLY;
    } else if (k >= 26) {   /* what the last search for an update found */
        static const char *const status[] = { "Not checked (off)", "%s available", "Not checked yet", "Latest: %s", "Up to date (%s)" };
        int i = k - 26;
        for (int t = 0; t < n_texts[l == ML_EN ? ML_FR : l]; t++) {
            Text *x = &texts[l == ML_EN ? ML_FR : l][t];
            if (!strcmp(x->key, status[i])) upd_status = l == ML_EN ? x->en : x->tr, x->seen = 1;
        }
    }
}

typedef struct { char label[UI_LABEL_BYTES], value[UI_VALUE_BYTES]; } Row;
static Row rows_of[2][UI_MAX_VISIBLE_ROWS];
static UiRowSpec specs[UI_MAX_VISIBLE_ROWS];
static UiWorkspaceLayout wl;

/* the lines of a wrapped text beyond those its box shows */
static int hidden(const char *s, UiRect box, float px) {
    const UiWrapLines *l = ui_text_wrap_kept(s, px, box.w);
    return l->line_count - ui_wrap_shown(l, box, px, UI_DETAIL_GAP(&wl.m));
}

/* a line that ends inside a word: "Men\u00fcspra" / "che". Between Chinese characters a line may end */
static int torn(const char *s, const UiTextLines *t) {
    for (int i = 1; i < t->wrap.line_count; i++) {
        const char *next = s + t->wrap.start[i], *last = next - 1;
        while (((unsigned char)*last & 0xC0u) == 0x80u) last--;
        if (*last != ' ' && ui_utf8_next(&last) < 0x2E80u && ui_utf8_next(&next) < 0x2E80u) return 1;
    }
    return 0;
}

static int within(UiRect a, UiRect b) {
    return a.x >= b.x - 0.02f && a.y >= b.y - 0.02f && a.x + a.w <= b.x + b.w + 0.02f && a.y + a.h <= b.y + b.h + 0.02f;
}
static int apart(UiRect a, UiRect b) {
    return a.x + a.w <= b.x + 0.02f || b.x + b.w <= a.x + 0.02f || a.y + a.h <= b.y + 0.02f || b.y + b.h <= a.y + 0.02f;
}
/* an armed row: the whole question and both buttons, each whole, and all to be seen as soon as the question comes up, with
 * the row at the lower end of the list before (menu.c menu_place_rows, twice: before the question and with it) */
static void test_question(const UiMetrics *m, int n, int i, const char *q, const char *yes, const char *no) {
    UiRowSpec ask = specs[i];
    g_menu_scroll_y = 0.0f, g_menu_sel = i, g_menu_ensured_sel = -1;
    specs[i].armed = 0;
    menu_place_rows(m, specs, n, 3);
    if (!within(g_menu_wl.rows[i].row, g_menu_wl.body_clip)) fault("row out of sight", q, 0.0f, 0.0f);
    specs[i] = ask;
    menu_place_rows(m, specs, n, 3);
    const UiRowLayout *r = &g_menu_wl.rows[i];
    UiRect text = ui_row_label_box(r, m);
    UiTextLines t;
    float px = ui_confirm_px(r, ui_dp_px(m, ui_text_dp(13.0f)), yes, no), line = ui_font_line_height_em();
    ui_text_lines(&t, q, text, m->body_px, ui_label_min_px(m));
    if (t.cut) fault("question", q, ui_text_width(q, t.px), text.w);
    if (t.px * line * (float)t.lines > text.h + 0.05f) fault("question, up and down", q, t.px * line * (float)t.lines, text.h);
    if (!r->active || !within(r->row, g_menu_wl.body_clip)) fault("question's row out of sight", q, r->row.h, g_menu_wl.body_clip.h);
    if (i + 1 < n && r[1].row.y < r->row.y + r->row.h) fault("the next row over the question's", q, r[1].row.y, r->row.y + r->row.h);
    if (g_menu_wl.max_scroll_y > 0.0f && fabsf(g_menu_wl.rows[n - 1].row.y + g_menu_wl.rows[n - 1].row.h + g_menu_wl.scroll_y - g_menu_wl.max_scroll_y -
                                               g_menu_wl.body_clip.y - g_menu_wl.body_clip.h) > 9.0f * m->scale) fault("the end of the list", q, 0.0f, 0.0f);
    if (ui_workspace_hit(&g_menu_wl, r->confirm_btn.x + 1.0f, r->confirm_btn.y + r->confirm_btn.h - 1.0f).kind != UI_HIT_ROW_CONFIRM ||
        ui_workspace_hit(&g_menu_wl, r->cancel_btn.x + 1.0f, r->cancel_btn.y + r->cancel_btn.h - 1.0f).kind != UI_HIT_ROW_CANCEL)
        fault("button that no click reaches", q, 0.0f, 0.0f);
    const struct { const char *s; UiRect r; } b[2] = { { yes, r->confirm_btn }, { no, r->cancel_btn } };
    for (int k = 0; k < 2; k++) {
        fits("button", b[k].s, px, b[k].r.w);
        if (px * line > b[k].r.h) fault("button, up and down", b[k].s, px * line, b[k].r.h);
        if (px < ui_dp_px(m, 10.0f) - 0.01f) fault("the buttons' size", b[k].s, px, ui_dp_px(m, 10.0f));
        if (t.lines == 1 && b[k].r.h < 20.0f * m->scale) fault("button lower than its row has room for", b[k].s, b[k].r.h, 20.0f * m->scale);
        if (!within(b[k].r, r->row) || !apart(b[k].r, text) || !apart(b[k].r, b[!k].r)) fault("button's place", q, b[k].r.x, b[k].r.y);
        if (r->inc_btn.w > 0.0f && (!apart(b[k].r, r->inc_btn) || !apart(b[k].r, r->dec_btn))) fault("button over an arrow", q, 0.0f, 0.0f);
    }
}

static void test_rows(int l) {
    static float arrow[UI_SEC_COUNT][MI_BIND_BASE];   /* where a row's "<" stands */
    memset(arrow, 0, sizeof arrow);
    for (int k = 0; k < STATES; k++)
        for (int sec = 0; sec < UI_SEC_COUNT; sec++) {
            int items[UI_MAX_VISIBLE_ROWS], n;
            UiMetrics m;
            state(k, l);
            lang(l);   /* (reset() sets English) */
            n = menu_collect_section(sec, items, UI_MAX_VISIBLE_ROWS);
            if (sec == UI_SEC_SUPPORT && k >= 23 && k <= 25) items[n++] = MI_UPD_INSTALL, items[n++] = MI_UPD_GET, items[n++] = MI_UPD_SKIP;
            metrics(&m);
            for (int i = 0; i < n; i++) {
                menu_describe_row(items[i], rows_of[1][i].label, UI_LABEL_BYTES, rows_of[1][i].value, UI_VALUE_BYTES, &specs[i]);
                ui_row_measure(&specs[i], &m, items[i] == MI_LANG ? TR(LABEL, "Game language") : rows_of[1][i].label, rows_of[1][i].value);
            }
            ui_workspace_compute(&wl, &m, specs, n, 0.0f, 3);
            for (int i = 0; i < n; i++) {
                const UiRowLayout *r = &wl.rows[i];
                const char *label = rows_of[1][i].label;
                int own_line = items[i] == MI_LANG || items[i] == MI_MENU_LANG;   /* found by who cannot read the menu */
                if (WIN[at.win].small && !specs[i].armed && !own_line) continue;
                char *value = rows_of[1][i].value, def[UI_VALUE_BYTES] = "", help[UI_HELP_BYTES];
                UiTextLines t;
                ui_text_lines(&t, label, ui_row_label_box(r, &m), m.body_px, r->label_min_px);
                if (t.cut && !specs[i].armed) fault("label", label, ui_text_width(label, t.px), ui_row_label_box(r, &m).w);
                if (!t.cut && torn(label, &t)) fault("label, a word in two", label, t.px, ui_row_label_box(r, &m).w);
                if (t.px * ui_font_line_height_em() * (float)t.lines > r->label.h + 0.05f) fault("label, up and down", label, t.px * (float)t.lines, r->label.h);
                if (items[i] == MI_MENU_LANG && (!within(r->value_pill, r->row) || !apart(r->value_pill, ui_row_label_box(r, &m)) ||
                                                 !apart(r->reset_btn, ui_row_label_box(r, &m)) || !apart(r->reset_btn, r->value_pill)))
                    fault("the language row's boxes", label, r->value_pill.x, r->value_pill.w);
                if (r->value_pill.w > 0.0f && value[0] && (!WIN[at.win].small || items[i] == MI_MENU_LANG)) {
                    float pad, px = menu_fit_value(items[i], value, UI_VALUE_BYTES, &m, r->value_pill.w, &pad);
                    fits("value", value, px, r->value_pill.w - pad * 2.0f);
                }
                if (r->dec_btn.w > 0.0f && items[i] < MI_BIND_BASE && items[i] != MI_PAD_LAYOUT && items[i] != MI_PRESET && items[i] != MI_SWAP) {
                    float *x = &arrow[sec][items[i]];
                    if (*x > 0.0f && fabsf(*x - r->dec_btn.x) > 0.01f && specs[i].kind != UI_ROW_SLIDER) fault("the arrow moves", label, r->dec_btn.x, *x);
                    *x = r->dec_btn.x;
                }
                if (specs[i].armed) test_question(&m, n, i, label, specs[i].yes, specs[i].no);
                /* the detail card with this row selected */
                int mod = menu_item_modified(items[i], def, sizeof def), en_hidden = 0;
                UiDetailLayout d;
                const char *h = menu_help(items[i], help, sizeof help);
                if (!h || wl.detail_card.w <= 0.0f) continue;
                int more = 0;
                ui_detail_compute(&d, &wl, label, 0, mod && def[0], NULL, h);
                more = hidden(h, d.help, d.help_px);
                if (more > 0 && l != ML_EN) {   /* the English one does not fit either: then no more lines than that one */
                    char eh[UI_HELP_BYTES];
                    UiDetailLayout ed;
                    lang(ML_EN);
                    const char *e = menu_help(items[i], eh, sizeof eh);
                    ui_detail_compute(&ed, &wl, label, 0, mod && def[0], NULL, e);
                    en_hidden = hidden(e, ed.help, ed.help_px);
                    lang(l);
                }
                if (more > en_hidden) fault("help, lines that do not show", h, (float)more, (float)en_hidden);
                if (d.title.w > 0.0f) {
                    ui_text_lines(&t, label, d.title, ui_dp_px(&m, ui_text_dp(14.0f)), ui_dp_px(&m, ui_least_dp(11.0f)));
                    if (t.cut) fault("title", label, ui_text_width(label, t.px), d.title.w);
                    if (!t.cut && torn(label, &t)) fault("title, a word in two", label, t.px, d.title.w);
                }
                if (d.pill.w > 0.0f) {
                    UiRect r2 = { 0.0f, 0.0f, d.pill.w - (d.tall ? 12.0f * m.scale : 0.0f), d.pill.h };
                    ui_text_lines(&t, def, r2, d.px, ui_dp_px(&m, ui_least_dp(11.0f)));
                    if (t.cut) fault("default pill", def, ui_text_width(def, t.px), r2.w);
                }
            }
        }
}

/* a window's sizes from 400x240 on */
static const struct { int w, h; } size[] = { { 400, 240 }, { 480, 272 }, { 560, 315 }, { 640, 360 }, { 640, 480 }, { 720, 480 }, { 800, 480 },
                                             { 854, 480 }, { 960, 540 }, { 1024, 600 }, { 1280, 720 }, { 1920, 1080 } };

/* the row of the menu's language, for who cannot read the menu: its English words too, and the search finds it by them */
static void test_language_row(int l) {
    char label[UI_LABEL_BYTES], value[UI_VALUE_BYTES], want[UI_LABEL_BYTES];
    UiRowSpec sp;
    at.lang = l, at.win = 1, at.compact = 0, at.scale = 100;
    state(0, l);
    lang(l);
    const char *own = albw_tr("Menu language");
    snprintf(want, sizeof want, l == ML_EN ? "%s" : "%s (Menu\u00a0language)", own);
    menu_describe_row(MI_MENU_LANG, label, sizeof label, value, sizeof value, &sp);
    if (strcmp(label, want)) fault("the language row's label", label, 0.0f, 0.0f);
    if (l == ML_AR) {   /* as it is drawn, from left to right: the English words in order, in their brackets */
        static const char en[] = "(Menu\1language)";
        uint16_t v[UI_LINE_UNITS];
        int n = ui_text_visual(label, -1, v, UI_LINE_UNITS), ok = n > (int)strlen(en);
        for (int i = 0; ok && en[i]; i++) ok = v[i] == (en[i] == 1 ? 0xA0 : en[i]);
        if (!ok) fault("the language row's brackets", label, (float)n, 0.0f);
    }
    static const char *const query[] = { "menu language", "Menu language", "language menu" };
    for (int q = 0; q < LEN(query) + 1; q++) {
        g_search_on = 1;
        if (!found(q < LEN(query) ? query[q] : own, MI_MENU_LANG)) fault("no search result", q < LEN(query) ? query[q] : own, 0.0f, 0.0f);
        g_search_on = 0;
    }
    int was = menu_lang_force_english(1);   /* the bug report */
    menu_describe_row(MI_MENU_LANG, label, sizeof label, value, sizeof value, &sp);
    if (strcmp(label, "Menu language")) fault("the language row's label in English", label, 0.0f, 0.0f);
    menu_lang_force_english(was);
}

/* That row in the list of File, selected: its label is whole, with no word in two, in every window from 320x200 on, on Auto
 * and chosen. A part of the sweep (every 20 px up to 1300x800, menu sizes by 10) that the rule was made with: each kind of
 * layout, with each form of the row. The limit: a window lower than 132 units, whose list shows less than one row */
static void test_language_row_windows(int l) {
    static const short width[] = { 320, 360, 400, 480, 560, 640, 720, 960, 1280 }, height[] = { 200, 220, 240, 320, 400, 480, 600, 720 };
    static const struct { float density, display; int touch; } screen[] = { { 1.0f, 1.0f, 0 }, { 1.0f, 1.5f, 0 }, { 2.0f, 2.0f, 0 }, { 1.0f, 2.0f, 1 } };
    static const int size_pct[] = { 80, 100, 120, 150 };
    char what[96];
    at.lang = l, at.win = -1;
    for (int chosen = 0; chosen < 2; chosen++) {
        int items[UI_MAX_VISIBLE_ROWS], n, at_ = 0;
        state(0, l);
        g_layout_cfg.menu_language = chosen ? l : 0, g_menu_lang_auto = l;
        lang(l);
        n = menu_collect_section(UI_SEC_FILE, items, UI_MAX_VISIBLE_ROWS);
        for (int i = 0; i < n; i++) {
            menu_describe_row(items[i], rows_of[1][i].label, UI_LABEL_BYTES, rows_of[1][i].value, UI_VALUE_BYTES, &specs[i]);
            if (items[i] == MI_MENU_LANG) at_ = i;
        }
        const char *label = rows_of[1][at_].label;
        char *value = rows_of[1][at_].value;
        for (int k = 0; k < LEN(width) * LEN(height) * LEN(screen) * LEN(size_pct); k++) {
            int w = width[k % LEN(width)], h = height[k / LEN(width) % LEN(height)], pct = size_pct[k / LEN(width) / LEN(height) % LEN(size_pct)];
            int sc = k / LEN(width) / LEN(height) / LEN(size_pct);
            float d = screen[sc].density;
            UiMetrics m;
            UiTextLines t;
            ui_compute_metrics(&m, (int)((float)w * d), (int)((float)h * d), d, screen[sc].display, pct, screen[sc].touch, 0, 0, 0, 0, 0);
            phone_metrics(&m, screen[sc].display);
            if (m.dp_h < 132.0f) continue;
            for (int i = 0; i < n; i++) ui_row_measure(&specs[i], &m, rows_of[1][i].label, rows_of[1][i].value);
            g_menu_scroll_y = 0.0f, g_menu_sel = at_, g_menu_ensured_sel = -1;
            menu_place_rows(&m, specs, n, 3);
            const UiRowLayout *r = &g_menu_wl.rows[at_];
            UiRect box = ui_row_label_box(r, &m);
            snprintf(what, sizeof what, "%s, %dx%d, screen %d, menu %d%%, %s", label, w, h, sc, pct, chosen ? "chosen" : "Auto");
            ui_text_lines(&t, label, box, m.body_px, r->label_min_px);
            if (t.cut) fault("the language row, cut", what, ui_text_width(label, t.px), box.w);
            else if (torn(label, &t)) fault("the language row, a word in two", what, t.px, box.w);
            if (t.px * ui_font_line_height_em() * (float)t.lines > box.h + 0.05f) fault("the language row, up and down", what, t.px * (float)t.lines, box.h);
            if (t.px < (h > 240 ? ui_label_min_px(&m) : ui_small_px(&m)) - 0.01f) fault("the language row's letters", what, t.px, ui_label_min_px(&m));
            if (!within(r->row, g_menu_wl.body_clip)) fault("the language row out of sight", what, r->row.h, g_menu_wl.body_clip.h);
            if (r[1].row.y < r->row.y + r->row.h) fault("the next row over the language row", what, r[1].row.y, r->row.y + r->row.h);
            float spare = r->label_min_px < ui_label_min_px(&m) - 0.01f ? 0.0f : 1.01f * m.scale;   /* small letters: clear of the row's outline */
            float over = r->row.y - spare - box.y, under = box.y + box.h - r->row.y - r->row.h - spare;
            if (over > 0.0f || under > 0.0f || !within(r->value_pill, r->row) || !within(r->reset_btn, r->reset_btn.w > 0.0f ? r->row : r->reset_btn) ||
                !apart(r->value_pill, box) || !apart(r->reset_btn, box) || !apart(r->reset_btn, r->value_pill) || (chosen && r->reset_btn.w <= 0.0f))
                fault("the language row's boxes", what, r->value_pill.x, r->value_pill.w);
            if (h >= 240) {   /* lower ones: the label comes first */
                float pad, px = menu_fit_value(MI_MENU_LANG, value, UI_VALUE_BYTES, &m, r->value_pill.w, &pad);
                if (ui_text_width(value, px) > r->value_pill.w - pad * 2.0f + 0.02f) fault("the language row's value", what, ui_text_width(value, px), r->value_pill.w);
            }
            UiDetailLayout c;
            ui_detail_compute(&c, &g_menu_wl, label, 0, 0, NULL, NULL);
            if (c.title.w > 0.0f) {
                ui_text_lines(&t, label, c.title, ui_dp_px(&m, ui_text_dp(14.0f)), ui_dp_px(&m, ui_least_dp(11.0f)));
                if (t.cut || torn(label, &t)) fault("the language row's title", what, ui_text_width(label, t.px), c.title.w);
            }
        }
    }
}

/* the menu's change of language (menu.c ALBW_MENU_LANG_BLOCK) */
static int ui_lang_use(int l) { lang(l); return l; }
#include "menu_lang_block.inc"

/* A language chosen while the row stands at the lower end of the list: the row can get higher, and stays in view */
static void test_language_row_change(int l) {
    static const struct { int w, h, pct; } win[] = { { 320, 400, 150 }, { 320, 240, 150 }, { 400, 240, 150 }, { 400, 480, 150 }, { 640, 480, 120 } };
    char what[96];
    at.lang = l, at.win = -1;
    for (int k = 0; k < LEN(win); k++) {
        UiMetrics m;
        state(0, l);
        g_layout_cfg.menu_language = 0, g_menu_lang_auto = ML_EN;
        menu_lang_apply(ML_EN);
        ui_compute_metrics(&m, win[k].w, win[k].h, 1.0f, 1.0f, win[k].pct, 0, 0, 0, 0, 0, 0);
        snprintf(what, sizeof what, "%dx%d, menu %d%%", win[k].w, win[k].h, win[k].pct);
        for (int picked = 0; picked < 2; picked++) {
            int items[UI_MAX_VISIBLE_ROWS], n = menu_collect_section(UI_SEC_FILE, items, UI_MAX_VISIBLE_ROWS), sel = 0;
            for (int i = 0; i < n; i++) {
                menu_describe_row(items[i], rows_of[1][i].label, UI_LABEL_BYTES, rows_of[1][i].value, UI_VALUE_BYTES, &specs[i]);
                ui_row_measure(&specs[i], &m, rows_of[1][i].label, rows_of[1][i].value);
                if (items[i] == MI_MENU_LANG) sel = i;
            }
            if (!picked) g_menu_scroll_y = 0.0f, g_menu_sel = sel, g_menu_ensured_sel = -1;
            menu_place_rows(&m, specs, n, 3);
            const UiRowLayout *r = &g_menu_wl.rows[sel];
            if (!within(r->row, g_menu_wl.body_clip)) fault(picked ? "the language row after its change" : "the language row before its change", what, r->row.h, g_menu_wl.body_clip.h);
            if (picked) break;
            g_layout_cfg.menu_language = l;
            menu_lang_apply(l);
        }
    }
}

/* the header while a search is on: a box for what is typed, with room for a few letters, and the globe button beside it */
static void test_search_header(const UiMetrics *m, int l) {
    static const char *const typed[] = { NULL, "v_", "menu language_" };
    const char *name = ui_lang_name(l);
    char what[96], hint[UI_LABEL_BYTES];
    UiRowSpec sp = { .kind = UI_ROW_CYCLE, .enabled = 1, .has_stepper = 1 };
    snprintf(what, sizeof what, "%s, %dx%d, scale %.2f", name, m->fb_w, m->fb_h, m->scale);
    snprintf(hint, sizeof hint, "%s _", TR(BUTTON, "Type to search"));
    ui_workspace_compute(&wl, m, &sp, 1, 0.0f, 3);
    float px = fmaxf(ui_text_dp(12.0f) * m->scale, ui_text_dp(12.0f)), letters = ui_text_width("menu_", px);
    for (int arrow = 0; arrow < 2; arrow++)
        for (int q = -1; q < LEN(typed); q++) {   /* -1: no search */
            UiHeaderLayout h;
            const char *text = q < 0 ? TR(BUTTON, "Search  /") : typed[q] ? typed[q] : hint;
            ui_header_compute(&h, &wl, name, arrow, TR(TAB, "Search"), text, q >= 0);
            if (q >= 0 && h.pill.w - 24.0f * m->scale < letters) fault("no box for the search's letters", what, h.pill.w - 24.0f * m->scale, letters);
            if (h.pill.w > 0.0f && (!within(h.pill, wl.header) || !apart(h.pill, h.lang_hit))) fault("the search box's place", what, h.pill.x, h.pill.w);
            if (!within(h.lang, wl.header) || !apart(h.lang, wl.close_btn) || !within(h.lang, h.lang_hit) || !apart(h.lang_hit, wl.close_btn) ||
                !within(h.globe, h.lang) || h.globe.w < 1.25f * 11.0f) fault("the globe button", what, h.lang.x, h.lang.w);
            if (h.name.w > 0.0f ? !within(h.name, h.lang) || !apart(h.name, h.globe) || ui_text_width(name, h.lang_px) > h.name.w + 0.02f : q < 0)
                fault("the globe button's name", what, h.name.x, h.name.w);
        }
}
static void test_search_headers(int l) {
    UiMetrics m;
    at.lang = l;
    lang(l);
    for (at.win = 0; at.win < LEN(WIN); at.win++)
        for (at.scale = 100; at.scale <= 150; at.scale += 50)
            for (at.compact = 0; at.compact < 2; at.compact++) metrics(&m), test_search_header(&m, l);
    at.win = at.compact = 0;
    for (int i = 0; i < LEN(size) * 2; i++)
        for (at.scale = 80; at.scale <= 150; at.scale += 10) {
            ui_compute_metrics(&m, size[i / 2].w, size[i / 2].h, 1.0f, i & 1 ? 1.5f : 1.0f, at.scale, 0, 0, 0, 0, 0, 0);
            test_search_header(&m, l);
        }
}

/* ---- the texts outside the rows */
static int has(const Text *t, const char *slot) {
    const char *p = strstr(t->slots, slot);
    return p && (p == t->slots || p[-1] == ',') && (!p[strlen(slot)] || p[strlen(slot)] == ',');
}
static int is(const Text *t, const char *key) { return !strcmp(t->key, key); }

/* smaller letters rather than a word in two: each label in a box a little wider than its longest word in the smallest letters */
static void test_whole_words(int l) {
    int saved = 0;
    at.lang = l, at.win = 1, at.compact = 0, at.scale = 100;
    lang(l);
    for (int i = 0; i < n_texts[l]; i++) {
        const char *s = texts[l][i].tr;
        if (!has(&texts[l][i], "label")) continue;
        UiRect r = { 0.0f, 0.0f, 0.0f, 60.0f };
        for (const char *p = s; *p; p += strcspn(p, " "), p += *p == ' ') {
            char word[UI_LABEL_BYTES];
            snprintf(word, sizeof word, "%.*s", (int)strcspn(p, " "), p);
            r.w = fmaxf(r.w, ui_text_width(word, 11.0f) * 1.01f);
        }
        UiTextLines t, small, large;
        ui_text_lines(&small, s, r, 11.0f, 11.0f);
        ui_text_lines(&large, s, r, 14.0f, 14.0f);
        ui_text_lines(&t, s, r, 14.0f, 11.0f);
        if (small.cut || torn(s, &small)) continue;
        if (t.cut || torn(s, &t)) fault("a word in two that smaller letters keep whole", s, t.px, r.w);
        saved += !large.cut && torn(s, &large);
    }
    if (l == ML_DE && !saved) fault("no label for this check", "", 0.0f, 0.0f);
}

static void test_legend(const Text *t, const char *s) {
    char out[UI_LEGEND_BYTES];
    const UiMetrics *m = &wl.m;
    float px = ui_dp_px(m, ui_text_dp(12.0f)), small = ui_dp_px(m, ui_least_dp(11.0f));
    float room = ui_footer_box(&wl).w;
    if (strstr(t->en, "   |   ") && !strstr(t->en, "Cancel")) {   /* the footer; the one of the camera's test, in a pill */
        if (strstr(t->en, "Return to Menu")) {
            UiSlotBox z;
            m = &over_game;
            small = ui_dp_px(m, ui_least_dp(11.0f));
            UiRect window = { 0.0f, 0.0f, (float)m->fb_w, (float)m->fb_h };
            ui_slot_box(&z, UI_BOX_ZOOM, m, window, 1e5f);
            px = z.px, room = z.text.w;
        } else if (m->bp == UI_BP_COMPACT ? !strstr(t->en, "Up/Down   |") && !strstr(t->en, "D-Pad Nav   |") && !strstr(t->en, "X Close")
                                          : !!strstr(t->en, "Up/Down   |")) return;   /* of the other style */
        const char *last = s;
        for (const char *p = s; (p = strstr(p, "   |   ")) != NULL; p += 7) last = p + 7;
        float fit = ui_legend_fit(out, sizeof out, s, px, small, room);
        fits("legend", out, fit, room);
        if (fit < small - 0.01f) fault("the legend's size", out, fit, small);
        size_t n = strlen(out), e = strlen(last);
        if (n < e || strcmp(out + n - e, last)) fault("legend without its end", out, 0.0f, 0.0f);
        if (n < strlen(s) && ui_text_width(s, small) <= room) fault("legend, cut too early", out, 0.0f, 0.0f);
        if (n == e) fault("legend, only its end", out, 0.0f, 0.0f);
    } else if (strstr(t->en, "bindings?")) {   /* the short question in the footer */
        fits("footer", s, 12.0f, room);   /* menu_draw: ui_fit_line, down to 12 px */
    } else if (strstr(t->en, "Unsaved progress") || strstr(t->en, "Cancel") || has(t, "button")) return;   /* test_warning */
    else if (wl.preview_note.w > 0.0f && !is(t, "Tap") && !is(t, "Enter") && !is(t, "Left / Right") && !is(t, "D-pad Left / Right")) {
        float nw = wl.preview_note.w, full = ui_slot_px(UI_BOX_PREVIEW_NOTE, m, wl.preview_note);
        fits("line under the preview", s, ui_slot_fit_px(UI_BOX_PREVIEW_NOTE, m, wl.preview_note, ui_text_width(s, full), nw), nw);
    }
}

static void test_warning(int l) {   /* the footer while a question waits that costs progress */
    char out[2][UI_LEGEND_BYTES], keys[UI_LEGEND_BYTES];
    const UiMetrics *m = &wl.m;
    UiRect lr = ui_footer_box(&wl);
    const char *warn = TR(LEGEND, "Unsaved progress will be lost!");
    for (int kind = 0; kind < 3; kind++)
        for (int q = 0; q < 2; q++) {
            float px = ui_dp_px(m, ui_text_dp(12.0f)), fpx = 0.0f;
            g_input_hint_kind = kind;
            menu_loss_keys(keys, sizeof keys, q ? MI_LANG : MI_QUIT);
            int n = ui_warn_lines(out, warn, keys, px, lr.w, lr.h, &fpx);
            for (int i = 0; i < n; i++) fits("warning", out[i], fpx, lr.w);
            if (strncmp(out[0], warn, strlen(warn))) fault("not the whole warning", out[0], 0.0f, 0.0f);
            if (!strstr(out[n - 1], keys) && !WIN[at.win].small) fault("warning without its keys", out[n - 1], 0.0f, 0.0f);
            float least = WIN[at.win].small ? 10.0f : l == ML_AR ? 12.0f : l == ML_ZH ? 13.0f : 10.0f;
            if (fpx < least - 0.01f) fault("the warning's size", out[0], fpx, least);
        }
    g_input_hint_kind = 0;
}

static void test_text(const Text *t, const char *s) {
    const UiMetrics *m = &wl.m;
    float dp = m->scale;
    UiRect window = { 0.0f, 0.0f, (float)m->fb_w, (float)m->fb_h };
    UiSlotBox b;
    UiTextLines tl;
    if (has(t, "tab")) {
        if (!is(t, "Search")) fits("section tab", s, ui_tab_px(&wl), wl.section_tab[0].w - (m->bp == UI_BP_DESKTOP ? 28.0f : 8.0f) * dp);
    }
    if (has(t, "legend")) test_legend(t, s);
    UiDetailLayout d = { 0 };
    if (has(t, "note")) ui_detail_compute(&d, &wl, "-", 0, 1, s, NULL);
    if (has(t, "note") && d.note.w <= 0.0f) {   /* no detail card: one or two lines in the footer, as whole as the English note */
        ui_footer_note(&tl, s, &wl);
        if (tl.cut) {
            int l = menu_lang_get();
            float w = ui_text_width(s, tl.px);
            lang(ML_EN);
            ui_footer_note(&tl, t->en, &wl);
            lang(l);
            if (!tl.cut) fault("note in the footer", s, w, ui_footer_box(&wl).w * 2.0f);
        }
    }
    if (at.scale > 100) return;
    /* on the game's top screen, as wide as the window at most: the line under the pause pages, the title's prompt */
    if (has(t, "pause") || strstr(s, "{A}")) fits("line on the picture", s, 15.0f, window.w * 0.96f);
    if (d.note.w > 0.0f) {
        int more = hidden(s, d.note, d.note_px);
        if (more > 0) {
            UiDetailLayout e;
            ui_detail_compute(&e, &wl, "-", 0, 1, t->en, NULL);
            int en = hidden(t->en, e.note, e.note_px);
            if (more > en) fault("note, lines that do not show", s, (float)more, (float)en);
        }
    }
    m = &over_game, dp = m->scale;
    if (has(t, "toast")) {
        float px = ui_slot_px(UI_BOX_TOAST, m, window), label = ui_text_width(TR(TOAST, "Save State"), px);
        if (ui_text_width(s, px) < label) label = 0.0f;
        float w = ui_text_width(s, px) + label + 12.0f * dp;
        ui_slot_box(&b, UI_BOX_TOAST, m, window, w);
        float fit = ui_slot_fit_px(UI_BOX_TOAST, m, window, w, b.text.w);
        if (w * fit / px > b.text.w + 0.02f) fault("toast", s, w * fit / px, b.text.w);
    }
    if (has(t, "card") && !strstr(s, "{A}")) {
        int id = strstr(t->en, "Warming") ? UI_BOX_CARD_TITLE : strstr(t->en, "First run") ? UI_BOX_CARD_LINE : UI_BOX_NOTICE;
        UiRect in = window;
        if (id == UI_BOX_NOTICE)   /* over the game's top screen: 400x240 above 320x240, as large as the window allows */
            in.h = fminf(window.w * 0.6f, window.h * 0.5f), in.w = in.h / 0.6f;
        float px = ui_slot_px(id, m, in), w = ui_text_width(s, px);
        ui_slot_box(&b, id, m, in, w);
        float room = b.text.w;
        if (id == UI_BOX_CARD_TITLE) {
            char pct[16], n[48];
            ui_percent(pct, sizeof pct, 100);
            ui_fmt(n, sizeof n, "300 / 300  (%s)", pct);
            room -= ui_text_width(n, ui_dp_px(m, ui_text_dp(13.0f))) + 10.0f * dp;
        }
        fits("card", s, ui_slot_fit_px(id, m, in, w, room), room);
    }
    m = &wl.m;
    if (has(t, "badge") && wl.preview_card.w > 0.0f) {
        UiRect card = wl.preview_card, in = card;
        int id = strstr(t->en, "SLOT") ? UI_BOX_SLOT_BADGE : is(t, "LIVE PREVIEW") ? UI_BOX_BADGE :
                 is(t, "Paused") || is(t, "Dual Windows") ? UI_BOX_TAG : UI_BOX_SLOT_STATE;
        if (id == UI_BOX_TAG) {   /* right of the badge */
            ui_slot_box(&b, UI_BOX_BADGE, m, card, ui_text_width(TR(BADGE, "LIVE PREVIEW"), ui_slot_px(UI_BOX_BADGE, m, card)));
            in.x = b.box.x + b.box.w;
            in.w = card.x + card.w - in.x;
        }
        float w = ui_text_width(s, ui_slot_px(id, m, in));
        ui_slot_box(&b, id, m, in, w);
        fits("badge", s, ui_slot_fit_px(id, m, in, w, b.text.w), b.text.w);
    }
}

/* the save-state badge with a state of another build: in one of its forms */
static void test_slot_badge(void) {
    if (wl.preview_card.w <= 0.0f) return;
    char s[UI_LEGEND_BYTES], date[UI_VALUE_BYTES];
    UiRect card = wl.preview_card;
    for (int form = 0; form < UI_DATE_FORMS; form++) {
        UiSlotBox b;
        ui_state_date(date, sizeof date, 1797948300, 1, form);
        ui_fmt(s, sizeof s, albw_trf("SLOT %d \xc2\xb7 %s"), 10, date);
        float w = ui_text_width(s, ui_slot_px(UI_BOX_SLOT_BADGE, &wl.m, card));
        ui_slot_box(&b, UI_BOX_SLOT_BADGE, &wl.m, card, w);
        if (w * ui_slot_fit_px(UI_BOX_SLOT_BADGE, &wl.m, card, w, b.text.w) / b.px <= b.text.w + 0.02f) return;
    }
    fault("the badge's date", s, 0.0f, 0.0f);
}

/* ---- the name box (menu.c ne_draw): the settings search and the game's own names */
typedef struct { float button, legend, note; int cut; } NameBox;   /* sizes; cut: something is not whole */
static NameBox name_box(const UiMetrics *m, int page, const char *const *pad, char *what, size_t n) {
    NameBox r = { 0 };
    UiNeLayout l;
    ui_ne_layout_compute_page(&l, m, page, pad);
    const char *label[4] = { albw_trc(UI_NE_BTN_SPACE), albw_trc(UI_NE_BTN_DELETE), albw_trc(UI_NE_BTN_CANCEL), albw_trc(UI_NE_BTN_OK) };
    const UiRect *at_[4] = { &l.space_btn, &l.del_btn, &l.cancel_btn, &l.ok_btn };
    what[0] = 0;
    r.button = ui_ne_button_px(&l, ui_dp_px(m, ui_text_dp(12.0f)));
    for (int b = 0; b < 4; b++)
        if (ui_text_width(label[b], r.button) > at_[b]->w) r.cut = 1, snprintf(what, n, "%s", label[b]);
    float tpx = fmaxf(16.0f * m->scale, 14.0f);
    const char *title = albw_trc(UI_NE_TITLE);
    if (ui_text_width(title, tpx) > l.title.w) r.cut = 1, snprintf(what, n, "%s", title);
    r.note = 9.0f;
    if (l.note.w > 0.0f) {
        const char *const note[2] = { albw_trc(UI_NE_NOTE_AR), albw_trc(UI_NE_NOTE_AR_SHORT) };
        const char *s = note[ui_fit_line(note, 2, ui_dp_px(m, ui_text_dp(11.0f)), 9.0f, l.note.w, &r.note)];
        if (ui_text_width(s, r.note) > l.note.w + 0.02f) r.cut = 1, snprintf(what, n, "%s", s);
    }
    r.legend = 10.0f;
    if (l.hint.h > 0.0f) {
        char leg[UI_LEGEND_BYTES];
        int lines = 1;
        ui_ne_legend(leg, sizeof leg, page != UI_NE_LATIN, pad != NULL, pad ? pad[0] : "A", pad ? pad[1] : "B", pad ? pad[2] : "Y",
                     ui_dp_px(m, ui_text_dp(11.0f)), l.hint.w, l.hint_lines, &r.legend, &lines);
        char *second = lines == 2 ? strchr(leg, '\n') : NULL;
        if (second) *second++ = 0;
        if (ui_text_width(leg, r.legend) > l.hint.w + 0.02f || (second && ui_text_width(second, r.legend) > l.hint.w + 0.02f)) r.cut = 1, snprintf(what, n, "%s", leg);
    }
    return r;
}

static void test_name_box(int l) {
    at.lang = l;
    static const struct { int w, h; float pd; int scale; } tiny[] = { { 300, 400, 1.0f, 150 }, { 800, 288, 2.0f, 150 } };
    static const char *const names[3] = { "Cross", "Circle", "Triangle" };
    for (int w = 0; w < LEN(WIN) * 2 + LEN(tiny); w++)
        for (int page = UI_NE_LATIN; page <= UI_NE_ARABIC; page++)
            for (int pad = 0; pad < 2; pad++) {
                UiMetrics m;
                char what[UI_LEGEND_BYTES], en_what[UI_LEGEND_BYTES];
                const int t = w - LEN(WIN) * 2;
                at.win = t < 0 ? w / 2 : 0, at.compact = 0, at.scale = t < 0 ? w % 2 ? 150 : 100 : 150;
                lang(ML_EN);
                if (t < 0) metrics(&m);
                else ui_compute_metrics(&m, tiny[t].w, tiny[t].h, tiny[t].pd, 1.0f, tiny[t].scale, 0, 0, 0, 0, 0, 0);
                NameBox en = name_box(&m, page, pad ? names : NULL, en_what, sizeof en_what);
                lang(l);
                NameBox r = name_box(&m, page, pad ? names : NULL, what, sizeof what);
                if (r.cut && !en.cut) fault("name box", what, (float)page, (float)pad);
                if (r.button < 9.0f && r.button < en.button * 0.6f) fault("name box's buttons", "size", r.button, en.button);
            }
}

static int bytes_of(const Text *t) {
    return has(t, "label") ? UI_LABEL_BYTES : has(t, "value") || has(t, "pill") ? UI_VALUE_BYTES : has(t, "note") ? UI_NOTE_BYTES :
           has(t, "toast") ? UI_TOAST_VALUE_BYTES : has(t, "help") ? UI_HELP_BYTES : UI_LEGEND_BYTES;
}

static void load(int l, const char *path) {
    char line[4096];
    FILE *f = fopen(path, "r");
    if (!f) exit(2);
    texts[l] = calloc(2000, sizeof **texts);
    while (texts[l] && n_texts[l] < 2000 && fgets(line, sizeof line, f)) {
        char *p = strdup(line), *field[4] = { p };
        p[strcspn(p, "\n")] = 0;
        for (int i = 1; i < 4; i++) {
            char *tab = strchr(field[i - 1], '\t');
            if (!tab) exit(2);
            *tab = 0;
            field[i] = tab + 1;
        }
        texts[l][n_texts[l]++] = (Text){ field[0], field[1], field[2], field[3], 0 };
    }
    fclose(f);
    if (n_texts[l] < 400) { fprintf(stderr, "menu_fit_test: %s: %d texts\n", path, n_texts[l]); exit(2); }
}

/* menu sizes and system font sizes: the first two in every window, the others on phones, where the window's room does not make
 * them the same as one before */
static const struct { int scale; float font; } SIZES[] = { { 100, 1.0f }, { 150, 1.0f }, { 80, 1.0f }, { 125, 1.0f },
                                                           { 100, 1.3f }, { 150, 1.3f }, { 80, 1.3f }, { 125, 1.3f } };
static int another_size(int s) {
    UiMetrics now, m;
    if (!PHONE || !WIN[at.win].touch) return 0;
    lang(at.lang);
    metrics(&now);
    int another = 1;
    for (int i = 0; i < s && another; i++) {
        at.scale = SIZES[i].scale, at.font = SIZES[i].font;
        metrics(&m);
        another = memcmp(&m, &now, sizeof m) != 0;
    }
    at.scale = SIZES[s].scale, at.font = SIZES[s].font;
    return another;
}

int main(int argc, char **argv) {
    setenv("TZ", "UTC", 1);
    for (int a = 1; a + 1 < argc; a += 2)
        for (int l = ML_FR; l < ML_COUNT; l++)
            if (!strcmp(argv[a], menu_lang_key(l))) load(l, argv[a + 1]);
    for (int l = ML_FR; l < ML_COUNT; l++)
        if (!n_texts[l]) { fprintf(stderr, "menu_fit_test: no texts in %s\n", menu_lang_key(l)); return 2; }
    int checked = 0;
    for (int l = ML_EN; l < ML_COUNT; l++) test_name_box(l), test_whole_words(l), test_language_row(l), test_language_row_windows(l), test_language_row_change(l), test_search_headers(l);
    for (int l = ML_EN; l < ML_COUNT; l++)
        for (int s = 0; s < LEN(SIZES); s++)
            for (int w = 0; w < LEN(WIN); w++)
                for (int compact = 0; compact < (w < 2 ? 2 : 1); compact++) {
                    at.lang = l, at.win = w, at.compact = compact, at.scale = SIZES[s].scale, at.font = SIZES[s].font;
                    if (s > 1 && !another_size(s)) continue;
                    noting = l != ML_EN && !w && !s && !compact ? texts[l] : NULL, n_noting = n_texts[l];
                    test_rows(l);
                    noting = NULL;
                    lang(l);
                    UiMetrics m;
                    UiRowSpec sp = { .kind = UI_ROW_CYCLE, .enabled = 1, .has_stepper = 1 };
                    metrics(&m);
                    ui_workspace_compute(&wl, &m, &sp, 1, 0.0f, 3);
                    test_warning(l);
                    if (WIN[w].small) continue;
                    test_slot_badge();
                    int from = l == ML_EN ? ML_FR : l;
                    for (int i = 0; i < n_texts[from]; i++, checked++) test_text(&texts[from][i], l == ML_EN ? texts[from][i].en : texts[from][i].tr);
                }
    /* nothing was forgotten above: the rows showed each text of a row (those of this build: the suite runs it as Android too), and none is too long for
     * the memory it is written into */
    static const char *const elsewhere[] = {
        "unknown date", "%s (other build)", "%d%%",   /* ui_layout.c, inside the values above */
#ifdef ALBW_ANDROID   /* the rows that only the other build has */
        "Audio device", "System default", "Controllers in background", "Frame rate", "120 Hz (60 for now)", "120 Hz (inactive)",
        "Fullscreen (F11)", "Window mode (F5)", "Two windows",
#else
        "Azahar textures", "Choose folder", "On-screen controls", "Second display",
#endif
        "None", "save folder\004None", "Unlimited", ", ", "Shared key with: %s", "Controls", "Fullscreen", "Joined",
    };
    for (int i = 0; i < n_texts[ML_FR]; i++) {
        Text *t = &texts[ML_FR][i];
        int known = t->seen;
        for (int e = 0; e < LEN(elsewhere); e++) known |= is(t, elsewhere[e]);
        if (!known && (has(t, "label") || has(t, "value") || has(t, "pill"))) { bad++; fprintf(stderr, "menu_fit_test: no state shows %s \"%s\"\n", t->slots, t->en); }
        for (int l = ML_FR; l < ML_COUNT; l++)
            if ((int)strlen(texts[l][i].tr) >= bytes_of(t)) { bad++; fprintf(stderr, "menu_fit_test: %s: longer than its buffer: \"%s\"\n", menu_lang_key(l), texts[l][i].tr); }
    }
    if (bad) { fprintf(stderr, "menu_fit_test: %d faults\n", bad); return 1; }
    printf("menu_fit_test: %d texts, %d languages, %d windows ok (%d checks)\n", n_texts[ML_FR], ML_COUNT - 1, LEN(WIN), checked);
    return 0;
}
