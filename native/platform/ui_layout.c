/* Pure-C implementation of adaptive UI layout, MTSDF atlas unpacking, and hit-testing. */
#include "ui_layout.h"
#include "menu_font.h"
#include "menu_font_zh.h"   /* Chinese */
#include "menu_font_ar.h"   /* the Arabic letters' joined forms */
#include "menu_lang.c"      /* the menu's translations: whoever builds this file has them */
#include "../runtime/savestate.h"   /* SS_NOTE_* */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(__GNUC__) || defined(__clang__)
#define UI_NOINLINE __attribute__((noinline))
#else
#define UI_NOINLINE
#endif

static inline float ui_minf(float a, float b) { return a < b ? a : b; }
static inline float ui_maxf(float a, float b) { return a > b ? a : b; }
static inline float ui_clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}
static inline int ui_maxi(int a, int b) { return a > b ? a : b; }

static int ui_in_rect(UiRect r, float x, float y) {
    return r.w > 0.0f && r.h > 0.0f &&
           x >= r.x && x < r.x + r.w &&
           y >= r.y && y < r.y + r.h;
}

UI_NOINLINE int ui_lz4_decode_block(const uint8_t *src, int slen, uint8_t *dst, int dst_len) {
    if (!src || !dst || slen < 0 || dst_len < 0) return 0;
    if (dst_len == 0) return slen == 0;
    if (slen == 0) return 0;

    int sp = 0;
    int dp = 0;

    while (sp < slen) {
        unsigned tok = src[sp++];
        int lit_len = (int)(tok >> 4);
        if (lit_len == 15) {
            while (1) {
                if (sp >= slen) return 0;
                unsigned b = src[sp++];
                if ((int)b > dst_len - dp - lit_len) return 0;
                lit_len += (int)b;
                if (b != 255u) break;
            }
        }
        if (lit_len > slen - sp || lit_len > dst_len - dp) return 0;
        if (lit_len > 0) {
            memcpy(dst + dp, src + sp, (size_t)lit_len);
            sp += lit_len;
            dp += lit_len;
        }
        if (sp == slen)
            return (dp == dst_len && (tok & 0x0Fu) == 0u) ? 1 : 0;
        if (dp == dst_len) return 0;

        if (slen - sp < 2) return 0;
        int off = (int)src[sp] | ((int)src[sp + 1] << 8);
        sp += 2;
        if (off <= 0 || off > dp) return 0;

        int ml = (int)(tok & 0x0Fu) + 4;
        if ((tok & 0x0Fu) == 15u) {
            while (1) {
                if (sp >= slen) return 0;
                unsigned b = src[sp++];
                if ((int)b > dst_len - dp - ml) return 0;
                ml += (int)b;
                if (b != 255u) break;
            }
        }
        if (ml > dst_len - dp) return 0;
        for (int k = 0; k < ml; k++) {
            dst[dp] = dst[dp - off];
            dp++;
        }
        if (dp == dst_len && sp < slen) return 0;
    }

    return 0;
}

UI_NOINLINE int ui_font_decompress_rgba(uint8_t *dst_rgba, int dst_bytes) {
    const int expected = MENU_FONT_RAW_BYTES;
    if (!dst_rgba || dst_bytes < expected) return 0;

    uint8_t *planar = (uint8_t *)malloc((size_t)expected);
    if (!planar) return 0;

    if (!ui_lz4_decode_block(ui_font_atlas_lz4, MENU_FONT_LZ4_BYTES, planar, expected)) {
        free(planar);
        return 0;
    }

    const int npx = MENU_FONT_ATLAS_W * MENU_FONT_ATLAS_H;
    const uint8_t *pr = planar;
    const uint8_t *pg = planar + npx;
    const uint8_t *pb = planar + npx * 2;
    const uint8_t *pa = planar + npx * 3;
    for (int i = 0; i < npx; i++) {
        dst_rgba[i * 4 + 0] = pr[i];
        dst_rgba[i * 4 + 1] = pg[i];
        dst_rgba[i * 4 + 2] = pb[i];
        dst_rgba[i * 4 + 3] = pa[i];
    }
    free(planar);
    return 1;
}

UI_NOINLINE uint32_t ui_utf8_next_n(const char **p, const char *end) {
    const unsigned char *s = p ? (const unsigned char *)*p : NULL;
    if (!s || (end && (const char *)s >= end) || !*s) return 0u;
    size_t rem = end ? (size_t)(end - (const char *)s) : 4u;
    unsigned char b0 = s[0];
    if (b0 < 0x80u) {
        *p = (const char *)(s + 1);
        return (uint32_t)b0;
    }
    if ((b0 & 0xE0u) == 0xC0u && rem >= 2u && (s[1] & 0xC0u) == 0x80u) {
        uint32_t cp = ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(s[1] & 0x3Fu);
        *p = (const char *)(s + 2);
        return cp >= 0x80u ? cp : 0x3Fu;
    }
    if ((b0 & 0xF0u) == 0xE0u && rem >= 3u && (s[1] & 0xC0u) == 0x80u && (s[2] & 0xC0u) == 0x80u) {
        uint32_t cp = ((uint32_t)(b0 & 0x0Fu) << 12) |
                      ((uint32_t)(s[1] & 0x3Fu) << 6) |
                      (uint32_t)(s[2] & 0x3Fu);
        *p = (const char *)(s + 3);
        return (cp >= 0x800u && !(cp >= 0xD800u && cp <= 0xDFFFu)) ? cp : 0x3Fu;
    }
    if ((b0 & 0xF8u) == 0xF0u && rem >= 4u && (s[1] & 0xC0u) == 0x80u &&
        (s[2] & 0xC0u) == 0x80u && (s[3] & 0xC0u) == 0x80u) {
        uint32_t cp = ((uint32_t)(b0 & 0x07u) << 18) |
                      ((uint32_t)(s[1] & 0x3Fu) << 12) |
                      ((uint32_t)(s[2] & 0x3Fu) << 6) |
                      (uint32_t)(s[3] & 0x3Fu);
        *p = (const char *)(s + 4);
        return (cp >= 0x10000u && cp <= 0x10FFFFu) ? cp : 0x3Fu;
    }
    *p = (const char *)(s + 1);
    return 0x3Fu;
}

uint32_t ui_utf8_next(const char **p) {
    return ui_utf8_next_n(p, NULL);
}

const UiGlyph *ui_font_glyph(uint32_t cp) {
    /* O(1) direct index for standard ASCII space..tilde */
    if (cp >= 0x20u && cp <= 0x7Eu) {
        const UiGlyph *g = &ui_font_glyphs[cp - 0x20u];
        if (g->cp == cp) return g;
    }
    int lo = 0;
    int hi = MENU_FONT_GLYPH_COUNT - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        uint32_t mcp = ui_font_glyphs[mid].cp;
        if (mcp == cp) return &ui_font_glyphs[mid];
        if (mcp < cp) lo = mid + 1;
        else hi = mid - 1;
    }
    /* Fallback to '?' (0x3F), which always sits at ASCII offset 0x1F */
    return &ui_font_glyphs['?' - 0x20];
}

float ui_font_kern(uint32_t prev_cp, uint32_t cp) {
    if (!prev_cp || !cp || prev_cp > 0xFFFFu || cp > 0xFFFFu) return 0.0f;
    uint32_t key = (prev_cp << 16) | cp;
    int lo = 0;
    int hi = MENU_FONT_KERN_COUNT - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        uint32_t mk = ui_font_kerns[mid].pair;
        if (mk == key) return ui_font_kerns[mid].kern;
        if (mk < key) lo = mid + 1;
        else hi = mid - 1;
    }
    return 0.0f;
}

float ui_font_cap_height_em(void)  { return MENU_FONT_CAP_HEIGHT; }
float ui_font_line_height_em(void) { return MENU_FONT_LINE_HEIGHT; }
float ui_font_tab_adv_em(void)     { return MENU_FONT_TAB_ADV; }

static const UiGlyph *ui_find_glyph(const UiGlyph *g, int n, uint32_t cp) {
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        if (g[mid].cp == cp) return &g[mid];
        if (g[mid].cp < cp) lo = mid + 1;
        else hi = mid - 1;
    }
    return NULL;
}

const UiGlyph *ui_font_ar_glyph(uint32_t cp) { return ui_find_glyph(ui_font_ar_glyphs, MENU_FONT_AR_GLYPH_COUNT, cp); }

void ui_atlas_info(int atlas, UiAtlasInfo *a) {
    if (atlas == UI_ATLAS_ZH)
        *a = (UiAtlasInfo){ MENU_FONT_ZH_ATLAS_W, MENU_FONT_ZH_ATLAS_H, MENU_FONT_ZH_PX_RANGE, MENU_FONT_ZH_SIZE };
    else if (atlas == UI_ATLAS_AR)
        *a = (UiAtlasInfo){ MENU_FONT_AR_ATLAS_W, MENU_FONT_AR_ATLAS_H, MENU_FONT_AR_PX_RANGE, MENU_FONT_AR_SIZE };
    else *a = (UiAtlasInfo){ MENU_FONT_ATLAS_W, MENU_FONT_ATLAS_H, MENU_FONT_PX_RANGE, MENU_FONT_SIZE };
}

int ui_atlas_unpack(int atlas, uint8_t *plane, int bytes) {
    if (atlas == UI_ATLAS_ZH && bytes == MENU_FONT_ZH_PLANE_BYTES)
        return ui_lz4_decode_block(ui_font_zh_atlas_lz4, MENU_FONT_ZH_LZ4_BYTES, plane, bytes);
    if (atlas == UI_ATLAS_AR && bytes == MENU_FONT_AR_PLANE_BYTES)
        return ui_lz4_decode_block(ui_font_ar_atlas_lz4, MENU_FONT_AR_LZ4_BYTES, plane, bytes);
    return 0;
}

int (*ui_atlas_ready)(int atlas);

const UiGlyph *ui_glyph(uint32_t cp, int *atlas) {
    const UiGlyph *g = ui_font_glyph(cp), *other;
    *atlas = UI_ATLAS_INTER;
    if (g->cp == cp) return g;
    if ((other = ui_find_glyph(ui_font_zh_glyphs, MENU_FONT_ZH_GLYPH_COUNT, cp)) != NULL) *atlas = UI_ATLAS_ZH;
    else if ((other = ui_font_ar_glyph(cp)) != NULL) *atlas = UI_ATLAS_AR;
    if (other && (!ui_atlas_ready || ui_atlas_ready(*atlas))) return other;
    *atlas = UI_ATLAS_INTER;
    return g;   /* '?' */
}

/* ---- lines that are not drawn from left to right as they are typed (SPEC-menu-language 5.4) */

/* arabic/hooks.cpp, ui_line.h: a line of text as the glyphs to draw (shaped, visual order). Builds without them show the
 * text as it is. */
__attribute__((weak)) int rtl_ui_line(const uint16_t *s, int n, int para, int runs, uint16_t *out, int cap, int *rtl) {
    int k = 0;
    (void)para; (void)runs;
    for (; s && out && k < n && k < cap; k++) out[k] = s[k];
    if (rtl) *rtl = 0;
    return k;
}
__attribute__((weak)) int rtl_visual_line(const uint16_t *s, int n, uint16_t *out, int cap, int *rtl) {
    return rtl_ui_line(s, n, -1, 0, out, cap, rtl);
}

static int g_ui_rtl;
void ui_text_set_rtl(int on) { g_ui_rtl = on != 0; }
int ui_text_rtl(void) { return g_ui_rtl; }

/* a right-to-left letter in s, before the line's end */
static int ui_has_rtl(const char *s, const char *end) {
    for (const unsigned char *p = (const unsigned char *)s; (!end || (const char *)p < end) && *p && *p != '\n' && *p != '\r'; p++)
        if ((*p >= 0xD6u && *p <= 0xDFu) || *p == 0xE0u || (*p == 0xEFu && (!end || (const char *)p + 1 < end) && p[1] >= 0xACu && p[1] <= 0xBBu))
            return 1;
    return 0;
}

const char *ui_name(char *buf, size_t n, const char *name) {
    if (menu_lang_get() != ML_AR || g_menu_lang_english || n < 8 || !*name || ui_has_rtl(name, NULL)) return name;
    snprintf(buf, n - 3, "\xe2\x81\xa6%s", name);   /* U+2066 */
    ui_utf8_trim(buf);
    strcat(buf, "\xe2\x81\xa9");   /* U+2069 */
    return buf;
}

/* ui_text_visual, with "…" behind s when it is cut; name: s begins inside a name (UI_NAME) */
static int ui_visual(const char *s, int max_bytes, int cut, int name, uint16_t *v, int cap) {
    if (!s || max_bytes == 0) return 0;
    const char *end = max_bytes > 0 ? s + max_bytes : NULL;
    if (!*s || (!g_ui_rtl && !ui_has_rtl(s, end))) return 0;
    uint16_t line[UI_LINE_UNITS];
    int n = 0;
    if (name) line[n++] = 0x2066u;
    for (uint32_t cp; n < UI_LINE_UNITS - 2 && (cp = ui_utf8_next_n(&s, end)) && cp != '\n' && cp != '\r';) {
        line[n++] = (uint16_t)(cp <= 0xFFFFu ? cp : 0xFFFDu);
        if (cp == 0x2066u || cp == 0x2069u) name = cp == 0x2066u;
    }
    if (cut && name) line[n++] = 0x2069u;   /* the cut sign is not the name's */
    if (cut) line[n++] = 0x2026u;
    return rtl_ui_line(line, n, g_ui_rtl ? 1 : -1, g_ui_rtl, v, cap, NULL);
}

int ui_text_visual(const char *s, int max_bytes, uint16_t *v, int cap) { return ui_visual(s, max_bytes, 0, 0, v, cap); }

float ui_text_u16_width(const uint16_t *v, int n, float px) {
    float w = 0.0f;
    uint32_t prev = 0u;
    for (int i = 0; i < n; i++) {
        int atlas;
        const UiGlyph *g = ui_glyph(v[i], &atlas);
        if (!atlas) w += ui_font_kern(prev, v[i]) * px;
        w += g->adv * px;
        prev = atlas ? 0u : v[i];
    }
    return w;
}

float ui_text_width_n(const char *s, int max_bytes, float px) {
    if (!s || max_bytes == 0 || px <= 0.0f) return 0.0f;
    uint16_t v[UI_LINE_UNITS];
    int n = ui_text_visual(s, max_bytes, v, UI_LINE_UNITS);
    if (n) return ui_text_u16_width(v, n, px);
    const char *end = max_bytes > 0 ? s + max_bytes : NULL;
    const char *p = s;
    float x = 0.0f;
    uint32_t prev = 0u;
    while ((!end || p < end) && *p) {
        uint32_t cp = ui_utf8_next_n(&p, end);
        if (cp == '\n' || cp == '\r') break;
        int atlas;
        x += ui_font_kern(prev, cp) * px;
        x += ui_glyph(cp, &atlas)->adv * px;
        prev = atlas ? 0u : cp;
    }
    return x;
}

float ui_text_width(const char *s, float px) {
    return ui_text_width_n(s, -1, px);
}

#define UI_CUT "\xe2\x80\xa6"   /* the sign at the end of a cut text */

/* the width of the first `bytes` of s with the cut sign behind them */
static float ui_cut_width(const char *s, int bytes, float px) {
    uint16_t v[UI_LINE_UNITS];
    int n = ui_visual(s, bytes, 1, 0, v, UI_LINE_UNITS);
    return n ? ui_text_u16_width(v, n, px) : ui_text_width_n(s, bytes, px) + ui_text_width(UI_CUT, px);
}

/* the longest start of s (n bytes, a line that ui_text_visual orders) in whole letters that is no wider than max_w, with
 * the cut sign when cut. A letter's width depends on its neighbours: every try is shaped and measured as a whole. */
