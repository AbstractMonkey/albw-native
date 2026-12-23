/* Which characters a player name may hold, per font (name_chars.c), checked against what the fonts have: the game's
 * (data/messagefont_*.txt, one U+XXXX per line; arabic/check_recipes.py checks the Arabic one) and the name box's.
 *   name_chars_test <folder of the lists> */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "name_chars.h"
#include "ui_layout.h"

static int g_fail;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; if (g_fail <= 20) { fprintf(stderr, "FAIL %d: ", __LINE__); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } } while (0)

static uint8_t eu[0x10000], us[0x10000], ar[0x10000];

static void load(const char *dir, const char *file, uint8_t *has, int want) {
    char p[4096];
    unsigned cp, n = 0;
    snprintf(p, sizeof p, "%s/%s", dir, file);
    FILE *f = fopen(p, "r");
    if (!f) { perror(p); exit(1); }
    while (fscanf(f, " U+%4X", &cp) == 1) has[cp] = 1, n++;
    CHECK(feof(f) && (int)n == want, "%s: %u characters, want %d", file, n, want);
    fclose(f);
}

/* a letter with an accent, or a joined one (no multiplication or division sign) */
static int accented(uint32_t cp) { return cp >= 0xC0 && cp <= 0x17F && cp != 0xD7 && cp != 0xF7; }
static int arabic_letter(uint32_t cp) { return (cp >= 0x621 && cp <= 0x63A) || (cp >= 0x641 && cp <= 0x64A); }
static int box_has(uint32_t cp) { return ui_font_glyph(cp)->cp == cp; }

/* every character of s (UTF-8) */
static void all(int font, const char *s, int allowed) {
    while (*s) {
        uint32_t cp = ui_utf8_next(&s);
        CHECK(name_cp_allowed(font, cp) == allowed, "font %d: U+%04X must be %s", font, (unsigned)cp, allowed ? "allowed" : "refused");
    }
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    load(argv[1], "messagefont_eu.txt", eu, 687);
    load(argv[1], "messagefont_us.txt", us, 686);
    load(argv[1], "messagefont_ar.txt", ar, 294);

    int count[3] = {0};
    for (uint32_t cp = 0; cp <= 0x10FFFF; cp++) {
        int bmp = cp < 0x10000, box = bmp && box_has(cp), ascii = cp >= 0x20 && cp < 0x7F;
        int common = ascii && cp != '%' && cp != '@' && cp != '\\';
        int stock = name_cp_allowed(NAME_FONT_STOCK, cp), arabic = name_cp_allowed(NAME_FONT_ARABIC, cp);
        int replaced = name_cp_allowed(NAME_FONT_REPLACED, cp), none = name_cp_allowed(NAME_FONT_NONE, cp);
        if (common) CHECK(eu[cp] && us[cp] && ar[cp] && box, "U+%04X is not in every font", (unsigned)cp);
        CHECK(stock == (common || (bmp && accented(cp) && eu[cp] && us[cp] && box)), "stock font, U+%04X: %d", (unsigned)cp, stock);
        /* the Arabic letters are drawn as their shaped forms, in the game and in the box (arabic/test.cpp,
         * ui_layout_test.c) */
        CHECK(arabic == (common || arabic_letter(cp) || (bmp && accented(cp) && ar[cp] && box)),
              "Arabic font, U+%04X: %d", (unsigned)cp, arabic);
        CHECK(replaced == common, "replaced font, U+%04X: %d", (unsigned)cp, replaced);
        CHECK(none == ascii, "the settings search, U+%04X: %d", (unsigned)cp, none);
        if (cp >= 0x7F) count[0] += stock, count[1] += arabic;
        count[2] += replaced;
    }
    CHECK(count[0] == 58 && count[1] == 29 + 36 && count[2] == 92, "%d accented letters, %d in Arabic, %d plain",
          count[0], count[1], count[2]);

    /* the same said by hand */
    all(NAME_FONT_STOCK, "éñçüßãõœÑÄÖÜÃÆÕŸ", 1);
    all(NAME_FONT_ARABIC, "éèüñç", 1);
    all(NAME_FONT_ARABIC, "ëäößòìãõÑÂÜÓÃÆÕŸ", 0);
    all(NAME_FONT_ARABIC, "علي ةىءأإآؤئ", 1);
    all(NAME_FONT_STOCK, "علي", 0);
    all(NAME_FONT_REPLACED, "éعß林ÃÆÕŸ", 0);
    for (int font = NAME_FONT_STOCK; font <= NAME_FONT_REPLACED; font++) {
        static const uint32_t never[] = {0, '\t', 0x7F, 0xA0, 0x0301, 0x0640, 0x064E, 0x4E00, 0xFBE8, 0xD800, 0xDFFF, 0xFFFF, 0x1F642};
        all(font, "@%\\ÅØýẞΩЯ", 0);
        for (unsigned i = 0; i < sizeof never / sizeof *never; i++)
            CHECK(!name_cp_allowed(font, never[i]), "font %d: U+%04X", font, (unsigned)never[i]);
    }

    /* base + mark: every accented letter but the ones with no mark to take off, and nothing else */
    static const char *const pairs[] = {"ÀÈÌÒÙàèìòù", "ÁÉÍÓÚáéíóú", "ÂÊÎÔÛâêîôû", "ÑÃÕñãõ", "ÄËÏÖÜŸäëïöüÿ", "å", "Çç"};
    static const char *const bases[] = {"AEIOUaeiou", "AEIOUaeiou", "AEIOUaeiou", "NAOnao", "AEIOUYaeiouy", "a", "Cc"};
    static const uint16_t marks[] = {0x300, 0x301, 0x302, 0x303, 0x308, 0x30A, 0x327};
    int found = 0, listed = 0;
    for (uint32_t base = 0; base < 0x700; base++)
        for (uint32_t mark = 0x300; mark < 0x370; mark++) {
            uint32_t c = name_compose(base, mark);
            found += c != 0;
            if (c) CHECK(name_cp_allowed(NAME_FONT_STOCK, c), "U+%04X + U+%04X = U+%04X", (unsigned)base, (unsigned)mark, (unsigned)c);
        }
    for (int m = 0; m < 7; m++) {
        const char *w = pairs[m];
        for (const char *b = bases[m]; *b; b++, listed++) {
            uint32_t want = ui_utf8_next(&w);
            CHECK(name_compose((uint8_t)*b, marks[m]) == want, "%c + U+%04X", *b, marks[m]);
        }
        CHECK(!*w, "mark %d: a letter too many", m);
        CHECK(!name_compose(0xDF, marks[m]) && !name_compose(0xE9, marks[m]) && !name_compose(0, marks[m]), "U+%04X", marks[m]);
    }
    CHECK(found == 51 && listed == 51, "%d pairs, %d listed", found, listed);
    CHECK(!name_compose('U', 0x303) && !name_compose('Y', 0x301) && !name_compose('A', 0x30A), "a letter no name may hold");
    CHECK(!name_compose('e', 'e') && !name_compose('e', 0), "not a mark");

    if (g_fail) { fprintf(stderr, "name_chars_test: %d check(s) failed\n", g_fail); return 1; }
    printf("name_chars_test: ok (58 accented letters, 29 in Arabic, 51 with a mark; %d-bit)\n", (int)(sizeof(void *) * 8));
    return 0;
}
