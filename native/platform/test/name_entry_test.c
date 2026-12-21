/* Name Entry's editing (menu.c ALBW_NE_EDIT_BLOCK, extracted by tools/run_host_tests.sh; Codex review F6): the
 * Arabic letters only with the Arabic language, the limit in letters (code points, two UTF-8 bytes for an Arabic
 * one), Delete takes a whole letter, the D-pad cycle wraps through the Arabic keypad's letters. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ui_layout.h"

static char g_ne_text[128];
static unsigned g_ne_max;
static int g_ne_fresh, g_ne_arabic_ok, g_ne_page;

#include "ne_edit_block.inc"

static void reset(const char *s, unsigned max, int arabic, int page) {
    snprintf(g_ne_text, sizeof g_ne_text, "%s", s);
    g_ne_max = max;
    g_ne_fresh = 0;
    g_ne_arabic_ok = arabic;
    g_ne_page = page;
}

int main(void) {
    /* other languages: Latin only, the page never switches */
    reset("", 10, 0, UI_NE_LATIN);
    ne_add(0x0628);
    ne_add('A');
    ne_add(0x00EB);
    assert(!strcmp(g_ne_text, "A"));
    ne_switch_page();
    assert(g_ne_page == UI_NE_LATIN);

    /* Arabic: the letters, then the limit counts letters, not bytes */
    reset("", 10, 1, UI_NE_ARABIC);
    for (int i = 0; i < 12; i++) ne_add(0x0628);
    assert(ne_letters(g_ne_text) == 10 && strlen(g_ne_text) == 20);
    ne_add('A');
    assert(ne_letters(g_ne_text) == 10);

    /* tatweel and harakat are not letters Name Entry takes, with room left for them (Codex review round 2 R4) */
    reset("", 10, 1, UI_NE_ARABIC);
    ne_add(0x0628);
    ne_add(0x0640);   /* tatweel */
    ne_add(0x064E);   /* fatha */
    ne_add(0x0651);   /* shadda */
    ne_add(0x0652);   /* sukun */
    assert(!strcmp(g_ne_text, "\xD8\xA8") && ne_letters(g_ne_text) == 1);

    /* Delete takes the whole two-byte letter */
    reset("A", 10, 1, UI_NE_ARABIC);
    ne_add(0x0628);
    assert(!strcmp(g_ne_text, "A\xD8\xA8"));
    ne_del();
    assert(!strcmp(g_ne_text, "A"));
    ne_del();
    ne_del();
    assert(!strcmp(g_ne_text, ""));

    /* the game's initial text goes on the first letter */
    reset("Link", 10, 1, UI_NE_ARABIC);
    g_ne_fresh = 1;
    ne_add(0x0645);
    assert(!strcmp(g_ne_text, "\xD9\x85"));

    /* the D-pad cycle on the Arabic keypad: from empty, and wrapping both ways (yeh with hamza <-> alef) */
    reset("", 10, 1, UI_NE_ARABIC);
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

    puts("name entry: Arabic gate, letter limit, delete, cycle: passed");
    return 0;
}
