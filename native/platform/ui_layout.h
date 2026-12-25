/* Pure-C layout geometry, typography metrics, and hit-testing for the UI overlay.
 * Zero GL / SDL / libm dependencies so host tests and standalone tools compile cleanly.
 */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "menu_lang.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_BP_COMPACT  = 0, /* narrow / touch-portrait (< 640 dp) */
    UI_BP_HANDHELD = 1, /* Deck / landscape handheld (640..1023 dp or handheld mode) */
    UI_BP_DESKTOP  = 2  /* Desktop 3-column workspace (>= 1024 dp) */
} UiBreakpoint;

typedef enum {
    UI_SEC_FILE = 0,
    UI_SEC_DISPLAY,
    UI_SEC_SCREENS,
    UI_SEC_CONTROLS,
    UI_SEC_SUPPORT,
    UI_SEC_ADVANCED,
    UI_SEC_COUNT
} UiSectionId;

typedef enum {
    UI_ROW_ACTION = 0,
    UI_ROW_TOGGLE,
    UI_ROW_CYCLE,
    UI_ROW_SLIDER,
    UI_ROW_CONFIRM,
    UI_ROW_INFO,
    UI_ROW_RESTART_CYCLE,
    UI_ROW_PICK      /* opens a list; its value has half the row (a language's own name), or less where the label needs it */
} UiRowKind;

typedef struct {
    float x, y, w, h;
} UiRect;

typedef struct {
    int fb_w, fb_h;
    float scale;          /* effective pixels per dp */
    float scale_100;      /* ... at a menu size of 100% */
    float dp_w, dp_h;     /* viewport in dp */
    float body_px;        /* base body text size in px (>= 14) */
    float safe_l, safe_t, safe_r, safe_b; /* safe area insets in px */
    UiBreakpoint bp;
    int has_touch;
    int phone;            /* sized by ui_metrics_phone */
    float tab_label_em;   /* the widest section name at 1 px, set by the caller of ui_workspace_compute; 0: not known */
    float touch_px;       /* finger size for the header and the language picker (48 dp of the device); 0 without touch */
} UiMetrics;

#define UI_WRAP_MAX_LINES 16
typedef struct {
    int line_count;
    int start[UI_WRAP_MAX_LINES];
    int len[UI_WRAP_MAX_LINES];
    float width[UI_WRAP_MAX_LINES];
    uint32_t in_name;   /* bit i: line i begins inside a name (UI_NAME) */
    int torn;           /* a word wider than max_w goes on in the next line */
} UiWrapLines;

#ifndef UI_FONT_TYPES_DEFINED
#define UI_FONT_TYPES_DEFINED
typedef struct {
    uint32_t cp;
    float adv;
    float pl, pt, pr, pb;
    float al, at, ar, ab;
} UiGlyph;

typedef struct {
    uint32_t pair;
    float kern;
} UiKern;
#endif

#define UI_MAX_VISIBLE_ROWS 128   /* all sections combined (~90 rows) for full settings search */

typedef struct {
    UiRowKind kind;
    int enabled;
    int modified;
    int armed;       /* inline Confirm / Cancel active */
    int has_slider;
    int has_stepper;
    float slider_t;  /* 0..1 */
    int on;          /* a toggle that is on: its value is drawn green */
    int wide;        /* its values can be long: their box takes what the label leaves (arrows: one place for all values) */
    float label_w, value_w;   /* what label and value need, in px (ui_row_measure); 0: not known */
    const char *label;        /* the text of label_w */
    const char *yes, *no;     /* an armed row: its buttons */
} UiRowSpec;

/* Bytes for a shown text, by kind (menu_lang.h's slots). A Chinese character takes three, an Arabic letter two. Fill
 * them with ui_fmt, which cuts no character in half. */
