/* Host unit tests for ui_layout.c (MTSDF unpacking, UTF-8, metrics, responsive workspace, hit-testing)
 * and new layout.c config keys (ui_scale, show_fps, menu_style).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "layout.h"
#include "menu_font.h"
#include "menu_font_ar.h"
#include "platform.h"
#include "ui_layout.h"
#include "../../runtime/savestate.h"   /* SS_NOTE_* */

static int g_fail;
#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); g_fail++; } } while (0)

static int rect_inside(UiRect inner, UiRect outer) {
    return inner.x >= outer.x - 0.5f && inner.y >= outer.y - 0.5f &&
           inner.x + inner.w <= outer.x + outer.w + 0.5f &&
           inner.y + inner.h <= outer.y + outer.h + 0.5f;
}

static int rects_disjoint(UiRect a, UiRect b) {
    if (a.w <= 0.0f || a.h <= 0.0f || b.w <= 0.0f || b.h <= 0.0f) return 1;
    return (a.x + a.w <= b.x + 0.5f) || (b.x + b.w <= a.x + 0.5f) ||
           (a.y + a.h <= b.y + 0.5f) || (b.y + b.h <= a.y + 0.5f);
}

static void test_font_and_typography(void) {
    uint8_t *rgba = (uint8_t *)calloc(1, MENU_FONT_RAW_BYTES);
    CHECK(rgba != NULL);
    CHECK(ui_font_decompress_rgba(rgba, MENU_FONT_RAW_BYTES) == 1);
    CHECK(ui_font_decompress_rgba(rgba, MENU_FONT_RAW_BYTES - 1) == 0);

    long nz = 0;
    for (int i = 0; i < MENU_FONT_RAW_BYTES; i++)
        if (rgba[i] != 0) nz++;
    CHECK(nz > 10000);
    free(rgba);

    /* UTF-8 decoding + fallback */
    const char *s = "A\xC3\xA9\xE2\x9C\x93\xFF!";
    CHECK(ui_utf8_next(&s) == 'A');
    CHECK(ui_utf8_next(&s) == 0xE9u);     /* Latin e-acute */
    CHECK(ui_utf8_next(&s) == 0x2713u);   /* checkmark */
    CHECK(ui_utf8_next(&s) == '?');       /* invalid byte falls back cleanly */
    CHECK(ui_utf8_next(&s) == '!');
    CHECK(ui_utf8_next(&s) == 0u);

    /* Every glyph resolves without crash */
    CHECK(ui_font_glyph('A')->cp == 'A');
    CHECK(ui_font_glyph(0x2026u)->cp == 0x2026u);
    CHECK(ui_font_glyph(0x1F600u)->cp == '?');

    /* Tabular digits: uniform advance and zero inter-digit kerning */
    float tab = ui_font_tab_adv_em();
    CHECK(tab > 0.5f && tab < 0.8f);
    for (uint32_t d = '0'; d <= '9'; d++) {
        CHECK(fabsf(ui_font_glyph(d)->adv - tab) < 1e-5f);
        CHECK(fabsf(ui_font_kern(d, '1')) < 1e-6f);
        CHECK(fabsf(ui_font_kern('A', d)) < 1e-6f);
    }
    CHECK(fabsf(ui_text_width("000.0", 20.0f) - ui_text_width("111.1", 20.0f)) < 1e-3f);

    /* Real GPOS kerning pair exists for proportional Latin uppercase */
    CHECK(ui_font_kern('A', 'V') < -0.01f || ui_font_kern('T', 'o') < -0.01f);

    /* Name Entry's Arabic atlas: every Arabic Presentation Forms-B letter form (U+FE80..U+FEFC: hamza .. yaa and the
     * lam-alef ligatures) and alef maksura's initial and medial forms (U+FBE8, U+FBE9), all rtl_visual_line gives for
     * the letters Name Entry takes (arabic/test.cpp), have an outline inside the atlas; nothing else is in it */
    for (uint32_t i = 0; i < 2 + 0xFEFDu - 0xFE80u; i++) {
        uint32_t cp = i < 2 ? 0xFBE8u + i : 0xFE80u + i - 2;
        const UiGlyph *g = ui_font_ar_glyph(cp);
        CHECK(g && g->cp == cp && g->adv > 0.1f && g->adv < 2.0f);
        CHECK(g && g->al >= 0.0f && g->ar <= 1.0f && g->at >= 0.0f && g->ab <= 1.0f && g->ar > g->al && g->ab > g->at);
    }
    CHECK(ui_font_ar_glyph(0x060Cu) && ui_font_ar_glyph(0x061Bu) && ui_font_ar_glyph(0x061Fu));   /* comma, semicolon, ? */
    CHECK(MENU_FONT_AR_GLYPH_COUNT == 0xFEFC - 0xFE80 + 1 + 2 + 3);
    CHECK(ui_font_ar_glyph(0x0627u) == NULL && ui_font_ar_glyph('A') == NULL && ui_font_ar_glyph(0xFEFDu) == NULL);
    CHECK(ui_font_ar_glyph(0xFBE7u) == NULL && ui_font_ar_glyph(0xFBEAu) == NULL);
    int ar_bytes = MENU_FONT_AR_ATLAS_W * MENU_FONT_AR_ATLAS_H;
    uint8_t *ar = (uint8_t *)malloc((size_t)ar_bytes);
    CHECK(ar != NULL);
    CHECK(ui_atlas_unpack(UI_ATLAS_AR, ar, ar_bytes - 1) == 0);
    CHECK(ui_atlas_unpack(UI_ATLAS_AR, ar, ar_bytes) == 1);
    long ar_ink = 0;
    for (int i = 0; i < ar_bytes; i++) ar_ink += ar[i] > 128;
    CHECK(ar_ink > 10000);
    /* the alef's isolated form is inked (its atlas rectangle holds distances above the edge) */
    const UiGlyph *alef = ui_font_ar_glyph(0xFE8Du);
    int ink_alef = 0;
    for (int y = (int)(alef->at * MENU_FONT_AR_ATLAS_H); y < (int)(alef->ab * MENU_FONT_AR_ATLAS_H); y++)
        for (int x = (int)(alef->al * MENU_FONT_AR_ATLAS_W); x < (int)(alef->ar * MENU_FONT_AR_ATLAS_W); x++)
            ink_alef += ar[y * MENU_FONT_AR_ATLAS_W + x] > 128;
    CHECK(ink_alef > 20);
    free(ar);

    /* Wrapping respects max width */
    const char *para = "A Link Between Worlds native port workspace wraps clean prose onto lines.";
    UiWrapLines wl;
    ui_text_wrap(para, 16.0f, 180.0f, &wl);
    CHECK(wl.line_count >= 2);
    for (int i = 0; i < wl.line_count; i++)
        CHECK(wl.width[i] <= 180.5f);

    /* Bounded UTF-8 & surrogate / out-of-range scalar checks (exact heap allocations for ASan) */
    {
        char *b1 = (char *)malloc(1);
        CHECK(b1 != NULL);
        if (b1) {
            b1[0] = (char)0xC3;
            const char *p = b1;
            CHECK(ui_utf8_next_n(&p, b1 + 1) == 0x3Fu && p == b1 + 1);
            CHECK(ui_utf8_next_n(&p, b1 + 1) == 0u);
            CHECK(fabsf(ui_text_width_n(b1, 1, 16.0f) - ui_text_width("?", 16.0f)) < 1e-4f);
            free(b1);
        }
        char *b2 = (char *)malloc(2);
        CHECK(b2 != NULL);
        if (b2) {
            b2[0] = (char)0xE2; b2[1] = (char)0x9C;
            const char *p = b2;
            CHECK(ui_utf8_next_n(&p, b2 + 2) == 0x3Fu && p == b2 + 1);
            CHECK(ui_utf8_next_n(&p, b2 + 2) == 0x3Fu && p == b2 + 2);
            CHECK(fabsf(ui_text_width_n(b2, 2, 16.0f) - ui_text_width("??", 16.0f)) < 1e-4f);
            free(b2);
        }
        char *b3 = (char *)malloc(3);
        CHECK(b3 != NULL);
        if (b3) {
            b3[0] = (char)0xF0; b3[1] = (char)0x9F; b3[2] = (char)0x98;
            const char *p = b3;
            CHECK(ui_utf8_next_n(&p, b3 + 3) == 0x3Fu);
            CHECK(ui_utf8_next_n(&p, b3 + 3) == 0x3Fu);
            CHECK(ui_utf8_next_n(&p, b3 + 3) == 0x3Fu);
            CHECK(p == b3 + 3);
            free(b3);
        }
        const char *sur_lo = "\xED\xA0\x80"; /* U+D800 */
        const char *sur_hi = "\xED\xBF\xBF"; /* U+DFFF */
        const char *above  = "\xF4\x90\x80\x80"; /* U+110000 */
        const char *over2  = "\xC0\xAF";
        CHECK(ui_utf8_next(&sur_lo) == 0x3Fu);
        CHECK(ui_utf8_next(&sur_hi) == 0x3Fu);
        CHECK(ui_utf8_next(&above) == 0x3Fu);
        CHECK(ui_utf8_next(&over2) == 0x3Fu);
    }

    /* Strict LZ4 block decoder validation */
    {
        uint8_t dst[64];
        const uint8_t valid_lit[] = { 0x50, 'a', 'b', 'c', 'd', 'e' };
        CHECK(ui_lz4_decode_block(valid_lit, sizeof valid_lit, dst, 5) == 1);
        CHECK(memcmp(dst, "abcde", 5) == 0);

        const uint8_t valid_match[] = { 0x50, 'a', 'b', 'c', 'd', 'e', 0x05, 0x00, 0x50, 'X', 'Y', 'Z', '!', '!' };
        CHECK(ui_lz4_decode_block(valid_match, sizeof valid_match, dst, 14) == 1);
        CHECK(memcmp(dst, "abcdeabcdXYZ!!", 14) == 0);

        const uint8_t trailing_garbage[] = { 0x50, 'a', 'b', 'c', 'd', 'e', 0x00 };
        CHECK(ui_lz4_decode_block(trailing_garbage, sizeof trailing_garbage, dst, 5) == 0);

        const uint8_t eof_after_ff_lit[] = { 0xF0, 0xFF };
        CHECK(ui_lz4_decode_block(eof_after_ff_lit, sizeof eof_after_ff_lit, dst, 15) == 0);

        const uint8_t eof_after_ff_ml[] = { 0x5F, 'a', 'b', 'c', 'd', 'e', 0x05, 0x00, 0xFF };
        CHECK(ui_lz4_decode_block(eof_after_ff_ml, sizeof eof_after_ff_ml, dst, 24) == 0);

        const uint8_t ends_on_match[] = { 0x50, 'a', 'b', 'c', 'd', 'e', 0x05, 0x00 };
        CHECK(ui_lz4_decode_block(ends_on_match, sizeof ends_on_match, dst, 9) == 0);

        const uint8_t bad_term_nibble[] = { 0x51, 'a', 'b', 'c', 'd', 'e' };
        CHECK(ui_lz4_decode_block(bad_term_nibble, sizeof bad_term_nibble, dst, 5) == 0);

        const uint8_t zero_off[] = { 0x50, 'a', 'b', 'c', 'd', 'e', 0x00, 0x00, 0x50, '1', '2', '3', '4', '5' };
        CHECK(ui_lz4_decode_block(zero_off, sizeof zero_off, dst, 14) == 0);

        const uint8_t oob_off[] = { 0x50, 'a', 'b', 'c', 'd', 'e', 0x06, 0x00, 0x50, '1', '2', '3', '4', '5' };
        CHECK(ui_lz4_decode_block(oob_off, sizeof oob_off, dst, 14) == 0);

        CHECK(ui_lz4_decode_block(valid_lit, sizeof valid_lit, dst, 4) == 0);
    }
}

