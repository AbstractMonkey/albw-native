/* name_chars.h. platform.c includes this file: the link takes no other source of native/platform by itself.
 * The tables are fixed and measured, not read from the mounted font; name_chars_test.c checks them against the fonts'
 * character lists (platform/test/data/messagefont_*.txt) and the name box's font (menu_font.h). */
#include "name_chars.h"

/* the accented letters both ROMs' own font and the name box have (the box's font is the limit: no upper-case a with
 * ring) */
static const uint16_t nc_latin_stock[] = {
    0x00C0, 0x00C1, 0x00C2, 0x00C3, 0x00C4, 0x00C6, 0x00C7, 0x00C8, 0x00C9, 0x00CA, 0x00CB, 0x00CC, 0x00CD, 0x00CE,
    0x00CF, 0x00D1, 0x00D2, 0x00D3, 0x00D4, 0x00D5, 0x00D6, 0x00D9, 0x00DA, 0x00DB, 0x00DC, 0x00DF, 0x00E0, 0x00E1,
    0x00E2, 0x00E3, 0x00E4, 0x00E5, 0x00E6, 0x00E7, 0x00E8, 0x00E9, 0x00EA, 0x00EB, 0x00EC, 0x00ED, 0x00EE, 0x00EF,
    0x00F0, 0x00F1, 0x00F2, 0x00F3, 0x00F4, 0x00F5, 0x00F6, 0x00F8, 0x00F9, 0x00FA, 0x00FB, 0x00FC, 0x00FF, 0x0152,
    0x0153, 0x0178,
};
/* the ones of them the Arabic translation's font has */
static const uint16_t nc_latin_ar[] = {
    0x00C0, 0x00C1, 0x00C7, 0x00C8, 0x00C9, 0x00CA, 0x00CD, 0x00CF, 0x00D4, 0x00DA, 0x00E0, 0x00E1, 0x00E2, 0x00E7,
    0x00E8, 0x00E9, 0x00EA, 0x00ED, 0x00EE, 0x00EF, 0x00F1, 0x00F3, 0x00F4, 0x00F9, 0x00FA, 0x00FB, 0x00FC, 0x0152,
    0x0153,
};

static int nc_has(const uint16_t *t, int n, uint32_t cp) {
    int lo = 0;
    while (lo < n) {
        int mid = lo + (n - lo) / 2;
        if (t[mid] == cp) return 1;
        if (t[mid] < cp) lo = mid + 1;
        else n = mid;
    }
    return 0;
}

int name_cp_allowed(int font, uint32_t cp) {
    if (cp < 0x20u) return 0;
    if (cp < 0x7Fu)   /* no font we know has @ and \; the game's own keyboard refused % as well */
        return font == NAME_FONT_NONE || (cp != '%' && cp != '@' && cp != '\\');
    switch (font) {
    case NAME_FONT_STOCK:
        return nc_has(nc_latin_stock, (int)(sizeof nc_latin_stock / sizeof *nc_latin_stock), cp);
    case NAME_FONT_ARABIC:   /* and the letters the game shapes (arabic/rtl_core.h): hamza .. ghain, faa .. yaa */
        return (cp >= 0x0621u && cp <= 0x063Au) || (cp >= 0x0641u && cp <= 0x064Au) ||
               nc_has(nc_latin_ar, (int)(sizeof nc_latin_ar / sizeof *nc_latin_ar), cp);
    default:   /* NONE; REPLACED: a font we do not know, plain letters only */
        return 0;
    }
}

uint32_t name_compose(uint32_t base, uint32_t mark) {
    static const struct { uint16_t mark; char base[13]; uint16_t letter[12]; } t[] = {
        {0x0300, "AEIOUaeiou", {0xC0, 0xC8, 0xCC, 0xD2, 0xD9, 0xE0, 0xE8, 0xEC, 0xF2, 0xF9}},          /* grave */
        {0x0301, "AEIOUaeiou", {0xC1, 0xC9, 0xCD, 0xD3, 0xDA, 0xE1, 0xE9, 0xED, 0xF3, 0xFA}},          /* acute */
        {0x0302, "AEIOUaeiou", {0xC2, 0xCA, 0xCE, 0xD4, 0xDB, 0xE2, 0xEA, 0xEE, 0xF4, 0xFB}},          /* circumflex */
        {0x0303, "NAOnao", {0xD1, 0xC3, 0xD5, 0xF1, 0xE3, 0xF5}},                                      /* tilde */
        {0x0308, "AEIOUYaeiouy", {0xC4, 0xCB, 0xCF, 0xD6, 0xDC, 0x178, 0xE4, 0xEB, 0xEF, 0xF6, 0xFC, 0xFF}},   /* diaeresis */
        {0x030A, "a", {0xE5}},                                                                         /* ring */
        {0x0327, "Cc", {0xC7, 0xE7}},                                                                  /* cedilla */
    };
    for (unsigned i = 0; i < sizeof t / sizeof *t; i++) {
        if (t[i].mark != mark) continue;
        for (int k = 0; t[i].base[k]; k++)
            if ((unsigned char)t[i].base[k] == base) return t[i].letter[k];
    }
    return 0;
}