#define UI_LABEL_BYTES       192
#define UI_VALUE_BYTES       192   /* a value, the "Default" pill */
#define UI_NOTE_BYTES        384
#define UI_TOAST_LABEL_BYTES 96
#define UI_TOAST_VALUE_BYTES 192
#define UI_HELP_BYTES        768   /* a help text with button names in it */
#define UI_LEGEND_BYTES      400   /* footer, zoom pill, badge, name box's legend */

typedef struct {
    UiRect row;
    UiRect label;
    UiRect value_pill;
    UiRect dec_btn;
    UiRect inc_btn;
    UiRect slider_track;
    UiRect reset_btn;
    UiRect confirm_btn;
    UiRect cancel_btn;
    int active;
    int no_dot;           /* changed, but the label needs the room of the dot before it: the reset button says so alone */
    float label_min_px;   /* the label's smallest size (ui_text_lines) */
    UiRowSpec spec;
} UiRowLayout;

typedef struct {
    UiMetrics m;
    UiRect outer;
    UiRect header;
    UiRect close_btn;
    UiRect rail;
    UiRect tabs_bar;
    UiRect section_tab[UI_SEC_COUNT];
    UiRect body;
    UiRect body_clip;
    UiRect scrollbar_track;
    UiRect scrollbar_thumb;
    UiRect inspector;
    UiRect preview_card;
    UiRect preview_top_frame;
    UiRect preview_bot_frame;
    UiRect preview_note;
    UiRect detail_card;
    UiRect footer;

    int section_count;
    int row_count;
    float row_h;
    float row_gap;
    float scroll_y;
    float max_scroll_y;
    float total_content_h;
    int top_shown;       /* 1 if top 3DS screen appears in live preview */
    int bot_shown;       /* 1 if bottom 3DS screen appears in live preview */
    UiRowLayout rows[UI_MAX_VISIBLE_ROWS];
} UiWorkspaceLayout;

typedef enum {
    UI_HIT_NONE = 0,
    UI_HIT_OUTSIDE,
    UI_HIT_CLOSE,
    UI_HIT_SECTION,
    UI_HIT_ROW,
    UI_HIT_ROW_VALUE,
    UI_HIT_ROW_DEC,
    UI_HIT_ROW_INC,
    UI_HIT_ROW_SLIDER,
    UI_HIT_ROW_RESET,
    UI_HIT_ROW_CONFIRM,
    UI_HIT_ROW_CANCEL,
    UI_HIT_PREVIEW,
    UI_HIT_SCROLLBAR,
    UI_HIT_BODY
} UiHitKind;

typedef struct {
    UiHitKind kind;
    int index;       /* section index or row index */
    float slider_t;  /* normalized [0..1] when kind == UI_HIT_ROW_SLIDER */
} UiHitResult;

#define UI_PREVIEW_TOP        1
#define UI_PREVIEW_BOT        2
#define UI_PREVIEW_WIDESCREEN 4

typedef struct {
    int fb_w, fb_h;
    UiRect outer;
    UiRect title;
    UiRect field;
    UiRect keys[68];
    uint16_t key_cp[68];   /* the letter each key types (UTF-16 code unit) */
    int    nkeys;
    UiRect space_btn;
    UiRect del_btn;
    UiRect cancel_btn;
    UiRect ok_btn;
    UiRect lang_btn;       /* switches Latin / Arabic letters; zero size on UI_NE_LATIN */
    UiRect note;           /* UI_NE_NOTE_AR, right of the title, else in its own row under it (where the title row
                            * cannot hold the short note at 9 px); zero size on UI_NE_LATIN, and where that row would
                            * leave the keys under 12 px (round 3 Q1) */
    UiRect hint;
    int    hint_lines;     /* 2 where the last legend ui_ne_legend draws (the controller's, with its button names;
                            * the keys' with none) cannot fit one line at 10 px and splits into two at a ", ": the
                            * hint is two lines tall; else 1 */
} UiNeLayout;