static void test_responsive_breakpoints_and_hit(void) {
    UiRowSpec specs[16];
    for (int i = 0; i < 16; i++) {
        specs[i] = (UiRowSpec){ UI_ROW_TOGGLE, 1, (i % 3 == 0), 0, 0, 0, 0.0f, 0, 0, 0, 0, 0, 0, 0 };
    }
    specs[2] = (UiRowSpec){ UI_ROW_SLIDER, 1, 1, 0, 1, 0, 0.5f, 0, 0, 0, 0, 0, 0, 0 };
    specs[3] = (UiRowSpec){ UI_ROW_CONFIRM, 1, 0, 1, 0, 0, 0.0f, 0, 0, 0, 0, 0, 0, 0 };
    specs[0] = (UiRowSpec){ UI_ROW_RESTART_CYCLE, 1, 1, 1, 0, 1, 0.0f, 0, 0, 0, 0, 0, 0, 0 };
    specs[4] = (UiRowSpec){ UI_ROW_CYCLE, 1, 0, 0, 0, 1, 0.0f, 0, 0, 0, 0, 0, 0, 0 };

    struct {
        int w, h;
        float pd, ds;
        int scale_pct, touch, handheld;
        UiBreakpoint exp_bp;
    } cases[] = {
        { 320,  240, 1.0f, 1.0f, 100, 0, 0, UI_BP_COMPACT },
        { 400,  240, 1.0f, 1.0f, 100, 0, 0, UI_BP_COMPACT },
        { 800,  240, 1.0f, 1.0f, 100, 0, 0, UI_BP_HANDHELD },
        { 390,  844, 1.0f, 1.0f, 100, 1, 0, UI_BP_COMPACT },
        { 1280, 800, 1.0f, 1.0f, 100, 0, 1, UI_BP_HANDHELD },
        { 1280, 720, 1.0f, 1.0f, 100, 0, 0, UI_BP_DESKTOP },
        { 1920,1080, 1.0f, 1.0f, 100, 0, 0, UI_BP_DESKTOP },
        { 3840,2160, 2.0f, 2.0f, 100, 0, 0, UI_BP_DESKTOP },
        { 1280, 720, 1.0f, 1.0f,  80, 0, 0, UI_BP_DESKTOP },
        { 1280, 720, 1.0f, 1.0f, 150, 0, 0, UI_BP_HANDHELD },
    };

    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        UiMetrics m;
        ui_compute_metrics(&m, cases[c].w, cases[c].h, cases[c].pd, cases[c].ds,
                           cases[c].scale_pct, cases[c].touch, cases[c].handheld,
                           10, 20, 10, 12);
        CHECK(m.bp == cases[c].exp_bp);
        CHECK(m.body_px >= 14.0f);

        UiWorkspaceLayout wl;
        ui_workspace_compute(&wl, &m, specs, 16, 0.0f, 3);
        UiRect vp = { m.safe_l, m.safe_t, (float)m.fb_w - m.safe_l - m.safe_r,
                      (float)m.fb_h - m.safe_t - m.safe_b };
        CHECK(rect_inside(wl.outer, vp));
        CHECK(rect_inside(wl.header, wl.outer));
        CHECK(rect_inside(wl.footer, wl.outer));
        CHECK(rect_inside(wl.body, wl.outer));
        CHECK(rects_disjoint(wl.header, wl.body));
        CHECK(rects_disjoint(wl.body, wl.footer));
        if (wl.tabs_bar.w > 0.0f) {
            CHECK(rect_inside(wl.tabs_bar, wl.outer));
            CHECK(rects_disjoint(wl.tabs_bar, wl.body));
        }
        CHECK(wl.row_h <= wl.body_clip.h + 0.5f);
        if (wl.rail.w > 0.0f) {
            CHECK(rect_inside(wl.rail, wl.outer));
            CHECK(rects_disjoint(wl.rail, wl.body));
        }
        if (wl.inspector.w > 0.0f) {
            CHECK(rect_inside(wl.inspector, wl.outer));
            CHECK(rects_disjoint(wl.body, wl.inspector));
            CHECK(rects_disjoint(wl.preview_top_frame, wl.preview_bot_frame));
        }
        for (int s = 0; s < UI_SEC_COUNT; s++) {
            CHECK(rect_inside(wl.section_tab[s], wl.outer));
            float cx = wl.section_tab[s].x + wl.section_tab[s].w * 0.5f;
            float cy = wl.section_tab[s].y + wl.section_tab[s].h * 0.5f;
            UiHitResult hr = ui_workspace_hit(&wl, cx, cy);
            CHECK(hr.kind == UI_HIT_SECTION && hr.index == s);
        }
        if (m.bp == UI_BP_COMPACT) CHECK(wl.row_h >= 46.0f * m.scale - 0.5f);

        /* Hit-test close, slider, confirm, cancel, reset, outside */
        CHECK(ui_workspace_hit(&wl, 1.0f, 1.0f).kind == UI_HIT_OUTSIDE);
        CHECK(ui_workspace_hit(&wl, wl.close_btn.x + 4, wl.close_btn.y + 4).kind == UI_HIT_CLOSE);

        const UiRowLayout *sr = &wl.rows[2];
        if (sr->active && !rect_inside(sr->slider_track, wl.body_clip)) {
            UiHitResult clipped = ui_workspace_hit(&wl, sr->slider_track.x + sr->slider_track.w * 0.75f,
                                                   sr->slider_track.y + sr->slider_track.h * 0.5f);
            CHECK(clipped.kind != UI_HIT_ROW_SLIDER);
        }
        {
            float sy2 = ui_workspace_ensure_visible(&wl, 2, 0.0f);
            UiWorkspaceLayout wl2;
            ui_workspace_compute(&wl2, &m, specs, 16, sy2, 3);
            const UiRowLayout *sr2 = &wl2.rows[2];
            CHECK(sr2->active && rect_inside(sr2->row, wl2.body_clip));
            UiHitResult sh = ui_workspace_hit(&wl2, sr2->slider_track.x + sr2->slider_track.w * 0.75f,
                                              sr2->slider_track.y + sr2->slider_track.h * 0.5f);
            CHECK(sh.kind == UI_HIT_ROW_SLIDER && sh.index == 2 && fabsf(sh.slider_t - 0.75f) < 0.05f);
            UiHitResult rh = ui_workspace_hit(&wl2, sr2->reset_btn.x + sr2->reset_btn.w * 0.5f,
                                              sr2->reset_btn.y + sr2->reset_btn.h * 0.5f);
            CHECK(rh.kind == UI_HIT_ROW_RESET && rh.index == 2);
        }
        {
            const UiRowLayout *row = &wl.rows[0];
            UiWorkspaceLayout before;
            specs[0].armed = 0;
            ui_workspace_compute(&before, &m, specs, 16, 0.0f, 3);
            specs[0].armed = 1;
            CHECK(before.rows[0].dec_btn.x == row->dec_btn.x);
            CHECK(before.rows[0].inc_btn.x == row->inc_btn.x);
            CHECK(before.rows[0].value_pill.w > 0 && before.rows[0].reset_btn.w > 0);
            UiRect buttons[] = { row->dec_btn, row->confirm_btn, row->cancel_btn, row->inc_btn };
            UiHitKind hits[] = { UI_HIT_ROW_DEC, UI_HIT_ROW_CONFIRM, UI_HIT_ROW_CANCEL, UI_HIT_ROW_INC };
            for (int j = 0; j < 4; ++j) {
                UiRect b = buttons[j];
                CHECK(rect_inside(b, row->row) && b.w > 0);
                CHECK(!j || buttons[j-1].x + buttons[j-1].w <= b.x);
                CHECK(ui_workspace_hit(&wl, b.x + b.w/2, b.y + b.h/2).kind == hits[j]);
            }
        }
        {
            float sy3 = ui_workspace_ensure_visible(&wl, 3, 0.0f);
            UiWorkspaceLayout wl3;
            ui_workspace_compute(&wl3, &m, specs, 16, sy3, 3);
            CHECK(ui_workspace_ensure_visible(&wl3, 3, wl3.scroll_y) == wl3.scroll_y);
            UiWorkspaceLayout low = wl3;   /* a list lower than the row */
            low.body_clip.h = low.rows[3].row.h * 0.9f, low.max_scroll_y += wl3.body_clip.h;
            float sy4 = ui_workspace_ensure_visible(&low, 3, 0.0f), by = low.scroll_y - sy4;
            low.scroll_y = sy4;
            for (int j = 0; j < low.row_count; ++j) low.rows[j].row.y += by;
            CHECK(ui_workspace_ensure_visible(&low, 3, sy4) == sy4);
            const UiRowLayout *cr3 = &wl3.rows[3];
            CHECK(cr3->active && rect_inside(cr3->row, wl3.body_clip));
            CHECK(ui_workspace_hit(&wl3, cr3->confirm_btn.x + 4, cr3->confirm_btn.y + 4).kind == UI_HIT_ROW_CONFIRM);
            CHECK(ui_workspace_hit(&wl3, cr3->cancel_btn.x + 4, cr3->cancel_btn.y + 4).kind == UI_HIT_ROW_CANCEL);
        }
    }

    /* Live Preview aspect ratio (4:3 and widescreen, dual and single screen) */
    {
        UiMetrics dm;
        ui_compute_metrics(&dm, 1280, 720, 1.0f, 1.0f, 100, 0, 0, 0, 0, 0, 0);
        float bezel = 4.0f * dm.scale;
        static const int masks[5] = {
            UI_PREVIEW_TOP,
            UI_PREVIEW_BOT,
            UI_PREVIEW_TOP | UI_PREVIEW_BOT,
            UI_PREVIEW_TOP | UI_PREVIEW_WIDESCREEN,
            UI_PREVIEW_TOP | UI_PREVIEW_BOT | UI_PREVIEW_WIDESCREEN
        };
        for (int i = 0; i < 5; i++) {
            UiWorkspaceLayout pwl;
            ui_workspace_compute(&pwl, &dm, specs, 8, 0.0f, masks[i]);
            float top_exp = (masks[i] & UI_PREVIEW_WIDESCREEN) ? (427.0f / 240.0f) : (400.0f / 240.0f);
            if (pwl.top_shown) {
                float iw = pwl.preview_top_frame.w - bezel * 2.0f;
                float ih = pwl.preview_top_frame.h - bezel * 2.0f;
                CHECK(iw > 10.0f && ih > 10.0f);
                CHECK(fabsf(iw / ih - top_exp) < 1e-3f);
                CHECK(rect_inside(pwl.preview_top_frame, pwl.preview_card));
            }
            if (pwl.bot_shown) {
                float iw = pwl.preview_bot_frame.w - bezel * 2.0f;
                float ih = pwl.preview_bot_frame.h - bezel * 2.0f;
                CHECK(iw > 10.0f && ih > 10.0f);
                CHECK(fabsf(iw / ih - (320.0f / 240.0f)) < 1e-3f);
                CHECK(rect_inside(pwl.preview_bot_frame, pwl.preview_card));
            }
        }
    }

    /* Name Entry layout bounds across narrow portrait & short landscape viewports */
    {
        struct { int w, h, sl, st, sr, sb; } ne_cases[] = {
            { 390, 844,  0,  0,  0,  0 },
            { 390, 844, 10, 20, 10, 12 },
            { 400, 240,  0,  0,  0,  0 },
            { 800, 240,  0,  0,  0,  0 },
            { 800, 240, 10, 20, 10, 12 },
            {1280, 720,  0,  0,  0,  0 },
        };
        for (size_t i = 0; i < sizeof ne_cases / sizeof ne_cases[0]; i++) {
            UiMetrics nm;
            ui_compute_metrics(&nm, ne_cases[i].w, ne_cases[i].h, 1.0f, 1.0f, 100, 1, 0,
                               ne_cases[i].sl, ne_cases[i].st, ne_cases[i].sr, ne_cases[i].sb);
            UiNeLayout nl;
            ui_ne_layout_compute(&nl, &nm);
            UiRect vp = { nm.safe_l, nm.safe_t, (float)nm.fb_w - nm.safe_l - nm.safe_r,
                          (float)nm.fb_h - nm.safe_t - nm.safe_b };
            CHECK(rect_inside(nl.outer, vp));
            CHECK(nl.nkeys == 67);
            for (int k = 0; k < nl.nkeys; k++) {
                CHECK(nl.keys[k].w > 2.0f && nl.keys[k].h > 2.0f);
                CHECK(rect_inside(nl.keys[k], nl.outer));
                CHECK(rect_inside(nl.keys[k], vp));
            }
            CHECK(rect_inside(nl.space_btn, nl.outer) && rect_inside(nl.space_btn, vp));
            CHECK(rect_inside(nl.del_btn, nl.outer) && rect_inside(nl.del_btn, vp));
            CHECK(rect_inside(nl.cancel_btn, nl.outer) && rect_inside(nl.cancel_btn, vp));
            CHECK(rect_inside(nl.ok_btn, nl.outer) && rect_inside(nl.ok_btn, vp));
            CHECK(rects_disjoint(nl.space_btn, nl.del_btn));
            CHECK(rects_disjoint(nl.del_btn, nl.cancel_btn));
            CHECK(rects_disjoint(nl.cancel_btn, nl.ok_btn));
            CHECK(nl.lang_btn.w == 0.0f && nl.key_cp[0] == 'A' && nl.key_cp[66] == '?');

            /* with the Arabic letters: the switch key in front of the four buttons, same rows */
            for (int page = UI_NE_LATIN_SWITCH; page <= UI_NE_ARABIC; page++) {
                UiNeLayout al;
                ui_ne_layout_compute_page(&al, &nm, page, NULL);
                CHECK(rect_inside(al.outer, vp));
                CHECK(al.nkeys == (page == UI_NE_ARABIC ? 51 : 67));
                for (int k = 0; k < al.nkeys; k++) {
                    CHECK(al.keys[k].w > 2.0f && al.keys[k].h > 2.0f);
                    CHECK(rect_inside(al.keys[k], al.outer) && rect_inside(al.keys[k], vp));
                    for (int j = 0; j < k; j++) CHECK(rects_disjoint(al.keys[j], al.keys[k]));
                    CHECK(rects_disjoint(al.keys[k], al.lang_btn));
                }
                UiRect btn[5] = { al.lang_btn, al.space_btn, al.del_btn, al.cancel_btn, al.ok_btn };
                for (int b = 0; b < 5; b++) {
                    CHECK(btn[b].w > 2.0f && rect_inside(btn[b], al.outer) && rect_inside(btn[b], vp));
                    if (b) CHECK(rects_disjoint(btn[b - 1], btn[b]) && btn[b - 1].x < btn[b].x);
                }
                /* the same rows, unless the Arabic legend takes two hint lines or the note its own row (round 2) */
                if (al.hint_lines == nl.hint_lines && al.note.y == al.title.y)
                    CHECK(al.outer.h == nl.outer.h && al.ok_btn.y == nl.ok_btn.y);
                UiNeLayout sw;   /* both Arabic-language pages: one layout */
                ui_ne_layout_compute_page(&sw, &nm, UI_NE_LATIN_SWITCH, NULL);
                CHECK(al.outer.h == sw.outer.h && al.ok_btn.y == sw.ok_btn.y && al.hint.h == sw.hint.h);
                if (page == UI_NE_ARABIC) {
                    /* alef .. zay from the right; hamza ends the third row; the digits row as on the Latin keypad */
                    CHECK(al.key_cp[0] == 0x0627 && al.key_cp[10] == 0x0632 && al.keys[0].x > al.keys[10].x);
                    CHECK(al.key_cp[30] == 0x0621 && al.key_cp[31] == 0x0623 && al.key_cp[35] == 0x0626);
                    CHECK(al.key_cp[36] == '0' && al.key_cp[50] == '?' && al.keys[36].x < al.keys[50].x);
                    for (int k = 0; k < 36; k++)
                        CHECK((al.key_cp[k] >= 0x0621 && al.key_cp[k] <= 0x063A) ||
                              (al.key_cp[k] >= 0x0641 && al.key_cp[k] <= 0x064A));
                } else {
                    for (int k = 0; k < 67; k++) CHECK(al.key_cp[k] == nl.key_cp[k]);
                }
            }
        }
    }
}

static void test_layout_ui_config_roundtrip(const char *dir) {
    LayoutConfig c, d;
    layout_defaults(&c);
    CHECK(c.menu_centered == 1);
    CHECK(c.ui_scale == 100);
    CHECK(c.fps_mode == LAYOUT_FPS_OFF);

    c.ui_scale = 125;
    c.fps_mode = LAYOUT_FPS_OVERLAY;
    c.menu_centered = 0;

    char path[512];
    snprintf(path, sizeof path, "%s/ui.cfg", dir);
    CHECK(layout_save(&c, path) == 0);
    CHECK(layout_load(&d, path) == 0);
    CHECK(d.ui_scale == 125 && d.fps_mode == LAYOUT_FPS_OVERLAY && d.menu_centered == 0);

    FILE *fp = fopen(path, "a");
    CHECK(fp != NULL);
    if (fp) {
        fputs("menu_style workspace\nshow_fps title\nui_scale 200\n", fp);
        fclose(fp);
    }
    CHECK(layout_load(&d, path) == 0);
    CHECK(d.menu_centered == 1 && d.fps_mode == LAYOUT_FPS_TITLE && d.ui_scale == LAYOUT_UI_SCALE_MAX);
}

/* F8 review F2 (PR #152): the armed "Reset controls to default" prompt names its scope (menu.c menu_describe_row,
 * MI_BIND_RESET). In a 400x240 window the row has about 154 px for the label at 100% UI scale and no detail card,
 * so "Reset shared controller bindings?" is cut to "Reset shared cont..."; menu_draw then shows the whole
 * label in the footer line, which must hold every one of them at every UI scale. Round 2 (R2-F1): at a higher
 * scale the footer cannot hold it either, so menu_draw fits the line (ui_fit_line): the whole label, else the
 * scope-first short one ("Reset shared bindings?"), at a smaller size if need be. The scope must show in full. */
static void test_reset_prompt_scope_fits(void) {
    static const char *const armed[] = { "Reset keyboard bindings?", "Remove controller's own bindings?",
                                         "Reset shared controller bindings?" };
    static const char *const brief[] = { "Reset keyboard bindings?", "Remove own bindings?", "Reset shared bindings?" };
    static const char *const scope[] = { "keyboard", "own", "shared" };
    static const int sizes[][2] = { { 400, 240 }, { 480, 272 }, { 400, 480 }, { 640, 360 } };
    static const int scales[] = { 100, 125, LAYOUT_UI_SCALE_MAX };
    /* round 2 (R2-F1): pixel density and display scale above 1 (a 400x480 framebuffer at 2x density and 150% UI
     * scale is scale 3: a 316 px footer for 36 px text) */
    static const float dens[][2] = { { 1.0f, 1.0f }, { 1.5f, 1.0f }, { 2.0f, 1.0f }, { 1.0f, 2.0f }, { 2.0f, 2.0f },
                                     { 3.0f, 1.0f }, { 4.0f, 1.0f } };
    UiRowSpec sp[3] = { { UI_ROW_CYCLE, 1, 0, 0, 0, 1, 0.0f, 0, 0, 0, 0, 0, 0, 0 }, { UI_ROW_CONFIRM, 1, 0, 1, 0, 0, 0.0f, 0, 0, 0, 0, 0, 0, 0 },
                        { UI_ROW_ACTION, 1, 0, 0, 0, 0, 0.0f, 0, 0, 0, 0, 0, 0, 0 } };
    static UiWorkspaceLayout wl;
    int clipped_rows = 0, brief_lines = 0, smaller_lines = 0;
    for (size_t s = 0; s < sizeof sizes / sizeof sizes[0]; s++)
        for (size_t k = 0; k < sizeof scales / sizeof scales[0]; k++)
            for (size_t d = 0; d < sizeof dens / sizeof dens[0]; d++)
            for (int touch = 0; touch < 2; touch++) {
                UiMetrics m;
                ui_compute_metrics(&m, sizes[s][0], sizes[s][1], dens[d][0], dens[d][1], scales[k], touch, 0, 0, 0, 0, 0);
                ui_workspace_compute(&wl, &m, sp, 3, 0.0f, 3);
                float dp = m.scale;
                float sub_px = fmaxf(12.0f * dp, 12.0f);               /* menu_draw's footer text size */
                float foot_w = wl.footer.w - 8.0f * dp;                 /* menu_draw's footer legend rect */
                float row_w = wl.rows[1].label.w - 4.0f * dp;           /* ui_text_clipped_left(lrect, 2 dp, ...) */
                for (size_t i = 0; i < sizeof armed / sizeof armed[0]; i++) {
                    const char *const fit[2] = { armed[i], brief[i] };   /* menu_draw's MI_BIND_RESET footer */
                    float fpx = 0.0f;
                    int c = ui_fit_line(fit, 2, sub_px, 12.0f, foot_w, &fpx);
                    CHECK(c == 0 || c == 1);
                    CHECK(ui_text_width(fit[c], fpx) <= foot_w);     /* drawn whole, not cut */
                    CHECK(strstr(fit[c], scope[i]) != NULL);
                    CHECK(fpx >= 12.0f && fpx <= sub_px);
                    CHECK(c == 1 || fpx == sub_px);                     /* the whole label is never shrunk */
                    if (dens[d][0] == 1.0f && dens[d][1] == 1.0f)
                        CHECK(c == 0 && fpx == sub_px);                 /* round 1: the whole label, full size */
                    brief_lines += c == 1;
                    smaller_lines += fpx < sub_px;
                    clipped_rows += ui_text_width(armed[i], m.body_px) > row_w;
                }
            }
    CHECK(clipped_rows > 0);   /* the case the footer line is for still exists (400x240 at 100%) */
    CHECK(brief_lines > 0 && smaller_lines > 0);   /* and the ones the short line and the smaller size are for */
    /* the reviewer's case: 400x480 at 2x density, 150% UI scale: a 316 px footer, 36 px text */
    UiMetrics m;
    ui_compute_metrics(&m, 400, 480, 2.0f, 1.0f, LAYOUT_UI_SCALE_MAX, 0, 0, 0, 0, 0, 0);
    ui_workspace_compute(&wl, &m, sp, 3, 0.0f, 3);
    const char *const all[2] = { armed[2], brief[2] };
    float fpx = 0.0f, foot_w = wl.footer.w - 8.0f * m.scale;
    CHECK(m.scale == 3.0f && ui_text_width(armed[2], 36.0f) > foot_w);
    CHECK(ui_fit_line(all, 2, 36.0f, 12.0f, foot_w, &fpx) == 1 && fpx < 36.0f && fpx >= 24.0f);
    CHECK(ui_text_width(brief[2], fpx) <= foot_w);
    /* a line that fits keeps its size; one that cannot fit even at min_px stops there */
    CHECK(ui_fit_line(all, 2, 12.0f, 10.0f, 1000.0f, &fpx) == 0 && fpx == 12.0f);
    CHECK(ui_fit_line(all, 2, 36.0f, 12.0f, 20.0f, &fpx) == 1 && fpx == 12.0f);
}

