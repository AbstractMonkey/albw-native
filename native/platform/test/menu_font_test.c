/* The three font headers tools/gen_menu_font.py makes: every character listed once, its box inside the atlas, apart from
 * the others and with something drawn in it, the packed atlas exactly as large as the header says; and the characters each
 * must have: also every one of every translated text (menu_lang_data.h), Arabic after its shaping (arabic/ui_line.h). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "menu_font.h"
#include "menu_font_ar.h"
#include "menu_font_zh.h"
#include "ui_layout.h"
#include "menu_lang_data.h"   /* after menu_lang.h */

static int g_fail;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; if (g_fail <= 20) { fprintf(stderr, "FAIL %d: ", __LINE__); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } } while (0)
#define LEN(a) ((int)(sizeof(a) / sizeof *(a)))

typedef struct {
    const char *name;
    const UiGlyph *g;
    int n, count, w, h, planes, bytes;
    float em;
    const unsigned char *lz;
    int lz_len, lz_size;
} Font;

static const Font fonts[] = {
    {"menu_font.h", ui_font_glyphs, LEN(ui_font_glyphs), MENU_FONT_GLYPH_COUNT, MENU_FONT_ATLAS_W, MENU_FONT_ATLAS_H, 4,
     MENU_FONT_RAW_BYTES, MENU_FONT_SIZE, ui_font_atlas_lz4, MENU_FONT_LZ4_BYTES, LEN(ui_font_atlas_lz4)},
    {"menu_font_zh.h", ui_font_zh_glyphs, LEN(ui_font_zh_glyphs), MENU_FONT_ZH_GLYPH_COUNT, MENU_FONT_ZH_ATLAS_W,
     MENU_FONT_ZH_ATLAS_H, 1, MENU_FONT_ZH_PLANE_BYTES, MENU_FONT_ZH_SIZE, ui_font_zh_atlas_lz4, MENU_FONT_ZH_LZ4_BYTES,
     LEN(ui_font_zh_atlas_lz4)},
    {"menu_font_ar.h", ui_font_ar_glyphs, LEN(ui_font_ar_glyphs), MENU_FONT_AR_GLYPH_COUNT, MENU_FONT_AR_ATLAS_W,
     MENU_FONT_AR_ATLAS_H, 1, MENU_FONT_AR_PLANE_BYTES, MENU_FONT_AR_SIZE, ui_font_ar_atlas_lz4, MENU_FONT_AR_LZ4_BYTES,
     LEN(ui_font_ar_atlas_lz4)},
};

static int has(const Font *f, uint32_t cp) {
    for (int i = 0; i < f->n; i++)
        if (f->g[i].cp == cp) return 1;
    return 0;
}

static void must_have(const Font *f, const char *s) {
    while (*s) {
        uint32_t cp = ui_utf8_next(&s);
        CHECK(has(f, cp), "%s: no U+%04X", f->name, (unsigned)cp);
    }
}

static int whole(float v) { return fabsf(v - roundf(v)) < 1e-2f; }

static void check(const Font *f) {
    CHECK(f->n == f->count && f->lz_len == f->lz_size && f->bytes == f->w * f->h * f->planes, "%s: a wrong #define", f->name);
    uint8_t *a = malloc((size_t)f->bytes + 1);
    if (!a) exit(1);
    CHECK(ui_lz4_decode_block(f->lz, f->lz_len, a, f->bytes - 1) == 0 && ui_lz4_decode_block(f->lz, f->lz_len, a, f->bytes + 1) == 0,
          "%s: unpacks to another size", f->name);
    CHECK(ui_lz4_decode_block(f->lz, f->lz_len, a, f->bytes) == 1, "%s: does not unpack to %d bytes", f->name, f->bytes);
    for (int i = 0; i < f->n; i++) {
        const UiGlyph *g = &f->g[i];
        unsigned cp = (unsigned)g->cp;
        CHECK(i == 0 || f->g[i - 1].cp < g->cp, "%s: U+%04X is not in order, or there twice", f->name, cp);
        CHECK(g->adv > 0.0f && g->adv < 2.0f, "%s: U+%04X is %f wide", f->name, cp, (double)g->adv);
        if (cp == 0x20 || cp == 0xA0) {
            CHECK(g->ar == 0.0f && g->ab == 0.0f, "%s: a space with a box", f->name);
            continue;
        }
        /* msdf-atlas-gen's boxes run from the middle of a texel to the middle of another, the Arabic ones along edges */
        float x0 = g->al * (float)f->w, y0 = g->at * (float)f->h, x1 = g->ar * (float)f->w, y1 = g->ab * (float)f->h;
        CHECK(x0 >= 0.0f && y0 >= 0.0f && x1 <= (float)f->w && y1 <= (float)f->h && x1 > x0 && y1 > y0,
              "%s: the box of U+%04X is not inside the atlas", f->name, cp);
        CHECK(whole(x0 * 2.0f) && whole(y0 * 2.0f) && whole(x1 * 2.0f) && whole(y1 * 2.0f), "%s: U+%04X between texels", f->name, cp);
        CHECK(fabsf((g->pr - g->pl) * f->em - (x1 - x0)) < 1.0f && fabsf((g->pb - g->pt) * f->em - (y1 - y0)) < 1.0f,
              "%s: U+%04X is drawn at another size than it is in the atlas", f->name, cp);
        int ink = 0;
        for (int y = (int)y0; y < (int)y1; y++)
            for (int x = (int)x0; x < (int)x1; x++) ink += a[y * f->w + x] > 128;
        CHECK(ink > 0, "%s: U+%04X is empty", f->name, cp);
        for (int k = 0; k < i; k++) {
            const UiGlyph *o = &f->g[k];
            CHECK(o->ar <= o->al || g->al >= o->ar || o->al >= g->ar || g->at >= o->ab || o->at >= g->ab,
                  "%s: U+%04X over U+%04X", f->name, cp, (unsigned)o->cp);
        }
    }
    free(a);
}