/* Name Entry keypads: Latin only (no switch key), Latin or Arabic letters with the switch key */
enum { UI_NE_LATIN, UI_NE_LATIN_SWITCH, UI_NE_ARABIC };
/* TR: title of the box in which the player types a name */
#define UI_NE_TITLE N_(NAME, "Enter Name")
/* With the Arabic language (the switch key), right of the title at the hint's size: the game draws an Arabic
 * name only in Arabic (blank in any other language; the save keeps it). The short one is for narrow panels. */
/* TR: a name in Arabic letters is seen only while the game's language is Arabic */
#define UI_NE_NOTE_AR       N_(NAME, "Arabic names show only in Arabic")
/* TR: the same, shorter: a name in Arabic letters is seen only while the game's language is Arabic */
#define UI_NE_NOTE_AR_SHORT N_(NAME, "Shown only in Arabic")
/* Name Entry's action buttons' labels (menu.c ne_draw). The letter switch names the other keypad: "ABC" on the Arabic
 * letters; on the Latin ones Arabic. */
/* TR: button that types a space */
#define UI_NE_BTN_SPACE   N_(BUTTON, "Space")
/* TR: button that deletes the last letter */
#define UI_NE_BTN_DELETE  N_(BUTTON, "Delete")
#define UI_NE_BTN_CANCEL  N_(BUTTON, "Cancel")
#define UI_NE_BTN_OK      N_(BUTTON, "OK")
#define UI_NE_BTN_LATIN   "ABC"
#define UI_NE_BTN_ARABIC  "عربي"
/* Name Entry's legend in its hint line (ui_ne_legend; ui_layout_test checks that it fits the hint whole at 10 px
 * or more with every controller's button names at every UI scale and on the compact viewports): %s confirm, cancel
 * and, with the Arabic letters, alt. The middle one drops "Pad:". The last one with a controller drops the keys
 * (the on-screen OK, Cancel and letter switch buttons stand for Enter, Esc and Tab); with no controller it keeps
 * them and drops the pad's buttons instead (Codex review round 2 R1). */
/* TR: Up/Down chooses a letter; %s is the button that adds it, e.g. "A", the second %s the one that deletes,
 * e.g. "B"; Pad: on a controller */
#define UI_NE_LEGEND        NF_(NAME, "Enter OK / Esc Cancel   |   Pad: Up/Down letter, Right/%s add, Left/%s del, Start OK")
/* TR: Up/Down chooses a letter; %s is the button that adds it, e.g. "A", the second %s the one that deletes,
 * e.g. "B" */
#define UI_NE_LEGEND_MID    NF_(NAME, "Enter OK / Esc Cancel  |  Up/Down letter, Right/%s add, Left/%s del, Start OK")
/* TR: Up/Down chooses a letter; %s is the button that adds it, e.g. "A", the second %s the one that deletes,
 * e.g. "B" */
#define UI_NE_LEGEND_PAD    NF_(NAME, "Up/Down letter, Right/%s add, Left/%s del, Start OK")
/* TR: the keys: type the name, Enter is OK, Esc is Cancel */
#define UI_NE_LEGEND_KEYS   N_(NAME, "Type name / Enter OK / Esc Cancel")
/* TR: Up/Down chooses a letter; %s is the button that adds it, e.g. "A", the second %s the one that deletes,
 * e.g. "B", the third %s the one that changes between Arabic and Latin letters, as Tab does, e.g. "Y"; Pad: on a controller */
#define UI_NE_LEGEND_AR     NF_(NAME, "Tab Letters   |   Pad: Up/Down letter, Right/%s add, Left/%s del, %s Letters, Start OK")
/* TR: Up/Down chooses a letter; %s is the button that adds it, e.g. "A", the second %s the one that deletes,
 * e.g. "B", the third %s the one that changes between Arabic and Latin letters, e.g. "Y" */
#define UI_NE_LEGEND_AR_MID NF_(NAME, "Tab Letters  |  Up/Down letter, Right/%s add, Left/%s del, %s Letters, Start OK")
/* TR: Up/Down chooses a letter; %s is the button that adds it, e.g. "A", the second %s the one that deletes,
 * e.g. "B", the third %s the one that changes between Arabic and Latin letters, e.g. "Y" */