/* Codex review F4: Name Entry's controller legend fits its hint line uncut (ui_text_clipped_left elides it) with
 * every controller's button names, where the panel is at its widest. Codex SPEC review F6: at every UI scale too;
 * at 80% on 1280x720 the hint is 406.4 px while the text stays 11 px. ui_ne_legend takes a shorter legend there,
 * at full size; with no controller it keeps the keyboard keys, and from 100% every legend is whole on one line */
static void test_name_entry_legend_fits(void) {
    static const char *const names[][3] = {   /* confirm, cancel, alt (input.c in_label_text) */
        { "A", "B", "Y" },   /* keyboard: no controller, input_menu_labels gives the Xbox names */
        { "A", "B", "Y" }, { "B", "A", "X" }, { "Cross", "Circle", "Triangle" }, { "Circle", "Cross", "Square" },
    };
    static const int sizes[][2] = { { 1280, 720 }, { 1920, 1080 }, { 3840, 2160 } };
    static const int scales[] = { 80, 100, 125, 150 };
    int bad = 0;
    for (size_t s = 0; s < sizeof sizes / sizeof sizes[0]; s++)
        for (size_t u = 0; u < sizeof scales / sizeof scales[0]; u++) {
            UiMetrics m;
            ui_compute_metrics(&m, sizes[s][0], sizes[s][1], 1.0f, 1.0f, scales[u], 0, 0, 0, 0, 0, 0);
            float px = m.scale * 11.0f > 11.0f ? m.scale * 11.0f : 11.0f;   /* menu.c: uid_maxf(11.0f * dp, 11.0f) */
            for (int page = UI_NE_LATIN; page <= UI_NE_ARABIC; page++)
                for (size_t k = 0; k < sizeof names / sizeof names[0]; k++) {
                    UiNeLayout l;
                    ui_ne_layout_compute_page(&l, &m, page, k ? names[k] : NULL);
                    CHECK(l.hint.h > 0.0f);
                    char buf[200];
                    float fpx = 0.0f;
                    int lines = 0;
                    int v = ui_ne_legend(buf, sizeof buf, page != UI_NE_LATIN, k != 0, names[k][0], names[k][1],
                                         names[k][2], px, l.hint.w, l.hint_lines, &fpx, &lines);
                    float w = ui_text_width(buf, fpx);
                    int keys = page == UI_NE_LATIN ? strstr(buf, "Enter OK") && strstr(buf, "Esc Cancel")
                                                   : strstr(buf, "Tab Letters") != NULL;
                    if (w > l.hint.w || fpx != px || lines != 1 || l.hint_lines != 1 || (k == 0 && !keys) ||
                        (scales[u] >= 100 && v != 0)) {
                        fprintf(stderr, "legend %d: %.1f px at %.2f > hint %.1f px (%dx%d, %d%%): %s\n", v, w, fpx,
                                l.hint.w, sizes[s][0], sizes[s][1], scales[u], buf);
                        bad++;
                    }
                }
        }
    CHECK(bad == 0);
}

/* Codex review F2: with the Arabic language, Name Entry says in its title row that an Arabic name shows only in
 * Arabic, whole and beside the title, at every UI scale; a phone in portrait at 150% takes the short note */
static void test_name_entry_note_fits(void) {
    static const int sizes[][2] = { { 1280, 720 }, { 1920, 1080 }, { 3840, 2160 } };
    static const int scales[] = { 80, 100, 125, 150 };
    for (size_t s = 0; s < sizeof sizes / sizeof sizes[0]; s++)
        for (size_t u = 0; u < sizeof scales / sizeof scales[0]; u++) {
            UiMetrics m;
            ui_compute_metrics(&m, sizes[s][0], sizes[s][1], 1.0f, 1.0f, scales[u], 0, 0, 0, 0, 0, 0);
            float tpx = m.scale * 16.0f > 14.0f ? m.scale * 16.0f : 14.0f;   /* menu.c ne_draw */
            float hpx = m.scale * 11.0f > 11.0f ? m.scale * 11.0f : 11.0f;
            for (int page = UI_NE_LATIN; page <= UI_NE_ARABIC; page++) {
                UiNeLayout l;
                ui_ne_layout_compute_page(&l, &m, page, NULL);
                if (page == UI_NE_LATIN) { CHECK(l.note.w == 0.0f); continue; }   /* Latin only: no note */
                float w = ui_text_width(UI_NE_NOTE_AR, hpx);
                if (w > l.note.w) fprintf(stderr, "note %.1f px > %.1f px (%dx%d, %d%%)\n", w, l.note.w, sizes[s][0], sizes[s][1], scales[u]);
                CHECK(w <= l.note.w);
                CHECK(l.note.x >= l.title.x + ui_text_width(UI_NE_TITLE, tpx));   /* clear of the title */
                CHECK(l.note.x + l.note.w <= l.title.x + l.title.w + 0.01f && l.note.y == l.title.y);
            }
        }
    UiMetrics m;
    ui_compute_metrics(&m, 1080, 2400, 2.625f, 1.0f, 150, 1, 1, 0, 0, 0, 0);
    UiNeLayout l;
    ui_ne_layout_compute_page(&l, &m, UI_NE_ARABIC, NULL);
    static const char *const note[2] = { UI_NE_NOTE_AR, UI_NE_NOTE_AR_SHORT };
    float hpx = m.scale * 11.0f, npx = 0.0f;
    int k = ui_fit_line(note, 2, hpx, 9.0f, l.note.w, &npx);
    CHECK(l.note.w > 0.0f && k == 1 && ui_text_width(note[k], npx) <= l.note.w && npx >= 9.0f);
}

/* Name Entry's compact viewports (the layout bounds cases above, phones, a small window at 2x density and 150%) */
static const struct { int w, h; float pd; int scale, touch, sl, st, sr, sb; } ne_views[] = {
    { 390, 844, 1.0f, 100, 1, 0, 0, 0, 0 },      { 390, 844, 1.0f, 100, 1, 10, 20, 10, 12 },
    { 400, 240, 1.0f, 100, 1, 0, 0, 0, 0 },      { 800, 240, 1.0f, 100, 1, 10, 20, 10, 12 },
    { 400, 480, 2.0f, 150, 0, 0, 0, 0, 0 },      { 400, 480, 2.0f, 150, 1, 0, 0, 0, 0 },
    { 360, 800, 1.0f, 100, 1, 0, 0, 0, 0 },      { 360, 800, 1.0f, 150, 1, 0, 0, 0, 0 },
    { 1080, 2400, 2.625f, 100, 1, 0, 0, 0, 0 },  { 1080, 2400, 2.625f, 150, 1, 0, 0, 0, 0 },
    { 1080, 2400, 2.625f, 80, 1, 0, 0, 0, 0 },   { 2400, 1080, 2.625f, 100, 1, 80, 0, 80, 0 },
    { 720, 1600, 2.0f, 150, 1, 0, 0, 0, 0 },     { 1280, 720, 1.0f, 80, 0, 0, 0, 0, 0 },
    { 400, 288, 2.0f, 150, 0, 0, 0, 0, 0 },      { 400, 288, 2.0f, 150, 1, 0, 0, 0, 0 },
};
#define NE_VIEWS (sizeof ne_views / sizeof ne_views[0])

static void ne_view_metrics(UiMetrics *m, size_t i) {
    ui_compute_metrics(m, ne_views[i].w, ne_views[i].h, ne_views[i].pd, 1.0f, ne_views[i].scale, ne_views[i].touch, 0,
                       ne_views[i].sl, ne_views[i].st, ne_views[i].sr, ne_views[i].sb);
}

/* Codex review round 2 R1 / R2: on the compact viewports too, the legend is drawn whole at 10 px or more (R2: on
 * two lines where one cannot hold it), and with no controller it keeps the keyboard keys (R1: at 390x844 with 10 px
 * insets the controller-only legend won). The Latin page keeps its one hint line. */
static void test_name_entry_legend_compact(void) {
    static const char *const names[][3] = {   /* the first: no controller (input_menu_labels: the Xbox names) */
        { "A", "B", "Y" }, { "A", "B", "Y" }, { "B", "A", "X" }, { "Cross", "Circle", "Triangle" },
        { "Circle", "Cross", "Square" },
    };
    int bad = 0, hints = 0, two = 0, keys_only = 0;
    for (size_t i = 0; i < NE_VIEWS; i++) {
        UiMetrics m;
        ne_view_metrics(&m, i);
        float px = m.scale * 11.0f > 11.0f ? m.scale * 11.0f : 11.0f;
        UiRect vp = { m.safe_l, m.safe_t, (float)m.fb_w - m.safe_l - m.safe_r, (float)m.fb_h - m.safe_t - m.safe_b };
        for (int page = UI_NE_LATIN; page <= UI_NE_ARABIC; page++)
            for (size_t k = 0; k < sizeof names / sizeof names[0]; k++) {
                UiNeLayout l;
                ui_ne_layout_compute_page(&l, &m, page, k ? names[k] : NULL);
                CHECK(rect_inside(l.outer, vp) && rect_inside(l.ok_btn, l.outer));
                /* the Latin page keeps its one hint line, and with no controller every page (verifier N1) */
                CHECK((page != UI_NE_LATIN && k != 0) || l.hint_lines == 1);
                if (l.hint.h <= 0.0f) continue;
                hints++;
                CHECK(rect_inside(l.hint, l.outer) && l.hint.y >= l.ok_btn.y + l.ok_btn.h);
                char buf[200];
                float fpx = 0.0f;
                int lines = 0;
                int v = ui_ne_legend(buf, sizeof buf, page != UI_NE_LATIN, k != 0, names[k][0], names[k][1],
                                     names[k][2], px, l.hint.w, l.hint_lines, &fpx, &lines);
                char *nl = strchr(buf, '\n');
                float w = ui_text_width(buf, fpx), w2 = nl ? ui_text_width(nl + 1, fpx) : 0.0f;
                int keys = page == UI_NE_LATIN ? strstr(buf, "Enter OK") && strstr(buf, "Esc Cancel")
                                               : strstr(buf, "Tab Letters") != NULL;
                int ok = w <= l.hint.w && w2 <= l.hint.w && fpx >= 10.0f && lines >= 1 && lines <= l.hint_lines &&
                         (lines == 2) == (nl != NULL) &&
                         (float)lines * fpx * ui_font_line_height_em() <= l.hint.h + 0.5f &&
                         (k == 0 ? keys : strstr(buf, "Start OK") != NULL);
                if (!ok) {
                    fprintf(stderr, "legend %d (%d lines) %.1f / %.1f px at %.2f, hint %.1f x %.1f px "
                            "(%dx%d @%.3g %d%%, page %d, pad %zu): %s\n", v, lines, w, w2, fpx, l.hint.w, l.hint.h,
                            ne_views[i].w, ne_views[i].h, ne_views[i].pd, ne_views[i].scale, page, k, buf);
                    bad++;
                }
                two += lines == 2;
                keys_only += k == 0 && v == 2;
            }
    }
    CHECK(hints > 0 && two > 0 && keys_only > 0);   /* the two lines and the keyboard legend are exercised */
    CHECK(bad == 0);
}

/* Codex review round 2 R3: the Arabic-names note fits at 9 px or more on the compact viewports, clear of the title
 * and inside the panel (at 400x480, 2x density, 150% the title row left it 3.9 px) */
static void test_name_entry_note_compact(void) {
    static const char *const note[2] = { UI_NE_NOTE_AR, UI_NE_NOTE_AR_SHORT };
    int bad = 0, omitted = 0;
    for (size_t i = 0; i < NE_VIEWS; i++) {
        UiMetrics m;
        ne_view_metrics(&m, i);
        float tpx = m.scale * 16.0f > 14.0f ? m.scale * 16.0f : 14.0f;
        float hpx = m.scale * 11.0f > 11.0f ? m.scale * 11.0f : 11.0f;
        for (int page = UI_NE_LATIN_SWITCH; page <= UI_NE_ARABIC; page++) {
            UiNeLayout l;
            ui_ne_layout_compute_page(&l, &m, page, NULL);
            float npx = 0.0f;
            int k = ui_fit_line(note, 2, hpx, 9.0f, l.note.w, &npx);
            int ok = l.note.w > 0.0f && ui_text_width(note[k], npx) <= l.note.w && npx >= 9.0f &&
                     rect_inside(l.note, l.outer) && rects_disjoint(l.note, l.field) &&
                     (l.note.y > l.title.y || l.note.x >= l.title.x + ui_text_width(UI_NE_TITLE, tpx));
            /* round 3 Q1: no note only where the title row cannot hold the short one at 9 px and a row of its own
             * (16 or 18 dp: the short or tall layout) would leave the keys under 12 px */
            float row_h = (l.title.h < 20.0f * m.scale ? 16.0f : 18.0f) * m.scale;
            float vp_h = (float)m.fb_h - m.safe_t - m.safe_b;
            if (l.note.w == 0.0f && l.note.h == 0.0f && ++omitted)
                ok = l.title.w - ui_text_width(UI_NE_TITLE, tpx) - 12.0f * m.scale < ui_text_width(note[1], 9.0f) &&
                     l.outer.h - 6.0f * l.keys[0].h + row_h + 6.0f * 12.0f > vp_h;
            if (!ok) {
                fprintf(stderr, "note %.1f px at %.2f in %.1f px (%dx%d @%.3g %d%%)\n", ui_text_width(note[k], npx),
                        npx, l.note.w, ne_views[i].w, ne_views[i].h, ne_views[i].pd, ne_views[i].scale);
                bad++;
            }
        }
    }
    CHECK(bad == 0 && omitted > 0);   /* 400x288 at 2x density, 150%: no room for the note */
}

/* Codex review round 3 Q1: the action row (the letter switch, Space, Delete, Cancel, OK) stays on screen with the
 * Arabic letters. At 400x288, 2x density, 150% the note's own row pushed it to y 315-327 of 288. Checked on the
 * compact viewports, and across a sweep of viewports wherever the Latin page's row (master's) is on screen. */
static int ne_actions_inside(const UiNeLayout *l, UiRect vp) {
    const UiRect b[5] = { l->lang_btn, l->space_btn, l->del_btn, l->cancel_btn, l->ok_btn };
    for (int i = l->lang_btn.w > 0.0f ? 0 : 1; i < 5; i++)
        if (b[i].w <= 0.0f || !rect_inside(b[i], vp)) return 0;
    return 1;
}

