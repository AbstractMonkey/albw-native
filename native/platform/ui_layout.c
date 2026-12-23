/* Pure-C implementation of adaptive UI layout, MTSDF atlas unpacking, and hit-testing. */
#include "ui_layout.h"
#include "menu_font.h"
#include "menu_font_ar.h"   /* Name Entry's Arabic letters */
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

const UiGlyph *ui_font_ar_glyph(uint32_t cp) {
    int lo = 0;
    int hi = MENU_FONT_AR_GLYPH_COUNT - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        uint32_t mcp = ui_font_ar_glyphs[mid].cp;
        if (mcp == cp) return &ui_font_ar_glyphs[mid];
        if (mcp < cp) lo = mid + 1;
        else hi = mid - 1;
    }
    return NULL;
}

UI_NOINLINE int ui_font_ar_decompress_rgba(uint8_t *dst_rgba, int dst_bytes) {
    const int npx = MENU_FONT_AR_ATLAS_W * MENU_FONT_AR_ATLAS_H;
    if (!dst_rgba || dst_bytes < npx * 4 || npx != MENU_FONT_AR_PLANE_BYTES) return 0;
    /* the plane goes in the last quarter, then spreads forward: pixel i reads plane byte i at 3 * npx + i,
     * which the writes of pixels 0 .. i - 1 (bytes 0 .. 4 * i - 1) have not reached */
    uint8_t *plane = dst_rgba + (size_t)npx * 3;
    if (!ui_lz4_decode_block(ui_font_ar_atlas_lz4, MENU_FONT_AR_LZ4_BYTES, plane, npx)) return 0;
    for (int i = 0; i < npx; i++) {
        uint8_t v = plane[i];
        dst_rgba[i * 4 + 0] = v;
        dst_rgba[i * 4 + 1] = v;
        dst_rgba[i * 4 + 2] = v;
        dst_rgba[i * 4 + 3] = v;
    }
    return 1;
}

float ui_text_width_n(const char *s, int max_bytes, float px) {
    if (!s || max_bytes == 0 || px <= 0.0f) return 0.0f;
    const char *end = max_bytes > 0 ? s + max_bytes : NULL;
    const char *p = s;
    float x = 0.0f;
    uint32_t prev = 0u;
    while ((!end || p < end) && *p) {
        uint32_t cp = ui_utf8_next_n(&p, end);
        if (cp == '\n' || cp == '\r') break;
        x += ui_font_kern(prev, cp) * px;
        x += ui_font_glyph(cp)->adv * px;
        prev = cp;
    }
    return x;
}

