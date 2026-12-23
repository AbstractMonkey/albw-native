/* A table of translations that the test fills (menu_lang.c MENU_LANG_DATA), in the form of menu_lang_data.h: the texts of
 * PR "languages" without its files. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static int MENU_LANG_TEXTS;
static char menu_lang_keys[4096], menu_lang_text[8192];
static uint32_t menu_lang_key_at[64], menu_lang_text_at[ML_COUNT][64];

typedef struct { const char *en, *tr[ML_COUNT]; } Sample;
static int sample_order(const void *a, const void *b) { return strcmp(((const Sample *)a)->en, ((const Sample *)b)->en); }
static void sample_table(Sample *t, int n) {
    size_t k = 0, x = 1;
    qsort(t, (size_t)n, sizeof *t, sample_order);
    for (int i = 0; i < n; i++) {
        menu_lang_key_at[i] = (uint32_t)k;
        k += (size_t)snprintf(menu_lang_keys + k, sizeof menu_lang_keys - k, "%s", t[i].en) + 1;
        for (int l = 0; l < ML_COUNT; l++) {
            if (!t[i].tr[l]) continue;
            menu_lang_text_at[l][i] = (uint32_t)x;
            x += (size_t)snprintf(menu_lang_text + x, sizeof menu_lang_text - x, "%s", t[i].tr[l]) + 1;
        }
    }
    if (n > 64 || k > sizeof menu_lang_keys || x > sizeof menu_lang_text) abort();
    MENU_LANG_TEXTS = n;
}
