/* The lookup of the menu's translations (menu_lang.c) on the table that tools/gen_menu_lang.py makes of its fixture
 * (tools/tests/menu_lang_fixture: French and Italian), ui_fmt and ui_utf8_trim. run_host_tests.sh compiles menu_lang.c
 * with -DMENU_LANG_DATA="<the fixture's header>". */
#include "menu_lang.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

static void is(const char *what, const char *got, const char *want) {
    if (!strcmp(got, want)) return;
    fprintf(stderr, "menu_lang_test: %s: \"%s\", want \"%s\"\n", what, got, want);
    failures++;
}
static void num(const char *what, int got, int want) {
    if (got == want) return;
    fprintf(stderr, "menu_lang_test: %s: %d, want %d\n", what, got, want);
    failures++;
}

#define NB "\302\240"   /* the no-break space the script puts in */

static void lookup(void) {
    static const char off[] = "Off";
    char buf[80];
    /* English, the start: the argument itself */
    num("the first language", menu_lang_get(), ML_EN);
    num("English is the argument itself", TR(VALUE, off) == off, 1);
    is("English, context", TRC(VALUE, "show fps", "Title"), "Title");
    is("English, table with a context", TRV(NC_(VALUE, "show fps", "Title")), "Title");
    is("English, table", TRV(N_(VALUE, "Off")), "Off");

    menu_lang_set(ML_FR);
    num("French", menu_lang_get(), ML_FR);
    is("found", TR(VALUE, "Off"), "Non");
    is("the first key", TR(HELP, "Brightness of the picture (50% to 150%)."),
       "Luminosité de l'image (de 50" NB "% à 150" NB "%).");
    is("the last key", TRC(VALUE, "show fps", "Title"), "Titre");
    is("quotes", TR(NOTE, "Lost on \"Reset\": are you sure?"), "Perdu avec «" NB "Reset" NB "»" NB ": êtes-vous sûr" NB "?");
    is("table", TRV(N_(VALUE, "Off")), "Non");
    is("table with a context", TRV(NC_(VALUE, "bug report", "Save")), "Créer");
    ui_fmt(buf, sizeof buf, TRF(VALUE, "Slot %d"), 3);
    is("format", buf, "Emplacement 3");
    ui_fmt(buf, sizeof buf, TRFV(NF_(NOTE, "Zoom %d%% saved")), 120);
    is("format with a percent sign", buf, "Zoom 120" NB "% enregistré");
    /* missing: English. A word that only has entries with a context is missing without it, and in another context */
    is("missing", TR(VALUE, "Not in the table"), "Not in the table");
    is("before the first key", TR(VALUE, "A"), "A");
    is("after the last key", TR(VALUE, "zzz"), "zzz");
    is("empty", TR(VALUE, ""), "");
    is("without its context", TR(VALUE, "Title"), "Title");
    is("in another context", TRC(VALUE, "vibration", "Title"), "Title");

    menu_lang_set(ML_IT);
    is("Italian", TR(VALUE, "Off"), "No");
    menu_lang_set(ML_ZH);   /* no file yet */
    is("a language without translations", TR(VALUE, "Off"), "Off");
    menu_lang_set(ML_COUNT);
    num("not a language", menu_lang_get(), ML_EN);
    menu_lang_set(ML_AUTO);
    num("Auto is no language", menu_lang_get(), ML_EN);
    is("the first key", menu_lang_key(ML_AUTO), "auto");
    is("English's key", menu_lang_key(ML_EN), "en");
    is("Arabic's key", menu_lang_key(ML_AR), "ar");
    is("the last key", menu_lang_key(ML_ZH), "zh");
    is("no language's key", menu_lang_key(ML_COUNT), "auto");
}

static void force_english(void) {
    menu_lang_set(ML_FR);
    num("not forced before", menu_lang_force_english(1), 0);
    is("forced", TR(VALUE, "Off"), "Off");
    is("forced, context", TRC(VALUE, "bug report", "Save"), "Save");
    is("forced, format", TRF(VALUE, "Slot %d"), "Slot %d");
    num("the language stays", menu_lang_get(), ML_FR);
    num("forced twice", menu_lang_force_english(1), 1);   /* inside another: it restores what it found */
    num("the inner one ends", menu_lang_force_english(1), 1);
    is("still forced", TR(VALUE, "Off"), "Off");
    num("the outer one ends", menu_lang_force_english(0), 1);
    is("French again", TR(VALUE, "Off"), "Non");
    menu_lang_set(ML_EN);
}

