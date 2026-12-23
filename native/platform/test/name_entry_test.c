/* Name Entry's editing (menu.c ALBW_NE_EDIT_BLOCK, extracted by tools/run_host_tests.sh; Codex review F6): the
 * letters of the game's font only (name_chars.c), the limit in letters (code points, two UTF-8 bytes for an accented
 * or Arabic one), a refused key changes nothing, a combining mark joins only the letter typed right before it, Delete
 * takes a whole letter, the D-pad cycle wraps through the Arabic keypad's letters, broken UTF-8 is dropped. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "name_chars.h"
#include "ui_layout.h"

static char g_ne_text[128], g_ne_old[128];
static unsigned g_ne_max;
static int g_ne_fresh, g_ne_font, g_ne_base, g_ne_arabic_ok, g_ne_page;

#include "ne_edit_block.inc"

static void reset(const char *s, unsigned max, int font, int page) {
    ne_begin(s, max, font);
    g_ne_fresh = 0;
    g_ne_page = page;
}

#define IS(want) do { if (strcmp(g_ne_text, want)) { fprintf(stderr, "name_entry_test.c:%d: \"%s\", want \"%s\"\n", \
    __LINE__, g_ne_text, want); return 1; } } while (0)

/* the default name with nothing typed yet, and then one or two text events */
static void fresh(int font, const char *event1, const char *event2) {
    ne_begin("Link", 10, font);
    ne_type(event1);
    ne_type(event2);
}
/* s typed, then one or two text events */
static void after(const char *s, int font, const char *event1, const char *event2) {
    ne_begin("Link", 10, font);
    ne_type(s);
    ne_type(event1);
    ne_type(event2);
}

#define ACUTE "\xCC\x81"       /* U+0301 */
#define DIAERESIS "\xCC\x88"   /* U+0308 */
#define TILDE "\xCC\x83"       /* U+0303 */

/* the letters of each font */
static int letters(void) {
    /* the ROM's own font */
    after("Zoë", NAME_FONT_STOCK, "", "");
    IS("Zoë");
    ne_del();
    ne_type("é");
    IS("Zoé");
    after("ÀÉÎýñçüßœÿ", NAME_FONT_STOCK, "ã", "");   /* no y with acute in the name box's font */
    IS("ÀÉÎñçüßœÿã");                                 /* ten letters of two bytes each */
    assert(ne_letters(g_ne_text) == 10 && strlen(g_ne_text) == 20);
    ne_type("x");
    IS("ÀÉÎñçüßœÿã");
    after("JOÃO", NAME_FONT_STOCK, "", "");
    IS("JOÃO");
    after("a@%\\ع", NAME_FONT_STOCK, "", "");
    IS("a");
    for (uint32_t cp = 0xC0; cp < 0x180; cp++)        /* the D-pad cycle goes on from any accented letter */
        for (int d = -1; d <= 1; d += 2) {
            if (!name_cp_allowed(NAME_FONT_STOCK, cp)) continue;
            reset("Zo", 10, NAME_FONT_STOCK, UI_NE_LATIN);
            ne_add(cp);
            assert(ne_letters(g_ne_text) == 3);
            ne_cycle(d);
            assert(strlen(g_ne_text) == 3 && !strncmp(g_ne_text, "Zo", 2) && name_cp_allowed(NAME_FONT_STOCK, (uint8_t)g_ne_text[2]));
        }

    /* the Arabic font: its own accented letters */
    after("Zoë", NAME_FONT_ARABIC, "", "");
    IS("Zo");
    after("Hélène", NAME_FONT_ARABIC, "", "");
    IS("Hélène");
    after("Ali علي", NAME_FONT_ARABIC, "", "");
    IS("Ali علي");

    /* a font we do not know: plain letters */
    after("Zoé", NAME_FONT_REPLACED, "", "");
    IS("Zo");

    /* the settings search: ASCII, all of it */
    after("a@%\\é", NAME_FONT_NONE, "e" ACUTE, "");
    IS("a@%\\e");
    return 0;
}