static void test_name_entry_actions_on_screen(void) {
    static const char *const names[][3] = { { "A", "B", "Y" }, { "Cross", "Circle", "Triangle" } };
    static const float pds[] = { 1.0f, 1.5f, 2.0f, 3.0f };
    static const int scales[] = { 80, 100, 125, 150 };
    int bad = 0;
    long swept = 0;
    for (size_t i = 0; i < NE_VIEWS; i++) {
        UiMetrics m;
        ne_view_metrics(&m, i);
        UiRect vp = { m.safe_l, m.safe_t, (float)m.fb_w - m.safe_l - m.safe_r, (float)m.fb_h - m.safe_t - m.safe_b };
        for (int page = UI_NE_LATIN; page <= UI_NE_ARABIC; page++)
            for (int k = -1; k < 2; k++) {
                UiNeLayout l;
                ui_ne_layout_compute_page(&l, &m, page, k >= 0 ? names[k] : NULL);
                if (!ne_actions_inside(&l, vp)) {
                    fprintf(stderr, "action row y %.1f-%.1f off %.0f px (%dx%d @%.3g %d%%, page %d, pad %d)\n",
                            l.ok_btn.y, l.ok_btn.y + l.ok_btn.h, vp.y + vp.h, ne_views[i].w, ne_views[i].h,
                            ne_views[i].pd, ne_views[i].scale, page, k);
                    bad++;
                }
            }
    }
    for (int w = 80; w <= 2600; w += w < 480 ? 16 : 74)
        for (int h = 80; h <= 2600; h += h < 480 ? 11 : 106)
            for (size_t a = 0; a < sizeof pds / sizeof pds[0]; a++)
                for (size_t s = 0; s < sizeof scales / sizeof scales[0]; s++)
                    for (int touch = 0; touch <= 1; touch++) {
                        UiMetrics m;
                        ui_compute_metrics(&m, w, h, pds[a], 1.0f, scales[s], touch, 0, 0, 0, 0, 0);
                        UiRect vp = { 0.0f, 0.0f, (float)w, (float)h };
                        UiNeLayout l;
                        ui_ne_layout_compute(&l, &m);
                        if (!ne_actions_inside(&l, vp)) continue;   /* master's row is off screen here too */
                        swept++;
                        for (int page = UI_NE_LATIN_SWITCH; page <= UI_NE_ARABIC; page++)
                            for (int k = -1; k < 2; k++) {
                                ui_ne_layout_compute_page(&l, &m, page, k >= 0 ? names[k] : NULL);
                                if (!ne_actions_inside(&l, vp)) {
                                    if (bad < 8)
                                        fprintf(stderr, "action row y %.1f-%.1f off %d px (%dx%d @%.3g %d%% touch "
                                                "%d, page %d, pad %d)\n", l.ok_btn.y, l.ok_btn.y + l.ok_btn.h, h, w,
                                                h, pds[a], scales[s], touch, page, k);
                                    bad++;
                                }
                            }
                    }
    CHECK(swept > 10000);
    if (bad) fprintf(stderr, "action row off screen: %d case(s)\n", bad);
    CHECK(bad == 0);
}

/* Codex review round 3 Q2: with the letter switch the action row has five buttons. At 300x400, 150% "Delete"
 * (55.4 px) and "Cancel" (59.8 px) at 18 px overlapped by 7.2 px in buttons 44.4 px wide. Round 4 W1: the labels
 * fitted only across, and at 800x288, 2x density, 150% the buttons are 10.5 px tall but the labels stayed 36 px: the
 * final ya's dots of the switch's Arabic label landed at y 290.7-293.3 of 288. Each label's ink box, centred at
 * ui_ne_button_px as menu.c ne_draw draws it and decoded from the atlases, lies inside its button (so clear of its
 * neighbours) and, where the row is on screen, inside the viewport; the four of a page without the switch as well, and
 * where the wished size fits they have it. */
typedef struct { float x0, y0, x1, y1; } NeInk;   /* em, from the pen's start on the baseline; x0 > x1: no ink */

/* the median of a texel's RGB (ch 4), or its one channel, in glyph g's atlas box (x0..x1, y0..y1 inclusive), 0 outside */
static int ne_texel(const uint8_t *atlas, int ch, int aw, int x, int y, const int box[4]) {
    if (x < box[0] || x > box[1] || y < box[2] || y > box[3]) return 0;
    const uint8_t *t = atlas + ((size_t)y * (size_t)aw + (size_t)x) * (size_t)ch;
    if (ch == 1) return *t;
    int lo = t[0] < t[1] ? t[0] : t[1], hi = t[0] < t[1] ? t[1] : t[0];
    return hi < t[2] ? hi : (lo > t[2] ? lo : t[2]);
}

/* glyph g's ink in its atlas: where the text shader draws (ui_draw.c: the median of
 * RGB at or over 0.5 less its bias, at most 0.035), the edge interpolated between a texel in and its neighbour out */
static NeInk ne_glyph_ink(const UiGlyph *g, int which) {
    static uint8_t *atlas[UI_ATLASES];
    const int thr = 118;   /* (0.5 - 0.035) * 255 */
    NeInk k = { 1e9f, 1e9f, -1e9f, -1e9f };
    if (!(g->ar > g->al && g->ab > g->at)) return k;
    UiAtlasInfo info;
    ui_atlas_info(which, &info);
    int aw = info.w, ah = info.h, ch = which ? 1 : 4;
    if (!atlas[which]) {
        int bytes = aw * ah * ch;
        atlas[which] = (uint8_t *)malloc((size_t)bytes);
        CHECK(atlas[which] != NULL);
        if (!atlas[which]) return k;
        CHECK((which ? ui_atlas_unpack(which, atlas[which], bytes) : ui_font_decompress_rgba(atlas[which], bytes)) == 1);
    }
    /* the texels whose centres lie in the glyph's atlas bounds */
    const int box[4] = { (int)ceilf(g->al * (float)aw - 0.5f), (int)floorf(g->ar * (float)aw - 0.5f),
                         (int)ceilf(g->at * (float)ah - 0.5f), (int)floorf(g->ab * (float)ah - 0.5f) };
    float tx = (g->pr - g->pl) / ((g->ar - g->al) * (float)aw), ty = (g->pb - g->pt) / ((g->ab - g->at) * (float)ah);
    for (int y = box[2]; y <= box[3]; y++)
        for (int x = box[0]; x <= box[1]; x++) {
            int med = ne_texel(atlas[which], ch, aw, x, y, box);
            if (med < thr) continue;
            float ex = g->pl + (((float)x + 0.5f) / (float)aw - g->al) / (g->ar - g->al) * (g->pr - g->pl);
            float ey = g->pt + (((float)y + 0.5f) / (float)ah - g->at) / (g->ab - g->at) * (g->pb - g->pt);
            static const int d[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
            float e[4] = { 0.0f, 0.0f, 0.0f, 0.0f };   /* how far the ink reaches toward each neighbour, in texels */
            for (int i = 0; i < 4; i++) {
                int nb = ne_texel(atlas[which], ch, aw, x + d[i][0], y + d[i][1], box);
                e[i] = nb >= thr ? 1.0f : (float)(med - thr) / (float)(med - nb);
            }
            k.x0 = fminf(k.x0, ex - e[0] * tx); k.x1 = fmaxf(k.x1, ex + e[1] * tx);
            k.y0 = fminf(k.y0, ey - e[2] * ty); k.y1 = fmaxf(k.y1, ey + e[3] * ty);
        }
    return k;
}

/* label b (ne_labels_fit's order) of the page: its ink box and its advance (*adv), in em */
static NeInk ne_label_ink(int b, int page, float *adv) {
    static const char *const s[5] = { UI_NE_BTN_LATIN, UI_NE_BTN_SPACE, UI_NE_BTN_DELETE, UI_NE_BTN_CANCEL,
                                      UI_NE_BTN_OK };
    const char *p = b == 0 && page == UI_NE_LATIN_SWITCH ? UI_NE_BTN_ARABIC : s[b];
    NeInk k = { 1e9f, 1e9f, -1e9f, -1e9f };
    float pen = 0.0f;
    uint32_t prev = 0u;
    uint16_t v[64];
    int n = ui_text_visual(p, -1, v, 64);
    CHECK((n == 4) == (b == 0 && page == UI_NE_LATIN_SWITCH));   /* shaped (test/ui_line.cpp) */
    for (int i = 0; n ? i < n : *p != 0; i++) {
        int atlas;
        uint32_t cp = n ? v[i] : ui_utf8_next(&p);
        const UiGlyph *g = ui_glyph(cp, &atlas);
        CHECK(g->cp == cp && atlas == (n ? UI_ATLAS_AR : UI_ATLAS_INTER));
        pen += ui_font_kern(prev, cp);
        NeInk gk = ne_glyph_ink(g, atlas);
        if (gk.x0 <= gk.x1) {
            k.x0 = fminf(k.x0, pen + gk.x0); k.x1 = fmaxf(k.x1, pen + gk.x1);
            k.y0 = fminf(k.y0, gk.y0); k.y1 = fmaxf(k.y1, gk.y1);
        }
        pen += g->adv;
        prev = cp;
    }
    CHECK(fabsf(pen - ui_text_width(b == 0 && page == UI_NE_LATIN_SWITCH ? UI_NE_BTN_ARABIC : s[b], 1.0f)) < 1e-4f);
    *adv = pen;
    return k;
}

/* 1 where every label of the page's action row fits as above; *text: the first that does not, for a report */
static int ne_labels_fit(const UiMetrics *m, int page, char *text, size_t n) {
    UiNeLayout l;
    ui_ne_layout_compute_page(&l, m, page, NULL);
    float kpx = m->scale * 12.0f > 12.0f ? m->scale * 12.0f : 12.0f;   /* menu.c ne_draw */
    float bpx = ui_ne_button_px(&l, kpx);
    int room = 1;   /* at the wished size every label has 2 px at its sides, 1 px above and below */
    UiRect vp = { m->safe_l, m->safe_t, (float)m->fb_w - m->safe_l - m->safe_r,
                  (float)m->fb_h - m->safe_t - m->safe_b };
    int on_screen = ne_actions_inside(&l, vp);
    const UiRect r[5] = { l.lang_btn, l.space_btn, l.del_btn, l.cancel_btn, l.ok_btn };
    for (int b = page == UI_NE_LATIN; b < 5; b++) {
        float adv;
        NeInk k = ne_label_ink(b, page, &adv);
        room &= adv * kpx <= r[b].w - 4.0f && -k.y0 * kpx - ui_font_cap_height_em() * 0.5f * kpx < r[b].h * 0.5f - 2.0f &&
                k.y1 * kpx + ui_font_cap_height_em() * 0.5f * kpx < r[b].h * 0.5f - 2.0f;
        CHECK(k.x0 < k.x1 && k.y0 < k.y1);
        float x = r[b].x + (r[b].w - adv * bpx) * 0.5f;                                 /* centred */
        float base = r[b].y + r[b].h * 0.5f + ui_font_cap_height_em() * 0.5f * bpx;   /* ui_baseline_center_y */
        const float aa = 0.5f;   /* the shader's antialiasing reaches half a pixel out */
        float ix0 = x + k.x0 * bpx - aa, ix1 = x + k.x1 * bpx + aa;
        float iy0 = base + k.y0 * bpx - aa, iy1 = base + k.y1 * bpx + aa;
        int in_btn = ix0 >= r[b].x - 0.01f && iy0 >= r[b].y - 0.01f && ix1 <= r[b].x + r[b].w + 0.01f &&
                     iy1 <= r[b].y + r[b].h + 0.01f;
        int in_vp = !on_screen || (ix0 >= vp.x - 0.01f && iy0 >= vp.y - 0.01f && ix1 <= vp.x + vp.w + 0.01f &&
                                   iy1 <= vp.y + vp.h + 0.01f);
        if (!in_btn || !in_vp) {
            snprintf(text, n, "at %.2f px label %d ink x %.1f-%.1f y %.1f-%.1f, button x %.1f-%.1f y %.1f-%.1f, "
                     "viewport to y %.0f", bpx, b, ix0, ix1, iy0, iy1, r[b].x, r[b].x + r[b].w, r[b].y,
                     r[b].y + r[b].h, vp.y + vp.h);
            return 0;
        }
    }
    if (page == UI_NE_LATIN && room && bpx != kpx) {
        snprintf(text, n, "are %.2f px, though they fit at %.2f", bpx, kpx);
        return 0;
    }
    return 1;
}

static void test_name_entry_action_labels_fit(void) {
    static const float pds[] = { 1.0f, 1.5f, 2.0f, 3.0f };
    static const int scales[] = { 80, 100, 125, 150 };
    int bad = 0;
    char text[400];
    /* and Codex's: round 3 Q2's 300x400, 150%; round 4 W1's 800x288, 2x density, 150% */
    static const struct { int w, h; float pd; int scale; } codex[] = {
        { 300, 400, 1.0f, 150 }, { 800, 288, 2.0f, 150 },
    };
    for (size_t i = 0; i < NE_VIEWS + sizeof codex / sizeof codex[0]; i++) {
        UiMetrics m;
        size_t c = i - NE_VIEWS;
        if (i < NE_VIEWS) ne_view_metrics(&m, i);
        else ui_compute_metrics(&m, codex[c].w, codex[c].h, codex[c].pd, 1.0f, codex[c].scale, 0, 0, 0, 0, 0, 0);
        for (int page = UI_NE_LATIN; page <= UI_NE_ARABIC; page++)
            if (!ne_labels_fit(&m, page, text, sizeof text)) {
                fprintf(stderr, "action labels (%dx%d @%.3g %d%%, page %d) %s\n", m.fb_w, m.fb_h,
                        i < NE_VIEWS ? ne_views[i].pd : codex[c].pd, i < NE_VIEWS ? ne_views[i].scale : codex[c].scale,
                        page, text);
                bad++;
            }
    }
    for (int w = 80; w <= 2600; w += w < 480 ? 8 : 74)
        for (int h = 80; h <= 2600; h += h < 480 ? 50 : 212)
            for (size_t a = 0; a < sizeof pds / sizeof pds[0]; a++)
                for (size_t s = 0; s < sizeof scales / sizeof scales[0]; s++)
                    for (int touch = 0; touch <= 1; touch++) {
                        UiMetrics m;
                        ui_compute_metrics(&m, w, h, pds[a], 1.0f, scales[s], touch, 0, 0, 0, 0, 0);
                        for (int page = UI_NE_LATIN; page <= UI_NE_ARABIC; page++)
                            if (!ne_labels_fit(&m, page, text, sizeof text)) {
                                if (bad < 8)
                                    fprintf(stderr, "action labels (%dx%d @%.3g %d%% touch %d, page %d) %s\n", w, h,
                                            pds[a], scales[s], touch, page, text);
                                bad++;
                            }
                    }
    if (bad) fprintf(stderr, "action labels' ink outside their buttons or the viewport: %d case(s)\n", bad);
    CHECK(bad == 0);
}

/* Round 2 verifier N1: with no controller the Latin page draws the keyboard legend, which fits one hint line or,
 * on the narrowest windows, cannot be split (no ", "), so narrow windows keep master's (9d00a063) layout: no second
 * hint line taken from the keys' height. The values are master's ui_ne_layout_compute at these viewports. */
static void test_name_entry_latin_no_pad_matches_master(void) {
    static const struct { int w, h; float pd; int scale; float outer_h, key_h, ok_y, hint_y, hint_h; } c[] = {
        { 360, 800, 2.0f, 150, 788.0f, 83.8333f, 631.207f, 727.040f, 48.0f },
        { 300, 400, 1.0f, 150, 394.0f, 41.9167f, 315.603f, 363.520f, 24.0f },
        /* windows this narrow cannot fit the keyboard legend on one line either, and it has no ", " to split at:
         * a second line it can never use stays unreserved */
        { 160, 400, 1.0f, 100, 352.0f, 36.0f, 302.160f, 346.160f, 18.0f },
        { 80, 201, 1.0f, 80, 197.8f, 20.3f, 158.044f, 181.544f, 12.8f },
    };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++)
        for (int touch = 0; touch <= 1; touch++) {
            UiMetrics m;
            ui_compute_metrics(&m, c[i].w, c[i].h, c[i].pd, 1.0f, c[i].scale, touch, 0, 0, 0, 0, 0);
            UiNeLayout l;
            ui_ne_layout_compute(&l, &m);   /* Latin, no controller */
            int ok = l.hint_lines == 1 && fabsf(l.outer.h - c[i].outer_h) < 0.01f &&
                     fabsf(l.keys[0].h - c[i].key_h) < 0.01f && fabsf(l.ok_btn.y - c[i].ok_y) < 0.01f &&
                     fabsf(l.hint.y - c[i].hint_y) < 0.01f && fabsf(l.hint.h - c[i].hint_h) < 0.01f;
            if (!ok)
                fprintf(stderr, "Latin, no controller (%dx%d @%.3g %d%% touch %d): %d hint lines, key h %.4f "
                        "(master %.4f), ok y %.3f (%.3f), hint y %.3f h %.3f (%.3f, %.3f)\n", c[i].w, c[i].h, c[i].pd,
                        c[i].scale, touch, l.hint_lines, l.keys[0].h, c[i].key_h, l.ok_btn.y, c[i].ok_y, l.hint.y,
                        l.hint.h, c[i].hint_y, c[i].hint_h);
            CHECK(ok);
        }
}