static int ui_longest_start(const char *s, int n, float px, float max_w, int cut) {
    int at[UI_LINE_UNITS], letters = 0;   /* where the first 0, 1, 2 ... letters end */
    const char *p = s, *end = s + n;
    at[0] = 0;
    while (letters < UI_LINE_UNITS - 1 && p < end && ui_utf8_next_n(&p, end)) at[++letters] = (int)(p - s);
    int lo = 0, hi = letters + 1;   /* lo letters fit, hi do not */
    while (hi - lo > 1) {
        int mid = lo + (hi - lo) / 2;
        float w = cut ? ui_cut_width(s, at[mid], px) : ui_text_width_n(s, at[mid], px);
        if (w <= max_w) lo = mid;
        else hi = mid;
    }
    /* the next letter can make the last one narrower ("خانة فا" fits where "خانة ف" does not): two letters further at most,
     * in every text of the menu */
    for (int i = lo + 1, last = lo + 4; i <= last && i <= letters; i++)
        if ((cut ? ui_cut_width(s, at[i], px) : ui_text_width_n(s, at[i], px)) <= max_w) lo = i;
    return at[lo];
}

UI_NOINLINE void ui_text_fit(const char *s, float px, float max_w, UiTextFit *f) {
    f->bytes = (int)strlen(s);
    f->cut = 0;
    f->width = ui_text_width(s, px);
    if (f->width <= max_w + 0.01f) return;   /* a pill as wide as its text, less its padding again: rounded */
    f->cut = 1;
    if (g_ui_rtl || ui_has_rtl(s, NULL)) {
        f->bytes = ui_longest_start(s, (int)strcspn(s, "\r\n"), px, max_w, 1);
        /* a path cut at "~/save-" would be drawn as "…-~/save": no loose sign before the cut */
        int n = f->bytes;
        while (n && strchr(" -_.,:;/(|~", s[n - 1])) n--;
        if (n) f->bytes = n;
        f->width = ui_cut_width(s, f->bytes, px);
        return;
    }
    float sign = ui_text_width(UI_CUT, px), room = ui_maxf(0.0f, max_w - sign), x = 0.0f;
    const char *p = s, *fit = s;
    uint32_t prev = 0u;
    while (*p) {
        int atlas;
        uint32_t cp = ui_utf8_next(&p);
        float adv = ui_font_kern(prev, cp) * px + ui_glyph(cp, &atlas)->adv * px;
        if (x + adv > room) break;
        x += adv;
        fit = p;
        prev = atlas ? 0u : cp;
    }
    f->bytes = (int)(fit - s);
    f->width = x + sign;
}

int ui_text_fit_visual(const char *s, const UiTextFit *f, uint16_t *v, int cap) {
    return ui_visual(s, f->bytes, f->cut, 0, v, cap);
}

float ui_text_place(UiRect r, int align, float pad, float px, const char *s, UiTextFit *f) {
    ui_text_fit(s, px, align ? r.w - pad * 2.0f : r.w, f);
    if (!align) {
        if (f->cut && !f->bytes) {   /* not even one letter: whole, over the edge (a key of the name box, tiny window) */
            f->bytes = (int)strlen(s);
            f->cut = 0;
            f->width = ui_text_width(s, px);
        }
        return r.x + (r.w - f->width) * 0.5f;
    }
    return (align < 0) != g_ui_rtl ? r.x + pad : r.x + r.w - pad - f->width;
}

UI_NOINLINE int ui_fit_line(const char *const *s, int n, float px, float min_px, float max_w, float *fit_px) {
    *fit_px = px;
    if (n <= 0) return 0;
    for (int i = 0; i < n - 1; i++)
        if (ui_text_width(s[i], px) <= max_w) return i;
    float w = ui_text_width(s[n - 1], px);
    if (w > max_w && w > 0.0f)   /* width scales with the size: just under it, for float rounding */
        *fit_px = ui_maxf(px * (max_w / w) * 0.995f, ui_minf(min_px, px));
    return n - 1;
}

UI_NOINLINE int ui_warn_lines(char out[2][UI_LEGEND_BYTES], const char *warn, const char *keys, float px, float max_w,
                              float max_h, float *fit_px) {
    const float min_px = ui_minf(9.0f, px);
    int lines = 1;
    out[1][0] = 0;
    ui_fmt(out[0], UI_LEGEND_BYTES, keys[0] ? "%s   |   %s" : "%s%s", warn, keys);
    *fit_px = ui_minf(px, px * max_w * 0.995f / ui_maxf(ui_text_width(out[0], px), 1.0f));
    if (*fit_px >= px || !keys[0]) {
        *fit_px = ui_maxf(*fit_px, min_px);
        return 1;
    }
    float w = ui_maxf(ui_text_width(warn, px), ui_text_width(keys, px));   /* one below the other */
    float two = ui_minf(ui_minf(px, px * max_w * 0.995f / w), max_h * 0.5f / ui_font_line_height_em());
    if (two > *fit_px) *fit_px = two, lines = 2;
    if (*fit_px < min_px) {
        lines = 1;
        *fit_px = ui_maxf(min_px, ui_minf(px, px * max_w * 0.995f / ui_text_width(warn, px)));
    } else if (lines == 1) return 1;
    else ui_fmt(out[1], UI_LEGEND_BYTES, "%s", keys);
    ui_fmt(out[0], UI_LEGEND_BYTES, "%s", warn);
    return lines;
}

void ui_percent(char *buf, size_t n, int percent) {
    /* TR: a number and the percent sign, e.g. of a volume */
    ui_fmt(buf, n, TRF(VALUE, "%d%%"), percent);
}