/* what a text is drawn with: no character falls back to '?' */
static void drawn(int lang, const char *text) {
    uint16_t v[1024];
    for (const char *s = text; *s; s += *s == '\n') {
        int n = ui_text_visual(s, -1, v, LEN(v)), atlas;
        CHECK(n < 512, "%s: a line longer than ui_text_visual takes: \"%s\"", menu_lang_key(lang), text);
        for (int i = 0; i < n; i++)
            CHECK(ui_glyph(v[i], &atlas)->cp == v[i], "%s: no U+%04X, in \"%s\"", menu_lang_key(lang), (unsigned)v[i], text);
        while (*s && *s != '\n') {
            uint32_t cp = ui_utf8_next(&s);
            if (!n) CHECK(ui_glyph(cp, &atlas)->cp == cp, "%s: no U+%04X, in \"%s\"", menu_lang_key(lang), (unsigned)cp, text);
        }
    }
}

static void translations(void) {
    static const char *const own[] = {"English", "Français", "Deutsch", "Italiano", "Español", "العربية", "Português (Brasil)", "简体中文"};
    for (int l = ML_FR; l < ML_COUNT; l++) {
        menu_lang_set(l);
        ui_text_set_rtl(l == ML_AR);
        for (int i = 0; i < MENU_LANG_TEXTS; i++) {
            uint32_t at = menu_lang_text_at[l][i];
            CHECK(at, "%s: not translated: \"%s\"", menu_lang_key(l), menu_lang_keys + menu_lang_key_at[i]);
            drawn(l, menu_lang_text + at);
        }
        for (int i = 0; i < LEN(own); i++) drawn(l, own[i]);   /* the language picker */
    }
    menu_lang_set(ML_EN);
    ui_text_set_rtl(0);
}

int main(void) {
    const Font *la = &fonts[0], *zh = &fonts[1], *ar = &fonts[2];
    for (int i = 0; i < LEN(fonts); i++) check(&fonts[i]);
    /* text looks a character up in Inter first: a second one elsewhere would never be drawn */
    for (int i = 0; i < zh->n; i++)
        CHECK(!has(la, zh->g[i].cp) && !has(ar, zh->g[i].cp), "U+%04X is in two atlases", (unsigned)zh->g[i].cp);
    for (int i = 0; i < ar->n; i++) CHECK(!has(la, ar->g[i].cp), "U+%04X is in two atlases", (unsigned)ar->g[i].cp);

    CHECK(LEN(ui_font_kerns) == MENU_FONT_KERN_COUNT, "%d kerning pairs", LEN(ui_font_kerns));
    for (int i = 0; i < LEN(ui_font_kerns); i++) {
        uint32_t p = ui_font_kerns[i].pair;
        CHECK((i == 0 || ui_font_kerns[i - 1].pair < p) && has(la, p >> 16) && has(la, p & 0xFFFFu), "kerning pair %08X", (unsigned)p);
    }

    for (uint32_t cp = 0x20; cp < 0x7F; cp++) CHECK(has(la, cp), "menu_font.h: no U+%04X", (unsigned)cp);
    must_have(la, "ÀÂÆÇÉÈÊËÎÏÔŒÙÛÜŸàâæçéèêëîïôœùûüÿ«»\u00a0°");   /* French */
    must_have(la, "ÄÖÜẞäöüß„“‚‘");                                 /* German */
    must_have(la, "ÀÈÉÌÒÙàèéìòù“”ªº");                             /* Italian */
    must_have(la, "ÁÉÍÑÓÚÜáéíñóúü¿¡«»ªº€");                       /* Spanish */
    must_have(la, "ÁÂÃÀÇÉÊÍÓÔÕÚáâãàçéêíóôõú“”");                 /* Portuguese */
    must_have(la, "–—’…•·×←↑→↓▶◀◆✓‹›");
    must_have(zh, "简体中文，。、：；！？（）");   /* the language picker's entry, STYLE-GUIDE.md's marks */
    must_have(ar, "،؛؟");
    for (uint32_t cp = 0xFE80; cp <= 0xFEFC; cp++) CHECK(has(ar, cp), "menu_font_ar.h: no U+%04X", (unsigned)cp);

    translations();

    if (g_fail) { fprintf(stderr, "menu_font_test: %d check(s) failed\n", g_fail); return 1; }
    printf("menu_font_test: ok (%d, %d and %d characters; %d-bit)\n", la->n, zh->n, ar->n, (int)(sizeof(void *) * 8));
    return 0;
}