/* a refused first key leaves the default name, still to be replaced by the first letter that is taken */
static int refused_first(void) {
    static const struct { int font; const char *key; } t[] = {
        {NAME_FONT_STOCK, "@"}, {NAME_FONT_STOCK, ACUTE}, {NAME_FONT_ARABIC, "ë"}, {NAME_FONT_REPLACED, "é"}, {NAME_FONT_NONE, "é"},
    };
    for (unsigned i = 0; i < sizeof t / sizeof *t; i++) {
        fresh(t[i].font, t[i].key, "");
        IS("Link");
        assert(g_ne_fresh);
        ne_type("Z");
        IS("Z");
        assert(!g_ne_fresh);
    }
    return 0;
}

/* combining marks, in the letter's text event or in the next one */
static int marks(void) {
    for (int split = 0; split < 2; split++) {
#define TYPE(before, font, letter, mark) after(before, font, split ? letter : letter mark, split ? mark : "")
        TYPE("Zo", NAME_FONT_STOCK, "e", DIAERESIS);
        IS("Zoë");
        TYPE("JO", NAME_FONT_STOCK, "A", TILDE);
        IS("JOÃ");
        TYPE("HA", NAME_FONT_STOCK, "Y", DIAERESIS);
        IS("HAŸ");
        TYPE("", NAME_FONT_STOCK, "e", ACUTE);
        IS("é");
        TYPE("123456789", NAME_FONT_STOCK, "e", ACUTE);     /* the tenth letter */
        IS("123456789é");
        TYPE("Zo", NAME_FONT_ARABIC, "e", DIAERESIS);       /* a letter the Arabic font lacks: only the mark goes */
        IS("Zoe");
        TYPE("Zo", NAME_FONT_ARABIC, "e", ACUTE);
        IS("Zoé");
        TYPE("Zo", NAME_FONT_REPLACED, "e", ACUTE);
        IS("Zoe");
        TYPE("", NAME_FONT_STOCK, "x", ACUTE);              /* no such letter */
        IS("x");
        TYPE("", NAME_FONT_STOCK, "e", ACUTE DIAERESIS);    /* one mark per letter */
        IS("é");

        /* only the letter typed right before the mark (Codex review F1): not the one before a refused letter */
        TYPE("123456789a", NAME_FONT_STOCK, "e", ACUTE);
        IS("123456789a");
        TYPE("a", NAME_FONT_STOCK, "@", ACUTE);
        IS("a");
        TYPE("a", NAME_FONT_STOCK, "ع", ACUTE);
        IS("a");
        TYPE("a", NAME_FONT_ARABIC, "ë", ACUTE);
        IS("a");
        TYPE("a", NAME_FONT_STOCK, "\xCC\xA3", ACUTE);      /* U+0323, a mark no name takes */
        IS("a");
#undef TYPE
    }
    /* nor one that Delete or the cycle left there, nor across a page switch or an opening */
    after("ab", NAME_FONT_STOCK, "", "");
    ne_del();
    ne_type(ACUTE);
    IS("a");
    reset("", 10, NAME_FONT_STOCK, UI_NE_LATIN);
    ne_cycle(1);
    ne_type(ACUTE);
    IS("A");
    after("a", NAME_FONT_ARABIC, "", "");
    ne_switch_page();
    ne_type(ACUTE);
    IS("a");
    after("a", NAME_FONT_STOCK, "", "");
    reset("a", 10, NAME_FONT_STOCK, UI_NE_LATIN);
    ne_type(ACUTE);
    IS("a");
    return 0;
}

/* broken UTF-8 is a refused character, not the '?' it decodes to: cut short, a surrogate in three bytes (how Java's
 * strings may hold half an emoji), a lone second byte, an overlong form, past the last character */