#define UI_NE_LEGEND_AR_PAD NF_(NAME, "Up/Down letter, Right/%s add, Left/%s del, %s Letters, Start OK")
/* TR: the keys: Enter is OK, Esc is Cancel, Tab changes between Arabic and Latin letters */
#define UI_NE_LEGEND_AR_KEYS N_(NAME, "Enter OK / Esc Cancel / Tab Letters")

/* Font atlas decompression & UTF-8 text measurement */
int ui_lz4_decode_block(const uint8_t *src, int slen, uint8_t *dst, int dst_len);
int ui_font_decompress_rgba(uint8_t *dst_rgba, int dst_bytes);
uint32_t ui_utf8_next_n(const char **p, const char *end);
uint32_t ui_utf8_next(const char **p);
const UiGlyph *ui_font_glyph(uint32_t cp);
float ui_font_kern(uint32_t prev_cp, uint32_t cp);
const UiGlyph *ui_font_ar_glyph(uint32_t cp);   /* menu_font_ar.h: an Arabic letter's joined form, else NULL */

/* The atlases: Inter's, always there, and one for each of the two other scripts, one channel, loaded when first needed */
enum { UI_ATLAS_INTER, UI_ATLAS_ZH, UI_ATLAS_AR, UI_ATLASES };
typedef struct {
    int w, h;
    float px_range;   /* of its distance field, in texels */
    float em;         /* texels */
} UiAtlasInfo;
void ui_atlas_info(int atlas, UiAtlasInfo *a);
int ui_atlas_unpack(int atlas, uint8_t *plane, int bytes);   /* a script's: w x h bytes; 0 = failed */
/* asked before a script's glyph is given out: can it be drawn (ui_draw.c loads its atlas)? NULL: yes */
extern int (*ui_atlas_ready)(int atlas);
/* the glyph every text is measured and drawn with: of the first atlas that has cp and is there, else Inter's '?' */
const UiGlyph *ui_glyph(uint32_t cp, int *atlas);

/* The menu's language is Arabic: every text is a right-to-left paragraph, in which a Latin run keeps its order, and left
 * and right inside a box change places. Off, a text's own first letter decides, and boxes are filled from the left. */
void ui_text_set_rtl(int on);
int  ui_text_rtl(void);
/* A name from outside the translations in a text that is shown: a key (some are only a sign: "[", "Keypad +"), a device, a
 * folder; or a reason in English, which can have a colon or end with a quote. In an Arabic menu it is put between U+2066
 * and U+2069, which ui_text_visual takes out again: it is drawn as it is spelled, and the signs around it stay out of it.
 * Else (and for a name with right-to-left letters) the name itself. */
#define UI_NAME(name) ui_name((char[UI_VALUE_BYTES]){ 0 }, UI_VALUE_BYTES, name)
const char *ui_name(char *buf, size_t n, const char *name);
/* The glyphs of a line from left to right, joined and in order; 0: it is drawn as it is typed. */
#define UI_LINE_UNITS 512   /* the longest line, as native/arabic/ui_line.h */
int  ui_text_visual(const char *s, int max_bytes, uint16_t *v, int cap);

/* A text on one line of a given width: whole, or its start with "…" (at the left in a right-to-left paragraph). */
typedef struct {
    int   bytes;   /* of the text */
    int   cut;     /* "…" stands behind them */
    float width;   /* with it */
} UiTextFit;
void ui_text_fit(const char *s, float px, float max_w, UiTextFit *f);
int  ui_text_fit_visual(const char *s, const UiTextFit *f, uint16_t *v, int cap);   /* as ui_text_visual */
/* Where a text stands in r, cut to it: align -1 at its start (left; in an Arabic menu right), 0 in the middle, 1 at its
 * end; pad on both sides unless in the middle. Returns the left edge. */