/* Round 2 R2 follow-up (470c44b5; verifier N2): a two-line legend splits at the comma that leaves its longer line
 * the shortest, not at the last comma whose first line fits (here "..., Left/Circle del," / "Triangle Letters,
 * Start OK") */
static void test_name_entry_legend_split_balanced(void) {
    char buf[200];
    float fpx = 0.0f;
    int lines = 0;
    int v = ui_ne_legend(buf, sizeof buf, 1, 1, "Cross", "Circle", "Triangle", 11.0f, 326.0f, 2, &fpx, &lines);
    const char *want = "Up/Down letter, Right/Cross add,\nLeft/Circle del, Triangle Letters, Start OK";
    if (v != 2 || lines != 2 || strcmp(buf, want))
        fprintf(stderr, "Arabic PlayStation legend in 326 px: legend %d, %d lines at %.2f px:\n%s\n", v, lines, fpx,
                buf);
    CHECK(v == 2 && lines == 2 && !strcmp(buf, want) && fpx >= 10.0f);
}

/* the windows the menu's boxes are checked in: desktop, handheld, small, phones both ways round */
static const struct { int w, h; float ds; int touch, handheld; } WINDOWS[] = {
    { 1920, 1080, 1.0f, 0, 0 }, { 1280, 720, 1.0f, 0, 0 }, { 1280, 800, 1.0f, 0, 1 }, { 800, 480, 1.0f, 0, 0 },
    { 640, 480, 1.0f, 0, 0 },   { 1080, 2400, 2.625f, 1, 0 }, { 2400, 1080, 2.625f, 1, 0 }, { 720, 1600, 2.0f, 1, 0 },
    { 1600, 720, 2.0f, 1, 0 },
};
static UiWorkspaceLayout g_wl;
static void window_layout_as(size_t k, int scale, int in_menu) {   /* 0: a box over the game, not in the menu */
    UiMetrics m;
    ui_compute_metrics(&m, WINDOWS[k].w, WINDOWS[k].h, 1.0f, WINDOWS[k].ds, scale, WINDOWS[k].touch, WINDOWS[k].handheld,
                       0, 0, 0, 0);
    if (WINDOWS[k].touch && in_menu) ui_metrics_phone(&m, WINDOWS[k].ds);
    UiRowSpec sp[1] = { { UI_ROW_CYCLE, 1, 0, 0, 0, 1, 0.0f, 0, 0, 0, 0, 0, 0, 0 } };
    ui_workspace_compute(&g_wl, &m, sp, 1, 0.0f, 3);
}
static void window_layout(size_t k, int scale) { window_layout_as(k, scale, 1); }

/* The menu on phones and tablets (ui_metrics_phone): its labels are as large as Android's texts (14 sp) upright, as large as
 * five rows and two panes let them be sideways, and nothing is smaller than before. l, t, b: a cut-out's and a bar's side */
static void test_phone_text_size(void) {
    static const struct { int w, h; float ds; int l, t, b; float label, large; } P[] = {   /* label, large: dp at font size 1, 1.3 */
        { 1008, 2077, 2.25f, 0, 0, 0, 14.0f, 17.0f },  { 2244, 1008, 2.25f, 0, 0, 0, 13.4f, 13.4f },   /* Pixel 8 Pro at 1008x2244 */
        { 2244, 900, 2.25f, 0, 0, 0, 12.0f, 12.0f },   { 1008, 2077, 2.25f, 0, 108, 54, 14.0f, 15.6f },
        { 1344, 2992, 3.0f, 0, 0, 0, 14.0f, 17.4f },   { 2992, 1344, 3.0f, 0, 0, 0, 13.4f, 13.4f },    /* ... at 1344x2992 */
        { 1080, 2274, 2.625f, 0, 0, 0, 14.0f, 15.9f }, { 2400, 954, 2.625f, 0, 0, 0, 10.9f, 10.9f },   /* Pixel 6 */
        { 1080, 2088, 2.75f, 0, 0, 0, 13.9f, 13.9f },  { 2220, 948, 2.75f, 0, 0, 0, 10.3f, 10.3f },    /* Pixel 3a */
        { 720, 1504, 2.0f, 0, 0, 0, 13.8f, 13.8f },    { 1600, 720, 2.0f, 0, 0, 0, 10.8f, 10.8f },     /* a small one */
        { 1600, 624, 2.0f, 0, 0, 0, 9.3f, 9.3f },      { 2244, 900, 2.25f, 108, 0, 54, 11.3f, 11.3f },
        { 1600, 2560, 2.0f, 0, 0, 0, 14.0f, 18.1f },   { 2560, 1600, 2.0f, 0, 0, 0, 14.0f, 18.1f },    /* a tablet */
        { 1920, 1080, 2.5f, 0, 0, 0, 13.0f, 13.0f },   { 1920, 960, 2.5f, 0, 0, 0, 11.5f, 11.5f },     /* a handheld */
    };
    for (size_t i = 0; i < sizeof P / sizeof *P; i++)
        for (int font = 0; font < 2; font++) {
            float sp = P[i].ds * (font ? 1.3f : 1.0f), want = font ? P[i].large : P[i].label, last = 0.0f, last_small = 0.0f;
            float w = (float)(P[i].w - P[i].l), h = (float)(P[i].h - P[i].t - P[i].b);
            float room = w > h ? fminf(w / 800.0f, h / 465.0f) : fminf(w / 360.0f, h / 760.0f), full = fminf(sp, room);
            for (int pct = 80; pct <= LAYOUT_UI_SCALE_MAX; pct += 5) {
                UiMetrics was, m;
                UiRowSpec s[10] = { 0 };
                ui_compute_metrics(&was, P[i].w, P[i].h, 1.0f, P[i].ds, pct, 1, 0, P[i].l, P[i].t, 0, P[i].b);
                m = was;
                ui_metrics_phone(&m, sp);
                /* the menu size works as before: never smaller than it was, never smaller for a larger one */
                CHECK(m.scale >= was.scale && m.scale >= last && ui_small_px(&m) >= last_small - 0.01f);
                CHECK(m.fb_w == was.fb_w && m.fb_h == was.fb_h && m.touch_px == was.touch_px);
                CHECK(fabsf(m.dp_w * m.scale - (float)m.fb_w) < 0.1f && fabsf(m.dp_h * m.scale - (float)m.fb_h) < 0.1f);
                last = m.scale, last_small = ui_small_px(&m);
                /* the menu size is a part of what 100% is here, also where the window's room decides that: 80% is a fifth
                 * smaller on every phone, and more than 100% goes as far as there is room (or as it did before) */
                CHECK(fabsf(m.scale - fmaxf(fminf(full * (float)pct / 100.0f, room), was.scale)) < 0.001f && (pct > 100 || m.scale > was.scale));
                if (pct != 100) continue;
                m.tab_label_em = 4.0f;
                for (int k = 0; k < 10; k++) s[k].enabled = 1;
                ui_workspace_compute(&g_wl, &m, s, 10, 0.0f, 3);
                float label = m.body_px / P[i].ds, rows = g_wl.body_clip.h / (g_wl.row_h + g_wl.row_gap), tab = ui_tab_px(&g_wl) / m.body_px;
                int ok = label >= want - 0.05f && rows >= 5.0f && tab >= 0.85f;
                if (!ok)
                    fprintf(stderr, "phone %dx%d at density %.3f, insets %d %d %d, font size %.1f: labels %.1f dp of %.1f, sections %.2f of that, %.1f rows\n",
                            P[i].w, P[i].h, P[i].ds, P[i].l, P[i].t, P[i].b, font ? 1.3 : 1.0, label, want, tab, rows);
                CHECK(ok);
            }
        }
    static const struct { int pct; float scale; } sideways[] = { { 80, 1.5484f }, { 100, 1.9355f }, { 125, 1.9355f } };   /* (2.25 x 80% would be 1.80, hardly smaller) */
    for (int i = 0; i < 3; i++) {
        UiMetrics m;
        ui_compute_metrics(&m, 2244, 900, 1.0f, 2.25f, sideways[i].pct, 1, 0, 0, 0, 0, 0);
        ui_metrics_phone(&m, 2.25f);
        CHECK(fabsf(m.scale - sideways[i].scale) < 0.001f);
    }
    /* two panes only where there is the width for them, by what a cut-out leaves; a small or unknown window stays as it was */
    static const struct { int w, h; float ds; int l, t, b, bp; } S[] = {
        { 1008, 1000, 2.25f, 108, 0, 54, UI_BP_COMPACT },  { 1000, 1008, 2.25f, 0, 108, 54, UI_BP_HANDHELD },
        { 2244, 1008, 2.25f, 108, 0, 54, UI_BP_HANDHELD }, { 1008, 2077, 2.25f, 0, 108, 54, UI_BP_COMPACT },
        { 2560, 1600, 2.0f, 0, 0, 0, UI_BP_DESKTOP },      { 1600, 2560, 2.0f, 0, 0, 0, UI_BP_COMPACT },
        { 900, 720, 2.25f, 0, 0, 0, UI_BP_COMPACT },       { 960, 720, 2.25f, 0, 0, 0, UI_BP_HANDHELD },     /* a part of the screen: 750 and 800 dp wide */
        { 960, 720, 2.25f, 0, 0, 54, UI_BP_HANDHELD },     { 960, 720, 2.25f, 30, 0, 0, UI_BP_COMPACT },
    };
    for (size_t i = 0; i < sizeof S / sizeof *S; i++) {
        UiMetrics m;
        ui_compute_metrics(&m, S[i].w, S[i].h, 1.0f, S[i].ds, 100, 1, 0, S[i].l, S[i].t, 0, S[i].b);
        ui_metrics_phone(&m, S[i].ds);
        if ((int)m.bp != S[i].bp) fprintf(stderr, "phone %dx%d: layout %d, want %d\n", S[i].w, S[i].h, (int)m.bp, S[i].bp);
        CHECK((int)m.bp == S[i].bp);
        UiRowSpec s[10] = { 0 };
        m.tab_label_em = 4.0f;
        ui_workspace_compute(&g_wl, &m, s, 10, 0.0f, 3);
        float rows = g_wl.body_clip.h / (g_wl.row_h + g_wl.row_gap);
        if (rows < 4.5f) fprintf(stderr, "phone %dx%d: %.1f rows\n", S[i].w, S[i].h, rows);
        CHECK(rows >= 4.5f);
    }
    static const struct { int w, h; float sp; } same[] = { { 1008, 2077, 0.0f }, { 1008, 2077, -1.0f }, { 640, 360, 2.0f }, { 400, 800, 1.0f }, { 1008, 500, 2.25f }, { 960, 720, 2.25f } };
    for (size_t i = 0; i < sizeof same / sizeof *same; i++) {
        UiMetrics was, m;
        ui_compute_metrics(&was, same[i].w, same[i].h, 1.0f, 2.25f, 100, 1, 0, 0, 0, 0, 0);
        m = was;
        ui_metrics_phone(&m, same[i].sp);
        CHECK(!memcmp(&m, &was, sizeof m));
    }
    /* desktop: as ever */
    static const struct { int w, h; float pd, ds, scale; int bp; } D[] = {
        { 1280, 720, 1.0f, 1.0f, 1.0f, UI_BP_DESKTOP },  { 1280, 720, 1.0f, 1.5f, 1.2f, UI_BP_DESKTOP }, { 1920, 1080, 1.0f, 1.0f, 1.40625f, UI_BP_DESKTOP },
        { 1920, 1080, 1.0f, 2.25f, 1.40625f, UI_BP_DESKTOP }, { 3840, 2160, 2.0f, 2.0f, 2.4f, UI_BP_DESKTOP }, { 640, 480, 1.0f, 1.5f, 1.2f, UI_BP_COMPACT },
        { 1000, 700, 1.0f, 2.0f, 1.2f, UI_BP_HANDHELD },
    };
    for (size_t i = 0; i < sizeof D / sizeof *D; i++) {
        UiMetrics m;
        ui_compute_metrics(&m, D[i].w, D[i].h, D[i].pd, D[i].ds, 100, 0, 0, 0, 0, 0, 0);
        CHECK(fabsf(m.scale - D[i].scale) < 0.001f && (int)m.bp == D[i].bp && !m.phone);
    }
}

/* The detail card's boxes (ui_detail_compute): stacked in order inside the card, only what the row has; a short card
 * has no title, no "Default" pill, and shows the conflict rather than the note */
static void test_detail_card(void) {
    int tall = 0, small = 0;
    for (size_t k = 0; k < sizeof WINDOWS / sizeof *WINDOWS; k++)
        for (int scale = 80; scale <= 150; scale += 10)
            for (int has = 0; has < 8; has++) {
                int conflict = has & 1, modified = has >> 1 & 1, note = has >> 2 & 1;
                window_layout(k, scale);
                UiDetailLayout d;
                ui_detail_compute(&d, &g_wl, "Title", conflict, modified, note ? "Saved" : "", "Help.");
                if (g_wl.detail_card.w <= 0.0f || g_wl.detail_card.h <= 30.0f) {
                    CHECK(d.title.w == 0.0f && d.pill.w == 0.0f && d.note.w == 0.0f && d.help.w == 0.0f);
                    continue;
                }
                *(d.tall ? &tall : &small) += 1;
                CHECK((d.title.w > 0.0f) == d.tall);
                CHECK((d.pill.w > 0.0f) == (conflict || (modified && d.tall && !note)));   /* the note's place */
                CHECK((d.note.w > 0.0f) == (note && (d.tall || !conflict)));
                const UiRect r[4] = { d.title, d.pill, d.note, d.help };
                float y = g_wl.detail_card.y;
                for (int i = 0; i < 4; i++) {
                    if (r[i].w <= 0.0f) continue;
                    CHECK(r[i].y >= y && r[i].h > 0.0f);
                    CHECK(rect_inside(r[i], g_wl.detail_card));
                    y = r[i].y + r[i].h;
                }
                CHECK(d.help.w > 0.0f || !d.tall || has);   /* help shows where nothing pushes it down */
            }
    CHECK(tall > 100 && small > 10);

    /* a long help text pushes the title out, then gets smaller, then pushes the "Default" pill out; a short one leaves all
     * as it is. A long note has as many lines as it needs, in the place of the pill */
    char text[400] = "";
    int seen = 0;
    float px = 0.0f;
    window_layout(3, 100);
    for (int n = 0; n < 60; n++) {
        UiDetailLayout d;
        strcat(text, "words ");
        ui_detail_compute(&d, &g_wl, "Title", 0, 1, NULL, text);
        int what = d.title.w > 0.0f ? 1 : d.help_px == d.px ? 2 : d.pill.w > 0.0f ? 4 : 8;
        CHECK(what >= seen);   /* in this order */
        seen = what;
        const UiWrapLines *l = ui_text_wrap_kept(text, d.help_px, d.help.w);
        if (what < 8) CHECK(ui_wrap_shown(l, d.help, d.help_px, UI_DETAIL_GAP(&g_wl.m)) == l->line_count);
        px = d.help_px;
    }
    CHECK(seen == 8 && px == 11.0f);
    UiDetailLayout d;
    ui_detail_compute(&d, &g_wl, "Title", 1, 1, "Saved", "Help.");
    CHECK(d.pill.w > 0.0f && d.note.w > 0.0f && d.note.y >= d.pill.y + d.pill.h);   /* a conflict stays */
    ui_detail_compute(&d, &g_wl, "Title", 0, 1, "~/.local/state/albw-port/bug-reports/2026-12-22: words words words words words words", NULL);
    CHECK(d.pill.w == 0.0f && d.note.h > 2.0f * d.note_px && ui_text_wrap_kept("Saved", d.px, d.note.w)->line_count == 1);
}

