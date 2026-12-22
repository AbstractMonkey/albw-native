/* The lookup of the menu's translations (menu_lang.c) on the table that tools/gen_menu_lang.py makes of its fixture
 * (tools/tests/menu_lang_fixture: French and Italian), ui_fmt and ui_utf8_trim. run_host_tests.sh compiles menu_lang.c
 * with -DMENU_LANG_DATA="<the fixture's header>". */
#include "menu_lang.h"

#include <stdio.h>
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

int main(void) {
    lookup();
    force_english();
    cut_text();
    if (failures) {
        fprintf(stderr, "menu_lang_test: %d failed\n", failures);
        return 1;
    }
    printf("menu_lang_test: ok\n");
    return 0;
}