float ui_text_place(UiRect r, int align, float pad, float px, const char *s, UiTextFit *f);

float ui_font_cap_height_em(void);
float ui_font_line_height_em(void);
float ui_font_tab_adv_em(void);
float ui_text_width(const char *s, float px);
float ui_text_width_n(const char *s, int max_bytes, float px);
float ui_text_u16_width(const uint16_t *v, int n, float px);   /* glyphs of ui_text_visual */
float ui_text_dp(float dp);   /* the size of a text of dp in the menu's language: small Chinese and Arabic text is larger */
float ui_least_dp(float dp);   /* the least size a text gets that is made smaller to fit: dp, in Chinese 13, in Arabic 12 */
float ui_dp_px(const UiMetrics *m, float dp);   /* dp in pixels, at least dp */
/* the size of a row's value s in a box w wide, 13 dp (Chinese 14); one that is too long gets a smaller margin (*pad), then
 * smaller letters, 11 dp at least */
float ui_value_px(const UiMetrics *m, const char *s, float w, float *pad);
/* a text in a box: on one line at px, else smaller, but not under min_px, else on two lines where the box is high enough
 * (at a size that breaks no word, if there is one), else on one, cut */
typedef struct {
    float px;
    int   lines, cut;
    UiWrapLines wrap;   /* two lines */
} UiTextLines;
void ui_text_lines(UiTextLines *t, const char *s, UiRect r, float px, float min_px);
/* A legend, its pieces parted by "   |   ", in max_w: whole at px, a little smaller (not under min_px), else without whole
 * pieces, the one before the last first: the last, which closes, stays. Returns the size. */
float ui_legend_fit(char *out, size_t n, const char *s, float px, float min_px, float max_w);
/* "60%" as the menu's language writes it ("60 %" in French) */
void ui_percent(char *buf, size_t n, int percent);
/* Lines of at most max_w: broken at spaces, in Chinese also between characters, except beside marks that may not start
 * or end a line */
void ui_text_wrap(const char *s, float px, float max_w, UiWrapLines *out);
/* the same, kept from frame to frame: a help text stands there for many, and an Arabic line is shaped per word */
const UiWrapLines *ui_text_wrap_kept(const char *s, float px, float max_w);
/* how many of its lines a box shows (ui_draw_wrapped_text) */
int ui_wrap_shown(const UiWrapLines *l, UiRect box, float px, float line_gap);
/* ui_text_visual of line i. A line in the middle of a name has neither of its marks and is still the name's. */
int ui_wrap_visual(const char *s, const UiWrapLines *l, int i, uint16_t *v, int cap);
/* One line in max_w: the first of the n strings that fits at px, else the last (the shortest) at the size that
 * fits it, but not below min_px (there it is still cut). Returns its index; *fit_px: the size to draw it at. */
int ui_fit_line(const char *const *s, int n, float px, float min_px, float max_w, float *fit_px);
/* The footer while a question waits whose answer loses unsaved progress: warn, then keys ("" none), on one line, or in two
 * where that lets them be larger, at most px and at least 9 px high. Where not even that fits max_w x max_h, the keys go
 * and never the warning. Returns the lines; *fit_px: the size to draw them at. */
int ui_warn_lines(char out[2][UI_LEGEND_BYTES], const char *warn, const char *keys, float px, float max_w, float max_h,
                  float *fit_px);
/* Name Entry's legend (UI_NE_LEGEND*, the _AR ones with the Arabic letters) with the active controller's button
 * names (pad: a controller is connected; else the _KEYS one is the last), written to buf: the longest that fits
 * max_w at px (ui_fit_line; the last at down to 10 px). Where the last cannot fit one line at 10 px and max_lines
 * is 2, it is split after a comma (", ", "، ", "，") into two lines ('\n' between them) at the largest size from px down to 10 px
 * that fits both; else it is cut. Returns its index (0 the whole legend); *fit_px: the size to draw it at;
 * *lines: 1 or 2. */