/* what is too long for its line: smaller, then two lines, then cut (labels); without whole pieces, and never without the last
 * (the footer) */
static void test_too_long(void) {
    static const char s[] = "Eigene Belegung dieses Controllers entfernen?";
    UiTextLines t;
    float w = ui_text_width(s, 14.0f);
    static const struct { float w, h; int lines, cut; float least; } T[] = {
        { 1.01f, 38, 1, 0, 14.0f }, { 0.90f, 38, 1, 0, 12.5f }, { 0.60f, 38, 2, 0, 12.0f }, { 0.60f, 20, 1, 1, 12.0f }, { 0.20f, 38, 1, 1, 12.0f },
    };
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
        ui_text_lines(&t, s, (UiRect){ 0, 0, w * T[i].w, T[i].h }, 14.0f, 12.0f);
        CHECK(t.lines == T[i].lines && t.cut == T[i].cut && t.px >= T[i].least && t.px <= 14.0f);
        if (t.cut) continue;
        if (t.lines == 1) CHECK(ui_text_width(s, t.px) <= w * T[i].w + 0.02f);
        else CHECK(t.wrap.line_count == 2 && t.wrap.width[0] <= w * T[i].w && t.wrap.width[1] <= w * T[i].w && 2.0f * t.px * ui_font_line_height_em() <= T[i].h);
    }

    static const char legend[] = "Up/Down Select   |   Left/Right Adjust   |   Tab Sections   |   Enter Activate   |   Backspace Reset   |   Esc Close";
    static const char *const shorter[] = {
        legend,
        "Up/Down Select   |   Left/Right Adjust   |   Tab Sections   |   Enter Activate   |   Esc Close",
        "Up/Down Select   |   Left/Right Adjust   |   Tab Sections   |   Esc Close",
        "Up/Down Select   |   Left/Right Adjust   |   Esc Close",
        "Up/Down Select   |   Esc Close",
        "Esc Close",
    };
    char out[UI_LEGEND_BYTES];
    for (size_t i = 0; i < sizeof shorter / sizeof *shorter; i++) {
        float room = ui_text_width(shorter[i], 12.0f) + 0.5f;
        CHECK(ui_legend_fit(out, sizeof out, legend, 12.0f, 11.0f, room) == 12.0f && !strcmp(out, shorter[i]));
        float px = ui_legend_fit(out, sizeof out, legend, 12.0f, 11.0f, room * 0.95f);   /* a little smaller before a piece goes */
        CHECK(px >= 11.0f && px < 12.0f && !strcmp(out, shorter[i]) && ui_text_width(out, px) <= room * 0.95f);
    }
    float px = ui_legend_fit(out, sizeof out, legend, 12.0f, 11.0f, 10.0f);
    CHECK(px == 9.0f && !strcmp(out, "Esc Close"));
    window_layout(4, 100);   /* 640x480 */
    px = ui_legend_fit(out, sizeof out, legend, 12.0f, 11.0f, ui_footer_box(&g_wl).w);
    CHECK(px >= 11.0f && !strcmp(out, legend));

    /* a note in the footer: what does not fit at the least size of its language gets the largest one at which it fits */
    window_layout(4, 150);
    menu_lang_set(ML_ZH);
    ui_footer_note(&t, "没有存档集：请将文件夹放入 /home/deck/.local/share/albw-port/save-sets", &g_wl);
    CHECK(!t.cut && t.lines == 2 && t.px >= 18.0f && t.px < 19.5f);
    static char longest[600];
    memset(longest, 'w', sizeof longest - 1);   /* it never fits: cut, and not made smaller for nothing */
    ui_footer_note(&t, longest, &g_wl);
    CHECK(t.cut && t.px == 19.5f);
    menu_lang_set(ML_EN);
}

/* A value's box takes what the label leaves where its values can be long, and the arrows stand still whatever the value; one
 * without arrows gets wider for a long value and narrower for a long label */
static void test_value_boxes(void) {
    for (size_t k = 0; k < sizeof WINDOWS / sizeof *WINDOWS; k++)
        for (int scale = 100; scale <= 150; scale += 50) {
            window_layout(k, scale);
            const UiMetrics m = g_wl.m;
            static const char *const value[3] = { "Off", "Large top + small bottom", "Default (top above bottom)" };
            float dec = 0.0f;
            for (int v = 0; v < 6; v++) {
                UiRowSpec sp[4] = {
                    { .kind = UI_ROW_CYCLE, .enabled = 1, .modified = v & 1, .has_stepper = 1, .wide = 1 },
                    { .kind = UI_ROW_CYCLE, .enabled = 1, .modified = v & 1 },
                    { .kind = UI_ROW_RESTART_CYCLE, .enabled = 1, .modified = v & 1, .armed = v == 3, .has_stepper = 1 },
                    { .kind = UI_ROW_SLIDER, .enabled = 1, .modified = v & 1, .has_slider = 1 },
                };
                const char *label[4] = { "Screen layout (F2)", "A", "Game language", "Distancia de la cámara" };
                for (int i = 0; i < 4; i++) ui_row_measure(&sp[i], &m, label[i], i == 3 ? "100%" : value[v % 3]);
                ui_workspace_compute(&g_wl, &m, sp, 4, 0.0f, 3);
                for (int i = 0; i < 4; i++) {
                    const UiRowLayout *r = &g_wl.rows[i];
                    const UiRect box[6] = { r->label, r->dec_btn, r->value_pill, r->inc_btn, r->reset_btn, r->slider_track };
                    for (int a = 0; a < 6; a++) {
                        if (box[a].w <= 0.0f) continue;
                        CHECK(rect_inside(box[a], r->row));
                        for (int b = a + 1; b < 6; b++) CHECK(box[b].w <= 0.0f || rects_disjoint(box[a], box[b]));
                    }
                    CHECK(ui_text_width(label[i], m.body_px) <= ui_row_label_box(r, &m).w + 0.02f);
                }
                float pad, px = ui_value_px(&m, value[v % 3], g_wl.rows[0].value_pill.w, &pad);
                CHECK(ui_text_width(value[v % 3], px) <= g_wl.rows[0].value_pill.w - pad * 2.0f + 0.02f);
                CHECK(ui_text_width(value[v % 3], px) <= g_wl.rows[1].value_pill.w - pad * 2.0f + 0.02f);
                if (v == 3) {   /* the two buttons of an armed row: one size, for the longer text */
                    const UiRowLayout *r = &g_wl.rows[2];
                    float all = ui_dp_px(&m, 13.0f), long_px = ui_confirm_px(r, all, "OK", "Restablecer todo ahora");
                    CHECK(ui_confirm_px(r, all, "OK", "No") == all && long_px >= 10.0f && long_px < all);
                    CHECK(ui_confirm_px(r, all, "Restablecer todo ahora", "OK") <= all && (long_px == 10.0f || ui_text_width("Restablecer todo ahora", long_px) <= r->cancel_btn.w));
                }
                CHECK(!v || fabsf(dec - g_wl.rows[0].dec_btn.x - g_wl.rows[2].dec_btn.x) < 0.01f);
                dec = g_wl.rows[0].dec_btn.x + g_wl.rows[2].dec_btn.x;
            }
        }
}

/* a question's buttons, down to a window with no room for them below it: always there, in their row and on the list */
static void test_question_buttons(void) {
    int below = 0, beside = 0;
    for (int w = 240; w <= 700; w += 20)
        for (int h = 100; h <= 400; h += 20)
            for (int scale = 80; scale <= LAYOUT_UI_SCALE_MAX; scale += 10)
                for (int k = 0; k < 4; k++) {
                    UiMetrics m;
                    UiRowSpec sp[4] = { { .kind = UI_ROW_CONFIRM, .enabled = 1 }, { .kind = UI_ROW_CONFIRM, .enabled = 1 },
                                        { .kind = UI_ROW_RESTART_CYCLE, .enabled = 1, .has_stepper = 1 }, { .kind = UI_ROW_CONFIRM, .enabled = 1 } };
                    ui_compute_metrics(&m, w, h, 1.0f, 1.0f, scale, 0, 0, 0, 0, 0, 0);
                    sp[k].armed = 1, sp[k].yes = "Bestätigen", sp[k].no = "Abbrechen";
                    for (int i = 0; i < 4; i++) ui_row_measure(&sp[i], &m, "¿Restablecer las asignaciones comunes a los mandos?", "");
                    ui_workspace_compute(&g_wl, &m, sp, 4, 0.0f, 3);
                    ui_workspace_compute(&g_wl, &m, sp, 4, ui_workspace_ensure_visible(&g_wl, k, 0.0f), 3);
                    const UiRowLayout *r = &g_wl.rows[k];
                    int ok = r->confirm_btn.w > 0.0f && r->cancel_btn.w > 0.0f && r->confirm_btn.h >= 13.9f * m.scale && r->cancel_btn.h >= 13.9f * m.scale &&
                             rect_inside(r->confirm_btn, r->row) && rect_inside(r->cancel_btn, r->row) && rects_disjoint(r->confirm_btn, r->cancel_btn);
                    if (!ok) fprintf(stderr, "question %d in %dx%d at %d%%: buttons %.1fx%.1f and %.1fx%.1f in a row of %.1fx%.1f\n", k, w, h, scale,
                                     r->confirm_btn.w, r->confirm_btn.h, r->cancel_btn.w, r->cancel_btn.h, r->row.w, r->row.h);
                    CHECK(ok);
                    if (r->confirm_btn.y > r->label.y + r->label.h - 1.0f) below++;
                    else beside++;
                }
    CHECK(below > 0 && beside > 0);
}

/* a percentage as the menu's language writes it */
static void test_percent(void) {
    static const struct { int lang; const char *want; } T[] = {
        { ML_EN, "60%" }, { ML_FR, "60\302\240%" }, { ML_DE, "60\302\240%" }, { ML_IT, "60%" }, { ML_ES, "60\302\240%" }, { ML_AR, "60%" },
        { ML_PT, "60%" }, { ML_ZH, "60%" },
    };
    char b[16];
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
        menu_lang_set(T[i].lang);
        ui_percent(b, sizeof b, 60);
        CHECK(!strcmp(b, T[i].want));
    }
    menu_lang_set(ML_EN);
}

/* The other boxes (ui_slot_box): the text's room lies in the box and the box in its place, for a short text and one that
 * is far too long; a text that is no wider than the room of the box it asked for has that room */
static void test_slot_boxes(void) {
    static const char *const live = "LIVE PREVIEW";
    for (size_t k = 0; k < sizeof WINDOWS / sizeof *WINDOWS; k++)
        for (int scale = 80; scale <= 150; scale += 10)
            for (int id = UI_BOX_TOAST; id <= UI_BOX_PREVIEW_NOTE; id++) {
                window_layout_as(k, scale, id >= UI_BOX_BADGE);
                const UiMetrics *m = &g_wl.m;
                UiRect win = { 0.0f, 0.0f, (float)m->fb_w, (float)m->fb_h }, in = win, badge = { 0 };
                if (id >= UI_BOX_BADGE) {
                    in = g_wl.preview_card;
                    if (in.w <= 0.0f) continue;   /* no preview in this style */
                    UiSlotBox b;
                    ui_slot_box(&b, UI_BOX_BADGE, m, in, ui_text_width(live, ui_slot_px(UI_BOX_BADGE, m, in)));
                    badge = b.box;
                    CHECK(fabsf(badge.w - 104.0f * m->scale) < 0.01f);   /* the English one, as it always was */
                    CHECK(ui_text_width(live, b.px) <= b.text.w);
                }
                if (id == UI_BOX_TAG) {
                    float x = badge.x + badge.w;
                    in = (UiRect){ x, in.y, in.x + in.w - x, in.h };
                } else if (id == UI_BOX_PREVIEW_NOTE) in = g_wl.preview_note;
                float px = ui_slot_px((UiBoxId)id, m, in);
                CHECK(px >= 10.5f * m->scale - 0.01f);
                static const float words[] = { 40.0f, 5000.0f };
                for (int w = 0; w < 2; w++) {
                    UiSlotBox b;
                    ui_slot_box(&b, (UiBoxId)id, m, in, words[w]);
                    int ok = b.px == px && b.text.w > 0.0f && b.text.h > 0.0f && rect_inside(b.text, b.box) &&
                             rect_inside(b.box, in) && (w || words[w] <= b.text.w + 0.5f);
                    if (!ok)
                        fprintf(stderr, "ui_slot_box %d, %dx%d at %d%%, text %.0f: box %.1f %.1f %.1f %.1f, text %.1f %.1f %.1f "
                                "%.1f\n", id, m->fb_w, m->fb_h, scale, words[w], b.box.x, b.box.y, b.box.w, b.box.h, b.text.x,
                                b.text.y, b.text.w, b.text.h);
                    CHECK(ok);
                }
            }
}

/* The footer while a question waits whose answer loses unsaved progress (ui_warn_lines, menu_draw): the warning is
 * whole and first, and Confirm / Cancel stand behind or below it, in every window and menu style, in English and in the
 * longest of the languages. Only in a window of 400x240 do the keys give way to a long warning: the row has both as
 * buttons. */
static void test_loss_warning_fits(void) {
    static const char *const text[][2] = {
        { "Unsaved progress will be lost!", "Enter Confirm   |   Esc Cancel" },
        { "Unsaved progress will be lost!", "Triangle Confirm   |   Circle Cancel" },
        { "La progression non sauvegardée sera perdue !", "Entrée : redémarrer   |   Échap : annuler" },
        { "Nicht gespeicherter Fortschritt geht verloren!", "EINGABE: Bestätigen   |   Esc: Abbrechen" },
        { "Unsaved progress will be lost!", "" },   /* a finger */
    };
    static const int scales[] = { 80, 100, 125, LAYOUT_UI_SCALE_MAX };
    static const struct { int w, h; float ds; int touch; } more[] = {   /* tiny ones, a small phone at 267 dp */
        { 400, 240, 1.0f, 0 }, { 480, 272, 1.0f, 0 }, { 400, 480, 1.0f, 0 }, { 640, 360, 1.0f, 0 }, { 480, 960, 1.8f, 1 },
    };
    int seen[3] = { 0 }, n = (int)(sizeof WINDOWS / sizeof *WINDOWS), m2 = (int)(sizeof more / sizeof *more);
    for (int k = 0; k < n + m2; k++)
        for (size_t s = 0; s < sizeof scales / sizeof *scales; s++)
            for (int compact = 0; compact < 2; compact++)
                for (size_t t = 0; t < sizeof text / sizeof *text; t++) {
                    UiMetrics m;
                    if (k < n) ui_compute_metrics(&m, WINDOWS[k].w, WINDOWS[k].h, 1.0f, WINDOWS[k].ds, scales[s], WINDOWS[k].touch, WINDOWS[k].handheld, 0, 0, 0, 0);
                    else ui_compute_metrics(&m, more[k - n].w, more[k - n].h, 1.0f, more[k - n].ds, scales[s], more[k - n].touch, 0, 0, 0, 0, 0);
                    if (k < n ? WINDOWS[k].touch : more[k - n].touch) ui_metrics_phone(&m, k < n ? WINDOWS[k].ds : more[k - n].ds);
                    if (compact && m.bp == UI_BP_DESKTOP) m.bp = UI_BP_HANDHELD;   /* Pause menu layout: Compact */
                    UiRowSpec sp[1] = { { UI_ROW_CONFIRM, 1, 0, 1, 0, 0, 0.0f, 0, 0, 0, 0, 0, 0, 0 } };
                    ui_workspace_compute(&g_wl, &m, sp, 1, 0.0f, 3);
                    float dp = m.scale, px = fmaxf(12.0f * dp, 12.0f), fpx = 0.0f;
                    float w = g_wl.footer.w - 8.0f * dp, h = g_wl.footer.h - 4.0f * dp;   /* menu_draw's footer line */
                    char out[2][UI_LEGEND_BYTES];
                    int lines = ui_warn_lines(out, text[t][0], text[t][1], px, w, h, &fpx);
                    int keys = strstr(out[lines - 1], text[t][1]) != NULL;
                    const UiRowLayout *rl = &g_wl.rows[0];
                    if (!keys && k == n) keys = rl->confirm_btn.w > 0.0f && rect_inside(rl->confirm_btn, g_wl.body) && rect_inside(rl->cancel_btn, g_wl.body);
                    int ok = (lines == 1 || lines == 2) && !strncmp(out[0], text[t][0], strlen(text[t][0])) && fpx <= px && fpx >= 9.0f &&
                             ui_text_width(out[0], fpx) <= w && (lines == 1 || ui_text_width(out[1], fpx) <= w) &&
                             (lines == 1 || 2.0f * fpx * ui_font_line_height_em() <= h + 0.01f) && keys;
                    if (!ok)
                        fprintf(stderr, "warning: window %d at %d%%, text %d: %d line(s) at %.2f px in %.0fx%.0f: \"%s\"%s\n", k,
                                scales[s], (int)t, lines, fpx, w, h, out[0], keys ? "" : " without the keys");
                    CHECK(ok);
                    seen[lines]++;
                    if (k == 5 && scales[s] == 100) CHECK(fpx >= 10.5f * dp);   /* a phone, upright */
                }
    CHECK(seen[1] > 0 && seen[2] > 0);
    /* room for the warning alone: the keys go, not the warning */
    char out[2][UI_LEGEND_BYTES];
    float fpx = 0.0f, w = ui_text_width(text[2][0], 9.5f);
    CHECK(ui_warn_lines(out, text[2][0], text[2][1], 12.0f, w, 12.0f, &fpx) == 1 && !strcmp(out[0], text[2][0]));
    CHECK(ui_text_width(out[0], fpx) <= w && fpx >= 9.0f);
}