float ui_text_width(const char *s, float px) {
    return ui_text_width_n(s, -1, px);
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

void ui_state_date(char *buf, size_t n, int64_t when, int older) {
    char date[UI_VALUE_BYTES];
    struct tm tm;
    time_t w = (time_t)when;
    if (localtime_r(&w, &tm))
        ui_fmt(date, sizeof date, "%04d-%02d-%02d %02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
    else   /* a time the C library cannot map */
        /* TR: when a save state was made */
        ui_fmt(date, sizeof date, "%s", TR(VALUE, "unknown date"));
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
        ui_fmt(buf, n, TRF(TOAST, "Save state %d failed: %s"), slot + 1, why);
        return 2;
    case SS_NOTE_SAVE_REFUSED:
        /* TR: no save state can be made until the game is started again; %d is the slot, %s the reason in English, e.g.
         * "range table overflow (1 dropped, limit 256)" */
        ui_fmt(buf, n, TRF(TOAST, "Cannot save state %d: %s"), slot + 1, why);
        return 2;
    case SS_NOTE_LOAD_EMPTY:
        /* TR: %d is the save-state slot, which holds nothing */
        ui_fmt(buf, n, TRF(TOAST, "Cannot load state %d: empty"), slot + 1);
        return 2;
    case SS_NOTE_LOAD_FAILED:
        /* TR: %d is the save-state slot, %s the reason in English, e.g. "damaged state (renderer)" */
        ui_fmt(buf, n, TRF(TOAST, "Cannot load state %d: %s"), slot + 1, why);
        return 2;
    case SS_NOTE_SAVE_NOT_NOW:
        /* TR: a save state cannot be made at this moment, a little later it can; %d is its slot, %s the reason in English,
         * e.g. "thread 3 is busy: file" */
        ui_fmt(buf, n, TRF(TOAST, "Cannot save state %d now: %s"), slot + 1, why);
        return 2;
    case SS_NOTE_LOAD_NOT_NOW:
        /* TR: a save state cannot be loaded at this moment, a little later it can; %d is its slot, %s the reason in
         * English, e.g. "thread 3 is busy: file" */
        ui_fmt(buf, n, TRF(TOAST, "Cannot load state %d now: %s"), slot + 1, why);
        return 2;
    case SS_NOTE_UNAVAILABLE:
        /* TR: %s is the reason in English, e.g. "out of memory" */
        ui_fmt(buf, n, TRF(TOAST, "Save states unavailable: %s"), why);
        return 2;
    }
    return 0;
}

/* s split after the ", " that leaves both lines within max_w at px, the longer one the shortest: the length of
 * the first line (with the comma), else -1 */
static int ui_ne_split2(const char *s, float px, float max_w) {
    int best = -1;
    float best_w = max_w;
    for (const char *p = strstr(s, ", "); p; p = strstr(p + 2, ", ")) {
        int cut = (int)(p - s) + 1;
        float w = ui_maxf(ui_text_width_n(s, cut, px), ui_text_width(s + cut + 1, px));
        if (w <= best_w) best = cut, best_w = w;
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
            int cut = ui_ne_split2(all[k], q, max_w);
            if (cut >= 0) {
                if (n) ui_fmt(buf, n, "%.*s\n%s", cut, all[k], all[k] + cut + 1);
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

UI_NOINLINE void ui_text_wrap(const char *s, float px, float max_w, UiWrapLines *out) {
    memset(out, 0, sizeof(*out));
    if (!s || !*s || px <= 0.0f) return;
    if (max_w <= px) max_w = px * 4.0f;

    int total_len = (int)strlen(s);
    int line_start = 0;
    while (line_start < total_len && out->line_count < UI_WRAP_MAX_LINES) {
        while (line_start < total_len && s[line_start] == ' ') line_start++;
        if (line_start >= total_len) break;

        if (s[line_start] == '\n') {
            line_start++;
            continue;
        }

        const char *p = s + line_start;
        float w = 0.0f;
        uint32_t prev = 0u;
        int last_space = -1;
        int break_pos = -1;
        float width_at_space = 0.0f;

        while (*p && *p != '\n') {
            int cur_off = (int)(p - s);
            const char *next_p = p;
            uint32_t cp = ui_utf8_next(&next_p);
            float kw = ui_font_kern(prev, cp) * px;
            float gw = ui_font_glyph(cp)->adv * px;
            if (cur_off > line_start && (w + kw + gw) > max_w) {
                if (last_space > line_start) {
                    break_pos = last_space;
                    w = width_at_space;
                } else {
                    break_pos = cur_off;
                }
                break;
            }
            w += kw + gw;
            if (cp == ' ') {
                last_space = cur_off;
                width_at_space = w - gw;
            }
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

UI_NOINLINE void ui_compute_metrics(UiMetrics *m, int fb_w, int fb_h,
                                    float pixel_density, float display_scale,
                                    int ui_scale_pct, int has_touch, int is_handheld,
                                    int safe_l, int safe_t, int safe_r, int safe_b) {
    memset(m, 0, sizeof(*m));
    m->fb_w = ui_maxi(fb_w, 1);
    m->fb_h = ui_maxi(fb_h, 1);
    m->has_touch = has_touch ? 1 : 0;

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

    m->scale = s;
    m->dp_w = (float)m->fb_w / s;
    m->dp_h = (float)m->fb_h / s;
    m->body_px = ui_maxf(14.0f * s, 14.0f);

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
    float edge = (short_vp ? 4.0f : (m->bp == UI_BP_COMPACT ? 8.0f : 16.0f)) * dp;
    float ux0 = m->safe_l + edge;
    float uy0 = m->safe_t + edge;
    float ux1 = (float)m->fb_w - m->safe_r - edge;
    float uy1 = (float)m->fb_h - m->safe_b - edge;
    float avail_w = ui_maxf(ux1 - ux0, 160.0f);
    float avail_h = ui_maxf(uy1 - uy0, 100.0f);

    float max_w = m->bp == UI_BP_DESKTOP ? 1080.0f * dp : (m->bp == UI_BP_HANDHELD ? 940.0f * dp : 560.0f * dp);
    float max_h = m->bp == UI_BP_DESKTOP ? 670.0f * dp : (m->bp == UI_BP_HANDHELD ? 620.0f * dp : avail_h);
    float ow = ui_minf(avail_w, max_w);
    float oh = ui_minf(avail_h, max_h);
    wl->outer = (UiRect){ ux0 + (avail_w - ow) * 0.5f, uy0 + (avail_h - oh) * 0.5f, ow, oh };

    float opad = (short_vp ? 6.0f : (m->bp == UI_BP_COMPACT ? 10.0f : 16.0f)) * dp;
    float header_h = (short_vp ? 26.0f : (m->bp == UI_BP_COMPACT ? 42.0f : 44.0f)) * dp;
    float footer_h = (short_vp ? 22.0f : (m->bp == UI_BP_COMPACT ? 34.0f : 36.0f)) * dp;
    float gap = (short_vp ? 4.0f : (m->bp == UI_BP_COMPACT ? 8.0f : 12.0f)) * dp;

    wl->header = (UiRect){ wl->outer.x + opad, wl->outer.y + opad * 0.75f, ow - opad * 2.0f, header_h };
    float close_sz = (short_vp ? 22.0f : ((m->has_touch || m->bp == UI_BP_COMPACT) ? 36.0f : 30.0f)) * dp;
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
        int two_rows = (!short_vp && mid.w < 420.0f * dp) ? 1 : 0;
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
            float d_h = 72.0f * dp;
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
    wl->total_content_h = wl->row_count > 0
        ? (float)wl->row_count * wl->row_h + (float)(wl->row_count - 1) * wl->row_gap + bpad * 2.0f
        : bpad * 2.0f;

    wl->max_scroll_y = ui_maxf(0.0f, wl->total_content_h - clip_h);
    wl->scroll_y = ui_clampf(scroll_y, 0.0f, wl->max_scroll_y);

    int has_scroll = wl->max_scroll_y > 1.0f;
    float sb_w = has_scroll ? 10.0f * dp : 0.0f;
    wl->body_clip = (UiRect){
        wl->body.x + 2.0f * dp,
        wl->body.y + 2.0f * dp,
        ui_maxf(wl->body.w - 4.0f * dp - (has_scroll ? sb_w + 4.0f * dp : 0.0f), 40.0f),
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

    float step_sz = (m->bp == UI_BP_COMPACT || m->has_touch ? 30.0f : 26.0f) * dp;
    float btn_h = (m->bp == UI_BP_COMPACT ? 28.0f : (m->has_touch ? 32.0f : 26.0f)) * dp;
    float reset_w = (m->bp == UI_BP_COMPACT || m->has_touch ? 28.0f : 24.0f) * dp;
    if (short_vp) {
        btn_h = ui_minf(btn_h, ui_maxf(16.0f * dp, wl->row_h - 4.0f * dp));
        step_sz = ui_minf(step_sz, btn_h);
        reset_w = ui_minf(reset_w, btn_h);
    }

    for (int i = 0; i < wl->row_count; i++) {
        UiRowLayout *rl = &wl->rows[i];
        rl->spec = specs ? specs[i] : (UiRowSpec){ UI_ROW_ACTION, 1, 0, 0, 0, 0, 0.0f, 0 };
        float ry = wl->body_clip.y + bpad + (float)i * (wl->row_h + wl->row_gap) - wl->scroll_y;
        float rx = wl->body_clip.x + bpad;
        float rw = ui_maxf(wl->body_clip.w - bpad * 2.0f, 80.0f);
        rl->row = (UiRect){ rx, ry, rw, wl->row_h };
        rl->active = (ry + wl->row_h >= wl->body_clip.y - 2.0f) && (ry <= wl->body_clip.y + wl->body_clip.h + 2.0f);

        /* Keep arrows stationary while browsing. A second click on either
         * arrow must never land on Restart, even after the debounce time. */
        if (rl->spec.kind == UI_ROW_RESTART_CYCLE) {
            float gap = 4.0f * dp;
            float left = rx + 10.0f * dp, right = rx + rw - 10.0f * dp;
            float cy = compact_rows ? ry + 32.0f * dp : ry + (wl->row_h - btn_h) * 0.5f;
            float available = right - left;
            if (!compact_rows) available -= ui_minf(96.0f * dp, available * 0.40f);
            float step = ui_minf(step_sz, available * 0.16f);
            float w = ui_minf(78.0f * dp, (available - 2 * step - 3 * gap) * 0.5f);
            float x = right - step - gap - 2 * w - gap;
            rl->inc_btn = (UiRect){ right - step, cy, step, btn_h };
            rl->dec_btn = (UiRect){ x - gap - step, cy, step, btn_h };
            if (rl->spec.armed) {
                rl->confirm_btn = (UiRect){ x, cy, w, btn_h };
                rl->cancel_btn = (UiRect){ x + w + gap, cy, w, btn_h };
            } else {
                float width = 2 * w + gap;
                if (rl->spec.modified) {
                    float reset = ui_minf(reset_w, width * 0.30f);
                    width -= reset + gap;
                    rl->reset_btn = (UiRect){ x + width + gap, cy, reset, btn_h };
                }
                rl->value_pill = (UiRect){ x, cy, width, btn_h };
            }
            rl->label = compact_rows ? (UiRect){ left, ry + 2 * dp, right - left, 28 * dp }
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
                has_bot ? 28.0f * dp : wl->row_h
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
                    rl->value_pill = (UiRect){ right_cur - vw, cy, vw, btn_h };
                }
            }
            continue;
        }

        float cy = ry + (wl->row_h - btn_h) * 0.5f;
        float right_cursor = rx + rw - 10.0f * dp;

        if (rl->spec.armed) {
            float cw = ui_minf(82.0f * dp, rw * 0.24f);
            float xw = ui_minf(78.0f * dp, rw * 0.22f);
            rl->cancel_btn = (UiRect){ right_cursor - xw, cy, xw, btn_h };
            right_cursor = rl->cancel_btn.x - 6.0f * dp;
            rl->confirm_btn = (UiRect){ right_cursor - cw, cy, cw, btn_h };
            right_cursor = rl->confirm_btn.x - 8.0f * dp;
        } else if (rl->spec.has_slider) {
            float tw = ui_clampf(rw * 0.24f, 64.0f * dp, 128.0f * dp);
            float vw = ui_minf(56.0f * dp, rw * 0.16f);
            rl->inc_btn = (UiRect){ right_cursor - step_sz, cy, step_sz, btn_h };
            right_cursor = rl->inc_btn.x - 4.0f * dp;
            rl->value_pill = (UiRect){ right_cursor - vw, cy, vw, btn_h };
            right_cursor = rl->value_pill.x - 6.0f * dp;
            rl->slider_track = (UiRect){ right_cursor - tw, cy, tw, btn_h };
            right_cursor = rl->slider_track.x - 4.0f * dp;
            rl->dec_btn = (UiRect){ right_cursor - step_sz, cy, step_sz, btn_h };
            right_cursor = rl->dec_btn.x - 6.0f * dp;
        } else if (rl->spec.has_stepper) {
            float vw = ui_clampf(rw * 0.26f, 76.0f * dp, 148.0f * dp);
            rl->inc_btn = (UiRect){ right_cursor - step_sz, cy, step_sz, btn_h };
            right_cursor = rl->inc_btn.x - 4.0f * dp;
            rl->value_pill = (UiRect){ right_cursor - vw, cy, vw, btn_h };
            right_cursor = rl->value_pill.x - 4.0f * dp;
            rl->dec_btn = (UiRect){ right_cursor - step_sz, cy, step_sz, btn_h };
            right_cursor = rl->dec_btn.x - 6.0f * dp;
        } else if (rl->spec.kind != UI_ROW_ACTION) {
            float vw = ui_clampf(rw * 0.30f, 72.0f * dp, 152.0f * dp);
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

UI_NOINLINE void ui_detail_compute(UiDetailLayout *d, const UiWorkspaceLayout *wl, int conflict, int modified,
                                   int note) {
    memset(d, 0, sizeof(*d));
    UiRect dc = wl->detail_card;
    if (!(dc.w > 0.0f && dc.h > 30.0f)) return;
    float dp = wl->m.scale, ip = 10.0f * dp;
    float x = dc.x + ip, y = dc.y + ip, w = dc.w - ip * 2.0f;
    d->tall = dc.h >= 86.0f * dp;
    if (d->tall) {
        d->title = (UiRect){ x, y, w, 20.0f * dp };
        y += 24.0f * dp;
        if (conflict || modified) {
            d->pill = (UiRect){ x, y, w, 22.0f * dp };
            y += 26.0f * dp;
        }
        if (note) {
            d->note = (UiRect){ x, y, w, 20.0f * dp };
            y += 22.0f * dp;
        }
    } else if (conflict || note) {
        UiRect line = { x, y, w, 18.0f * dp };
        if (conflict) d->pill = line;
        else d->note = line;
        y += 20.0f * dp;
    }
    if (y < dc.y + dc.h - 14.0f * dp) d->help = (UiRect){ x, y, w, (dc.y + dc.h - ip) - y };
}

UI_NOINLINE float ui_slot_px(UiBoxId id, const UiMetrics *m, UiRect in) {
    float dp = m->scale;
    switch (id) {
    case UI_BOX_TOAST: case UI_BOX_ZOOM: case UI_BOX_NOTICE: return ui_maxf(13.0f * dp, 13.0f);
    case UI_BOX_CARD: case UI_BOX_CARD_TITLE: return ui_maxf(15.0f * dp, 15.0f);
    case UI_BOX_CARD_LINE: return ui_maxf(12.0f * dp, 12.0f);
    /* sized like the game's own title-screen lettering: it scales with the top screen (not a fixed UI size), so the
     * prompt keeps its proportion from 720p up to 4K */
    case UI_BOX_HINT: return ui_clampf(in.h * 0.068f, 22.0f, 112.0f);
    case UI_BOX_SLOT_STATE: return 13.0f * dp;
    case UI_BOX_PREVIEW_NOTE: return 11.5f * dp;
    default: return 10.5f * dp;   /* the badges */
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
    float row_top = bpad + (float)row_idx * (wl->row_h + wl->row_gap);
    float row_bot = row_top + wl->row_h + bpad;
    if (row_top - bpad < scroll_y)
        scroll_y = ui_maxf(0.0f, row_top - bpad);
    else if (row_bot > scroll_y + wl->body_clip.h)
        scroll_y = row_bot - wl->body_clip.h;
    return ui_clampf(scroll_y, 0.0f, wl->max_scroll_y);
}

/* the hint lines the last legend ui_ne_legend draws needs in max_w (with no controller, pad NULL, the keys', else
 * the pad's with its button names: confirm, cancel, alt): 2 where it cannot fit one line at 10 px but splits into
 * two at its ", "; else 1 (the keys' legends have no ", ", so a second line they could never use is not reserved:
 * verifier N1) */
static int ui_ne_hint_lines(int arabic, const char *const *pad, float max_w) {
    char b[UI_LEGEND_BYTES];
    if (!pad) ui_fmt(b, sizeof b, "%s", arabic ? TRV(UI_NE_LEGEND_AR_KEYS) : TRV(UI_NE_LEGEND_KEYS));
    else if (arabic) ui_fmt(b, sizeof b, TRFV(UI_NE_LEGEND_AR_PAD), pad[0], pad[1], pad[2]);
    else ui_fmt(b, sizeof b, TRFV(UI_NE_LEGEND_PAD), pad[0], pad[1]);
    if (ui_text_width(b, 10.0f) <= max_w) return 1;
    return ui_ne_split2(b, 10.0f, max_w) >= 0 ? 2 : 1;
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
        out->note = (UiRect){ out->title.x + title_tw, out->title.y, out->title.w - title_tw, title_h };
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

/* a glyph's ink inside its plane bounds: they hold half the atlas' distance range and its padding around it, 2 + 2 px
 * of the 27 px em in both atlases (tools/gen_menu_font.py) */
#define UI_GLYPH_INK_INSET_EM ((MENU_FONT_PX_RANGE * 0.5f + 2.0f) / MENU_FONT_SIZE)

/* the extent of glyph g's ink above (*up) and below (*down) the baseline, in em, folded into *up / *down */
static void ui_glyph_ink_y(const UiGlyph *g, float *up, float *down) {
    if (!g || g->pb <= g->pt) return;   /* no ink: a space */
    *up = ui_maxf(*up, -(g->pt + UI_GLYPH_INK_INSET_EM));
    *down = ui_maxf(*down, g->pb - UI_GLYPH_INK_INSET_EM);
}

/* round 3 Q2: at 300x400, 150% the five buttons were 44.4 px wide and "Delete" and "Cancel" at 18 px overlapped by
 * 7.2 px; one size for every label (the switch's both, so it holds across a page switch), each within 2 px a side.
 * Round 4 W1: and within 1 px of its button's top and bottom, the ink as drawn (centred on the cap height:
 * ui_baseline_center_y); at 800x288, 2x density, 150% the buttons are 10.5 px tall and the switch's Arabic label at
 * 36 px put the final ya's dots at y 290.7-293.3 of 288. The Latin page's four keep px, as on master, short buttons
 * or not. */
UI_NOINLINE float ui_ne_button_px(const UiNeLayout *l, float px) {
    if (l->lang_btn.w <= 0.0f) return px;   /* the Latin page's four: master's */
    static const uint16_t arabic[] = UI_NE_BTN_ARABIC_VIS;
    float ar_em = 0.0f, up = 0.0f, down = 0.0f;
    for (size_t i = 0; i < sizeof arabic / sizeof arabic[0]; i++) {
        const UiGlyph *g = ui_font_ar_glyph(arabic[i]);
        if (!g) g = ui_font_glyph(arabic[i]);
        ar_em += g->adv;
        ui_glyph_ink_y(g, &up, &down);
    }
    const struct { const char *s; UiRect r; } b[5] = {
        { UI_NE_BTN_LATIN, l->lang_btn }, { TRV(UI_NE_BTN_SPACE), l->space_btn }, { TRV(UI_NE_BTN_DELETE), l->del_btn },
        { TRV(UI_NE_BTN_CANCEL), l->cancel_btn }, { TRV(UI_NE_BTN_OK), l->ok_btn },
    };
    float fit = px;
    for (int i = 0; i < 5; i++) {
        float em = ui_text_width(b[i].s, 1.0f);   /* widths scale with the size */
        if (i == 0) em = ui_maxf(em, ar_em);
        float avail = ui_maxf(b[i].r.w - 4.0f, b[i].r.w * 0.5f);
        if (em > 0.0f && em * fit > avail) fit = avail / em * 0.995f;
        for (const char *c = b[i].s; *c; c++) ui_glyph_ink_y(ui_font_glyph((unsigned char)*c), &up, &down);
    }
    /* the ink from the button's middle: the baseline lies half the cap height under it */
    float half_cap = ui_font_cap_height_em() * 0.5f;
    float reach = ui_maxf(up - half_cap, down + half_cap);
    float half_h = ui_maxf(l->space_btn.h * 0.5f - 1.0f, l->space_btn.h * 0.25f);   /* the five are one height */
    if (reach > 0.0f && reach * fit > half_h) fit = half_h / reach * 0.995f;
    return fit;
}