int ui_ne_legend(char *buf, size_t n, int arabic, int pad, const char *confirm, const char *cancel, const char *alt,
                 float px, float max_w, int max_lines, float *fit_px, int *lines);

/* The answers of the save-state interfaces (runtime/savestate.h) in the menu's language: a slot's date from
 * albw_ss_slot_when ("2026-12-22 14:05", with "(other build)"; form: UI_DATE_FORMS), and the outcome of the last request from
 * albw_ss_note_kind, which returns the toast's kind: 0 nothing to say, 1 done, 2 failed. */
#define UI_DATE_FORMS 3   /* whole; without the year; then without "(other build)" too: for a box that has no room */
void ui_state_date(char *buf, size_t n, int64_t when, int older, int form);
/* the compiler's __DATE__ ("Dec 22 2026") as "2026-12-22"; one that is not a date stays as it is */
void ui_build_date(char *buf, size_t n, const char *date);
int ui_state_note(char *buf, size_t n, int kind, int slot, const char *why);

/* Responsive metrics & workspace geometry */
void ui_compute_metrics(UiMetrics *m, int fb_w, int fb_h,
                        float pixel_density, float display_scale,
                        int ui_scale_pct, int has_touch, int is_handheld,
                        int safe_l, int safe_t, int safe_r, int safe_b);

/* ... and then the menu's own on Android (ui_draw.c ui_get_menu_metrics): sp_px: pixels of 1 sp, the player's font size in it;
 * 0 or less: not known, nothing changes */
void ui_metrics_phone(UiMetrics *m, float sp_px);

void ui_workspace_compute(UiWorkspaceLayout *wl, const UiMetrics *m,
                          const UiRowSpec *specs, int row_count,
                          float scroll_y, int preview_mask);

/* The header, filled from the right: X (wl->close_btn), the language button, the search pill; then from the left the title
 * and the section tag. What does not fit is left out (a box of zero size), in this order: tag, title, pill, the arrow; while
 * a query is typed the name in the button before the pill. */
typedef struct {
    UiRect title, tag, pill;
    UiRect lang;                 /* the button: globe and the language's own name (never cut: whole or not there) */
    UiRect lang_hit;             /* its touch area: up to the panel's edge, down to the tabs, half the gap at the sides */
    UiRect arrow, globe, name;   /* in the button; arrow: "Up leads here" */
    float  title_px, lang_px;
} UiHeaderLayout;
/* name: the language shown; arrow: wanted (the last input was not touch); tag, pill: their texts; searching: a query is
 * typed into the pill, which then takes 180 dp or what is left */
void ui_header_compute(UiHeaderLayout *h, const UiWorkspaceLayout *wl, const char *name, int arrow, const char *tag,
                       const char *pill, int searching);

/* The language picker: Auto and the eight languages, in the middle of the window over the menu; the same in every language,
 * from the left. One column, or two with Auto above them. */
typedef struct {
    UiRect panel, globe, close;
    UiRect entry[ML_COUNT];      /* by language, ML_AUTO first */
    UiRect line;                 /* between Auto and the languages */
    UiRect ok, cancel;           /* the bottom line: a button's name, then its sign; zero: left out */
    int    cols;
    float  px, foot_px;          /* the entries' text, the bottom line's */
    float  text_x;               /* the name begins here in its entry; the tick before it */
} UiLangPicker;
/* names: what the entries say; ok, cancel: the names of the two buttons, NULL after touch */
void ui_lang_picker_compute(UiLangPicker *p, const UiMetrics *m, const char *const names[ML_COUNT], const char *ok,
                            const char *cancel);
enum { UI_PICK_NONE = -1, UI_PICK_CLOSE = -2, UI_PICK_OUTSIDE = -3 };
int ui_lang_picker_hit(const UiLangPicker *p, float x, float y);   /* an entry, or one of these */
/* a language's name as the menu shows it: its own, but the English one where that cannot be drawn (no atlas) and while
 * English is forced */