/* a slot's date and the outcome of a save-state request, in words (runtime/savestate.h) */
static void test_state_texts(void) {
    static const struct { int kind, slot; const char *why, *want; int toast; } T[] = {
        { SS_NOTE_NONE, 0, "", "", 0 },
        { SS_NOTE_SAVED, 0, "95 MB", "Saved state 1 (95 MB)", 1 },
        { SS_NOTE_SAVED_RUN, 9, "95 MB", "This run only: state 10 saved (95 MB)", 1 },
        { SS_NOTE_LOADED, 1, "", "Loaded state 2", 1 },
        { SS_NOTE_SAVE_FAILED, 2, "cannot write state", "Save state 3 failed: cannot write state", 2 },
        { SS_NOTE_SAVE_REFUSED, 2, "range table overflow (1 dropped, limit 256)",
          "Cannot save state 3: range table overflow (1 dropped, limit 256)", 2 },
        { SS_NOTE_LOAD_EMPTY, 2, "", "Cannot load state 3: empty", 2 },
        { SS_NOTE_LOAD_FAILED, 2, "damaged file", "Cannot load state 3: damaged file", 2 },
        { SS_NOTE_SAVE_NOT_NOW, 2, "busy", "Cannot save state 3 now: busy", 2 },
        { SS_NOTE_LOAD_NOT_NOW, 2, "busy", "Cannot load state 3 now: busy", 2 },
        { SS_NOTE_UNAVAILABLE, 2, "out of memory", "Save states unavailable: out of memory", 2 },
    };
    char b[UI_TOAST_VALUE_BYTES], s[12];
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
        int k = ui_state_note(b, sizeof b, T[i].kind, T[i].slot, T[i].why);
        CHECK(k == T[i].toast && !strcmp(b, T[i].want));
        ui_state_note(s, sizeof s, T[i].kind, T[i].slot, T[i].why);
        CHECK(strlen(s) < sizeof s && !strncmp(b, s, strlen(s)));
    }
    setenv("TZ", "UTC", 1);
    ui_state_date(b, sizeof b, 1797948300, 0, 0);
    CHECK(!strcmp(b, "2026-12-22 14:05"));
    static const char *const form[UI_DATE_FORMS] = { "2026-12-22 14:05 (other build)", "12-22 14:05 (other build)", "12-22 14:05" };
    for (int i = 0; i < UI_DATE_FORMS; i++) {
        ui_state_date(b, sizeof b, 1797948300, 1, i);
        CHECK(!strcmp(b, form[i]));
    }
    if (sizeof(time_t) == 8) {   /* a year that does not fit an int */
        ui_state_date(b, sizeof b, INT64_MAX, 1, 0);
        CHECK(!strcmp(b, "unknown date (other build)"));
    }
}

/* the compiler's __DATE__ without its English month */
static void test_build_date(void) {
    static const struct { const char *date, *want; } T[] = {
        { "Dec 22 2026", "2026-12-22" }, { "Jan  1 2027", "2027-01-01" }, { "Feb 28 2027", "2027-02-28" },
        { "Mar  9 2027", "2027-03-09" }, { "Apr 30 2027", "2027-04-30" }, { "May 31 2027", "2027-05-31" },
        { "Jun  1 2027", "2027-06-01" }, { "Jul  2 2027", "2027-07-02" }, { "Aug  3 2027", "2027-08-03" },
        { "Sep  4 2027", "2027-09-04" }, { "Oct  5 2027", "2027-10-05" }, { "Nov  6 2027", "2027-11-06" },
        { "??? ?? ????", "??? ?? ????" }, { "redacted", "redacted" },   /* builds without a date */
    };
    char b[16];
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
        ui_build_date(b, sizeof b, T[i].date);
        CHECK(!strcmp(b, T[i].want));
    }
    ui_build_date(b, sizeof b, __DATE__);
    CHECK(strlen(b) == 10 && b[4] == '-' && b[7] == '-');
}

/* ---- the language button and the picker (SPEC-menu-language 4), in every menu language */
static const struct { int w, h; float ds; int phone, handheld; } lang_views[] = {
    { 320, 240, 1, 0, 0 }, { 400, 240, 1, 0, 0 }, { 640, 480, 1, 0, 0 }, { 800, 480, 1, 0, 1 }, { 1280, 720, 1, 0, 0 },
    { 1280, 800, 1, 0, 1 }, { 1920, 1080, 1, 0, 0 }, { 1920, 1080, 1.5f, 0, 0 }, { 3840, 2160, 2, 0, 0 },
    { 1080, 2400, 2.625f, 1, 0 }, { 2400, 1080, 2.625f, 1, 0 }, { 720, 1600, 2, 1, 0 }, { 1600, 720, 2, 1, 0 },
    { 1440, 3200, 3.5f, 1, 0 }, { 3200, 1440, 3.5f, 1, 0 }, { 1600, 2560, 2, 1, 0 }, { 2208, 1840, 2.625f, 1, 0 },
};
#define LANG_VIEWS (sizeof lang_views / sizeof *lang_views)
static float mid_x(UiRect r) { return r.x + r.w * 0.5f; }
static float mid_y(UiRect r) { return r.y + r.h * 0.5f; }
static void lang_metrics(UiMetrics *m, size_t v, int scale, int touch) {
    ui_compute_metrics(m, lang_views[v].w, lang_views[v].h, lang_views[v].ds >= 2 && !lang_views[v].phone ? lang_views[v].ds : 1.0f,
                       lang_views[v].ds, scale, touch, lang_views[v].handheld, 0, 0, 0, 0);
    if (lang_views[v].phone) ui_metrics_phone(m, lang_views[v].ds);
}
static void test_language_button(void) {
    static const int scales[] = { 80, 100, 125, 150 };
    static const UiRowSpec sp[1] = { { UI_ROW_ACTION, 1, 0, 0, 0, 0, 0.0f, 0, 0, 0, 0, 0, 0, 0 } };
    int pills = 0, tags = 0, no_arrow = 0, no_name = 0;
    for (size_t v = 0; v < LANG_VIEWS; v++)
        for (size_t u = 0; u < 4; u++)
            for (int k = 0; k < 8 * ML_COUNT; k++) {   /* touch, the compact style, a query, by language */
                int touch = k & 1, compact = k >> 1 & 1, query = k >> 2 & 1, lang = k >> 3;
                if (lang_views[v].phone && !touch) continue;
                UiMetrics m;
                menu_lang_set(lang);   /* (ML_AUTO: English) */
                lang_metrics(&m, v, scales[u], touch);
                if (compact && m.bp == UI_BP_DESKTOP) m.bp = UI_BP_HANDHELD;
                UiWorkspaceLayout wl;
                ui_workspace_compute(&wl, &m, sp, 1, 0.0f, 3);
                CHECK(rect_inside(wl.header, wl.outer) && rect_inside(wl.close_btn, wl.header));
                UiRect first = { 0 };
                for (int s = 0; s < UI_SEC_COUNT; s++)
                    for (int arrow = 0; arrow < 2; arrow++) {
                        static const char *const sec[UI_SEC_COUNT] = { "File", "Display", "Screens", "Controls", "Support", "Advanced" };
                        const char *name = menu_lang_own_name(lang), *pill = query ? "vsync_" : TR(BUTTON, "Search  /");
                        UiHeaderLayout h;
                        ui_header_compute(&h, &wl, name, arrow, TRV(sec[s]), pill, query);
                        /* there, whole, beside X, in the same place in every section */
                        CHECK(h.lang.w > 0.0f && rect_inside(h.lang, wl.header) && rect_inside(h.globe, h.lang));
                        CHECK(h.lang.x + h.lang.w < wl.close_btn.x && h.lang.y == wl.close_btn.y && h.lang.h == wl.close_btn.h);
                        if (h.name.w > 0.0f || !query) CHECK(rect_inside(h.name, h.lang) && ui_text_width(name, h.lang_px) <= h.name.w + 0.5f);
                        /* a query shows, and only where it needs the name's room the globe stands alone */
                        if (query) CHECK(h.pill.w > 24.0f * m.scale + ui_text_width("menu_", ui_text_dp(12.0f) * m.scale));
                        if (h.name.w <= 0.0f) CHECK(h.lang.x - wl.header.x - (0.50f + ui_text_width(name, 1.0f)) * h.lang_px < 120.0f * m.scale);
                        no_name += h.name.w <= 0.0f;
                        CHECK(h.lang_px >= 11.0f && h.lang_px <= h.lang.h * 0.9f);
                        CHECK(rects_disjoint(h.globe, h.name) && (h.arrow.w <= 0.0f || (rects_disjoint(h.arrow, h.globe) && rect_inside(h.arrow, h.lang))));
                        if (!s && !arrow) first = h.lang;
                        if (!arrow) CHECK(h.lang.x == first.x && h.lang.w == first.w && h.arrow.w == 0.0f);
                        no_arrow += arrow && h.arrow.w <= 0.0f;
                        /* its touch area: around it, clear of X, the pill, the tabs */
                        CHECK(rect_inside(h.lang, h.lang_hit) && h.lang_hit.y == wl.outer.y);
                        CHECK(rects_disjoint(h.lang_hit, wl.close_btn));
                        for (int t = 0; t < UI_SEC_COUNT; t++) CHECK(rects_disjoint(h.lang_hit, wl.section_tab[t]));
                        UiHitKind under = ui_workspace_hit(&wl, mid_x(h.lang), mid_y(h.lang)).kind;
                        CHECK(under == UI_HIT_NONE);
                        /* the rest, from the right */
                        if (h.pill.w > 0.0f) CHECK(rects_disjoint(h.pill, h.lang_hit) && rect_inside(h.pill, wl.header));
                        if (h.title.w > 0.0f) CHECK(h.pill.w > 0.0f && h.title.x + h.title.w <= h.pill.x);
                        if (h.tag.w > 0.0f) CHECK(h.title.w > 0.0f && h.tag.x >= h.title.x + h.title.w && h.tag.x + h.tag.w <= h.pill.x);
                        if (h.pill.w > 0.0f && !query) CHECK(ui_text_width(pill, ui_text_dp(12.0f) * m.scale) <= h.pill.w);
                        pills += h.pill.w <= 0.0f, tags += h.tag.w <= 0.0f && h.title.w > 0.0f;
                        if (touch) {   /* a finger's: 48 dp of the device, at most 12 % of the short side */
                            float want = 48.0f * lang_views[v].ds, most = 0.12f * (float)(lang_views[v].w < lang_views[v].h ? lang_views[v].w : lang_views[v].h);
                            want = want < most ? want : most;
                            CHECK(m.touch_px > want - 0.1f && m.touch_px < want + 0.1f);
                            CHECK(h.lang.h >= want - 0.1f && wl.close_btn.w >= want - 0.1f);
                        } else CHECK(m.touch_px == 0.0f);
                        if (lang_views[v].phone && scales[u] == 100) CHECK(h.lang_px >= 11.0f * lang_views[v].ds && h.pill.w > 0.0f);
                        if (lang_views[v].w == 1280 && scales[u] == 100 && !touch) CHECK(h.tag.w > 0.0f && (!arrow || h.arrow.w > 0.0f));
                    }
            }
    CHECK(pills > 0 && tags > 0 && no_arrow > 0 && no_name > 0);   /* the narrow windows the rules are for */
    menu_lang_set(ML_EN);
}

static void test_language_picker(void) {
    static const int scales[] = { 80, 100, 125, 150 };
    int two = 0, one = 0, no_foot = 0;
    for (size_t v = 0; v < LANG_VIEWS; v++)
        for (size_t u = 0; u < 4; u++)
            for (int k = 0; k < 4 * (ML_COUNT - 1) * (ML_COUNT - 1); k++) {
                int touch = k & 1, keys = k >> 1 & 1, lang = ML_EN + (k >> 2) % (ML_COUNT - 1), found = ML_EN + (k >> 2) / (ML_COUNT - 1);
                if (lang_views[v].phone && !touch) continue;
                UiMetrics m;
                menu_lang_set(lang);
                lang_metrics(&m, v, scales[u], touch);
                char first[UI_VALUE_BYTES];
                ui_fmt(first, sizeof first, TRF(ENTRY, "Auto: %s"), menu_lang_own_name(found));
                const char *names[ML_COUNT] = { first };
                for (int i = ML_EN; i < ML_COUNT; i++) names[i] = menu_lang_own_name(i);
                UiLangPicker p;
                ui_lang_picker_compute(&p, &m, names, keys ? "Triangle" : NULL, keys ? "Circle" : NULL);
                UiRect window = { 0, 0, (float)m.fb_w, (float)m.fb_h };
                CHECK(rect_inside(p.panel, window) && p.panel.w <= 0.9f * window.w + 0.5f);
                CHECK(rect_inside(p.globe, p.panel) && rect_inside(p.close, p.panel) && rect_inside(p.line, p.panel) && rects_disjoint(p.globe, p.close));
                CHECK(p.px >= 11.0f);
                for (int i = 0; i < ML_COUNT; i++) {
                    UiRect e = p.entry[i];
                    CHECK(rect_inside(e, p.panel) && rects_disjoint(e, p.close) && rects_disjoint(e, p.globe) && rects_disjoint(e, p.line));
                    CHECK(e.h == p.entry[0].h && p.close.h == e.h && p.px <= 0.75f * e.h);
                    CHECK(p.text_x + ui_text_width(names[i], p.px) <= e.w);   /* whole */
                    CHECK(ui_lang_picker_hit(&p, mid_x(e), mid_y(e)) == i);
                    for (int j = 0; j < i; j++) CHECK(rects_disjoint(e, p.entry[j]));
                    if (p.ok.w > 0.0f) CHECK(rects_disjoint(e, p.ok) && rects_disjoint(e, p.cancel));
                }
                CHECK(ui_lang_picker_hit(&p, mid_x(p.close), mid_y(p.close)) == UI_PICK_CLOSE);
                CHECK(ui_lang_picker_hit(&p, mid_x(p.line), mid_y(p.line)) == UI_PICK_NONE);
                CHECK(ui_lang_picker_hit(&p, p.panel.x - 1.0f, mid_y(p.panel)) == UI_PICK_OUTSIDE);
                /* the order of the settings, downwards */
                CHECK(p.entry[ML_AUTO].y < p.entry[ML_EN].y && p.entry[ML_EN].x == p.entry[ML_AUTO].x);
                for (int i = ML_FR; i < ML_COUNT; i++)
                    CHECK(p.cols == 2 && i == ML_ES ? p.entry[i].y == p.entry[ML_EN].y && p.entry[i].x > p.entry[ML_EN].x
                                                   : p.entry[i].y > p.entry[i - 1].y && p.entry[i].x == p.entry[i - 1].x);
                if (p.ok.w > 0.0f) CHECK(keys && rect_inside(p.ok, p.panel) && rect_inside(p.cancel, p.panel) && rects_disjoint(p.ok, p.cancel));
                one += p.cols == 1, two += p.cols == 2, no_foot += keys && p.ok.w <= 0.0f;
                if (touch && lang_views[v].phone && scales[u] == 100)
                    CHECK(p.entry[0].h >= m.touch_px - 0.1f && p.px >= 11.0f * lang_views[v].ds);
                if (lang_views[v].w == 1280 && scales[u] == 100) CHECK(p.cols == 1 && (!keys || p.ok.w > 0.0f));
            }
    CHECK(one > 0 && two > 0 && no_foot > 0);
    menu_lang_set(ML_EN);
}

