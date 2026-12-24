/* The language of the texts the port draws itself (docs/specs/SPEC-menu-language.md 6.1): the English text in the code
 * is the key of its translation. tools/gen_menu_lang.py reads the macros below out of native/platform/, keeps
 * translations/menu/<language>.po up to date with them and makes menu_lang_data.h of both. No SDL, no GL, no libm.
 *
 *   ui_osd_toast(N_(TOAST, "Screenshot"), TR(TOAST, "Save failed"), 2, 1800);   (it compares the name, in English)
 *   ui_fmt(val, vn, TRF(VALUE, "Slot %d"), slot + 1);
 *
 * Where a word's meaning is not plain, and for every %s, a comment on the line before (or right before the macro) says
 * it to the translator; each %s has an example:
 *   TR: %s is a file error, e.g. "disk full"
 *
 * slot: where the text shows, which is what limits its length (SPEC 6.3): TAB LABEL VALUE PILL HELP NOTE BUTTON LEGEND
 * PAUSE BADGE TOAST ENTRY CARD NAME. The compiler ignores it.
 * The name of a key, a device or a folder goes into a %s through UI_NAME (ui_layout.h).
 * Only the thread that draws calls these. A translated text is never kept, compared or logged, and no sentence is put
 * together from pieces.
 * An N_, NC_ or NF_ text stands in a "static const char *const NAME[] = {...}" of its own kind (NF_, or N_ and NC_) or is
 * a whole #define; that name is used for nothing else in native/platform. A printf format is a string literal, TRF("..."),
 * or TRFV() of such an entry, never a variable: tools/gen_menu_lang.py check refuses everything else. */
#pragma once
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { ML_AUTO, ML_EN, ML_FR, ML_DE, ML_IT, ML_ES, ML_AR, ML_PT, ML_ZH, ML_COUNT };   /* LayoutConfig.language's numbers */

const char *albw_tr(const char *en);                                    /* the text in the menu's language, else en */
const char *albw_trc(const char *key);                                  /* the same for "context\004text" (or plain text) */
const char *albw_trf(const char *en) __attribute__((format_arg(1)));    /* the same for a printf format */

#define TR(slot, en)        albw_tr(en)               /* plain text: a % is a percent sign; never a format argument */
#define TRF(slot, en)       albw_trf(en)              /* a printf format, in the format argument: %% for the sign */
#define TRC(slot, ctx, en)  albw_trc(ctx "\004" en)   /* one English word that needs two translations */
#define N_(slot, en)        en                        /* plain text in a table or header; TRV(p) where it is shown */
#define NC_(slot, ctx, en)  ctx "\004" en             /* the same with a context: the table's texts are only ever shown */
#define NF_(slot, en)       en                        /* a format in a table or header; TRFV(p) where it is used */
#define TRV(p)              albw_trc(p)
#define TRFV(p)             albw_trf(p)

void menu_lang_set(int lang);            /* ML_EN .. ML_ZH; anything else: English */
int  menu_lang_get(void);
const char *menu_lang_key(int lang);     /* "fr": the language as logs, reports and layout.cfg name it; "auto" */
int  menu_lang_force_english(int on);    /* every lookup gives English (the bug report); returns the state before */
int  menu_lang_english(void);            /* whether they do: the menu is English, or that is on */


/* Which language the menu starts in (SPEC 3). setting: LayoutConfig.menu_language. For Auto: albw_language (the variable
 * ALBW_LANGUAGE), when it names one of the eight; the game language chosen in layout.cfg (0: the system's); the first of the
 * system's preferred languages that is one of the eight; English. *why: which of them it was, for the log. */
int  menu_lang_resolve(int setting, const char *albw_language, int game_language, const char *const *system_tags, int n,
                       const char **why);
int  menu_lang_from_tag(const char *tag);   /* "pt-BR", "zh_Hans_CN", "fr_FR.UTF-8"; 0: none of the eight. Traditional Chinese is none */
/* The system's preferred languages on Linux, from the environment (NULL or "": not set), in order. Returns their number. */
int  menu_lang_linux_list(const char *language, const char *lc_all, const char *lc_messages, const char *lang,
                          char out[][24], int max);
const char *menu_lang_own_name(int lang);       /* as its speakers write it: never translated */
const char *menu_lang_english_name(int lang);   /* where the own name cannot be drawn */
const char *menu_lang_shown_name(int lang);     /* the own name; the English one while English is forced (the bug report) */

/* snprintf for a text that is shown: a character that the end of the buffer cuts through is left out whole */
int  ui_fmt(char *buf, size_t n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
void ui_utf8_trim(char *s);              /* drops a character at the end of s whose last bytes are missing */

#ifdef __cplusplus
}
#endif
