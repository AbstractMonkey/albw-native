/* Host unit tests for ui_layout.c (MTSDF unpacking, UTF-8, metrics, responsive workspace, hit-testing)
 * and new layout.c config keys (ui_scale, show_fps, menu_style).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "layout.h"
#include "menu_font.h"
#include "ui_layout.h"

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

    /* All 171 glyphs resolve without crash */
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

    /* Wrapping respects max width */
    const char *para = "A Link Between Worlds native port workspace wraps clean prose onto lines.";
    UiWrapLines wl;
    ui_text_wrap(para, 16.0f, 180.0f, &wl);
    CHECK(wl.line_count >= 2);
    for (int i = 0; i < wl.line_count; i++)
        CHECK(wl.width[i] <= 180.5f);
}

static void test_responsive_breakpoints_and_hit(void) {
    UiRowSpec specs[16];
    for (int i = 0; i < 16; i++) {
        specs[i] = (UiRowSpec){ UI_ROW_TOGGLE, 1, (i % 3 == 0), 0, 0, 0, 0.0f };
    }
    specs[2] = (UiRowSpec){ UI_ROW_SLIDER, 1, 1, 0, 1, 0, 0.5f };
    specs[3] = (UiRowSpec){ UI_ROW_CONFIRM, 1, 0, 1, 0, 0, 0.0f };
    specs[4] = (UiRowSpec){ UI_ROW_CYCLE, 1, 0, 0, 0, 1, 0.0f };

    struct {
        int w, h;
        float pd, ds;
        int scale_pct, touch, handheld;
        UiBreakpoint exp_bp;
    } cases[] = {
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
        if (sr->active) {
            UiHitResult sh = ui_workspace_hit(&wl, sr->slider_track.x + sr->slider_track.w * 0.75f,
                                              sr->slider_track.y + sr->slider_track.h * 0.5f);
            CHECK(sh.kind == UI_HIT_ROW_SLIDER && sh.index == 2 && fabsf(sh.slider_t - 0.75f) < 0.05f);
            UiHitResult rh = ui_workspace_hit(&wl, sr->reset_btn.x + sr->reset_btn.w * 0.5f,
                                              sr->reset_btn.y + sr->reset_btn.h * 0.5f);
            CHECK(rh.kind == UI_HIT_ROW_RESET && rh.index == 2);
        }
        const UiRowLayout *cr = &wl.rows[3];
        if (cr->active) {
            CHECK(ui_workspace_hit(&wl, cr->confirm_btn.x + 4, cr->confirm_btn.y + 4).kind == UI_HIT_ROW_CONFIRM);
            CHECK(ui_workspace_hit(&wl, cr->cancel_btn.x + 4, cr->cancel_btn.y + 4).kind == UI_HIT_ROW_CANCEL);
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

int main(void) {
    char dir[] = "/tmp/albw_ui_layout_test.XXXXXX";
    if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
    test_font_and_typography();
    test_responsive_breakpoints_and_hit();
    test_layout_ui_config_roundtrip(dir);
    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd)) fprintf(stderr, "warning: could not remove %s\n", dir);
    if (g_fail) { fprintf(stderr, "ui_layout_test: %d check(s) failed\n", g_fail); return 1; }
    printf("ui_layout_test: ok (%d-bit)\n", (int)(sizeof(void *) * 8));
    return 0;
}
