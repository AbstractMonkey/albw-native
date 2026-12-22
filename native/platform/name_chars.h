/* Which characters the player's name may hold (SPEC-player-names-i18n): those that both the font the game draws the
 * name with and the name box's own font have. No SDL, no GL (platform/test/name_chars_test.c). */
#ifndef ALBW_NAME_CHARS_H
#define ALBW_NAME_CHARS_H
#include <stdint.h>

/* the font that draws the player's name: what is mounted at <EU or US>/RegionBoot.szs (sdk/fs.c). NAME_FONT_NONE: the
 * text is not a player name (the settings search) */
enum { NAME_FONT_NONE = -1, NAME_FONT_STOCK, NAME_FONT_ARABIC, NAME_FONT_REPLACED };

int albw_name_font(void);                     /* sdk/fs.c; platform.c has a weak NAME_FONT_STOCK */
int name_cp_allowed(int font, uint32_t cp);   /* 1 = cp may be typed */
/* base + combining mark as one letter (e + U+0301 = é), or 0. Not every result is allowed in every font. */
uint32_t name_compose(uint32_t base, uint32_t mark);

#endif