static int malformed(void) {
    static const char *const bad[] = {
        "\xC3", "\xE0\xA4", "\xF0\x9F\x99", "\xED\xA0\xBD", "\xED\xA0\xBD\xED\xB8\x80", "\xA9", "\xC0\xBF", "\xF4\x90\x80\x80", "\xFF",
    };
    static const int fonts[] = {NAME_FONT_STOCK, NAME_FONT_ARABIC, NAME_FONT_REPLACED, NAME_FONT_NONE};
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++)
        for (unsigned f = 0; f < sizeof fonts / sizeof *fonts; f++) {
            fresh(fonts[f], bad[i], ACUTE);
            IS("Link");
            assert(g_ne_fresh);
            ne_type("?");                               /* the character itself is one a name may hold */
            IS("?");
            after("e", fonts[f], bad[i], ACUTE);        /* and no mark joins past a broken one */
            IS("e");
            after("a", fonts[f], bad[i], "?b");
            IS("a?b");
        }
    return 0;
}

int main(void) {
    if (letters() || refused_first() || marks() || malformed()) return 1;

    /* the settings search: plain Latin only, the page never switches */
    reset("", 10, NAME_FONT_NONE, UI_NE_LATIN);
    ne_add(0x0628);
    ne_add('A');
    ne_add(0x00EB);
    assert(!strcmp(g_ne_text, "A"));
    ne_switch_page();
    assert(g_ne_page == UI_NE_LATIN);

    /* Arabic: the letters, then the limit counts letters, not bytes */
    reset("", 10, NAME_FONT_ARABIC, UI_NE_ARABIC);
    for (int i = 0; i < 12; i++) ne_add(0x0628);
    assert(ne_letters(g_ne_text) == 10 && strlen(g_ne_text) == 20);
    ne_add('A');
    assert(ne_letters(g_ne_text) == 10);

    /* tatweel and harakat are not letters Name Entry takes, with room left for them (Codex review round 2 R4) */
    reset("", 10, NAME_FONT_ARABIC, UI_NE_ARABIC);
    ne_add(0x0628);
    ne_add(0x0640);   /* tatweel */
    ne_add(0x064E);   /* fatha */
    ne_add(0x0651);   /* shadda */
    ne_add(0x0652);   /* sukun */
    assert(!strcmp(g_ne_text, "\xD8\xA8") && ne_letters(g_ne_text) == 1);

    /* Delete takes the whole two-byte letter */
    reset("A", 10, NAME_FONT_ARABIC, UI_NE_ARABIC);
    ne_add(0x0628);
    assert(!strcmp(g_ne_text, "A\xD8\xA8"));
    ne_del();
    assert(!strcmp(g_ne_text, "A"));
    ne_del();
    ne_del();
    assert(!strcmp(g_ne_text, ""));

    /* the game's initial text goes on the first letter */
    reset("Link", 10, NAME_FONT_ARABIC, UI_NE_ARABIC);
    g_ne_fresh = 1;
    ne_add(0x0645);
    assert(!strcmp(g_ne_text, "\xD9\x85"));

    /* the D-pad cycle on the Arabic keypad: from empty, and wrapping both ways (yeh with hamza <-> alef) */
    reset("", 10, NAME_FONT_ARABIC, UI_NE_ARABIC);
    ne_cycle(-1);
    assert(!strcmp(g_ne_text, "\xD8\xA6"));   /* U+0626 */
    ne_cycle(1);
    assert(!strcmp(g_ne_text, "\xD8\xA7"));   /* U+0627 */
    ne_cycle(-1);
    assert(!strcmp(g_ne_text, "\xD8\xA6"));
    ne_switch_page();
    assert(g_ne_page == UI_NE_LATIN_SWITCH);
    ne_cycle(1);                              /* on the Latin page an Arabic letter cycles from 'A' */
    assert(!strcmp(g_ne_text, "B"));

    puts("name entry: letters per font, limit, combining marks, broken UTF-8, delete, cycle: passed");
    return 0;
}
