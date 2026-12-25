/* The lookup of the menu's translations (menu_lang.h). ui_layout.c includes this file; a test that builds without
 * ui_layout.c compiles it itself. */
#include "menu_lang.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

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

int menu_lang_english(void) { return g_menu_lang == ML_EN || g_menu_lang_english; }

const char *menu_lang_own_name(int lang) {
    static const char *const name[ML_COUNT] = { "", "English", "Français", "Deutsch", "Italiano", "Español", "العربية",
                                                "Português (Brasil)", "简体中文" };
    return name[lang > ML_AUTO && lang < ML_COUNT ? lang : ML_EN];
}
const char *menu_lang_english_name(int lang) {
    static const char *const name[ML_COUNT] = { "", "English", "French", "German", "Italian", "Spanish", "Arabic",
                                                "Portuguese", "Chinese" };
    return name[lang > ML_AUTO && lang < ML_COUNT ? lang : ML_EN];
}
const char *menu_lang_shown_name(int lang) {
    return g_menu_lang_english ? menu_lang_english_name(lang) : menu_lang_own_name(lang);
}

/* the subtag at *s, and *s behind its separator; its length */
static size_t menu_lang_subtag(const char **s, const char **at) {
    size_t n = strcspn(*s, "_-.@");
    *at = *s;
    *s += n + ((*s)[n] != 0);
    return n;
}

int menu_lang_from_tag(const char *tag) {
    const char *at;
    if (!tag || menu_lang_subtag(&tag, &at) != 2) return ML_AUTO;
    int lang = ML_AUTO;
    for (int i = ML_EN; i < ML_COUNT; i++) if (!strncasecmp(at, menu_lang_key(i), 2)) lang = i;
    if (lang != ML_ZH) return lang;
    int other = 0;
    while (*tag) {   /* the script before the country: zh_Hans_HK is Simplified Chinese */
        size_t n = menu_lang_subtag(&tag, &at);
        if (n == 4 && !strncasecmp(at, "Hans", 4)) return ML_ZH;
        if (n == 4 && !strncasecmp(at, "Hant", 4)) other = 1;
        if (n == 2 && (!strncasecmp(at, "TW", 2) || !strncasecmp(at, "HK", 2) || !strncasecmp(at, "MO", 2))) other = 1;
    }
    return other ? ML_AUTO : ML_ZH;
}

static int menu_lang_locale_set(const char *s) {
    return s && *s && strcmp(s, "C") && strncmp(s, "C.", 2) && strcmp(s, "POSIX");
}

/* Not SDL's list, which passes over LC_ALL. A "C" is skipped rather than obeyed: Steam is said to set LC_ALL=C. */
int menu_lang_linux_list(const char *language, const char *lc_all, const char *lc_messages, const char *lang,
                         char out[][24], int max) {
    const char *base = menu_lang_locale_set(lc_all) ? lc_all : menu_lang_locale_set(lc_messages) ? lc_messages :
                       menu_lang_locale_set(lang) ? lang : NULL;
    int n = 0;
    if (!base) return 0;   /* LANGUAGE counts only beside a locale, as for other programs */
    for (const char *s = language ? language : ""; *s && n < max - 1;) {
        size_t k = strcspn(s, ":");
        if (k) snprintf(out[n++], 24, "%.*s", (int)(k < 23 ? k : 23), s);
        s += k + (s[k] == ':');
    }
    if (n < max) snprintf(out[n++], 24, "%.23s", base);
    return n;
}

/* ALBW_LANGUAGE as the game reads it (sdk/services.c, lang_code and the two before it): a name or a 3DS code; 0: none of the eight */
static int menu_lang_from_variable(const char *s) {
    static const struct { const char *p; int lang; } t[] = {
        { "en", ML_EN }, { "fr", ML_FR }, { "de", ML_DE }, { "ge", ML_DE }, { "it", ML_IT }, { "es", ML_ES }, { "sp", ML_ES },
        { "ar", ML_AR }, { "pt", ML_PT }, { "portuguese", ML_PT }, { "zh", ML_ZH }, { "chinese", ML_ZH } };
    static const char code[] = { ML_AUTO, ML_EN, ML_FR, ML_DE, ML_IT, ML_ES, ML_ZH, ML_AUTO, ML_AUTO, ML_PT };
    while (*s == ' ' || *s == '\t' || *s == '"') s++;
    if (*s >= '0' && *s <= '9') {
        int v = atoi(s);
        return v >= 0 && v < (int)sizeof code ? code[v] : ML_AUTO;
    }
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (!strncasecmp(s, t[i].p, strlen(t[i].p))) return t[i].lang;
    return ML_AUTO;
}

int menu_lang_resolve(int setting, const char *albw_language, int game_language, const char *const *system_tags, int n,
                      const char **why) {
    int lang = setting > ML_AUTO && setting < ML_COUNT ? setting : ML_AUTO;
    *why = "set";
    if (lang) return lang;
    *why = "auto: ALBW_LANGUAGE";
    if (albw_language && (lang = menu_lang_from_variable(albw_language))) return lang;
    *why = "auto: game language";
    if (game_language > ML_AUTO && game_language < ML_COUNT) return game_language;
    *why = "auto: system language";
    for (int i = 0; i < n; i++) if ((lang = menu_lang_from_tag(system_tags[i]))) return lang;
    *why = "auto: no other found";
    return ML_EN;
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