/* s cut to n bytes, then trimmed */
static void trim(const char *s, size_t n, const char *want) {
    char b[64], what[80];
    snprintf(b, sizeof b, "%s", s);
    b[n] = 0;
    ui_utf8_trim(b);
    snprintf(what, sizeof what, "\"%s\" cut to %zu bytes", s, n);
    is(what, b, want);
}

static void cut_text(void) {
    trim("", 0, "");
    trim("abc", 3, "abc");
    trim("é", 2, "é"), trim("é", 1, "");
    trim("a中", 4, "a中"), trim("a中", 3, "a"), trim("a中", 2, "a");
    trim("中文", 6, "中文"), trim("中文", 5, "中"), trim("中文", 4, "中"), trim("中文", 3, "中");
    trim("a😀", 5, "a😀"), trim("a😀", 4, "a"), trim("a😀", 3, "a"), trim("a😀", 2, "a");
    trim("مرحبا", 9, "مرحب");
    trim("a\x80\x80\x80\x80", 5, "a\x80\x80\x80\x80");   /* no start of a character: left alone */

    /* every buffer size: ui_fmt gives the longest start of the text that ends with a whole character, and
     * snprintf's answer (the whole length) */
    static const char all[] = "Écran 中文 é 5";
    for (size_t n = 1; n <= sizeof all; n++) {
        char b[64], want[64], what[40];
        memset(b, 'x', sizeof b);
        num("ui_fmt's answer", ui_fmt(b, n, "%s %s 5", "Écran 中文", "é"), (int)sizeof all - 1);
        snprintf(want, sizeof want, "%s", all);
        size_t end = n - 1;
        while (end && ((unsigned char)all[end] & 0xC0) == 0x80) end--;
        want[end] = 0;
        snprintf(what, sizeof what, "ui_fmt into %zu bytes", n);
        is(what, b, want);
    }
    char half[8], b[32];
    snprintf(half, sizeof half, "%.7s", "中文字");   /* a list cut before, inside a letter */
    ui_fmt(b, sizeof b, "%s", half);
    is("a text that ends in half a character", b, "中文");
    char none = 'x';
    num("no buffer", ui_fmt(&none, 0, "%d", 12), 2);
    num("no buffer is not written", none, 'x');
}

static void tags(void) {
    static const struct { const char *tag; int want; } T[] = {
        { "en", ML_EN }, { "en_GB.UTF-8", ML_EN }, { "fr-CA", ML_FR }, { "DE_at", ML_DE }, { "it_CH", ML_IT }, { "es-419", ML_ES },
        { "ar_EG", ML_AR }, { "pt_PT", ML_PT }, { "pt-BR", ML_PT }, { "de_DE@euro", ML_DE },
        { "zh", ML_ZH }, { "zh_CN", ML_ZH }, { "zh_SG", ML_ZH }, { "zh-MY", ML_ZH }, { "zh_Hans", ML_ZH }, { "zh_Hans_HK", ML_ZH },
        { "zh-hans-TW", ML_ZH }, { "zh_CN.UTF-8", ML_ZH }, { "zh_TW", 0 }, { "zh-HK", 0 }, { "zh_mo", 0 }, { "zh_Hant", 0 },
        { "zh_Hant_CN", 0 }, { "zh_TW.UTF-8", 0 }, { "ja_JP", 0 }, { "est", 0 }, { "arn", 0 }, { "C", 0 }, { "C.UTF-8", 0 },
        { "POSIX", 0 }, { "", 0 }, { "_", 0 }, { NULL, 0 },
    };
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) num(T[i].tag ? T[i].tag : "no tag", menu_lang_from_tag(T[i].tag), T[i].want);
}

