/* The software keyboard's text (services.c ALBW_SWKBD_TEXT_BLOCK, extracted by tools/run_host_tests.sh): the
 * platform's name box works in UTF-8, the game in UTF-16 with a limit in code units (10 for the player's name).
 * An Arabic name goes to the game as its letters (logical order, no presentation forms), Latin text exactly as
 * before, and the game's initial text (UTF-16) comes back whole. The keyboard itself (func_003E426C, ALBW_SWKBD_ASK_BLOCK)
 * asks for a name, with the letters of the game's font, not for the settings search's plain text. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the platform's two boxes (platform/menu.c) */
static unsigned name_max;
static int plat_name_entry(const char *initial, char *out, size_t n, unsigned max_len) {
    name_max = max_len;
    snprintf(out, n, "%s+Zo\xC3\xAB", initial);
    return 1;
}
static __attribute__((unused)) int plat_text_entry(const char *initial, char *out, size_t n, unsigned max_len) {
    (void)initial, (void)max_len;
    snprintf(out, n, "search");
    return 1;
}

#include "swkbd_block.inc"
#include "swkbd_ask_block.inc"

static size_t units_of(const uint8_t *b, const uint16_t *want, size_t n) {
    for (size_t i = 0; i < n; i++) assert(((uint16_t)(b[2 * i] | b[2 * i + 1] << 8)) == want[i]);
    return n;
}