const char *ui_lang_name(int lang);

/* The title screen's "Press {A} or Enter" (single-screen mode), in one line on the top screen */
typedef struct {
    char  pre[UI_LABEL_BYTES];   /* before the button's picture, after it: without the spaces beside it */
    const char *post;
    float px, gap, rad, pre_w, post_w;   /* rad: the button's */
    UiRect line;                 /* from the first letter to the last, as high as the button */
} UiTitleHint;
void ui_title_hint_compute(UiTitleHint *h, UiRect top, const char *text);

/* The globe on the title screen (SPEC-menu-language 11, question 3): globe, the language's own name, the key or button that
 * opens the menu. In a corner of the window that is clear of the game's title and the port's prompt. */
#define UI_TITLE_CTL 16
typedef struct {
    UiRect area;                 /* where it may stand: the window */
    UiRect top, bottom;          /* the game's screens in the window; zero size: not shown */
    const char *hint;            /* the prompt on the top screen; NULL: none */
    UiRect ctl[UI_TITLE_CTL];    /* where a finger gets an on-screen control */
    int    ctl_n;
    UiRect fps;                  /* the FPS figure (ui_fps_box), drawn over the globe; zero size: not shown */
    float label_px;              /* on Android the letters of the menu's rows: the name's are not smaller where there is room; else 0 */
} UiTitleView;
typedef struct {
    UiRect box, globe, name, key;   /* key, name: zero size where there is no room for it (the name: only beside a cut-out) */
    UiRect hit;                  /* its touch area: up to the corner, finger size with touch; clear of the controls and the prompt */
    float  px;
    int    fb_w, fb_h;
} UiTitleGlobe;
/* name: the language shown; key: NULL for none. 1: placed; 0: no room (hit is empty) */
int ui_title_globe_compute(UiTitleGlobe *g, const UiMetrics *m, const UiTitleView *v, const char *name, const char *key);
/* a text in the title's picture (0 .. UI_TITLE_TEXTS - 1) in the window; zero size where its screen is not shown */
#define UI_TITLE_TEXTS 5
#define UI_TITLE_LINE 2     /* the copyright line */
#define UI_TITLE_PROMPT 3   /* from here on "Press A": the bottom screen's, the port's */
UiRect ui_title_text(const UiTitleView *v, int i);
/* the FPS figure at the top right of the window, for a text of this width */
UiRect ui_fps_box(const UiMetrics *m, float text_w);

/* The size of the section names: one for all six, the largest at which the widest (m.tab_label_em) fits its tab */
#define UI_TAB_MIN_PX 11.0f
float ui_tab_px(const UiWorkspaceLayout *wl);

void ui_ne_layout_compute(UiNeLayout *out, const UiMetrics *m);   /* UI_NE_LATIN, no controller */
/* pad_names: the connected controller's button names for the legend (confirm, cancel, alt; input_menu_labels),
 * NULL with none: they decide whether the hint takes two lines (hint_lines) */
void ui_ne_layout_compute_page(UiNeLayout *out, const UiMetrics *m, int page, const char *const *pad_names);
/* The size Name Entry's action buttons' labels are drawn at (centred), from px: the largest up to px at which every
 * label, with the letter switch both of its, fits its button, across (round 3 Q2) and up and down (round 4 W1) */
float ui_ne_button_px(const UiNeLayout *l, float px);

/* What a row's texts need, for ui_workspace_compute. label: of a row with arrows the one it has when it is not armed */
void ui_row_measure(UiRowSpec *sp, const UiMetrics *m, const char *label, const char *value);
UiRect ui_row_label_box(const UiRowLayout *rl, const UiMetrics *m);   /* the label's, beside the "changed" dot */
float ui_label_min_px(const UiMetrics *m);   /* a label's (ui_text_lines) */
float ui_small_px(const UiMetrics *m);   /* the least of a menu size of 100%: the menu language row's, where larger letters would be cut */
/* one size for the two buttons of an armed row: px, smaller where a text or the button's height needs it, down to 10 px */
float ui_confirm_px(const UiRowLayout *rl, float px, const char *yes, const char *no);
UiRect ui_footer_box(const UiWorkspaceLayout *wl);   /* the footer's text */
/* a note there, where there is no detail card: ui_text_lines, and down to 9 dp before the end of it (a folder) is cut */
void ui_footer_note(UiTextLines *t, const char *s, const UiWorkspaceLayout *wl);