static void auto_choice(void) {
    /* SPEC 3.2, "Cases the test holds" */
    static const struct { int setting; const char *var; int game; const char *sys[4]; int want; const char *why; } T[] = {
        { 0, NULL, 0, { "de_DE" }, ML_DE, "auto: system language" },
        { 0, NULL, 0, { "zh_CN", "en_US" }, ML_ZH, "auto: system language" },
        { 0, NULL, 0, { "zh_TW", "ja_JP", "fr_FR" }, ML_FR, "auto: system language" },
        { 0, NULL, 0, { "zh_TW" }, ML_EN, "auto: no other found" },
        { 0, NULL, 0, { "zh_Hans_HK" }, ML_ZH, "auto: system language" },
        { 0, NULL, 0, { "ja_JP" }, ML_EN, "auto: no other found" },
        { 0, NULL, 0, { NULL }, ML_EN, "auto: no other found" },
        { 0, NULL, 0, { "pt_PT" }, ML_PT, "auto: system language" },
        { 0, NULL, ML_IT, { "de_DE" }, ML_IT, "auto: game language" },
        { 0, NULL, ML_EN, { "zh_CN" }, ML_EN, "auto: game language" },
        { 0, NULL, ML_ZH, { "en_US" }, ML_ZH, "auto: game language" },   /* the player's files missing: the choice counts */
        { 0, NULL, ML_DE, { "en_US" }, ML_DE, "auto: game language" },   /* ... or the USA ROM without German */
        { 0, "ar", ML_FR, { "de_DE" }, ML_AR, "auto: ALBW_LANGUAGE" },
        { 0, "9", 0, { "de_DE" }, ML_PT, "auto: ALBW_LANGUAGE" },
        { 0, "6", 0, { "de_DE" }, ML_ZH, "auto: ALBW_LANGUAGE" },
        { 0, "3", 0, { "fr_FR" }, ML_DE, "auto: ALBW_LANGUAGE" },
        { 0, "German", 0, { "fr_FR" }, ML_DE, "auto: ALBW_LANGUAGE" },
        { 0, "Chinese", 0, { "fr_FR" }, ML_ZH, "auto: ALBW_LANGUAGE" },
        { 0, "ru", ML_FR, { "de_DE" }, ML_FR, "auto: game language" },
        { 0, "0", ML_FR, { "de_DE" }, ML_FR, "auto: game language" },
        { 0, "10", 0, { "de_DE" }, ML_DE, "auto: system language" },
        { 0, "xx", 0, { "de_DE" }, ML_DE, "auto: system language" },
        { 0, "", 0, { "de_DE" }, ML_DE, "auto: system language" },
        { ML_EN, "ar", ML_FR, { "zh_CN" }, ML_EN, "set" },
        { ML_ZH, NULL, 0, { "en_US" }, ML_ZH, "set" },
        { ML_COUNT, NULL, 0, { "it" }, ML_IT, "auto: system language" },   /* not a language */
        { 0, NULL, 99, { "it" }, ML_IT, "auto: system language" },
    };
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
        char what[40];
        const char *why = NULL;
        int n = 0;
        while (n < 4 && T[i].sys[n]) n++;
        snprintf(what, sizeof what, "Auto, case %zu", i);
        num(what, menu_lang_resolve(T[i].setting, T[i].var, T[i].game, T[i].sys, n, &why), T[i].want);
        is(what, why, T[i].why);
    }
}

static void linux_list(void) {
    static const struct { const char *language, *lc_all, *lc_messages, *lang, *want; } T[] = {
        { NULL, "C", NULL, "es_ES.UTF-8", "es_ES.UTF-8 " },
        { "fr:en", NULL, NULL, "de_DE", "fr en de_DE " },
        { NULL, "C.UTF-8", NULL, NULL, "" },
        { "fr", NULL, NULL, "C", "" },
        { "", "", "it_IT", "de_DE", "it_IT " },
        { NULL, "pt_BR", "it_IT", "de_DE", "pt_BR " },
        { ":fr::", NULL, NULL, "POSIX", "" },
        { ":fr::en", NULL, NULL, "de", "fr en de " },
        { "a-name-longer-than-its-place-in-the-list", NULL, NULL, "de", "a-name-longer-than-its- de " },
        { "a:b:c:d:e:f:g", NULL, NULL, "de", "a b c de " },   /* the list of four full: the locale stays */
        { NULL, NULL, NULL, NULL, "" },
    };
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
        char out[4][24], got[120] = "", what[40];
        int n = menu_lang_linux_list(T[i].language, T[i].lc_all, T[i].lc_messages, T[i].lang, out, 4);
        for (int k = 0; k < n; k++) strcat(got, out[k]), strcat(got, " ");
        snprintf(what, sizeof what, "Linux list, case %zu", i);
        is(what, got, T[i].want);
    }
}

/* platform.c plat_system_languages (ALBW_SYSTEM_LANGUAGES_BLOCK) as on Linux, then as each of the builds that ask SDL
 * compiles it: Windows with ALBW_WINDOWS alone (windows/build_windows.sh), Android with ALBW_ANDROID alone (tools/link.sh) */