int main(void) {
    uint8_t mem[64];
    char s[64];

    /* ASCII: one unit per byte, NUL after it (as the ASCII-only version wrote) */
    memset(mem, 0xAA, sizeof mem);
    assert(put_utf16(mem, 32, "Link") == 4);
    units_of(mem, (const uint16_t[]){'L', 'i', 'n', 'k', 0}, 5);
    assert(put_utf16(mem, 3, "Link") == 2);   /* the buffer's units, NUL included */

    /* Arabic: هشام is four code units, the letters themselves */
    memset(mem, 0xAA, sizeof mem);
    assert(put_utf16(mem, 32, "\xD9\x87\xD8\xB4\xD8\xA7\xD9\x85") == 4);
    units_of(mem, (const uint16_t[]){0x0647, 0x0634, 0x0627, 0x0645, 0}, 5);
    /* mixed, with a lam-alef and taa marbuta: لانا Ali فاطمة */
    assert(put_utf16(mem, 32, "\xD9\x84\xD8\xA7\xD9\x86\xD8\xA7 Ali") == 8);
    units_of(mem, (const uint16_t[]){0x0644, 0x0627, 0x0646, 0x0627, ' ', 'A', 'l', 'i', 0}, 9);
    /* ALBW_PLAYER_NAME is UTF-8 in every language (Codex review F5): an accented Latin name is its letters, as the
     * European fonts draw them, not one unit per byte as the ASCII-only version wrote (Zo + 0xC3 + 0xAB) */
    memset(mem, 0xAA, sizeof mem);
    assert(put_utf16(mem, 32, "Zo\xC3\xAB") == 3);
    units_of(mem, (const uint16_t[]){'Z', 'o', 0x00EB, 0}, 4);
    /* outside the BMP: a surrogate pair, never split by the buffer's end */
    assert(put_utf16(mem, 32, "a\xF0\x9F\x99\x82") == 3);
    units_of(mem, (const uint16_t[]){'a', 0xD83D, 0xDE42, 0}, 4);
    assert(put_utf16(mem, 3, "a\xF0\x9F\x99\x82") == 1);
    /* malformed UTF-8: '?' per bad byte, no read past the NUL */
    assert(put_utf16(mem, 32, "\xC3(\xE0\x80\x80\xED\xA0\x80") == 8);
    units_of(mem, (const uint16_t[]){'?', '(', '?', '?', '?', '?', '?', '?', 0}, 9);
    assert(put_utf16(mem, 32, "x\xD9") == 2);

    /* accented and mixed names reach the game's ten-unit buffer and come back as typed (SPEC-player-names-i18n N3) */
    static const char *const names[] = {"H\xC3\xA9l\xC3\xA8ne", "Zo\xC3\xA9 \xD8\xB9\xD9\x84\xD9\x8A"};
    for (int i = 0; i < 2; i++) {
        memset(mem, 0xAA, sizeof mem);
        assert(put_utf16(mem, 11, names[i]) == (i ? 7 : 6));
        get_utf16(mem, 11, s, sizeof s);
        assert(!strcmp(s, names[i]));
    }

    /* the limit counts UTF-16 units and cuts between characters */
    strcpy(s, "\xD8\xB9\xD8\xA8\xD8\xAF\xD8\xA7\xD9\x84\xD8\xB1\xD8\xAD\xD9\x85\xD9\x86\xD8\xA9\xD8\xA8");  /* 11 letters */
    utf8_cut_units(s, 10);
    assert(strlen(s) == 20);
    strcpy(s, "LinkLinkLinkLink");
    utf8_cut_units(s, 10);
    assert(!strcmp(s, "LinkLinkLi"));
    strcpy(s, "abcdefghi\xF0\x9F\x99\x82");
    utf8_cut_units(s, 10);
    assert(!strcmp(s, "abcdefghi"));

    /* the game's initial text, UTF-16 -> UTF-8 */
    put_utf16(mem, 32, "\xD9\x85\xD9\x86\xD9\x89");   /* منى */
    get_utf16(mem, 32, s, sizeof s);
    assert(!strcmp(s, "\xD9\x85\xD9\x86\xD9\x89"));
    put_utf16(mem, 32, "Link");
    get_utf16(mem, 32, s, sizeof s);
    assert(!strcmp(s, "Link"));
    get_utf16(mem, 2, s, sizeof s);              /* no NUL within the units given */
    assert(!strcmp(s, "Li"));
    get_utf16(mem, 32, s, 4);                    /* the output's size, NUL included */
    assert(!strcmp(s, "Lin"));
    const uint8_t lone[] = {0x00, 0xD8, 'x', 0, 0, 0};   /* an unpaired high surrogate */
    get_utf16(lone, 3, s, sizeof s);
    assert(!strcmp(s, "?x"));
    put_utf16(mem, 32, "a\xF0\x9F\x99\x82");
    get_utf16(mem, 32, s, sizeof s);
    assert(!strcmp(s, "a\xF0\x9F\x99\x82"));
    put_utf16(mem, 32, "\xD9\x87\xD8\xB4\xD8\xA7\xD9\x85");
    get_utf16(mem, 32, s, 4);                    /* a two-byte letter that does not fit is left out whole */
    assert(!strcmp(s, "\xD9\x87"));

    /* the software keyboard: "Link", ten units, the name box's answer */
    static const char *const automated[] = {"ALBW_PLAYER_NAME", "ALBW_NAME_ENTRY", "ALBW_NO_POPUP", "ALBW_ROUTE"};
    for (int i = 0; i < 4; i++) unsetenv(automated[i]);
    uint8_t cfg[0x400] = {0};
    cfg[SWKBD_MAX_TEXT_LEN] = 10;
    memset(cfg + SWKBD_INITIAL_TEXT_OFFSET, 0xFF, 4);   /* none */
    memset(mem, 0xAA, sizeof mem);
    assert(func_003E426C(NULL, cfg, mem, sizeof mem, 0, 0, 0, 0, 0) == 1);
    assert(name_max == 10 && rd_u16(cfg + SWKBD_TEXT_LENGTH) == 8);
    units_of(mem, (const uint16_t[]){'L', 'i', 'n', 'k', '+', 'Z', 'o', 0x00EB, 0}, 9);

    puts("swkbd text: UTF-8 <-> UTF-16, limits in code units, the name box asked: passed");
    return 0;
}