void ui_state_date(char *buf, size_t n, int64_t when, int older, int form) {
    char date[UI_VALUE_BYTES];
    struct tm tm;
    time_t w = (time_t)when;
    if (form >= 2) older = 0;
    if (localtime_r(&w, &tm) == NULL)   /* a time the C library cannot map */
        /* TR: when a save state was made */
        ui_fmt(date, sizeof date, "%s", TR(VALUE, "unknown date"));
    else if (form) ui_fmt(date, sizeof date, "%02d-%02d %02d:%02d", tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
    else
        ui_fmt(date, sizeof date, "%04d-%02d-%02d %02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
    if (older)
        /* TR: a save state made by another version of this program, which can be an older or a newer one; %s is its date,
         * e.g. "2026-12-22 14:05" */
        ui_fmt(buf, n, TRF(VALUE, "%s (other build)"), date);
    else ui_fmt(buf, n, "%s", date);
}

void ui_build_date(char *buf, size_t n, const char *date) {
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char mon[4] = "";
    int day = 0, year = 0;
    const char *m = sscanf(date, "%3s %d %d", mon, &day, &year) == 3 ? strstr(months, mon) : NULL;
    if (m) ui_fmt(buf, n, "%04d-%02d-%02d", year, (int)(m - months) / 3 + 1, day);
    else ui_fmt(buf, n, "%s", date);
}

int ui_state_note(char *buf, size_t n, int kind, int slot, const char *why) {
    if (n) buf[0] = 0;
    switch (kind) {
    case SS_NOTE_SAVED:
        /* TR: a save state was made; %d is its slot, %s its size, e.g. "95 MB" */
        ui_fmt(buf, n, TRF(TOAST, "Saved state %d (%s)"), slot + 1, why);
        return 1;
    case SS_NOTE_SAVED_RUN:
        /* TR: a save state was made, but it can be loaded only until the game is closed; say that first, because the end can
         * be cut off. %d is its slot, %s its size, e.g. "95 MB" */
        ui_fmt(buf, n, TRF(TOAST, "This run only: state %d saved (%s)"), slot + 1, why);
        return 1;
    case SS_NOTE_LOADED:
        ui_fmt(buf, n, TRF(TOAST, "Loaded state %d"), slot + 1);
        return 1;
    case SS_NOTE_SAVE_FAILED:
        /* TR: a save state could not be made; %d is its slot, %s the reason in English, e.g. "cannot write state" */
        ui_fmt(buf, n, TRF(TOAST, "Save state %d failed: %s"), slot + 1, UI_NAME(why));
        return 2;
    case SS_NOTE_SAVE_REFUSED:
        /* TR: no save state can be made until the game is started again; %d is the slot, %s the reason in English, e.g.
         * "range table overflow (1 dropped, limit 256)" */
        ui_fmt(buf, n, TRF(TOAST, "Cannot save state %d: %s"), slot + 1, UI_NAME(why));
        return 2;
    case SS_NOTE_LOAD_EMPTY:
        /* TR: %d is the save-state slot, which holds nothing */
        ui_fmt(buf, n, TRF(TOAST, "Cannot load state %d: empty"), slot + 1);
        return 2;
    case SS_NOTE_LOAD_FAILED:
        /* TR: %d is the save-state slot, %s the reason in English, e.g. "damaged state (renderer)" */
        ui_fmt(buf, n, TRF(TOAST, "Cannot load state %d: %s"), slot + 1, UI_NAME(why));
        return 2;
    case SS_NOTE_SAVE_NOT_NOW:
        /* TR: a save state cannot be made at this moment, a little later it can; %d is its slot, %s the reason in English,
         * e.g. "thread 3 is busy: file" */
        ui_fmt(buf, n, TRF(TOAST, "Cannot save state %d now: %s"), slot + 1, UI_NAME(why));
        return 2;
    case SS_NOTE_LOAD_NOT_NOW:
        /* TR: a save state cannot be loaded at this moment, a little later it can; %d is its slot, %s the reason in
         * English, e.g. "thread 3 is busy: file" */
        ui_fmt(buf, n, TRF(TOAST, "Cannot load state %d now: %s"), slot + 1, UI_NAME(why));
        return 2;
    case SS_NOTE_UNAVAILABLE:
        /* TR: %s is the reason in English, e.g. "out of memory" */
        ui_fmt(buf, n, TRF(TOAST, "Save states unavailable: %s"), UI_NAME(why));
        return 2;
    }
    return 0;
}

/* s split after the comma (", ", "، ", "，") that leaves both lines within max_w at px, the longer one the shortest: the
 * length of the first line (with the comma) and where the second starts (*second), else -1 */
static int ui_ne_split2(const char *s, float px, float max_w, int *second) {
    static const char comma[3][4] = { { ',', ' ' }, "\xd8\x8c ", "\xef\xbc\x8c" };
    int best = -1;
    float best_w = max_w;
    for (const char *p = s; *p; p++)
        for (int i = 0; i < 3; i++) {
            size_t n = strlen(comma[i]);
            if (strncmp(p, comma[i], n)) continue;
            int next = (int)(p - s) + (int)n, cut = comma[i][n - 1] == ' ' ? next - 1 : next;
            float w = ui_maxf(ui_text_width_n(s, cut, px), ui_text_width(s + next, px));
            if (w <= best_w) best = cut, best_w = w, *second = next;
        }
    return best;
}

UI_NOINLINE int ui_ne_legend(char *buf, size_t n, int arabic, int pad, const char *confirm, const char *cancel,
                             const char *alt, float px, float max_w, int max_lines, float *fit_px, int *lines) {
    char v[3][UI_LEGEND_BYTES];
    if (arabic) {
        ui_fmt(v[0], sizeof v[0], TRFV(UI_NE_LEGEND_AR), confirm, cancel, alt);
        ui_fmt(v[1], sizeof v[1], TRFV(UI_NE_LEGEND_AR_MID), confirm, cancel, alt);
        if (pad) ui_fmt(v[2], sizeof v[2], TRFV(UI_NE_LEGEND_AR_PAD), confirm, cancel, alt);
        else ui_fmt(v[2], sizeof v[2], "%s", TRV(UI_NE_LEGEND_AR_KEYS));
    } else {
        ui_fmt(v[0], sizeof v[0], TRFV(UI_NE_LEGEND), confirm, cancel);
        ui_fmt(v[1], sizeof v[1], TRFV(UI_NE_LEGEND_MID), confirm, cancel);
        if (pad) ui_fmt(v[2], sizeof v[2], TRFV(UI_NE_LEGEND_PAD), confirm, cancel);
        else ui_fmt(v[2], sizeof v[2], "%s", TRV(UI_NE_LEGEND_KEYS));
    }
    const char *const all[3] = { v[0], v[1], v[2] };
    float min_px = ui_minf(10.0f, px);
    int k = ui_fit_line(all, 3, px, min_px, max_w, fit_px);
    *lines = 1;
    if (max_lines >= 2 && ui_text_width(all[k], *fit_px) > max_w) {   /* two lines rather than cut (round 2 R2) */
        for (float q = px;; q = ui_maxf(q * 0.95f, min_px)) {
            int second = 0, cut = ui_ne_split2(all[k], q, max_w, &second);
            if (cut >= 0) {
                if (n) ui_fmt(buf, n, "%.*s\n%s", cut, all[k], all[k] + second);
                *fit_px = q;
                *lines = 2;
                return k;
            }
            if (q <= min_px) break;
        }
    }
    if (n) ui_fmt(buf, n, "%s", all[k]);
    return k;
}

/* Chinese line breaks: the marks that start no line and those that end none (W3C, Requirements for Chinese Text Layout,
 * 6.1.1, strict level, with their half-width forms; 6.1.2: percent, per-mille and degree signs stay with the number). A
 * space is a break whatever stands beside it. */
static int ui_cp_in(uint32_t cp, const char *set) {
    while (*set) if (ui_utf8_next(&set) == cp) return 1;
    return 0;
}
static int ui_zh_break(uint32_t prev, uint32_t cp) {   /* between two characters, neither of them a space */
    if (prev < 0x2E80u && cp < 0x2E80u) return 0;
    if (ui_cp_in(cp, "、。，．：；！？）》〉」』】〕〗］｝’”—–…·‧～／％‰°%,.:;!?)]}/~-")) return 0;
    return !ui_cp_in(prev, "（《〈「『【〔〖［｛‘“([{／/");
}

static int ui_word_char(char c) { return (unsigned char)c >= 0x80u || (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z'); }

/* may a word wider than the line be cut before s[at]? Both parts of a path keep their order then (ui_line.h run_end): the
 * start "~/save-" would be drawn as "-~/save" */
static int ui_path_break(const char *s, int at) {
    if (((unsigned char)s[at] & 0xC0u) == 0x80u) return 0;                        /* in a letter */
    if (at >= 3 && !memcmp(s + at - 3, "\xe2\x81\xa6", 3)) return 0;              /* behind UI_NAME's first mark */
    int open = 0;                                                                 /* in a pair of brackets */
    for (int k = 0; k < at; k++) open += (s[k] == '(' || s[k] == '[' || s[k] == '{') - (s[k] == ')' || s[k] == ']' || s[k] == '}');
    const char *b = s + at;
    while (*b && strchr("/~.\\-+@#_", *b)) b++;   /* the signs that lead a word */
    return !open && (ui_word_char(s[at - 1]) || s[at - 1] == '/' || s[at - 1] == '\\') && ui_word_char(*b);
}

/* the end of the line that starts at s (n bytes to the end of its paragraph), for text that ui_text_visual orders: only at
 * spaces, every try shaped and measured as a whole; a word wider than the line is cut at its last letter that fits */
static int ui_wrap_shaped(const char *s, int n, float px, float max_w, int *torn) {
    int fit = 0;
    for (int at = 0; at < n;) {
        while (at < n && s[at] == ' ') at++;
        while (at < n && s[at] != ' ') at++;
        if (ui_text_width_n(s, at, px) > max_w) break;
        fit = at;
    }
    *torn |= !fit;
    if (!fit) {
        int at = fit = ui_longest_start(s, n, px, max_w, 0);
        /* (measured again: an Arabic letter that is the last one now can be wider) */
        while (at && (!ui_path_break(s, at) || ui_text_width_n(s, at, px) > max_w)) at--;
        if (at) fit = at;
    }
    if (!fit) {
        const char *p = s;
        ui_utf8_next_n(&p, s + n);
        fit = (int)(p - s);
    }
    return fit;
}

int ui_wrap_visual(const char *s, const UiWrapLines *l, int i, uint16_t *v, int cap) {
    return ui_visual(s + l->start[i], l->len[i], 0, l->in_name >> i & 1u, v, cap);
}

UI_NOINLINE void ui_text_wrap(const char *s, float px, float max_w, UiWrapLines *out) {
    memset(out, 0, sizeof(*out));
    if (!s || !*s || px <= 0.0f) return;
    if (max_w <= px) max_w = px * 4.0f;

    int total_len = (int)strlen(s);
    int line_start = 0;
    int zh = 0;     /* a character that ui_zh_break is about; the lines of a text without one stay as they always were */
    int name = 0;   /* inside a name (UI_NAME) */
    for (const char *p = s; !zh && *p;) zh = ui_utf8_next(&p) >= 0x2E80u;
    while (line_start < total_len && out->line_count < UI_WRAP_MAX_LINES) {
        while (line_start < total_len && s[line_start] == ' ') line_start++;
        if (line_start >= total_len) break;

        if (s[line_start] == '\n') {
            line_start++;
            continue;
        }

        int para = (int)strcspn(s + line_start, "\n");
        if (g_ui_rtl || ui_has_rtl(s + line_start, s + line_start + para)) {
            int idx = out->line_count++;
            while (para > 1 && s[line_start + para - 1] == ' ') para--;
            out->start[idx] = line_start;
            out->len[idx] = ui_wrap_shaped(s + line_start, para, px, max_w, &out->torn);
            out->width[idx] = ui_text_width_n(s + line_start, out->len[idx], px);
            out->in_name |= (uint32_t)name << idx;
            for (const char *p = s + line_start, *end = p + out->len[idx]; p < end;) {
                uint32_t cp = ui_utf8_next_n(&p, end);
                if (cp == 0x2066u || cp == 0x2069u) name = cp == 0x2066u;
            }
            line_start += out->len[idx];
            continue;
        }

        const char *p = s + line_start;
        float w = 0.0f;
        uint32_t prev = 0u;
        int last_break = -1;   /* a space, or between two characters */
        int break_pos = -1;

        while (*p && *p != '\n') {
            int cur_off = (int)(p - s);
            const char *next_p = p;
            uint32_t cp = ui_utf8_next(&next_p);
            int atlas;
            float kw = ui_font_kern(prev, cp) * px;
            float gw = ui_glyph(cp, &atlas)->adv * px;
            if (prev && prev != ' ' && cp != ' ' && ui_zh_break(prev, cp)) last_break = cur_off;
            if (zh && cp == ' ') last_break = cur_off;   /* the word before it fits, whether or not the space does */
            if (cur_off > line_start && (w + kw + gw) > max_w) {
                break_pos = last_break > line_start ? last_break : cur_off;
                out->torn |= last_break <= line_start && cp != ' ';
                break;
            }
            w += kw + gw;
            if (cp == ' ') last_break = cur_off;
            prev = cp;
            p = next_p;
        }

        int line_end = (break_pos >= 0) ? break_pos : (int)(p - s);
        /* Trim trailing spaces when broken at natural end */
        while (line_end > line_start && s[line_end - 1] == ' ') line_end--;

        int idx = out->line_count++;
        out->start[idx] = line_start;
        out->len[idx] = line_end - line_start;
        out->width[idx] = ui_text_width_n(s + line_start, out->len[idx], px);

        line_start = (break_pos >= 0) ? break_pos : (int)(p - s);
        if (line_start < total_len && (s[line_start] == ' ' || s[line_start] == '\n'))
            line_start++;
    }
}

/* Chinese characters are dense: small text 14 dp, body text 15 (SPEC-menu-language 5.3); they are as wide as a line is
 * high, but the texts are about 0.7 times as long as the English ones. Arabic letters are low, and dots tell them apart:
 * 12 dp at least */
float ui_text_dp(float dp) {
    if (menu_lang_get() == ML_AR) return ui_maxf(dp, 12.0f);
    return menu_lang_get() != ML_ZH || dp > 14.0f ? dp : dp == 14.0f ? 15.0f : 14.0f;
}

float ui_least_dp(float dp) {
    int lang = menu_lang_get();
    return lang == ML_ZH ? ui_maxf(dp, 13.0f) : lang == ML_AR ? ui_maxf(dp, 12.0f) : dp;
}

float ui_dp_px(const UiMetrics *m, float dp) { return ui_maxf(dp * m->scale, dp); }

/* px made smaller for a text w wide at px, to fit max_w, but not under min_px */
static float ui_shrink(float px, float min_px, float w, float max_w) {
    if (w <= max_w + 0.01f || w <= 0.0f) return px;
    return ui_maxf(px * ui_maxf(max_w, 0.0f) / w * 0.995f, ui_minf(min_px, px));
}

UI_NOINLINE float ui_value_px(const UiMetrics *m, const char *s, float w, float *pad) {
    float px = ui_dp_px(m, ui_text_dp(13.0f)), text = ui_text_width(s, px), least = 4.0f * m->scale;
    *pad = ui_clampf((w - text) * 0.5f, least, 8.0f * m->scale);
    return ui_shrink(px, ui_dp_px(m, ui_least_dp(11.0f)), text, w - least * 2.0f);
}

UI_NOINLINE void ui_text_lines(UiTextLines *t, const char *s, UiRect r, float px, float min_px) {
    memset(t, 0, sizeof(*t));
    float w = ui_text_width(s, px), lh = ui_font_line_height_em();
    t->lines = 1;
    t->px = ui_shrink(px, min_px, w, r.w);
    if (w * t->px / px <= r.w + 0.01f) return;
    for (int torn = 0; torn < 2; torn++)   /* smaller letters rather than a word in two */
        for (float q = ui_minf(px, r.h / (2.0f * lh)); q >= min_px - 0.01f; q = q > min_px ? ui_maxf(q * 0.95f, min_px) : 0.0f) {
            ui_text_wrap(s, q, r.w, &t->wrap);
            if (t->wrap.line_count > 2 || t->wrap.torn > torn) continue;
            t->lines = t->wrap.line_count;
            t->px = q;
            return;
        }
    t->cut = 1;
}

UI_NOINLINE float ui_legend_fit(char *out, size_t n, const char *s, float px, float min_px, float max_w) {
    static const char sep[] = "   |   ";
    ui_fmt(out, n, "%s", s);
    for (;;) {
        float w = ui_text_width(out, px), fit = ui_shrink(px, min_px, w, max_w);
        if (w * fit / px <= max_w + 0.01f) return fit;
        char *last = NULL, *before = out;
        for (char *p = out; (p = strstr(p, sep)) != NULL; p += sizeof sep - 1) {
            if (last) before = last + sizeof sep - 1;
            last = p;
        }
        if (!last) return ui_shrink(px, ui_minf(min_px, 9.0f), w, max_w);
        last += sizeof sep - 1;
        memmove(before, last, strlen(last) + 1);
    }
}

static float ui_tab_pad(const UiMetrics *m) { return (m->bp == UI_BP_DESKTOP ? 14.0f : 4.0f) * m->scale; }

static float ui_tab_min_px(const UiMetrics *m) { return UI_TAB_MIN_PX * (m->phone ? m->scale : 1.0f); }

UI_NOINLINE float ui_tab_px(const UiWorkspaceLayout *wl) {
    const UiMetrics *m = &wl->m;
    float px = m->bp == UI_BP_COMPACT ? ui_clampf(m->body_px * 0.90f, 12.5f, m->phone ? m->body_px : 14.5f) : m->body_px;
    float room = wl->section_tab[0].w - ui_tab_pad(m) * 2.0f;
    if (m->tab_label_em > 0.0f && m->tab_label_em * px > room) px = ui_maxf(room / m->tab_label_em * 0.995f, ui_minf(ui_tab_min_px(m), px));
    return px;
}

static void ui_metrics_scale(UiMetrics *m, float s) {
    m->scale = s;
    m->dp_w = (float)m->fb_w / s;
    m->dp_h = (float)m->fb_h / s;
    m->body_px = ui_maxf(ui_text_dp(14.0f) * s, ui_text_dp(14.0f));
}

UI_NOINLINE void ui_compute_metrics(UiMetrics *m, int fb_w, int fb_h,
                                    float pixel_density, float display_scale,
                                    int ui_scale_pct, int has_touch, int is_handheld,
                                    int safe_l, int safe_t, int safe_r, int safe_b) {
    memset(m, 0, sizeof(*m));
    m->fb_w = ui_maxi(fb_w, 1);
    m->fb_h = ui_maxi(fb_h, 1);
    m->has_touch = has_touch ? 1 : 0;
    /* the display's scale as it is: the menu's own is capped below */
    if (has_touch)
        m->touch_px = ui_minf(48.0f * ui_maxf(display_scale, 1.0f), 0.12f * ui_minf((float)m->fb_w, (float)m->fb_h));

    /* Non-HiDPI windows (pixel_density <= 1.05) already receive logical pixel counts in fb_w/fb_h;
     * prevent OS fractional scaling (e.g. 150%) from compressing small/720p windows out of layout tiers. */
    float eff_ds = display_scale;
    if (pixel_density <= 1.05f) {
        if (fb_w < 640) eff_ds = 1.0f;
        else if (eff_ds > 1.20f) eff_ds = 1.20f;
    }
    float base_dpi = ui_clampf(ui_maxf(pixel_density, eff_ds), 1.0f, 4.0f);
    float wh_curve = ui_clampf(ui_minf((float)m->fb_w / 1360.0f, (float)m->fb_h / 768.0f),
                               1.0f, 2.4f);
    float scale_mul = ui_clampf((float)ui_scale_pct / 100.0f, 0.80f, 1.50f);
    float s = ui_maxf(base_dpi, wh_curve) * scale_mul;
    if (s < 0.75f) s = 0.75f;

    ui_metrics_scale(m, s);
    m->scale_100 = s / scale_mul;

    m->safe_l = safe_l > 0 ? (float)safe_l : 0.0f;
    m->safe_t = safe_t > 0 ? (float)safe_t : 0.0f;
    m->safe_r = safe_r > 0 ? (float)safe_r : 0.0f;
    m->safe_b = safe_b > 0 ? (float)safe_b : 0.0f;
    if (m->safe_l + m->safe_r >= (float)m->fb_w * 0.5f) m->safe_l = m->safe_r = 0.0f;
    if (m->safe_t + m->safe_b >= (float)m->fb_h * 0.5f) m->safe_t = m->safe_b = 0.0f;

    if (m->dp_w < 640.0f || (m->has_touch && (m->fb_h > m->fb_w || ui_minf(m->dp_w, m->dp_h) < 520.0f)))
        m->bp = UI_BP_COMPACT;
    else if (is_handheld || m->dp_w < 1024.0f || m->dp_h < 560.0f)
        m->bp = UI_BP_HANDHELD;
    else
        m->bp = UI_BP_DESKTOP;
}

/* Android gives a pixel density of 1 and its real density as the display's scale, which is capped above: every phone and tablet
 * got 1.2 pixels per dp, half the size of the system's texts. Here 1 dp of the menu is 1 sp of the system, times the menu size,
 * but not more than the window has room for, and never less than it was. 100% is what the room allows of 1 sp, and the menu size is a
 * part of that: 80% of 1 sp would be hardly smaller than 100% where the room decides (sideways). */
#define UI_PHONE_DP_W 360.0f        /* upright: with this much every language fits, also at a font size of 1.3 */
#define UI_PHONE_DP_H 760.0f
#define UI_PHONE_SIDE_DP_W 800.0f   /* sideways: the same, with two panes and five rows */
#define UI_PHONE_SIDE_DP_H 465.0f
#define UI_PHONE_PANES_DP_W 780.0f  /* two panes; on 750 a value and the lines under the preview are cut */
UI_NOINLINE void ui_metrics_phone(UiMetrics *m, float sp_px) {
    float w = (float)m->fb_w - m->safe_l - m->safe_r, h = (float)m->fb_h - m->safe_t - m->safe_b, mul = m->scale / m->scale_100;
    int side = w > h;
    float room = side ? ui_minf(w / UI_PHONE_SIDE_DP_W, h / UI_PHONE_SIDE_DP_H) : ui_minf(w / UI_PHONE_DP_W, h / UI_PHONE_DP_H);
    float base = ui_minf(sp_px, room);
    if (base <= m->scale_100) {   /* a part of the screen, or a display as coarse as a computer's: as large as it was */
        if (sp_px > 0.0f && w < UI_PHONE_PANES_DP_W * m->scale) m->bp = UI_BP_COMPACT;
        return;
    }
    m->phone = 1;
    m->scale_100 = base;
    ui_metrics_scale(m, ui_maxf(ui_minf(base * mul, room), m->scale));
    /* sideways two panes, with rows of one line: also on a phone, where only about three of the higher rows would show */
    if (!side || w < UI_PHONE_PANES_DP_W * m->scale || h < 430.0f * m->scale) m->bp = UI_BP_COMPACT;
    else m->bp = m->dp_w < 1024.0f || m->dp_h < 560.0f ? UI_BP_HANDHELD : UI_BP_DESKTOP;
}

UI_NOINLINE void ui_row_measure(UiRowSpec *sp, const UiMetrics *m, const char *label, const char *value) {
    sp->label = label;
    sp->label_w = ui_text_width(label, m->body_px) + 4.0f * m->scale + 1.0f;   /* the margins of ui_row_label_box */
    sp->value_w = value[0] ? ui_text_width(value, ui_dp_px(m, ui_text_dp(13.0f))) + 16.0f * m->scale + 1.0f : 0.0f;
}

#define UI_DOT_DP 13.0f   /* the "changed" dot before a label */

UiRect ui_row_label_box(const UiRowLayout *rl, const UiMetrics *m) {
    float dp = m->scale, dot = rl->spec.modified && !rl->no_dot ? UI_DOT_DP * dp : 0.0f, pad = 2.0f * dp;
    return (UiRect){ rl->label.x + (g_ui_rtl ? 0.0f : dot) + pad, rl->label.y, ui_maxf(rl->label.w - dot, 12.0f) - pad * 2.0f,
                     rl->label.h };
}

float ui_small_px(const UiMetrics *m) { return ui_least_dp(11.0f) * ui_maxf(ui_minf(m->scale, m->scale_100), 1.0f); }

float ui_label_min_px(const UiMetrics *m) { return ui_dp_px(m, ui_least_dp(12.0f)); }

UI_NOINLINE float ui_confirm_px(const UiRowLayout *rl, float px, const char *yes, const char *no) {
    px = ui_minf(px, ui_maxf(rl->confirm_btn.h / ui_font_line_height_em(), 10.0f));
    float fit = ui_shrink(px, 10.0f, ui_text_width(yes, px), rl->confirm_btn.w * 0.92f);
    return ui_minf(fit, ui_shrink(px, 10.0f, ui_text_width(no, px), rl->cancel_btn.w * 0.92f));
}

#define UI_STACK_GAP_DP 2.0f   /* above, between and below a text and the controls under it */

/* An armed row (rl->row, rl->spec): the question and its two buttons side by side. Where the question would be cut there, or
 * the buttons' texts too small to read, the question gets the whole width, in one line or two, and the buttons stand below
 * it: the row gets as high as that needs, at most max_h (what the list shows). Without room for the buttons there: beside */
static void ui_question_place(UiRowLayout *rl, const UiMetrics *m, float btn_h, float max_h) {
    float dp = m->scale, gap = UI_STACK_GAP_DP * dp, least = ui_label_min_px(m), line = ui_font_line_height_em();
    UiRect r = rl->row;
    UiTextLines t;
    float cw = ui_minf(82.0f * dp, r.w * 0.24f), xw = ui_minf(78.0f * dp, r.w * 0.22f), y = r.y + (r.h - btn_h) * 0.5f;
    rl->cancel_btn = (UiRect){ r.x + r.w - 10.0f * dp - xw, y, xw, btn_h };
    rl->confirm_btn = (UiRect){ rl->cancel_btn.x - 6.0f * dp - cw, y, cw, btn_h };
    rl->label = (UiRect){ r.x + 12.0f * dp, r.y, ui_maxf(rl->confirm_btn.x - 20.0f * dp - r.x, 20.0f), r.h };
    if (!rl->spec.yes || !rl->spec.label) return;
    ui_text_lines(&t, rl->spec.label, ui_row_label_box(rl, m), m->body_px, least);
    if (!t.cut && ui_confirm_px(rl, ui_dp_px(m, ui_text_dp(13.0f)), rl->spec.yes, rl->spec.no) >= ui_dp_px(m, 10.0f)) return;

    UiRect beside = rl->label;
    rl->label = (UiRect){ r.x + 8.0f * dp, r.y + gap, r.w - 14.0f * dp, least * line * 2.0f };
    ui_text_lines(&t, rl->spec.label, ui_row_label_box(rl, m), m->body_px, least);
    if (t.lines == 1) rl->label.h = t.px * line;
    float h = ui_maxf(ui_minf(rl->label.h + btn_h + gap * 3.0f, max_h), r.h);
    btn_h = ui_minf(btn_h, h - rl->label.h - gap * 3.0f);
    if (btn_h < 14.0f * dp) {
        rl->label = beside;
        return;
    }
    rl->row.h = h;
    cw = ui_minf((rl->label.w - 6.0f * dp) * 0.5f, 110.0f * dp), y = r.y + rl->row.h - gap - btn_h;
    rl->cancel_btn = (UiRect){ rl->label.x + rl->label.w - cw, y, cw, btn_h };
    rl->confirm_btn = (UiRect){ rl->cancel_btn.x - 6.0f * dp - cw, y, cw, btn_h };
}

UiRect ui_footer_box(const UiWorkspaceLayout *wl) {
    float dp = wl->m.scale;
    return (UiRect){ wl->footer.x + 4.0f * dp, wl->footer.y + 4.0f * dp, wl->footer.w - 8.0f * dp, wl->footer.h - 4.0f * dp };
}

UI_NOINLINE void ui_footer_note(UiTextLines *t, const char *s, const UiWorkspaceLayout *wl) {
    const UiMetrics *m = &wl->m;
    UiRect r = ui_footer_box(wl);
    float px = ui_dp_px(m, ui_text_dp(12.0f)), least = ui_dp_px(m, ui_least_dp(11.0f)), end = ui_dp_px(m, 9.0f);
    ui_text_lines(t, s, r, px, least);
    if (!t->cut) return;
    UiTextLines small;
    ui_text_lines(&small, s, r, px, end);
    if (small.cut) return;
    do {   /* the largest that fits: one line and two */
        least = ui_maxf(least * 0.95f, end);
        ui_text_lines(t, s, r, px, least);
    } while (t->cut && least > end);
}

/* The width of a value's box, `usual` when nothing is known of the texts: wider where the value needs it and the label
 * leaves it, narrower where the label needs it. room: for label and box. With arrows one width for all values of the row, so
 * that a second click lands on the arrow again. */
static float ui_value_w(const UiRowSpec *sp, float usual, float room, float dp) {
    if (sp->label_w <= 0.0f) return usual;
    float free_w = room - sp->label_w - (sp->has_stepper || sp->modified ? UI_DOT_DP * dp : 0.0f);
    if (sp->has_stepper) return sp->wide ? ui_clampf(free_w, usual, ui_maxf(usual, 240.0f * dp)) : usual;
    if (sp->value_w > usual) return ui_maxf(usual, ui_minf(sp->value_w, free_w));
    return ui_maxf(ui_minf(usual, free_w), ui_maxf(sp->value_w, 56.0f * dp));
}

/* a narrow and low window: the labels of the two language rows have a line of their own there too */
static int ui_row_low(const UiMetrics *m, float w, float h) {
    return m->dp_h < 320.0f && w - 20.0f * m->scale < 360.0f * m->scale && h >= 42.0f * m->scale;
}

/* The row that opens the list of languages (rl->row, rl->spec). below 0: the value beside the label (`compact`: in the line
 * below it), as in the other rows; 1: the label on the whole width, in one line or two, and the value and the reset button
 * below it, the row as high as that needs, at most max_h. least: the label's smallest size; value_px: a value beside it gets
 * a box for letters of this size only (0: its usual one). Answers whether the whole label shows */
static int ui_pick_form(UiRowLayout *rl, const UiMetrics *m, int compact, int below, float least, float value_px, float btn_h, float reset_w, float max_h) {
    float dp = m->scale, gap = UI_STACK_GAP_DP * dp, line = ui_font_line_height_em();
    UiRect r = rl->row;
    const char *label = rl->spec.label ? rl->spec.label : "";
    float left = r.x + (compact || below ? 10.0f : 12.0f) * dp, right = r.x + r.w - (compact ? 8.0f : 10.0f) * dp;
    float reset = rl->spec.modified ? reset_w + 6.0f * dp : 0.0f;   /* with the gap beside it */
    UiTextLines t;
    rl->label_min_px = least;
    rl->no_dot = below || value_px > 0.0f;
    rl->reset_btn = (UiRect){ 0 };
    if (below) {
        rl->label = (UiRect){ left, r.y + gap, right - left, ui_maxf(r.h - btn_h - gap * 3.0f, least * line * 2.0f) };
        ui_text_lines(&t, label, ui_row_label_box(rl, m), m->body_px, least);
        float text_h = t.px * line * (float)t.lines;
        rl->row.h = ui_clampf(text_h + btn_h + gap * 3.0f, r.h, ui_maxf(max_h, r.h));
        btn_h = ui_minf(btn_h, rl->row.h - text_h - gap * 3.0f);
        if (btn_h < 16.0f * dp) return 0;
        float cy = r.y + rl->row.h - gap - btn_h;
        rl->label.h = cy - gap - rl->label.y;
        if (reset > 0.0f) rl->reset_btn = (UiRect){ right - reset_w, cy, reset_w, btn_h };
        rl->value_pill = (UiRect){ left, cy, right - left - reset, btn_h };
        return !t.cut && !t.wrap.torn;
    }
    if (compact) {
        if (reset > 0.0f) rl->reset_btn = (UiRect){ right - reset_w, r.y + 4.0f * dp, reset_w, 24.0f * dp };
        rl->label = (UiRect){ left, r.y + 2.0f * dp, ui_maxf(right - reset - left, 40.0f), 30.0f * dp };
        rl->value_pill = (UiRect){ left, r.y + 32.0f * dp, right - left, btn_h };
    } else {
        float cy = r.y + (r.h - btn_h) * 0.5f;
        float vw = ui_value_w(&rl->spec, ui_minf(r.w * 0.52f, 260.0f * dp), right - 6.0f * dp - reset - left, dp);
        if (value_px > 0.0f && rl->spec.value_w > 0.0f)
            vw = ui_minf(vw, (rl->spec.value_w - 16.0f * dp) * value_px / ui_dp_px(m, ui_text_dp(13.0f)) * 1.01f + 8.0f * dp);
        rl->value_pill = (UiRect){ right - vw, cy, vw, btn_h };
        right -= vw + 6.0f * dp;
        if (reset > 0.0f) rl->reset_btn = (UiRect){ right - reset_w, cy, reset_w, btn_h };
        float spare = value_px > 0.0f ? -dp : dp;   /* two lines may use the gap between the rows (Chinese at 80%), or get smaller */
        rl->label = (UiRect){ left, r.y - spare, ui_maxf(right - reset - left, 20.0f), r.h + spare * 2.0f };
    }
    ui_text_lines(&t, label, ui_row_label_box(rl, m), m->body_px, least);
    return !t.cut && !t.wrap.torn;
}

/* ... in the first form that shows its whole label, for who cannot read the menu: the usual one, then the one with a line
 * for the label (that first in a low window). Then the same with smaller letters than a label's, down to ui_small_px, and a
 * value that is as small; then with less room for the value than it needs. Without room for all that: the usual one */
static void ui_pick_place(UiRowLayout *rl, const UiMetrics *m, int compact, float btn_h, float reset_w, float max_h) {
    const UiRect r = rl->row;
    int low = !compact && ui_row_low(m, r.w, r.h);
    float px = ui_label_min_px(m), least = px, value_px = 0.0f, end = ui_minf(ui_small_px(m), px);
    for (float f = 1.0f; f > 0.25f; f *= 0.95f) {
        for (int below = low, k = 0; k < 2; k++, below = !below, rl->row = r)
            if (ui_pick_form(rl, m, compact, below, least, value_px, btn_h, reset_w, max_h)) return;
        least = ui_maxf(px * f, end);
        value_px = ui_maxf(ui_dp_px(m, ui_least_dp(11.0f)) * f, end) * ui_minf(px * f / (end * 0.95f), 1.0f);
    }
    ui_pick_form(rl, m, compact, 0, px, 0.0f, btn_h, reset_w, max_h);
}

/* the rows that can be higher than the others, from rl->row and rl->spec; 0: another row */
static int ui_high_row_place(UiRowLayout *rl, const UiMetrics *m, int compact, float btn_h, float reset_w, float max_h) {
    if (rl->spec.armed && !compact && rl->spec.kind != UI_ROW_RESTART_CYCLE) ui_question_place(rl, m, btn_h, max_h);
    else if (rl->spec.kind == UI_ROW_PICK) ui_pick_place(rl, m, compact, btn_h, reset_w, max_h);
    else return 0;
    return 1;
}

static UiRect ui_fit_aspect(UiRect box, float ar) {
    if (box.w <= 0.0f || box.h <= 0.0f || ar <= 0.0f) return (UiRect){box.x, box.y, 0, 0};
    float w = box.w;
    float h = w / ar;
    if (h > box.h) {
        h = box.h;
        w = h * ar;
    }
    return (UiRect){ box.x + (box.w - w) * 0.5f, box.y + (box.h - h) * 0.5f, w, h };
}

UI_NOINLINE void ui_workspace_compute(UiWorkspaceLayout *wl, const UiMetrics *m,
                                      const UiRowSpec *specs, int row_count,
                                      float scroll_y, int preview_mask) {
    memset(wl, 0, sizeof(*wl));
    wl->m = *m;
    wl->section_count = UI_SEC_COUNT;
    wl->row_count = row_count < 0 ? 0 : (row_count > UI_MAX_VISIBLE_ROWS ? UI_MAX_VISIBLE_ROWS : row_count);
    wl->top_shown = (preview_mask & 1) ? 1 : 0;
    wl->bot_shown = (preview_mask & 2) ? 1 : 0;

    float dp = m->scale;
    int short_vp = (m->dp_h < 320.0f) ? 1 : 0;
    int slim = m->bp == UI_BP_COMPACT || (m->phone && m->dp_h < 560.0f);   /* small margins */
    float edge = (short_vp ? 4.0f : (slim ? 8.0f : 16.0f)) * dp;
    float ux0 = m->safe_l + edge;
    float uy0 = m->safe_t + edge;
    float ux1 = (float)m->fb_w - m->safe_r - edge;
    float uy1 = (float)m->fb_h - m->safe_b - edge;
    float avail_w = ui_maxf(ux1 - ux0, 160.0f);
    float avail_h = ui_maxf(uy1 - uy0, 100.0f);

    float max_w = m->bp == UI_BP_DESKTOP ? 1080.0f * dp : (m->bp == UI_BP_HANDHELD ? 940.0f * dp : 560.0f * dp);
    if (m->bp == UI_BP_COMPACT) max_w = ui_maxf(max_w, 5.5f * m->touch_px);   /* the header with its finger-size buttons */
    float max_h = m->bp == UI_BP_DESKTOP ? 670.0f * dp : (m->bp == UI_BP_HANDHELD ? 620.0f * dp : avail_h);
    float ow = ui_minf(avail_w, max_w);
    float oh = ui_minf(avail_h, max_h);
    wl->outer = (UiRect){ ux0 + (avail_w - ow) * 0.5f, uy0 + (avail_h - oh) * 0.5f, ow, oh };

    float opad = (short_vp ? 6.0f : (slim ? 10.0f : 16.0f)) * dp;
    float header_h = (short_vp ? 26.0f : (m->bp == UI_BP_COMPACT ? 42.0f : 44.0f)) * dp;
    header_h = ui_maxf(header_h, m->touch_px);
    float footer_h = (short_vp ? 22.0f : (m->bp == UI_BP_COMPACT ? 34.0f : 36.0f)) * dp;
    float gap = (short_vp ? 4.0f : (slim ? 8.0f : 12.0f)) * dp;

    wl->header = (UiRect){ wl->outer.x + opad, wl->outer.y + opad * 0.75f, ow - opad * 2.0f, header_h };
    float close_sz = (short_vp ? 22.0f : ((m->has_touch || m->bp == UI_BP_COMPACT) ? 36.0f : 30.0f)) * dp;
    close_sz = ui_maxf(close_sz, m->touch_px);
    wl->close_btn = (UiRect){
        wl->header.x + wl->header.w - close_sz,
        wl->header.y + (header_h - close_sz) * 0.5f,
        close_sz, close_sz
    };
    wl->footer = (UiRect){
        wl->outer.x + opad,
        wl->outer.y + oh - opad * 0.75f - footer_h,
        ow - opad * 2.0f,
        footer_h
    };

    float mid_y = wl->header.y + wl->header.h + gap * 0.75f;
    float mid_h = ui_maxf(wl->footer.y - gap * 0.75f - mid_y, 20.0f);
    UiRect mid = { wl->outer.x + opad, mid_y, ow - opad * 2.0f, mid_h };

    if (m->bp == UI_BP_DESKTOP) {
        float rail_w = ui_clampf(mid.w * 0.19f, 150.0f * dp, 196.0f * dp);
        float insp_w = ui_clampf(mid.w * 0.31f, 250.0f * dp, 336.0f * dp);
        if (mid.w - rail_w - insp_w - gap * 2.0f < 320.0f * dp)
            insp_w = ui_maxf(220.0f * dp, mid.w - rail_w - 320.0f * dp - gap * 2.0f);

        wl->rail = (UiRect){ mid.x, mid.y, rail_w, mid.h };
        float tab_h = 40.0f * dp;
        float tab_gap = 6.0f * dp;
        for (int s = 0; s < UI_SEC_COUNT; s++) {
            wl->section_tab[s] = (UiRect){
                wl->rail.x + 6.0f * dp,
                wl->rail.y + 8.0f * dp + (float)s * (tab_h + tab_gap),
                rail_w - 12.0f * dp,
                tab_h
            };
        }

        wl->inspector = (UiRect){ mid.x + mid.w - insp_w, mid.y, insp_w, mid.h };
        wl->body = (UiRect){
            wl->rail.x + rail_w + gap,
            mid.y,
            wl->inspector.x - gap - (wl->rail.x + rail_w + gap),
            mid.h
        };
    } else if (m->bp == UI_BP_HANDHELD) {
        float bar_h = (short_vp ? 24.0f : 36.0f) * dp;
        wl->tabs_bar = (UiRect){ mid.x, mid.y, mid.w, bar_h };
        float tgap = 6.0f * dp;
        float tw = (mid.w - tgap * (float)(UI_SEC_COUNT - 1)) / (float)UI_SEC_COUNT;
        for (int s = 0; s < UI_SEC_COUNT; s++) {
            wl->section_tab[s] = (UiRect){
                wl->tabs_bar.x + (float)s * (tw + tgap),
                wl->tabs_bar.y,
                tw,
                bar_h
            };
        }
        float sub_y = wl->tabs_bar.y + bar_h + gap * 0.75f;
        float sub_h = ui_maxf(mid.y + mid.h - sub_y, 20.0f);
        if (mid.w >= 620.0f * dp && !short_vp) {
            float insp_w = ui_clampf(mid.w * 0.34f, 210.0f * dp, 280.0f * dp);
            wl->inspector = (UiRect){ mid.x + mid.w - insp_w, sub_y, insp_w, sub_h };
            wl->body = (UiRect){ mid.x, sub_y, mid.w - insp_w - gap, sub_h };
        } else {
            wl->body = (UiRect){ mid.x, sub_y, mid.w, sub_h };
        }
    } else {
        /* UI_BP_COMPACT */
        float one_row = (mid.w - 5.0f * dp * (float)(UI_SEC_COUNT - 1)) / (float)UI_SEC_COUNT - ui_tab_pad(m) * 2.0f;
        int two_rows = !short_vp && (mid.w < 420.0f * dp || m->tab_label_em * ui_tab_min_px(m) > one_row);
        float bar_h = (short_vp ? 24.0f : (two_rows ? 74.0f : 38.0f)) * dp;
        wl->tabs_bar = (UiRect){ mid.x, mid.y, mid.w, bar_h };
        float tgap = 5.0f * dp;
        if (two_rows) {
            float tw = (mid.w - tgap * 2.0f) / 3.0f;
            float th = (bar_h - tgap) * 0.5f;
            for (int s = 0; s < UI_SEC_COUNT; s++) {
                int col = s % 3;
                int row = s / 3;
                wl->section_tab[s] = (UiRect){
                    mid.x + (float)col * (tw + tgap),
                    mid.y + (float)row * (th + tgap),
                    tw, th
                };
            }
        } else {
            float tw = (mid.w - tgap * (float)(UI_SEC_COUNT - 1)) / (float)UI_SEC_COUNT;
            for (int s = 0; s < UI_SEC_COUNT; s++) {
                wl->section_tab[s] = (UiRect){
                    mid.x + (float)s * (tw + tgap),
                    mid.y, tw, bar_h
                };
            }
        }
        float sub_y = wl->tabs_bar.y + bar_h + gap * 0.75f;
        float sub_h = ui_maxf(mid.y + mid.h - sub_y, 20.0f);
        if (sub_h >= 240.0f * dp) {
            float d_h = ui_clampf(sub_h * (m->phone ? 0.20f : 0.16f), 72.0f * dp, (m->phone ? 150.0f : 112.0f) * dp);   /* higher on an upright phone */
            wl->detail_card = (UiRect){ mid.x, sub_y + sub_h - d_h, mid.w, d_h };
            wl->body = (UiRect){ mid.x, sub_y, mid.w, sub_h - d_h - gap * 0.6f };
        } else {
            wl->body = (UiRect){ mid.x, sub_y, mid.w, sub_h };
        }
    }

    /* Inspector preview & detail cards */
    if (wl->inspector.w > 0.0f && wl->inspector.h > 0.0f) {
        float ip = 10.0f * dp;
        float min_detail = (wl->inspector.h >= 340.0f * dp) ? 156.0f * dp : 86.0f * dp;
        float prev_h = ui_clampf(wl->inspector.h * 0.50f, 130.0f * dp, 260.0f * dp);
        if (wl->inspector.h - prev_h - gap * 0.75f < min_detail)
            prev_h = ui_maxf(90.0f * dp, wl->inspector.h - gap * 0.75f - min_detail);

        wl->preview_card = (UiRect){ wl->inspector.x, wl->inspector.y, wl->inspector.w, prev_h };
        wl->detail_card = (UiRect){
            wl->inspector.x,
            wl->preview_card.y + prev_h + gap * 0.75f,
            wl->inspector.w,
            ui_maxf(wl->inspector.y + wl->inspector.h - (wl->preview_card.y + prev_h + gap * 0.75f), 40.0f * dp)
        };

        float head_h = 20.0f * dp;
        float note_h = 20.0f * dp;
        wl->preview_note = (UiRect){
            wl->preview_card.x + ip,
            wl->preview_card.y + wl->preview_card.h - ip - note_h,
            wl->preview_card.w - ip * 2.0f,
            note_h
        };
        UiRect scr_area = {
            wl->preview_card.x + ip,
            wl->preview_card.y + ip + head_h,
            wl->preview_card.w - ip * 2.0f,
            ui_maxf(wl->preview_note.y - (wl->preview_card.y + ip + head_h) - 6.0f * dp, 30.0f * dp)
        };

        float bezel = 4.0f * dp;
        float top_w_nat = (preview_mask & UI_PREVIEW_WIDESCREEN) ? 427.0f : 400.0f;
        float top_ar = top_w_nat / 240.0f;
        float bot_ar = 320.0f / 240.0f;
        float bot_rel = 320.0f / top_w_nat;
        if (wl->top_shown && wl->bot_shown) {
            float sgap = 6.0f * dp;
            /* Fit Top (400/427:240) stacked above Bottom (320:240) preserving relative width */
            float top_w_by_w = scr_area.w - bezel * 2.0f;
            float unit_h_per_top_w = (240.0f / top_w_nat) + (bot_rel * 240.0f / 320.0f);
            float top_w_by_h = (scr_area.h - bezel * 4.0f - sgap) / unit_h_per_top_w;
            float top_w = ui_maxf(ui_minf(top_w_by_w, top_w_by_h), 12.0f);
            float top_h = top_w / top_ar;
            float bot_w = top_w * bot_rel;
            float bot_h = bot_w / bot_ar;
            float tot_h = top_h + bot_h + bezel * 4.0f + sgap;
            float y0 = scr_area.y + (scr_area.h - tot_h) * 0.5f;
            wl->preview_top_frame = (UiRect){
                scr_area.x + (scr_area.w - (top_w + bezel * 2.0f)) * 0.5f,
                y0,
                top_w + bezel * 2.0f,
                top_h + bezel * 2.0f
            };
            wl->preview_bot_frame = (UiRect){
                scr_area.x + (scr_area.w - (bot_w + bezel * 2.0f)) * 0.5f,
                y0 + wl->preview_top_frame.h + sgap,
                bot_w + bezel * 2.0f,
                bot_h + bezel * 2.0f
            };
        } else if (wl->top_shown || wl->bot_shown) {
            UiRect inner_area = {
                scr_area.x + bezel,
                scr_area.y + bezel,
                ui_maxf(scr_area.w - bezel * 2.0f, 4.0f),
                ui_maxf(scr_area.h - bezel * 2.0f, 4.0f)
            };
            UiRect fitted = ui_fit_aspect(inner_area, wl->top_shown ? top_ar : bot_ar);
            UiRect frame = {
                fitted.x - bezel,
                fitted.y - bezel,
                fitted.w + bezel * 2.0f,
                fitted.h + bezel * 2.0f
            };
            if (wl->top_shown) wl->preview_top_frame = frame;
            else wl->preview_bot_frame = frame;
        }
    }

    /* Scrollable rows inside wl->body */
    int compact_rows = (m->bp == UI_BP_COMPACT && !short_vp) ? 1 : 0;
    float bpad = (short_vp ? 4.0f : 8.0f) * dp;
    float clip_h = ui_maxf(wl->body.h - 4.0f * dp, 20.0f);
    wl->row_h = short_vp
        ? ui_minf(46.0f * dp, ui_maxf(22.0f * dp, clip_h - bpad * 2.0f))
        : (compact_rows ? 66.0f : (m->has_touch ? 46.0f : 38.0f)) * dp;
    wl->row_gap = 4.0f * dp;
    float step_sz = (m->bp == UI_BP_COMPACT || m->has_touch ? 30.0f : 26.0f) * dp;
    float btn_h = (m->bp == UI_BP_COMPACT ? 28.0f : (m->has_touch ? 32.0f : 26.0f)) * dp;
    float reset_w = (m->bp == UI_BP_COMPACT || m->has_touch ? 28.0f : 24.0f) * dp;
    if (short_vp) {
        btn_h = ui_minf(btn_h, ui_maxf(16.0f * dp, wl->row_h - 4.0f * dp));
        step_sz = ui_minf(step_sz, btn_h);
        reset_w = ui_minf(reset_w, btn_h);
    }
    float rows_h = wl->row_count > 0
        ? (float)wl->row_count * wl->row_h + (float)(wl->row_count - 1) * wl->row_gap + bpad * 2.0f
        : bpad * 2.0f;

    /* the row of a question with its buttons below it is higher, and that of the menu's language with its value there; with
     * the scrollbar the list is narrower: asked again then. On a phone its place stays free without it, so that the arrows do
     * not move when rows come and go */
    float grown = 0.0f, bar_w = 14.0f * dp, bar_kept = m->phone ? bar_w : 0.0f, max_row_h = clip_h - bpad * 2.0f;
    for (int pass = 0; specs && pass < 2; pass++) {
        float w = ui_maxf(wl->body.w - 4.0f * dp - (rows_h + grown - clip_h > 1.0f ? bar_w : bar_kept), 40.0f);
        grown = 0.0f;
        for (int i = 0; i < wl->row_count; i++) {
            UiRowLayout q = { .spec = specs[i], .row = { 0.0f, 0.0f, ui_maxf(w - bpad * 2.0f, 80.0f), wl->row_h } };
            if (ui_high_row_place(&q, m, compact_rows, btn_h, reset_w, max_row_h)) grown += q.row.h - wl->row_h;
        }
    }
    wl->total_content_h = rows_h + grown;

    wl->max_scroll_y = ui_maxf(0.0f, wl->total_content_h - clip_h);
    wl->scroll_y = ui_clampf(scroll_y, 0.0f, wl->max_scroll_y);

    int has_scroll = wl->max_scroll_y > 1.0f;
    float sb_w = has_scroll ? 10.0f * dp : 0.0f;
    wl->body_clip = (UiRect){
        wl->body.x + 2.0f * dp,
        wl->body.y + 2.0f * dp,
        ui_maxf(wl->body.w - 4.0f * dp - (has_scroll ? bar_w : bar_kept), 40.0f),
        clip_h
    };
    if (has_scroll) {
        wl->scrollbar_track = (UiRect){
            wl->body.x + wl->body.w - sb_w - 4.0f * dp,
            wl->body_clip.y + 4.0f * dp,
            sb_w,
            ui_maxf(wl->body_clip.h - 8.0f * dp, 20.0f)
        };
        float ratio = wl->body_clip.h / wl->total_content_h;
        float th = ui_clampf(wl->scrollbar_track.h * ratio, 24.0f * dp, wl->scrollbar_track.h);
        float frac = wl->max_scroll_y > 0.0f ? (wl->scroll_y / wl->max_scroll_y) : 0.0f;
        wl->scrollbar_thumb = (UiRect){
            wl->scrollbar_track.x,
            wl->scrollbar_track.y + (wl->scrollbar_track.h - th) * frac,
            sb_w,
            th
        };
    }

    float line = ui_dp_px(m, ui_text_dp(14.0f)) * ui_font_line_height_em(), sgap = UI_STACK_GAP_DP * dp;
    int low = !compact_rows && ui_row_low(m, ui_maxf(wl->body_clip.w - bpad * 2.0f, 80.0f), wl->row_h);
    float low_h = ui_minf(btn_h, wl->row_h - line - sgap * 3.0f);

    float next_y = wl->body_clip.y + bpad - wl->scroll_y;
    for (int i = 0; i < wl->row_count; i++) {
        UiRowLayout *rl = &wl->rows[i];
        rl->spec = specs ? specs[i] : (UiRowSpec){ .kind = UI_ROW_ACTION, .enabled = 1 };
        float ry = next_y;
        float rx = wl->body_clip.x + bpad;
        float rw = ui_maxf(wl->body_clip.w - bpad * 2.0f, 80.0f);
        rl->row = (UiRect){ rx, ry, rw, wl->row_h };
        rl->label_min_px = ui_label_min_px(m);
        int placed = ui_high_row_place(rl, m, compact_rows, btn_h, reset_w, max_row_h);
        next_y += rl->row.h + wl->row_gap;
        rl->active = (ry + rl->row.h >= wl->body_clip.y - 2.0f) && (ry <= wl->body_clip.y + wl->body_clip.h + 2.0f);
        if (placed) continue;

        /* Keep arrows stationary while browsing. A second click on either
         * arrow must never land on Restart, even after the debounce time. */
        if (rl->spec.kind == UI_ROW_RESTART_CYCLE) {
            float gap = 4.0f * dp;
            float left = rx + 10.0f * dp, right = rx + rw - 10.0f * dp;
            int own_line = compact_rows || low;
            float bh = low ? low_h : btn_h;
            float cy = compact_rows ? ry + 32.0f * dp : low ? ry + wl->row_h - sgap - bh : ry + (wl->row_h - bh) * 0.5f;
            float available = right - left;
            if (!own_line) available -= ui_minf(96.0f * dp, available * 0.40f);
            float step = ui_minf(low ? bh : step_sz, available * 0.16f);
            float w = ui_minf(78.0f * dp, (available - 2 * step - 3 * gap) * 0.5f);
            if (rl->spec.label_w > 0.0f) {   /* the value gets what the label leaves; the arrows stay where they are */
                float taken = own_line ? 0.0f : rl->spec.label_w + UI_DOT_DP * dp + gap;
                w = ui_clampf((right - left - taken - 2 * step - 3 * gap) * 0.5f, w, ui_maxf(w, 110.0f * dp));
            }
            float x = right - step - gap - 2 * w - gap;
            rl->inc_btn = (UiRect){ right - step, cy, step, bh };
            rl->dec_btn = (UiRect){ x - gap - step, cy, step, bh };
            if (rl->spec.armed) {
                rl->confirm_btn = (UiRect){ x, cy, w, bh };
                rl->cancel_btn = (UiRect){ x + w + gap, cy, w, bh };
            } else {
                float width = 2 * w + gap;
                if (rl->spec.modified) {
                    float reset = ui_minf(reset_w, width * 0.30f);
                    width -= reset + gap;
                    rl->reset_btn = (UiRect){ x + width + gap, cy, reset, bh };
                }
                rl->value_pill = (UiRect){ x, cy, width, bh };
            }
            rl->label = compact_rows ? (UiRect){ left, ry + 2 * dp, right - left, 30 * dp }
                      : low          ? (UiRect){ left, ry + sgap, right - left, line }
                                     : (UiRect){ left, ry, rl->dec_btn.x - gap - left, wl->row_h };
            continue;
        }

        if (compact_rows) {
            float lx = rx + 10.0f * dp;
            float right_top = rx + rw - 8.0f * dp;
            int has_bot = (rl->spec.armed || rl->spec.has_slider || rl->spec.has_stepper ||
                           rl->spec.kind != UI_ROW_ACTION) ? 1 : 0;
            if (rl->spec.modified && !rl->spec.armed) {
                rl->reset_btn = (UiRect){ right_top - reset_w, ry + 4.0f * dp, reset_w, 24.0f * dp };
                right_top = rl->reset_btn.x - 6.0f * dp;
            }
            rl->label = (UiRect){
                lx,
                ry + (has_bot ? 2.0f * dp : 0.0f),
                ui_maxf(right_top - lx, 40.0f),
                has_bot ? 30.0f * dp : wl->row_h
            };
            if (has_bot) {
                float cy = ry + 32.0f * dp;
                float left_cur = lx;
                float right_cur = rx + rw - 8.0f * dp;
                if (rl->spec.armed) {
                    float xw = ui_minf(92.0f * dp, rw * 0.42f);
                    float cw = ui_minf(96.0f * dp, rw * 0.44f);
                    rl->cancel_btn = (UiRect){ right_cur - xw, cy, xw, btn_h };
                    right_cur = rl->cancel_btn.x - 6.0f * dp;
                    rl->confirm_btn = (UiRect){ right_cur - cw, cy, cw, btn_h };
                } else if (rl->spec.has_slider) {
                    float vw = ui_minf(64.0f * dp, rw * 0.24f);
                    rl->dec_btn = (UiRect){ left_cur, cy, step_sz, btn_h };
                    left_cur = rl->dec_btn.x + rl->dec_btn.w + 4.0f * dp;
                    rl->inc_btn = (UiRect){ right_cur - step_sz, cy, step_sz, btn_h };
                    right_cur = rl->inc_btn.x - 4.0f * dp;
                    rl->value_pill = (UiRect){ right_cur - vw, cy, vw, btn_h };
                    right_cur = rl->value_pill.x - 6.0f * dp;
                    rl->slider_track = (UiRect){ left_cur, cy, ui_maxf(right_cur - left_cur, 40.0f), btn_h };
                } else if (rl->spec.has_stepper) {
                    rl->dec_btn = (UiRect){ left_cur, cy, step_sz, btn_h };
                    left_cur = rl->dec_btn.x + rl->dec_btn.w + 4.0f * dp;
                    rl->inc_btn = (UiRect){ right_cur - step_sz, cy, step_sz, btn_h };
                    right_cur = rl->inc_btn.x - 4.0f * dp;
                    rl->value_pill = (UiRect){ left_cur, cy, ui_maxf(right_cur - left_cur, 60.0f), btn_h };
                } else {
                    float vw = ui_clampf(rw * 0.48f, 92.0f * dp, 172.0f * dp);
                    vw = ui_maxf(vw, ui_minf(rl->spec.value_w, right_cur - lx));   /* the label has a line of its own */
                    rl->value_pill = (UiRect){ right_cur - vw, cy, vw, btn_h };
                }
            }
            continue;
        }

        float cy = ry + (wl->row_h - btn_h) * 0.5f;
        float right_cursor = rx + rw - 10.0f * dp;

        if (rl->spec.has_slider) {
            float tw = ui_clampf(rw * 0.24f, 64.0f * dp, 128.0f * dp);
            float vw = ui_minf(56.0f * dp, rw * 0.16f);
            rl->inc_btn = (UiRect){ right_cursor - step_sz, cy, step_sz, btn_h };
            right_cursor = rl->inc_btn.x - 4.0f * dp;
            rl->value_pill = (UiRect){ right_cursor - vw, cy, vw, btn_h };
            right_cursor = rl->value_pill.x - 6.0f * dp;
            if (rl->spec.label_w > 0.0f) {   /* a shorter track where the label needs the room */
                float room = right_cursor - 4.0f * dp - step_sz - 6.0f * dp - (reset_w + 6.0f * dp) - (rx + 12.0f * dp);
                tw = ui_clampf(room - rl->spec.label_w - UI_DOT_DP * dp, ui_minf(tw, 56.0f * dp), tw);
            }
            rl->slider_track = (UiRect){ right_cursor - tw, cy, tw, btn_h };
            right_cursor = rl->slider_track.x - 4.0f * dp;
            rl->dec_btn = (UiRect){ right_cursor - step_sz, cy, step_sz, btn_h };
            right_cursor = rl->dec_btn.x - 6.0f * dp;
        } else if (rl->spec.has_stepper) {
            float vw = ui_clampf(rw * 0.26f, 76.0f * dp, 148.0f * dp);
            rl->inc_btn = (UiRect){ right_cursor - step_sz, cy, step_sz, btn_h };
            right_cursor = rl->inc_btn.x - 4.0f * dp;
            vw = ui_value_w(&rl->spec, vw, right_cursor - 4.0f * dp - step_sz - 6.0f * dp - (reset_w + 6.0f * dp) - (rx + 12.0f * dp), dp);
            rl->value_pill = (UiRect){ right_cursor - vw, cy, vw, btn_h };
            right_cursor = rl->value_pill.x - 4.0f * dp;
            rl->dec_btn = (UiRect){ right_cursor - step_sz, cy, step_sz, btn_h };
            right_cursor = rl->dec_btn.x - 6.0f * dp;
        } else if (rl->spec.kind != UI_ROW_ACTION) {
            float vw = ui_value_w(&rl->spec, ui_clampf(rw * 0.30f, 72.0f * dp, 152.0f * dp),
                                  right_cursor - 6.0f * dp - (rl->spec.modified ? reset_w + 6.0f * dp : 0.0f) - (rx + 12.0f * dp), dp);
            rl->value_pill = (UiRect){ right_cursor - vw, cy, vw, btn_h };
            right_cursor = rl->value_pill.x - 6.0f * dp;
        }

        if (rl->spec.modified && !rl->spec.armed) {
            rl->reset_btn = (UiRect){ right_cursor - reset_w, cy, reset_w, btn_h };
            right_cursor = rl->reset_btn.x - 6.0f * dp;
        }

        float lx = rx + 12.0f * dp;
        rl->label = (UiRect){ lx, ry, ui_maxf(right_cursor - lx, 20.0f), wl->row_h };
    }
}

/* ---- the language button and the picker (SPEC-menu-language 4) */
UI_NOINLINE void ui_header_compute(UiHeaderLayout *h, const UiWorkspaceLayout *wl, const char *name, int arrow,
                                   const char *tag, const char *pill, int searching) {
    const UiMetrics *m = &wl->m;
    float dp = m->scale, gap = 8.0f * dp;
    UiRect x = wl->close_btn;
    memset(h, 0, sizeof(*h));

    /* the button, in sizes of its text: pad, arrow, globe, name, pad */
    float name_em = ui_text_width(name, 1.0f), arrow_em = arrow ? ui_text_width("\xe2\x86\x91", 1.0f) + 0.35f : 0.0f;
    float em = 0.65f + 1.25f + 0.50f + name_em + 0.65f;
    float room = x.x - gap - wl->header.x;
    float sub_px = ui_maxf(ui_text_dp(12.0f) * dp, ui_text_dp(12.0f));
    float pill_w = ui_text_width(pill, sub_px) + 24.0f * dp;
    if (searching) pill_w = ui_maxf(pill_w, 180.0f * dp);
    float least = ui_maxf(ui_text_dp(13.0f) * dp, ui_text_dp(13.0f)), px = least;
    if (m->touch_px > 0.0f) {
        px = ui_maxf(least, 0.30f * x.h);
        least = ui_maxf(least, 0.24f * x.h);
    }
    if (searching && (em + arrow_em) * least + gap + 24.0f * dp + 4.0f * sub_px > room) {   /* the globe alone: a few letters must show */
        em -= 0.50f + name_em;
        name_em = 0.0f;
    }
    if (m->touch_px > 0.0f) {
        float fit = (room - gap - pill_w) / (em + arrow_em) * 0.998f;   /* a smaller name where that lets the pill in */
        if (fit < px && (searching || fit >= least)) px = ui_maxf(fit, least);
    }
    if (em * px > room) px = room / em;
    if ((em + arrow_em) * px > room) arrow_em = 0.0f;
    h->lang_px = px;
    float w = (em + arrow_em) * px;
    h->lang = (UiRect){ x.x - gap - w, x.y, w, x.h };
    float cx = h->lang.x + 0.65f * px;
    if (arrow_em > 0.0f) h->arrow = (UiRect){ cx, x.y, (arrow_em - 0.35f) * px, x.h };
    cx += arrow_em * px;
    h->globe = (UiRect){ cx, x.y + (x.h - 1.25f * px) * 0.5f, 1.25f * px, 1.25f * px };
    cx += 1.75f * px;
    if (name_em > 0.0f) h->name = (UiRect){ cx, x.y, name_em * px, x.h };
    float below = wl->rail.w > 0.0f ? wl->rail.y : wl->tabs_bar.y;
    h->lang_hit = (UiRect){ h->lang.x - gap * 0.5f, wl->outer.y, w + gap, below - wl->outer.y };

    float left = h->lang.x - gap, free_w = left - wl->header.x;
    if (searching && pill_w > free_w) pill_w = free_w >= 60.0f * dp ? free_w : 0.0f;
    if (pill_w > 0.0f && pill_w <= free_w) {
        h->pill = (UiRect){ left - pill_w, x.y, pill_w, x.h };
        left = h->pill.x - 10.0f * dp;
    } else return;   /* no room for the pill: none for what is left out before it */

    h->title_px = ui_maxf(18.0f * dp, 18.0f);
    float title_w = ui_text_width("ALBW Workspace", h->title_px) + 8.0f * dp + 1.0f;
    if (wl->header.x + title_w > left) return;
    h->title = (UiRect){ wl->header.x, wl->header.y, title_w, wl->header.h };
    UiRect t = { wl->header.x + title_w + 10.0f * dp, wl->header.y + (wl->header.h - 24.0f * dp) * 0.5f,
                 ui_maxf(120.0f * dp, ui_text_width(tag, sub_px) + 12.0f * dp + 1.0f), 24.0f * dp };
    if (t.x + t.w <= left) h->tag = t;
}

const char *ui_lang_name(int lang) {
    int atlas = lang == ML_ZH ? UI_ATLAS_ZH : lang == ML_AR ? UI_ATLAS_AR : UI_ATLAS_INTER;
    if (atlas && !g_menu_lang_english && ui_atlas_ready && !ui_atlas_ready(atlas)) return menu_lang_english_name(lang);
    return menu_lang_shown_name(lang);
}

#define UI_PICK_PAD_EM 0.50f    /* of an entry, on both sides */
#define UI_PICK_TICK_EM 1.40f   /* the tick and the gap behind it */
UI_NOINLINE void ui_lang_picker_compute(UiLangPicker *p, const UiMetrics *m, const char *const names[ML_COUNT],
                                        const char *ok, const char *cancel) {
    memset(p, 0, sizeof(*p));
    float dp = m->scale, edge = (m->dp_h < 320.0f ? 4.0f : 8.0f) * dp, pad = 10.0f * dp, gap = 4.0f * dp, sep = 4.0f * dp;
    UiRect area = { m->safe_l + edge, m->safe_t + edge, (float)m->fb_w - m->safe_l - m->safe_r - edge * 2.0f,
                    (float)m->fb_h - m->safe_t - m->safe_b - edge * 2.0f };
    float most_w = ui_minf(0.90f * (float)m->fb_w, area.w) - pad * 2.0f;

    /* the title and nine entries below each other, else the title, Auto and four lines of two */
    float rh = ui_maxf((m->has_touch ? 46.0f : 38.0f) * dp, m->touch_px);
    int lines = 10;
    if (pad * 2.0f + 10.0f * rh + 9.0f * gap + sep > area.h) lines = 6;
    p->cols = lines == 10 ? 1 : 2;
    float rest = pad * 2.0f + (float)(lines - 1) * gap + sep;
    if (rest + (float)lines * rh > area.h) rh = ui_maxf((area.h - rest) / (float)lines, 8.0f);
    float height = rest + (float)lines * rh;

    /* one size for all: the largest at which the widest fits */
    float auto_em = ui_text_width(names[ML_AUTO], 1.0f), name_em = 0.0f, side = UI_PICK_PAD_EM * 2.0f + UI_PICK_TICK_EM;
    for (int i = ML_EN; i < ML_COUNT; i++) name_em = ui_maxf(name_em, ui_text_width(names[i], 1.0f));
    float px = ui_minf(ui_maxf(ui_maxf(14.0f * dp, 14.0f), 0.36f * m->touch_px), 0.62f * rh);
    float col_px = p->cols == 1 ? most_w / (name_em + side) : (most_w - gap) * 0.5f / (name_em + side);
    px = ui_maxf(ui_minf(px, ui_minf(col_px, most_w / (auto_em + side)) * 0.995f), 11.0f);
    float need = p->cols == 1 ? (name_em + side) * px : (name_em + side) * px * 2.0f + gap;
    float inner = ui_minf(ui_maxf(ui_maxf(need, (auto_em + side) * px), 360.0f * dp - pad * 2.0f), most_w);
    p->px = px;
    p->text_x = (UI_PICK_PAD_EM + UI_PICK_TICK_EM) * px;

    /* the bottom line, where no entry gets smaller for it */
    float foot_h = 24.0f * dp, ok_w = 0.0f, cancel_w = 0.0f;
    p->foot_px = ui_maxf(13.0f * dp, 13.0f);
    if (ok && cancel) {
        ok_w = ui_text_width(ok, p->foot_px) + 1.5f * p->foot_px, cancel_w = ui_text_width(cancel, p->foot_px) + 1.5f * p->foot_px;
        if (height + gap + foot_h > area.h || ok_w + cancel_w + 2.5f * p->foot_px > inner) ok_w = 0.0f;
        else height += gap + foot_h;
    }

    p->panel = (UiRect){ area.x + (area.w - inner) * 0.5f - pad, area.y + (area.h - height) * 0.5f, inner + pad * 2.0f, height };
    float x = p->panel.x + pad, y = p->panel.y + pad;
    p->globe = (UiRect){ x + UI_PICK_PAD_EM * px, y + rh * 0.15f, rh * 0.70f, rh * 0.70f };
    p->close = (UiRect){ x + inner - rh, y, rh, rh };
    y += rh + gap;
    p->entry[ML_AUTO] = (UiRect){ x, y, inner, rh };
    y += rh + gap + sep;
    p->line = (UiRect){ x, y - (gap + sep) * 0.5f, inner, ui_maxf(dp, 1.0f) };
    float col_w = p->cols == 1 ? inner : (inner - gap) * 0.5f;
    for (int i = ML_EN; i < ML_COUNT; i++) {   /* filled downwards */
        int k = i - ML_EN, col = p->cols == 1 ? 0 : k / 4, row = p->cols == 1 ? k : k % 4;
        p->entry[i] = (UiRect){ x + (float)col * (col_w + gap), y + (float)row * (rh + gap), col_w, rh };
    }
    if (ok_w > 0.0f) {
        y = p->panel.y + height - pad - foot_h;
        p->ok = (UiRect){ x + UI_PICK_PAD_EM * px, y, ok_w, foot_h };
        p->cancel = (UiRect){ p->ok.x + ok_w + 2.0f * p->foot_px, y, cancel_w, foot_h };
    }
}

int ui_lang_picker_hit(const UiLangPicker *p, float x, float y) {
    if (!ui_in_rect(p->panel, x, y)) return UI_PICK_OUTSIDE;
    if (ui_in_rect(p->close, x, y)) return UI_PICK_CLOSE;
    for (int i = 0; i < ML_COUNT; i++) if (ui_in_rect(p->entry[i], x, y)) return i;
    return UI_PICK_NONE;
}

/* ---- the title screen: the port's prompt, the globe (SPEC-menu-language 11, question 3) */
UI_NOINLINE void ui_title_hint_compute(UiTitleHint *h, UiRect top, const char *text) {
    const char *at = strstr(text, "{A}");
    int pre_n = at ? (int)(at - text) : (int)strlen(text);
    h->post = at ? at + 3 : "";
    while (pre_n && text[pre_n - 1] == ' ') pre_n--;
    while (*h->post == ' ') h->post++;
    ui_fmt(h->pre, sizeof h->pre, "%.*s", pre_n, text);

    float cap_em = ui_font_cap_height_em(), w = 0.0f;
    UiSlotBox b;
    ui_slot_box(&b, UI_BOX_HINT, &(UiMetrics){ .scale = 1.0f }, top, 0.0f);
    h->px = b.px;
    for (int pass = 0; pass < 2; pass++) {
        h->pre_w = ui_text_width(h->pre, h->px);
        h->post_w = ui_text_width(h->post, h->px);
        h->gap = h->px * 0.34f;
        h->rad = cap_em * h->px * 0.64f;
        w = h->pre_w + h->gap + h->rad * 2.0f + h->gap + h->post_w;
        if (pass || w <= b.text.w || w <= 1.0f) break;
        h->px = ui_maxf(12.0f, h->px * (b.text.w / w));   /* too long: smaller */
    }
    h->line = (UiRect){ top.x + (top.w - w) * 0.5f, b.text.y + b.text.h * 0.5f - h->rad, w, h->rad * 2.0f };
}

UiRect ui_title_text(const UiTitleView *v, int i) {
    /* in pixels of the 3DS's 400 x 240 and 320 x 240, measured in the picture: the logo, the lower half of its triforce,
     * the copyright line; the bottom screen's "Press A" with room for the longer ones */
    static const UiRect at[UI_TITLE_TEXTS - 1] = { { 62, 32, 292, 142 }, { 276, 172, 56, 36 }, { 134, 212, 130, 22 }, { 60, 104, 200, 32 } };
    if (i == UI_TITLE_TEXTS - 1) {
        UiTitleHint h = { .line = { 0 } };
        if (v->hint && v->top.w > 0.0f) ui_title_hint_compute(&h, v->top, v->hint);
        return h.line;
    }
    UiRect s = i < 3 ? v->top : v->bottom, r = at[i];
    if (s.w <= 0.0f || s.h <= 0.0f) return (UiRect){ 0 };
    float k = s.h / 240.0f, x0 = s.x + (s.w - (i < 3 ? 400.0f : 320.0f) * k) * 0.5f;   /* (a wide top screen: in its middle) */
    return (UiRect){ x0 + r.x * k, s.y + r.y * k, r.w * k, r.h * k };
}

static int ui_overlap(UiRect a, UiRect b, float gap) {
    return b.w > 0.0f && b.h > 0.0f && a.x < b.x + b.w + gap && b.x < a.x + a.w + gap && a.y < b.y + b.h + gap && b.y < a.y + a.h + gap;
}

UiRect ui_fps_box(const UiMetrics *m, float text_w) {
    float dp = m->scale, w = text_w + 22.0f * dp;
    return (UiRect){ (float)m->fb_w - m->safe_r - 14.0f * dp - w, m->safe_t + 12.0f * dp, w, 26.0f * dp };
}

/* at the left or right end of this row (0: the window's lower edge, 1: the top screen's, 2: above the copyright line in that,
 * 3: the window's upper edge), pushed along it past the controls there: 1 where it is clear of all texts, and its touch area
 * of what a press is for: the prompt, and with `beside` the whole bottom screen, the game's touch screen; -1 where only the
 * copyright line is in the way. icon: the globe's width */
static int ui_title_globe_at(UiTitleGlobe *g, const UiMetrics *m, const UiTitleView *v, const char *name, const char *key,
                             float px, float icon, int row, int right, int beside) {
    float edge = ui_minf(10.0f * m->scale, 0.015f * (float)(m->fb_w < m->fb_h ? m->fb_w : m->fb_h));
    float name_w = ui_text_width(name, px), key_w = key ? ui_text_width(key, 0.82f * px) + 0.8f * px : 0.0f;
    float w = 0.6f * px + icon + (name_w > 0.0f ? 0.45f * px + name_w : 0.0f) + (key ? 0.6f * px + key_w : 0.0f) + (name_w > 0.0f ? 0.7f : 0.6f) * px;
    float h = 1.8f * px;
    UiRect a = v->area;
    float r = ui_minf(a.x + a.w, (float)m->fb_w - m->safe_r), b = ui_minf(a.y + a.h, (float)m->fb_h - m->safe_b);
    a.x = ui_maxf(a.x, m->safe_l), a.y = ui_maxf(a.y, m->safe_t);
    if (row == 1) b = ui_minf(b, v->top.y + v->top.h);
    if (row == 2) b = ui_minf(b, ui_title_text(v, UI_TITLE_LINE).y - 0.13f * px + edge);
    a.w = r - a.x, a.h = b - a.y;

    UiRect hit = { 0, 0, ui_maxf(w + 1.5f * edge, m->touch_px), ui_maxf(h + 1.5f * edge, m->touch_px) };
    if (hit.w > a.w || hit.h > a.h) return 0;
    hit.x = right ? a.x + a.w - hit.w : a.x;
    hit.y = row == 3 ? a.y : a.y + a.h - hit.h;
    for (int i = 0; i < v->ctl_n; i++)
        if (ui_overlap(hit, v->ctl[i], -0.1f)) {
            hit.x = right ? v->ctl[i].x - hit.w : v->ctl[i].x + v->ctl[i].w;
            i = -1;
            if (hit.x < a.x || hit.x + hit.w > a.x + a.w) return 0;   /* (also ends the search: it only moves one way) */
        }

    UiRect box = { right ? hit.x + hit.w - edge - w : hit.x + edge, row == 3 ? hit.y + edge : hit.y + hit.h - edge - h, w, h };
    int line = 0;
    for (int i = 0; i < UI_TITLE_TEXTS; i++) {
        UiRect t = ui_title_text(v, i);
        if (ui_overlap(box, t, 0.12f * px) || (i >= UI_TITLE_PROMPT && ui_overlap(hit, t, 0.0f))) {
            if (i != UI_TITLE_LINE) return 0;
            line = 1;
        }
    }
    if (ui_overlap(box, v->fps, 0.12f * px) || (beside && ui_overlap(hit, v->bottom, -0.5f))) return 0;
    if (line) return -1;

    float x = box.x + 0.6f * px;
    *g = (UiTitleGlobe){ .box = box, .hit = hit, .px = px, .fb_w = m->fb_w, .fb_h = m->fb_h };
    g->globe = (UiRect){ x, box.y + (h - icon) * 0.5f, icon, icon };
    if (name_w > 0.0f) g->name = (UiRect){ x + icon + 0.45f * px, box.y, name_w, h };
    if (key) g->key = (UiRect){ g->name.x + name_w + 0.6f * px, box.y + 0.25f * px, key_w, h - 0.5f * px };
    return 1;
}

/* the letters of the prompt that starts the game: the port's own, or the picture's "Press A", which is as large beside its screen */
static float ui_title_prompt_px(const UiTitleView *v) {
    if (!v->hint || v->top.w <= 0.0f) return 0.068f * (v->bottom.h > 0.0f ? v->bottom.h : v->top.h);
    UiTitleHint h;
    ui_title_hint_compute(&h, v->top, v->hint);
    return h.px;
}

UI_NOINLINE int ui_title_globe_compute(UiTitleGlobe *g, const UiMetrics *m, const UiTitleView *v, const char *name, const char *key) {
    float small = ui_dp_px(m, ui_text_dp(13.0f)), least = ui_small_px(m);
    if (m->touch_px > 0.0f) small = ui_maxf(small, 0.30f * m->touch_px), least = ui_maxf(least, 0.24f * m->touch_px);
    /* 18 dp, 20 with touch; not larger than the prompt, but as large as the menu's rows; at the least as those, else smaller */
    float rows = ui_maxf(small, v->label_px), large = ui_maxf(ui_minf(1.38f * small, ui_title_prompt_px(v)), rows);
    const float sizes[2][4] = { { large, (large * 2.0f + rows) / 3.0f, (large + rows * 2.0f) / 3.0f, rows }, { small, least } };
    UiMetrics whole = *m;   /* the window's edges too */
    whole.safe_l = whole.safe_t = whole.safe_r = whole.safe_b = 0.0f;
    /* below first: the notices and toasts come at the top. In each row with the key, then without it; the smaller letters only
     * where none has room for the others; then (1) the globe alone; then (2) the same over the edge of a bottom screen that
     * leaves no room; and last (4), where a phone's cut-out and gestures leave none for that either, up to the window's edge:
     * a tap works there.
     * up: the full size with the key above the copyright line, where only that line keeps it from a row. It goes before anything
     * smaller and, on Android, before the full size without the key (an upright phone with a controller) */
    static const signed char rows_at[2][4] = { { 0, 1, 2, -1 }, { 0, 1, 3, 2 } };
    for (int pass = 0; pass < 8; pass++) {
        const UiMetrics *edges = pass < 4 ? m : &whole;
        UiTitleGlobe up = { .fb_w = 0 };
        for (int i = 0; i < 2 * 4 * 2 * 4 * 2; i++) {
            int tight = i / 64, row = rows_at[tight][i / 16 % 4], no_key = i / 8 % 2, alone = pass & 1;
            float px = sizes[tight][i / 2 % 4], icon = ui_maxf(ui_minf(1.2f * px, 1.35f * small), px);   /* grows by 1.15 at most */
            if (row < 0 || px <= 0.0f || (alone && row == 2) || (!no_key && (!key || alone || (tight && px != small)))) continue;
            int full = !tight && i / 2 % 4 == 0, beside = !(pass & 2);
            int at = ui_title_globe_at(g, edges, v, alone ? "" : name, no_key ? NULL : key, px, icon, row, i & 1, beside);
            if (at > 0) {
                if (up.fb_w && (!full || (key && no_key && v->label_px > 0.0f))) *g = up;
                return 1;
            }
            if (at < 0 && full && !alone && !(key && no_key))
                for (int right = 0; right < 2 && !up.fb_w; right++)
                    ui_title_globe_at(&up, edges, v, name, no_key ? NULL : key, px, icon, 2, right, beside);
        }
    }
    memset(g, 0, sizeof *g);
    return 0;
}

/* the lines of a wrapped text of `total` that a box h high shows at px */
int ui_wrap_shown(const UiWrapLines *l, UiRect box, float px, float line_gap) {
    if (box.w <= 8.0f || box.h <= px) return 0;
    float step = px * ui_font_line_height_em() + line_gap, y = ui_font_cap_height_em() * px + 2.0f;
    int n = 0;
    while (n < l->line_count && y + (float)n * step <= box.h) n++;
    return n;
}

UI_NOINLINE const UiWrapLines *ui_text_wrap_kept(const char *s, float px, float max_w) {
    static struct { char s[1024]; int lang, rtl; float px, w; UiWrapLines wl; } kept[4];
    static int next;
    int lang = menu_lang_get();
    for (int i = 0; i < 4; i++)
        if (kept[i].px == px && kept[i].w == max_w && kept[i].lang == lang && kept[i].rtl == g_ui_rtl && !strcmp(kept[i].s, s))
            return &kept[i].wl;
    int i = next;
    next = (next + 1) % 4;
    ui_text_wrap(s, px, max_w, &kept[i].wl);
    kept[i].lang = lang;
    kept[i].rtl = g_ui_rtl;
    kept[i].px = strlen(s) < sizeof kept[i].s ? px : 0.0f;   /* 0: too long to keep */
    kept[i].w = max_w;
    snprintf(kept[i].s, sizeof kept[i].s, "%s", s);
    return &kept[i].wl;
}

UI_NOINLINE void ui_detail_compute(UiDetailLayout *d, const UiWorkspaceLayout *wl, const char *title, int conflict,
                                   int modified, const char *note, const char *help) {
    memset(d, 0, sizeof(*d));
    UiRect dc = wl->detail_card;
    if (!(dc.w > 0.0f && dc.h > 30.0f)) return;
    const UiMetrics *m = &wl->m;
    float dp = m->scale, ip = 10.0f * dp, gap = UI_DETAIL_GAP(m);
    float x = dc.x + ip, w = dc.w - ip * 2.0f, bottom = dc.y + dc.h - ip;
    float px = ui_dp_px(m, ui_text_dp(12.0f)), least = ui_minf(ui_dp_px(m, ui_least_dp(11.0f)), px);
    int tall = dc.h >= 86.0f * dp;
    float title_h = ui_text_width(title, ui_minf(ui_dp_px(m, ui_least_dp(11.0f)), ui_dp_px(m, 14.0f))) <= w ? 20.0f * dp :
                    ui_maxf(34.0f * dp, ui_dp_px(m, ui_least_dp(11.0f)) * ui_font_line_height_em() * 2.0f);   /* (Chinese at 80%) */
    if (note && !note[0]) note = NULL;
    /* 0: as designed; then without the title; then smaller; then without the "Default" pill */
    for (int step = 0; step < 4; step++) {
        float y = dc.y + ip;
        memset(d, 0, sizeof(*d));
        d->px = px;
        d->note_px = d->help_px = step < 2 ? px : least;
        d->tall = tall;
        if (tall && !step) {
            d->title = (UiRect){ x, y, w, title_h };
            y += title_h + 4.0f * dp;
        }
        if (conflict || (modified && tall && !note && step < 3)) {
            d->pill = (UiRect){ x, y, w, (tall ? 22.0f : 18.0f) * dp };
            y += (tall ? 26.0f : 20.0f) * dp;
        }
        int fits = 1;
        if (note && (tall || !conflict)) {
            const UiWrapLines *l = ui_text_wrap_kept(note, d->note_px, w);
            float lines = (float)l->line_count * (d->note_px * ui_font_line_height_em() + gap);
            d->note = (UiRect){ x, y, w, ui_minf(lines, bottom - y) };
            fits = ui_wrap_shown(l, d->note, d->note_px, gap) == l->line_count;
            y += lines + 4.0f * dp;
        }
        if (y < bottom - 4.0f * dp) d->help = (UiRect){ x, y, w, bottom - y };
        if (help && !note && fits) {
            const UiWrapLines *l = ui_text_wrap_kept(help, d->help_px, w);
            fits = ui_wrap_shown(l, d->help, d->help_px, gap) == l->line_count;
        }
        if (fits) return;
    }
}

UI_NOINLINE float ui_slot_px(UiBoxId id, const UiMetrics *m, UiRect in) {
    float dp = m->scale;
    switch (id) {
    case UI_BOX_TOAST: case UI_BOX_ZOOM: case UI_BOX_NOTICE: return ui_maxf(ui_text_dp(13.0f) * dp, ui_text_dp(13.0f));
    case UI_BOX_CARD: case UI_BOX_CARD_TITLE: return ui_maxf(15.0f * dp, 15.0f);
    case UI_BOX_CARD_LINE: return ui_maxf(ui_text_dp(12.0f) * dp, ui_text_dp(12.0f));
    /* sized like the game's own title-screen lettering: it scales with the top screen (not a fixed UI size), so the
     * prompt keeps its proportion from 720p up to 4K */
    case UI_BOX_HINT: return ui_clampf(in.h * 0.068f, 22.0f, 112.0f);
    case UI_BOX_SLOT_STATE: return ui_text_dp(13.0f) * dp;
    case UI_BOX_PREVIEW_NOTE: return ui_text_dp(11.5f) * dp;
    default: return ui_text_dp(10.5f) * dp;   /* the badges */
    }
}

/* a pill as wide as its text with pad on both sides, at most max_w, in the middle of `in` */
static UiRect ui_pill(UiRect in, float y, float w, float max_w, float h) {
    w = ui_minf(w, max_w);
    return (UiRect){ in.x + (in.w - w) * 0.5f, y, w, h };
}
static UiRect ui_inset_x(UiRect r, float left, float right) {
    return (UiRect){ r.x + left, r.y, ui_maxf(r.w - left - right, 0.0f), r.h };
}

UI_NOINLINE void ui_slot_box(UiSlotBox *out, UiBoxId id, const UiMetrics *m, UiRect in, float text_w) {
    float dp = m->scale, ip = 10.0f * dp;
    memset(out, 0, sizeof(*out));
    out->px = ui_slot_px(id, m, in);
    switch (id) {
    case UI_BOX_TOAST:
        out->box = ui_pill(in, m->safe_t + 12.0f * dp, text_w + 34.0f * dp, in.w - m->safe_l - m->safe_r - 28.0f * dp,
                           28.0f * dp);
        out->text = ui_inset_x(out->box, 22.0f * dp, 12.0f * dp);   /* after the dot */
        break;
    case UI_BOX_ZOOM:
        out->box = ui_pill(in, in.h - m->safe_b - 18.0f * dp - 32.0f * dp, text_w + 28.0f * dp,
                           in.w - m->safe_l - m->safe_r - 24.0f * dp, 32.0f * dp);
        out->text = ui_inset_x(out->box, 12.0f * dp, 12.0f * dp);
        break;
    case UI_BOX_NOTICE:
        out->box = ui_pill(in, in.y + 10.0f * dp, text_w + 28.0f * dp, in.w - 16.0f * dp, 28.0f * dp);
        out->text = ui_inset_x(out->box, 12.0f * dp, 12.0f * dp);
        break;
    case UI_BOX_HINT:
        out->box = (UiRect){ in.x, in.y + in.h * 0.835f - out->px, in.w, out->px * 2.0f };
        out->text = ui_inset_x(out->box, 12.0f, 12.0f);
        break;
    case UI_BOX_CARD: case UI_BOX_CARD_TITLE: case UI_BOX_CARD_LINE: {
        float w = ui_clampf(420.0f * dp, 240.0f, in.w - 32.0f * dp), h = 128.0f * dp, pad = 18.0f * dp;
        out->box = (UiRect){ (in.w - w) * 0.5f, (in.h - h) * 0.5f, w, h };
        out->text = (UiRect){ out->box.x + pad, out->box.y + (id == UI_BOX_CARD_LINE ? 82.0f : 14.0f) * dp,
                              w - pad * 2.0f, (id == UI_BOX_CARD_LINE ? 26.0f : 24.0f) * dp };
        break;
    }
    case UI_BOX_BADGE:   /* the text after a dot; no smaller than for the English one */
        out->box = (UiRect){ in.x + ip, in.y + ip, ui_minf(ui_maxf(104.0f * dp, text_w + 24.0f * dp), in.w - ip * 2.0f),
                             18.0f * dp };
        out->text = ui_inset_x(out->box, 18.0f * dp, 6.0f * dp);
        break;
    case UI_BOX_TAG:
        out->box = out->text = ui_inset_x((UiRect){ in.x, in.y + ip, in.w, 18.0f * dp }, 8.0f * dp, ip);
        break;
    case UI_BOX_SLOT_BADGE:
        out->box = (UiRect){ in.x + ip, in.y + ip, ui_minf(text_w + 16.0f * dp, in.w - ip * 2.0f), 18.0f * dp };
        out->text = ui_inset_x(out->box, 8.0f * dp, 8.0f * dp);
        break;
    case UI_BOX_SLOT_STATE: {   /* a frame of the top screen's shape between the badge and the note */
        float top = in.y + ip + 20.0f * dp, note = in.y + in.h - ip - 20.0f * dp;
        UiRect f = ui_fit_aspect((UiRect){ in.x + ip, top, in.w - ip * 2.0f, ui_maxf(note - top - 6.0f * dp, 30.0f * dp) },
                                 400.0f / 240.0f);
        out->box = f;
        out->text = (UiRect){ f.x, f.y + f.h * 0.5f - 9.0f * dp, f.w, 18.0f * dp };
        break;
    }
    case UI_BOX_PREVIEW_NOTE:
        out->box = out->text = in;
        break;
    }
}

float ui_slot_fit_px(UiBoxId id, const UiMetrics *m, UiRect in, float text_w, float room) {
    float px = ui_slot_px(id, m, in), least = ui_least_dp(px <= 11.5f * m->scale ? 10.0f : 11.0f);
    return ui_shrink(px, ui_minf(least * m->scale, px), text_w, room);
}

UI_NOINLINE UiHitResult ui_workspace_hit(const UiWorkspaceLayout *wl, float mx, float my) {
    UiHitResult res = { UI_HIT_NONE, -1, 0.0f };
    if (!ui_in_rect(wl->outer, mx, my)) {
        res.kind = UI_HIT_OUTSIDE;
        return res;
    }
    if (ui_in_rect(wl->close_btn, mx, my)) {
        res.kind = UI_HIT_CLOSE;
        return res;
    }
    for (int s = 0; s < wl->section_count; s++) {
        if (ui_in_rect(wl->section_tab[s], mx, my)) {
            res.kind = UI_HIT_SECTION;
            res.index = s;
            return res;
        }
    }
    if (ui_in_rect(wl->preview_top_frame, mx, my) ||
        ui_in_rect(wl->preview_bot_frame, mx, my) ||
        ui_in_rect(wl->preview_card, mx, my)) {
        res.kind = UI_HIT_PREVIEW;
        return res;
    }
    if (ui_in_rect(wl->scrollbar_track, mx, my)) {
        res.kind = UI_HIT_SCROLLBAR;
        if (wl->scrollbar_track.h > 0.0f)
            res.slider_t = ui_clampf((my - wl->scrollbar_track.y) / wl->scrollbar_track.h, 0.0f, 1.0f);
        return res;
    }
    if (ui_in_rect(wl->body_clip, mx, my)) {
        for (int i = 0; i < wl->row_count; i++) {
            const UiRowLayout *rl = &wl->rows[i];
            if (!rl->active || !ui_in_rect(rl->row, mx, my)) continue;
            res.index = i;
            if (ui_in_rect(rl->confirm_btn, mx, my)) { res.kind = UI_HIT_ROW_CONFIRM; return res; }
            if (ui_in_rect(rl->cancel_btn, mx, my))  { res.kind = UI_HIT_ROW_CANCEL;  return res; }
            if (ui_in_rect(rl->reset_btn, mx, my))   { res.kind = UI_HIT_ROW_RESET;   return res; }
            if (ui_in_rect(rl->dec_btn, mx, my))     { res.kind = UI_HIT_ROW_DEC;     return res; }
            if (ui_in_rect(rl->inc_btn, mx, my))     { res.kind = UI_HIT_ROW_INC;     return res; }
            if (ui_in_rect(rl->slider_track, mx, my)) {
                res.kind = UI_HIT_ROW_SLIDER;
                res.slider_t = ui_clampf((mx - rl->slider_track.x) / rl->slider_track.w, 0.0f, 1.0f);
                return res;
            }
            if (ui_in_rect(rl->value_pill, mx, my))  { res.kind = UI_HIT_ROW_VALUE;   return res; }
            res.kind = UI_HIT_ROW;
            return res;
        }
        res.kind = UI_HIT_BODY;
        return res;
    }
    return res;
}

UI_NOINLINE float ui_workspace_ensure_visible(const UiWorkspaceLayout *wl, int row_idx, float scroll_y) {
    if (row_idx < 0 || row_idx >= wl->row_count || wl->max_scroll_y <= 0.0f)
        return ui_clampf(scroll_y, 0.0f, wl->max_scroll_y);
    float bpad = (wl->m.dp_h < 320.0f ? 4.0f : 8.0f) * wl->m.scale;
    float row_top = wl->rows[row_idx].row.y - wl->body_clip.y + wl->scroll_y;
    float row_bot = row_top + wl->rows[row_idx].row.h + bpad;
    /* a row that is too high for the list with its margins: its middle. The answer is the same for the scroll it gives, but for
     * the rounding: the list stands still, and a question in it can be read and answered */
    float top = row_top - bpad, low = row_bot - wl->body_clip.h;
    float want = low > top ? (top + low) * 0.5f : ui_clampf(scroll_y, low, top);
    if (want < scroll_y - 0.05f || want > scroll_y + 0.05f) scroll_y = want;
    return ui_clampf(scroll_y, 0.0f, wl->max_scroll_y);
}

/* the hint lines the last legend ui_ne_legend draws needs in max_w (with no controller, pad NULL, the keys', else
 * the pad's with its button names: confirm, cancel, alt): 2 where it cannot fit one line at 10 px but splits into
 * two at a comma; else 1 (the keys' legends have none, so a second line they could never use is not reserved:
 * verifier N1) */
static int ui_ne_hint_lines(int arabic, const char *const *pad, float max_w) {
    char b[UI_LEGEND_BYTES];
    if (!pad) ui_fmt(b, sizeof b, "%s", arabic ? TRV(UI_NE_LEGEND_AR_KEYS) : TRV(UI_NE_LEGEND_KEYS));
    else if (arabic) ui_fmt(b, sizeof b, TRFV(UI_NE_LEGEND_AR_PAD), pad[0], pad[1], pad[2]);
    else ui_fmt(b, sizeof b, TRFV(UI_NE_LEGEND_PAD), pad[0], pad[1]);
    if (ui_text_width(b, 10.0f) <= max_w) return 1;
    int second;
    return ui_ne_split2(b, 10.0f, max_w, &second) >= 0 ? 2 : 1;
}

UI_NOINLINE void ui_ne_layout_compute(UiNeLayout *out, const UiMetrics *m) {
    ui_ne_layout_compute_page(out, m, UI_NE_LATIN, NULL);
}

UI_NOINLINE void ui_ne_layout_compute_page(UiNeLayout *out, const UiMetrics *m, int page,
                                           const char *const *pad_names) {
    static const uint16_t NE_ROWS[2][5][16] = {
        {
            u"ABCDEFGHIJKLM",
            u"NOPQRSTUVWXYZ",
            u"abcdefghijklm",
            u"nopqrstuvwxyz",
            u"0123456789.-'!?"
        },
        {   /* in alphabetical order, laid out from the right */
            { 0x0627, 0x0628, 0x062A, 0x062B, 0x062C, 0x062D, 0x062E, 0x062F, 0x0630, 0x0631, 0x0632 },
            { 0x0633, 0x0634, 0x0635, 0x0636, 0x0637, 0x0638, 0x0639, 0x063A, 0x0641, 0x0642, 0x0643 },
            { 0x0644, 0x0645, 0x0646, 0x0647, 0x0648, 0x064A, 0x0629, 0x0649, 0x0621 },
            { 0x0623, 0x0625, 0x0622, 0x0624, 0x0626 },
            u"0123456789.-'!?"
        },
    };
    int arabic = page == UI_NE_ARABIC;
    int has_switch = page != UI_NE_LATIN;
    memset(out, 0, sizeof(*out));
    out->fb_w = m->fb_w;
    out->fb_h = m->fb_h;

    float dp = m->scale;
    float avail_w = ui_maxf((float)m->fb_w - m->safe_l - m->safe_r, 80.0f);
    float avail_h = ui_maxf((float)m->fb_h - m->safe_t - m->safe_b, 80.0f);

    float margin_x = ui_minf(24.0f * dp, avail_w * 0.08f);
    float pw = ui_minf(540.0f * dp, avail_w - margin_x);
    if (pw < 120.0f && avail_w >= 120.0f) pw = avail_w;

    int short_h = (avail_h < 340.0f * dp) ? 1 : 0;
    int show_hint = (avail_h >= 250.0f * dp) ? 1 : 0;
    float pad = (pw < 420.0f * dp ? 10.0f : 16.0f) * dp;
    if (pad * 2.0f > pw * 0.2f) pad = pw * 0.06f;

    float top_pad   = (short_h ? 6.0f  : 12.0f) * dp;
    float title_h   = (short_h ? 18.0f : 24.0f) * dp;
    float gap1      = (short_h ? 4.0f  : 6.0f)  * dp;
    float field_h   = (short_h ? 24.0f : 36.0f) * dp;
    float gap2      = (short_h ? 5.0f  : 10.0f) * dp;
    float kgap      = (pw < 420.0f * dp || short_h) ? 2.5f * dp : 4.0f * dp;
    float act_gap   = (short_h ? 2.0f  : 4.0f)  * dp;
    float hint_gap  = show_hint ? (short_h ? 4.0f : 8.0f) * dp : 0.0f;
    float hint_h    = show_hint ? (short_h ? 16.0f : 18.0f) * dp : 0.0f;
    float bot_pad   = (short_h ? 6.0f  : 8.0f)  * dp;
    float inner_w   = ui_maxf(pw - pad * 2.0f, 20.0f);

    /* round 2 R2: two hint lines where the last legend drawn (with this controller's names, or the keys' with none)
     * cannot fit one at 10 px and can use two; with no controller the keys' fits or cannot split, and the keys keep
     * master's height (verifier N1) */
    int hint_lines = show_hint ? ui_ne_hint_lines(has_switch, pad_names, inner_w) : 1;
    hint_h *= (float)hint_lines;
    /* round 2 R3: the note in its own row under the title where the title row (after the title at menu.c ne_draw's
     * size and a gap) cannot hold the short one at 9 px */
    float title_tw = ui_text_width(TRV(UI_NE_TITLE), ui_maxf(16.0f * dp, 14.0f)) + 12.0f * dp;
    int note_row = has_switch && pw - pad * 2.0f - title_tw < ui_text_width(TRV(UI_NE_NOTE_AR_SHORT), 9.0f);
    float note_h = note_row ? (short_h ? 16.0f : 18.0f) * dp : 0.0f;

    float fixed_v = top_pad + title_h + note_h + gap1 + field_h + gap2 +
                    4.0f * kgap + act_gap + hint_gap + hint_h + bot_pad;
    /* round 3 Q1: that row only where the keys keep their least height (12 px) under it; else no note (the README
     * says it), as at 400x288, 2x density, 150%, where the row pushed the action row off the screen */
    int note_off = note_row && fixed_v + 6.0f * 12.0f > avail_h;
    if (note_off) {
        fixed_v -= note_h;
        note_row = 0;
        note_h = 0.0f;
    }
    float max_ph = ui_maxf(avail_h - (short_h ? 4.0f : 16.0f) * dp, avail_h * 0.96f);
    float kh = ui_clampf((max_ph - fixed_v) / 6.0f, 12.0f, 36.0f * dp);
    if (fixed_v + 6.0f * kh > avail_h && avail_h > fixed_v + 24.0f)
        kh = (avail_h - fixed_v) / 6.0f;
    float ph = fixed_v + 6.0f * kh;

    float px = m->safe_l + (avail_w - pw) * 0.5f;
    float py = m->safe_t + ui_maxf(0.0f, (avail_h - ph) * 0.42f);
    if (py + ph > m->safe_t + avail_h)
        py = ui_maxf(m->safe_t, m->safe_t + avail_h - ph);

    out->outer = (UiRect){ px, py, pw, ph };
    out->title = (UiRect){ px + pad, py + top_pad, pw - pad * 2.0f, title_h };
    if (note_row)   /* its own row, the panel's width */
        out->note = (UiRect){ out->title.x, out->title.y + title_h, out->title.w, note_h };
    else if (has_switch && !note_off)   /* the rest of the title row, after the title and a gap */
        out->note = (UiRect){ out->title.x + (g_ui_rtl ? 0.0f : title_tw), out->title.y, out->title.w - title_tw, title_h };
    out->field = (UiRect){ px + pad, out->title.y + title_h + note_h + gap1, pw - pad * 2.0f, field_h };

    float ky = out->field.y + field_h + gap2;
    for (int row = 0; row < 5; row++) {
        const uint16_t *rs = NE_ROWS[arabic][row];
        int len = 0;
        while (len < 16 && rs[len]) len++;
        int rtl = arabic && row < 4;   /* the Arabic letters start at the right; digits keep their order */
        float max_kw = (inner_w - (float)(len - 1) * kgap) / (float)len;
        if (max_kw < 2.0f) max_kw = inner_w / (float)len;
        float kw = ui_minf(kh, max_kw);
        float rw_tot = (float)len * kw + (float)(len - 1) * kgap;
        float kx = px + (pw - rw_tot) * 0.5f;
        for (int col = 0; col < len && out->nkeys < 68; col++) {
            int idx = out->nkeys++;
            int slot = rtl ? len - 1 - col : col;
            out->keys[idx] = (UiRect){ kx + (float)slot * (kw + kgap), ky, kw, kh };
            out->key_cp[idx] = rs[col];
        }
        ky += kh + (row < 4 ? kgap : act_gap);
    }

    /* Space, Delete, Cancel, OK; with the letter switch in front of them */
    float bgap = (pw < 340.0f * dp) ? 4.0f * dp : 8.0f * dp;
    int nb = has_switch ? 5 : 4;
    /* round 3 Q1: the five buttons' gaps at most a fifth of the row (at 80 px wide and 4.5 dp they took all of it,
     * the buttons none); the four keep master's */
    if (has_switch && 4.0f * bgap > inner_w * 0.2f) bgap = inner_w * 0.05f;
    float bw = (inner_w - (float)(nb - 1) * bgap) / (float)nb;
    float bx = px + pad;
    if (has_switch) {
        out->lang_btn = (UiRect){ bx, ky, bw, kh };
        bx += bw + bgap;
    }
    out->space_btn  = (UiRect){ bx, ky, bw, kh };
    out->del_btn    = (UiRect){ bx + (bw + bgap), ky, bw, kh };
    out->cancel_btn = (UiRect){ bx + 2.0f * (bw + bgap), ky, bw, kh };
    out->ok_btn     = (UiRect){ bx + 3.0f * (bw + bgap), ky, bw, kh };

    if (show_hint)
        out->hint = (UiRect){ px + pad, ky + kh + hint_gap, inner_w, hint_h };
    out->hint_lines = hint_lines;
}

/* the extent of glyph g's ink above (*up) and below (*down) the baseline, in em, folded into *up / *down. Its plane
 * bounds hold half the atlas' distance range and its padding, 2 px, around the ink (tools/gen_menu_font.py) */
static void ui_glyph_ink_y(const UiGlyph *g, int atlas, float *up, float *down) {
    if (g->pb <= g->pt) return;   /* no ink: a space */
    UiAtlasInfo a;
    ui_atlas_info(atlas, &a);
    float inset = (a.px_range * 0.5f + 2.0f) / a.em;
    *up = ui_maxf(*up, -(g->pt + inset));
    *down = ui_maxf(*down, g->pb - inset);
}

/* round 3 Q2: at 300x400, 150% the five buttons were 44.4 px wide and "Delete" and "Cancel" at 18 px overlapped by
 * 7.2 px; one size for every label (the switch's both, so it holds across a page switch), each within 2 px a side.
 * Round 4 W1: and within 1 px of its button's top and bottom, the ink as drawn (centred on the cap height:
 * ui_baseline_center_y); at 800x288, 2x density, 150% the buttons are 10.5 px tall and the switch's Arabic label at
 * 36 px put the final ya's dots at y 290.7-293.3 of 288. */
UI_NOINLINE float ui_ne_button_px(const UiNeLayout *l, float px) {
    const struct { const char *s; UiRect r; } b[6] = {
        { TRV(UI_NE_BTN_SPACE), l->space_btn }, { TRV(UI_NE_BTN_DELETE), l->del_btn },
        { TRV(UI_NE_BTN_CANCEL), l->cancel_btn }, { TRV(UI_NE_BTN_OK), l->ok_btn },
        { UI_NE_BTN_LATIN, l->lang_btn }, { UI_NE_BTN_ARABIC, l->lang_btn },
    };
    float fit = px, up = 0.0f, down = 0.0f;
    for (int i = 0; i < 6; i++) {
        if (b[i].r.w <= 0.0f) continue;   /* no switch */
        float em = ui_text_width(b[i].s, 1.0f);   /* widths scale with the size */
        float avail = ui_maxf(b[i].r.w - 4.0f, b[i].r.w * 0.5f);
        if (em * fit > avail) fit = avail / em * 0.995f;
        uint16_t v[UI_LINE_UNITS];
        int n = ui_text_visual(b[i].s, -1, v, UI_LINE_UNITS), atlas;
        const char *p = b[i].s;
        for (int k = 0; n ? k < n : *p != 0; k++) {
            const UiGlyph *g = ui_glyph(n ? v[k] : ui_utf8_next(&p), &atlas);
            ui_glyph_ink_y(g, atlas, &up, &down);
        }
    }
    /* the ink from the button's middle: the baseline lies half the cap height under it */
    float half_cap = ui_font_cap_height_em() * 0.5f;
    float reach = ui_maxf(up - half_cap, down + half_cap);
    float half_h = ui_maxf(l->space_btn.h * 0.5f - 1.0f, l->space_btn.h * 0.25f);   /* the buttons are one height */
    if (reach * fit > half_h) fit = half_h / reach * 0.995f;
    return fit;
}