/* the row that opens the picker: the longest value whole, at 10 px or more (from 400x240 on) */
static void test_language_row(void) {
    static const UiRowSpec sp[1] = { { UI_ROW_PICK, 1, 1, 0, 0, 0, 0.0f, 0, 0, 0, 0, 0, 0, 0 } };
    for (size_t v = 1; v < LANG_VIEWS; v++)
        for (int lang = ML_EN; lang < ML_COUNT; lang++) {
            UiMetrics m;
            menu_lang_set(lang);
            lang_metrics(&m, v, 100, lang_views[v].phone);
            UiWorkspaceLayout wl;
            ui_workspace_compute(&wl, &m, sp, 1, 0.0f, 3);
            UiRowLayout *r = &wl.rows[0];
            CHECK(r->value_pill.w > 0.0f && rect_inside(r->value_pill, r->row) && rects_disjoint(r->value_pill, r->label));
            CHECK(r->reset_btn.w > 0.0f && rects_disjoint(r->reset_btn, r->value_pill) && rects_disjoint(r->reset_btn, r->label));
            char val[UI_VALUE_BYTES];
            ui_fmt(val, sizeof val, TRF(ENTRY, "Auto: %s"), menu_lang_own_name(ML_PT));
            CHECK(ui_text_width(val, 10.0f * (m.scale > 1.0f ? m.scale : 1.0f)) <= r->value_pill.w - 16.0f * m.scale);
        }
    menu_lang_set(ML_EN);
}

/* the globe on the title screen (SPEC-menu-language 11, question 3): there in every window, screen mode and language, whole, clear
 * of the title's texts, the prompt, the update notice and the FPS figure; its touch area clear of the prompt, and of the bottom
 * screen (the game's touch screen) where there is room beside that. (With Android's on-screen controls: ui_reach_test) */
static UiRect of_screen(const Layout *l, int s) {
    return l->visible[s] ? (UiRect){ l->r[s].x, l->r[s].y, l->r[s].w, l->r[s].h } : (UiRect){ 0 };
}
/* the letters of the title's own prompt: the port's, or the game's on the bottom screen ("Press A": 18 px high at 1.5 times the
 * 3DS's size) */
static float title_prompt_px(const UiTitleView *v) {
    if (!v->hint || v->top.w <= 0.0f) return 0.068f * (v->bottom.h > 0.0f ? v->bottom.h : v->top.h);
    UiTitleHint h;
    ui_title_hint_compute(&h, v->top, v->hint);
    return h.px;
}
static void globe_check(const UiMetrics *m, const Layout *l, int single, int fps, int *seen) {
    static const char *const keys[] = { NULL, "Esc", "L3", "Esc / L3" };
    UiTitleView v = { .area = { 0, 0, (float)m->fb_w, (float)m->fb_h }, .top = of_screen(l, SCREEN_TOP), .bottom = of_screen(l, SCREEN_BOTTOM) };
    if (single) v.hint = TR(CARD, "Press {A} or Enter");
    float was = fmaxf(ui_dp_px(m, ui_text_dp(13.0f)), 0.30f * m->touch_px), prompt = title_prompt_px(&v);
    static const char *const rate[] = { NULL, "8888.8 FPS", "8888.8 FPS | 888 Hz" };   /* ui_osd_fps_box, frame_rate 60 and 120 */
    if (fps) v.fps = ui_fps_box(m, ui_text_width(rate[fps], ui_slot_px(UI_BOX_TOAST, m, v.area)));
    for (int k = 0; k < 4; k++) {
        const char *name = menu_lang_own_name(menu_lang_get());
        UiTitleGlobe g;
        int ok = ui_title_globe_compute(&g, m, &v, name, keys[k]);
        CHECK(ok);
        if (!ok) {
            fprintf(stderr, "  no globe: %dx%d lang %d single %d scale %.2f touch %.0f\n", m->fb_w, m->fb_h, menu_lang_get(), single, m->scale, m->touch_px);
            continue;
        }
        UiRect window = { m->safe_l, m->safe_t, (float)m->fb_w - m->safe_l - m->safe_r, (float)m->fb_h - m->safe_t - m->safe_b };
        CHECK(rect_inside(g.box, g.hit) && rect_inside(g.hit, window));
        CHECK(rect_inside(g.globe, g.box) && g.px >= 11.0f);
        /* no larger than the prompt's letters, or than 13 dp (on Android also the menu's rows: ui_reach_test R10) */
        CHECK(g.px <= fmaxf(prompt, was) + 0.01f && g.globe.w <= fmaxf(1.15f * 1.2f * was, g.px) + 0.01f);
        if (g.name.w > 0.0f) CHECK(rect_inside(g.name, g.box) && rects_disjoint(g.globe, g.name) && ui_text_width(name, g.px) <= g.name.w + 0.5f);
        else CHECK(v.bottom.w > 0.0f || (fps == 2 && m->fb_w <= 320));   /* alone, where only that stays beside the bottom screen,
                                                                          * or beside the long FPS figure in the smallest windows */
        CHECK(g.hit.w >= m->touch_px && g.hit.h >= m->touch_px);
        if (g.key.w > 0.0f) CHECK(keys[k] && rect_inside(g.key, g.box) && rects_disjoint(g.key, g.name));
        for (int i = 0; i < UI_TITLE_TEXTS; i++) CHECK(rects_disjoint(i < UI_TITLE_PROMPT ? g.box : g.hit, ui_title_text(&v, i)));
        CHECK(rects_disjoint(g.box, v.fps));
        int over = !rects_disjoint(g.hit, v.bottom);
        for (int c = 0; over && c < 4; c++) {   /* then no corner is free for one of this size */
            UiRect r = { c & 1 ? (float)m->fb_w - g.hit.w : 0.0f, c & 2 ? 0.0f : (float)m->fb_h - g.hit.h, g.hit.w, g.hit.h };
            UiRect wide = { r.x - 0.13f * g.px, r.y - 0.13f * g.px, r.w + 0.26f * g.px, r.h + 0.26f * g.px };
            int is_free = rects_disjoint(r, v.bottom) && rects_disjoint(wide, v.fps);
            for (int i = 0; i < UI_TITLE_TEXTS; i++) is_free &= rects_disjoint(wide, ui_title_text(&v, i));
            CHECK(!is_free);
        }
        /* above the copyright line only where no row beside it, the window's or the top screen's, is free for one of this size */
        UiRect line = ui_title_text(&v, UI_TITLE_LINE);
        int above = line.h > 0.0f && g.box.y > v.top.y + 0.5f * v.top.h && g.box.y + g.box.h <= line.y;
        for (int c = 0; above && c < 4; c++) {
            float low = c & 2 ? v.top.y + v.top.h : (float)m->fb_h, gap = 0.13f * g.px;
            UiRect r = { c & 1 ? (float)m->fb_w - g.hit.w : 0.0f, low - g.hit.h, g.hit.w, g.hit.h };
            UiRect wide = { r.x - gap, r.y - gap, r.w + 2.0f * gap, r.h + gap };
            int is_free = r.y >= 0.0f && rects_disjoint(r, v.bottom) && rects_disjoint(wide, v.fps);
            for (int i = 0; i < UI_TITLE_TEXTS; i++) is_free &= rects_disjoint(wide, ui_title_text(&v, i));
            CHECK(!is_free);
        }
        seen[4] += above;
        seen[2] += over, seen[3] += g.name.w <= 0.0f;
        /* the notice, as wide as it gets, in this language */
        char txt[UI_NOTE_BYTES];
        ui_fmt(txt, sizeof txt, TRF(CARD, "Update %s is out - open the menu (Esc / L3) > Support"), "v0.10.29");
        UiSlotBox b;
        ui_slot_box(&b, UI_BOX_NOTICE, m, v.top, ui_text_width(txt, ui_slot_px(UI_BOX_NOTICE, m, v.top)));
        int up = g.box.y < 0.5f * (float)m->fb_h;
        /* (the smallest windows have no room for both in some languages: menu_title_globe waits there until it has gone) */
        if (v.top.w > 0.0f && m->fb_h > 200 && m->fb_w > 400) CHECK(rects_disjoint(g.box, b.box));
        seen[0] += up, seen[1] += keys[k] && g.key.w <= 0.0f;
        if (m->fb_w >= 1280 && m->fb_h >= 720 && m->scale <= 1.5f) {
            float beside = v.bottom.w > 0.0f ? fmaxf(v.bottom.x, (float)m->fb_w - v.bottom.x - v.bottom.w) : (float)m->fb_w;
            CHECK(g.box.y > 0.4f * (float)m->fb_h && ((g.name.w > 0.0f && (!keys[k] || g.key.w > 0.0f)) || beside < 23.0f * ui_text_dp(13.0f) * m->scale));
            if (beside > 31.0f * was) CHECK(g.px >= fminf((k < 3 ? 1.33f : 1.2f) * was, 0.99f * prompt) && g.globe.w > fminf(1.1f * 1.2f * was, g.px));
        }
    }
}
/* its size where there is room, in every language: the name a third larger than the 13 dp it had (17.5 px and more at 1280x720),
 * the globe a little, the key's name there too; and in a window with little room beside the bottom screen as large as fits */
static void test_title_globe_size(void) {
    static const struct { int w, h, single; float least; } W[] = {
        { 1280, 720, 0, 1.33f }, { 1280, 720, 1, 1.33f }, { 1920, 1080, 0, 1.33f }, { 1920, 1080, 1, 1.33f }, { 1024, 768, 1, 1.33f }, { 1024, 768, 0, 1.2f },
    };
    for (size_t w = 0; w < sizeof W / sizeof *W; w++)
        for (int lang = ML_EN; lang < ML_COUNT; lang++) {
            menu_lang_set(lang);
            UiMetrics m;
            ui_compute_metrics(&m, W[w].w, W[w].h, 1.0f, 1.0f, 100, 0, 0, 0, 0, 0, 0);
            LayoutConfig c;
            layout_defaults(&c);
            c.single_screen = W[w].single;
            Layout l;
            layout_compute(&c, W[w].w, W[w].h, &l);
            UiTitleView v = { .area = { 0, 0, (float)m.fb_w, (float)m.fb_h }, .top = of_screen(&l, SCREEN_TOP), .bottom = of_screen(&l, SCREEN_BOTTOM) };
            if (W[w].single) v.hint = TR(CARD, "Press {A} or Enter");
            UiTitleGlobe g;
            const char *name = menu_lang_own_name(lang);
            float was = ui_text_dp(13.0f) * m.scale, icon;
            CHECK(ui_title_globe_compute(&g, &m, &v, name, "Esc") && g.name.w > 0.0f && g.key.w > 0.0f);
            icon = g.globe.w / (1.2f * was);
            int ok = g.px >= W[w].least * was && icon >= 1.10f && icon <= 1.15f && fabsf(g.globe.h - g.globe.w) < 0.01f;
            if (!ok) fprintf(stderr, "  the title's globe at %dx%d, single %d, %s: letters %.1f px, %.2f times 13 dp (%.2f), globe %.2f\n",
                             W[w].w, W[w].h, W[w].single, name, g.px, g.px / was, W[w].least, icon);
            CHECK(ok);
        }
    /* a small PC window with both screens, little room beside the copyright line: with the key above it rather than smaller; but
     * the full size stays beside it, also without the key */
    for (int c = 0; c < 2; c++) {
        menu_lang_set(c ? ML_IT : ML_ES);
        UiMetrics m;
        ui_compute_metrics(&m, 400, 480, 1.0f, 1.0f, 100, 0, 0, 0, 0, 0, 0);
        UiTitleView v = { .area = { 0, 0, 400, 480 }, .top = { 0, 0, 400, 240 }, .bottom = { 40, 240, 320, 240 } };
        UiTitleGlobe g;
        UiRect line = ui_title_text(&v, UI_TITLE_LINE);
        CHECK(ui_title_globe_compute(&g, &m, &v, menu_lang_own_name(menu_lang_get()), c ? "Esc / L3" : "Esc") && g.px > 1.25f * 13.0f);
        CHECK(c ? g.key.w <= 0.0f && g.box.y + g.box.h > line.y : g.key.w > 0.0f && g.box.y + g.box.h <= line.y);
    }
    menu_lang_set(ML_EN);
}
static void test_title_globe(void) {
    static const struct { int w, h; float ds; } W[] = {
        { 320, 200, 1 }, { 320, 240, 1 }, { 320, 400, 1 }, { 400, 240, 1 }, { 400, 480, 1 }, { 800, 960, 1 }, { 640, 400, 1 }, { 640, 480, 1 }, { 800, 480, 1 }, { 1024, 768, 1 },
        { 1280, 720, 1 }, { 1280, 800, 1 }, { 1280, 1440, 1 }, { 1920, 1080, 1 }, { 1920, 1080, 1.5f }, { 3440, 1440, 1 }, { 3840, 2160, 2 },
    };
    static const int scales[] = { 80, 100, 150 };
    int seen[5] = { 0 };
    for (size_t w = 0; w < sizeof W / sizeof *W; w++)
        for (int k = 0; k < 3 * 2 * 2 * 3 * (ML_COUNT - 1); k++) {
            int scale = scales[k % 3], touch = k / 3 % 2, wide = k / 6 % 2, fps = k / 12 % 3;
            menu_lang_set(ML_EN + k / 36);
            UiMetrics m;
            ui_compute_metrics(&m, W[w].w, W[w].h, W[w].ds >= 2 ? W[w].ds : 1.0f, W[w].ds, scale, touch, 0, 0, 0, 0, 0);
            LayoutConfig c;
            layout_defaults(&c);
            c.widescreen = wide;
            layout_set_top_w(wide ? LAYOUT_WIDE_TOP_W : 400);
            Layout l;
            for (int p = 0; p < LAYOUT_PRESET_COUNT; p++)   /* both screens */
                for (int swap = 0; swap < 2; swap++) {
                    c.preset = p, c.swap = swap;
                    layout_compute(&c, W[w].w, W[w].h, &l);
                    globe_check(&m, &l, 0, fps, seen);
                }
            c.preset = LAYOUT_DEFAULT, c.swap = 0, c.single_screen = 1;   /* one screen, the bottom one after Tab */
            for (c.show_bottom = 0; c.show_bottom < 2; c.show_bottom++) {
                layout_compute(&c, W[w].w, W[w].h, &l);
                globe_check(&m, &l, 1, fps, seen);
            }
            for (int s = SCREEN_TOP; s <= SCREEN_BOTTOM; s++) {   /* a window each */
                layout_compute_single(&c, s, W[w].w, W[w].h, &l);
                globe_check(&m, &l, 0, fps, seen);
            }
        }
    layout_set_top_w(400);
    menu_lang_set(ML_EN);
    CHECK(seen[0] > 0 && seen[1] > 0 && seen[2] > 0 && seen[3] > 0 && seen[4] > 0);   /* the narrow windows the rules are for */
}

int main(void) {
    char dir[] = "/tmp/albw_ui_layout_test.XXXXXX";
    if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
    test_font_and_typography();
    test_responsive_breakpoints_and_hit();
    test_layout_ui_config_roundtrip(dir);
    test_reset_prompt_scope_fits();
    test_name_entry_legend_fits();
    test_name_entry_note_fits();
    test_name_entry_legend_compact();
    test_name_entry_note_compact();
    test_name_entry_actions_on_screen();
    test_name_entry_action_labels_fit();
    test_name_entry_latin_no_pad_matches_master();
    test_name_entry_legend_split_balanced();
    test_phone_text_size();
    test_detail_card();
    test_too_long();
    test_value_boxes();
    test_question_buttons();
    test_percent();
    test_slot_boxes();
    test_loss_warning_fits();
    test_state_texts();
    test_build_date();
    test_language_button();
    test_language_picker();
    test_language_row();
    test_title_globe();
    test_title_globe_size();
    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd)) fprintf(stderr, "warning: could not remove %s\n", dir);
    if (g_fail) { fprintf(stderr, "ui_layout_test: %d check(s) failed\n", g_fail); return 1; }
    printf("ui_layout_test: ok (%d-bit)\n", (int)(sizeof(void *) * 8));
    return 0;
}