/* The detail card of the selected row (wl->detail_card), top down; a box of zero size is not shown */
typedef struct {
    UiRect title;   /* the row's label; tall cards only */
    UiRect pill;    /* the conflict line, else the "Default" one */
    UiRect note;    /* the last action's result, wrapped */
    UiRect help;    /* wrapped */
    float  px, note_px, help_px;   /* of the pill, note and help; the two get smaller where they do not fit */
    int    tall;    /* room for the title; the pill has a background and the note stands beside it */
} UiDetailLayout;
#define UI_DETAIL_GAP(m) (3.0f * (m)->scale)   /* between the lines of note and help */
/* Which of them the row has: a key conflict, a value that is not the default, a note ("" none), a help text (NULL none).
 * title: the row's label; one too long for a line gets two. The "Default" pill gives way to a note. A short card shows one of
 * the conflict and the note, and no "Default" pill. Where note or help would be cut, the title goes (the row says it too),
 * then they get smaller, then the "Default" pill goes. */
void ui_detail_compute(UiDetailLayout *d, const UiWorkspaceLayout *wl, const char *title, int conflict, int modified,
                       const char *note, const char *help);

/* The texts outside the rows, the detail card and the name box: their size and the room they have, for the code that
 * draws them and for the tests. `in` is what the box stands in: the window, or as given here. */
typedef enum {
    UI_BOX_TOAST,         /* text_w: the name's width, and the value's + 12 dp */
    UI_BOX_ZOOM,          /* "Zoom Preview" pill */
    UI_BOX_CARD,          /* shader card (no text of its own) */
    UI_BOX_CARD_TITLE,    /* its title; the count stands at the right end of the same line */
    UI_BOX_CARD_LINE,     /* its line under the bar */
    UI_BOX_NOTICE,        /* update notice; in: the top screen */
    UI_BOX_HINT,          /* title screen's prompt, its middle line; in: the top screen */
    UI_BOX_BADGE,         /* "LIVE PREVIEW"; in: the preview card */
    UI_BOX_TAG,           /* the word at the card's right end; in: the preview card right of the badge */
    UI_BOX_SLOT_BADGE,    /* the save-state slot; in: the preview card */
    UI_BOX_SLOT_STATE,    /* "No picture" ..., in an empty frame; in: the preview card */
    UI_BOX_PREVIEW_NOTE   /* the line under the preview; in: wl->preview_note */
} UiBoxId;
typedef struct {
    UiRect box;    /* the background */
    UiRect text;   /* the room for the text: it fits when it is no wider */
    float  px;     /* the text's size; UI_BOX_HINT: the largest */
} UiSlotBox;
float ui_slot_px(UiBoxId id, const UiMetrics *m, UiRect in);
void ui_slot_box(UiSlotBox *out, UiBoxId id, const UiMetrics *m, UiRect in, float text_w);   /* text_w: at ui_slot_px */
/* the size at which a text as wide as text_w at ui_slot_px fits into room: at most that one, and not much smaller */
float ui_slot_fit_px(UiBoxId id, const UiMetrics *m, UiRect in, float text_w, float room);

UiHitResult ui_workspace_hit(const UiWorkspaceLayout *wl, float mx, float my);

/* Snap row `row_idx` inside visible body_clip and return updated clamped scroll_y */
float ui_workspace_ensure_visible(const UiWorkspaceLayout *wl, int row_idx, float scroll_y);

#ifdef __cplusplus
}
#endif
