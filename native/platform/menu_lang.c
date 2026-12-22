/* The lookup of the menu's translations (menu_lang.h). ui_layout.c includes this file; a test that builds without
 * ui_layout.c compiles it itself. */
#include "menu_lang.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef MENU_LANG_DATA   /* menu_lang_test.c: a table of its own */
#include MENU_LANG_DATA
#else
#include "menu_lang_data.h"
#endif

static int g_menu_lang = ML_EN;
static int g_menu_lang_english;   /* menu_lang_force_english */

void menu_lang_set(int lang) { g_menu_lang = lang > ML_AUTO && lang < ML_COUNT ? lang : ML_EN; }
int menu_lang_get(void) { return g_menu_lang; }
const char *menu_lang_key(int lang) {
    static const char *const key[ML_COUNT] = { "auto", "en", "fr", "de", "it", "es", "ar", "pt", "zh" };
    return key[lang > ML_AUTO && lang < ML_COUNT ? lang : ML_AUTO];
}

int menu_lang_force_english(int on) {
    int before = g_menu_lang_english;
    g_menu_lang_english = on != 0;
    return before;
}

/* the translation of key, else other */
static const char *menu_lang_find(const char *key, const char *other) {
    if (g_menu_lang == ML_EN || g_menu_lang_english) return other;
    int lo = 0, hi = MENU_LANG_TEXTS - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2, c = strcmp(key, menu_lang_keys + menu_lang_key_at[mid]);
        if (!c) {
            uint32_t at = menu_lang_text_at[g_menu_lang][mid];   /* 0: not translated */
            return at ? menu_lang_text + at : other;
        }
        if (c < 0) hi = mid - 1;
        else lo = mid + 1;
    }
    return other;
}

const char *albw_tr(const char *en) { return menu_lang_find(en, en); }
const char *albw_trf(const char *en) { return menu_lang_find(en, en); }

const char *albw_trc(const char *key) {
    const char *mark = strchr(key, '\004');
    return menu_lang_find(key, mark ? mark + 1 : key);
}

void ui_utf8_trim(char *s) {
    size_t n = strlen(s), i = n;
    while (i && n - i < 3 && ((unsigned char)s[i - 1] & 0xC0u) == 0x80u) i--;
    if (!i) return;
    unsigned char lead = (unsigned char)s[i - 1];
    size_t len = lead >= 0xF0u ? 4 : lead >= 0xE0u ? 3 : lead >= 0xC0u ? 2 : 1;
    if (n - i + 1 < len) s[i - 1] = 0;
}

int ui_fmt(char *buf, size_t n, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(buf, n, fmt, ap);
    va_end(ap);
    if (n && k >= 0) ui_utf8_trim(buf);   /* also what an argument was cut to before */
    return k;
}