#if defined(ALBW_WINDOWS) || defined(ALBW_ANDROID)
#error "this test defines them itself"
#endif
#define plat_system_languages languages_linux
#include "system_languages_block.inc"
#undef plat_system_languages
typedef struct { const char *language, *country; } SDL_Locale;
static SDL_Locale *locales[5];
static int n_locales, freed;
static SDL_Locale **SDL_GetPreferredLocales(int *n) { *n = n_locales; return n_locales ? locales : NULL; }
static void SDL_free(void *p) { freed += p == (void *)locales; }
#define ALBW_WINDOWS
#define plat_system_languages languages_windows
#include "system_languages_block.inc"
#undef plat_system_languages
#undef ALBW_WINDOWS
#define ALBW_ANDROID
#define plat_system_languages languages_android
#include "system_languages_block.inc"
#undef plat_system_languages
#undef ALBW_ANDROID

static int first_of(char list[][24], int n) {   /* what Auto makes of the list */
    const char *tag[4], *why;
    for (int i = 0; i < n; i++) tag[i] = list[i];
    return menu_lang_resolve(ML_AUTO, NULL, 0, tag, n, &why);
}
static void system_languages(void) {
    char out[4][24];
    static const char *const var[] = { "LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG" }, *const is_[] = { "it:ar", "fr_FR", "de_DE", "es_ES" };
    static const char *const want[] = { "it", "fr_FR", "de_DE", "es_ES" };
    for (int v = 0; v < 4; v++) setenv(var[v], is_[v], 1);
    num("Linux: all four set", languages_linux(out, 4), 3);
    for (int v = 0; v < 4; v++) {   /* without the one before */
        languages_linux(out, 4);
        is(var[v], out[0], want[v]);
        unsetenv(var[v]);
    }
    num("Linux: none set", languages_linux(out, 4), 0);

    num("LANG again", setenv("LANG", "es_ES", 1), 0);   /* what the two below do not look at */
    for (int android = 0; android < 2; android++) {
        int (*const list)(char out[][24], int max) = android ? languages_android : languages_windows;
        const int before = failures;
        SDL_Locale has[] = { { "zh", "TW" }, { NULL, "CH" }, { "de", NULL }, { "fr", "FR" }, { "pt", "BR" } };
        for (int i = 0; i < 5; i++) locales[i] = &has[i];
        n_locales = 5, freed = 0;
        num("SDL's list", list(out, 4), 4);
        is("language and country", out[0], "zh_TW");
        is("a language alone", out[1], "de");
        is("the last one", out[3], "pt_BR");
        num("Traditional Chinese, then German", first_of(out, 4), ML_DE);
        num("a list with less room", list(out, 2), 2);
        has[0].country = "CN";
        num("the list", first_of(out, list(out, 4)), ML_ZH);
        num("SDL's list freed", freed, 3);
        n_locales = 0;
        num("SDL has none", list(out, 4), 0);
        if (failures > before) fprintf(stderr, "menu_lang_test: ... as the %s build compiles it\n", android ? "Android" : "Windows");
    }
    unsetenv("LANG");
}

static void names(void) {
    static const char *const own[ML_COUNT] = { "", "English", "Français", "Deutsch", "Italiano", "Español", "العربية",
                                               "Português (Brasil)", "简体中文" };
    menu_lang_set(ML_FR);
    for (int l = ML_EN; l < ML_COUNT; l++) is("own name", menu_lang_own_name(l), own[l]), is("shown", menu_lang_shown_name(l), own[l]);
    is("no language's name", menu_lang_own_name(ML_COUNT), "English");
    menu_lang_force_english(1);   /* the bug report */
    is("Chinese while English is forced", menu_lang_shown_name(ML_ZH), "Chinese");
    is("Portuguese while English is forced", menu_lang_shown_name(ML_PT), "Portuguese");
    is("the own name stays", menu_lang_own_name(ML_ZH), own[ML_ZH]);
    menu_lang_force_english(0);
    menu_lang_set(ML_EN);
}

int main(void) {
    lookup();
    force_english();
    cut_text();
    tags();
    auto_choice();
    linux_list();
    system_languages();
    names();
    if (failures) {
        fprintf(stderr, "menu_lang_test: %d failed\n", failures);
        return 1;
    }
    printf("menu_lang_test: ok\n");
    return 0;
}
