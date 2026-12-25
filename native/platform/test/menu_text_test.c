/* The path every text of the port's UI takes (SPEC-menu-language 5.3, 5.4): glyphs from three atlases, Arabic shaped and
 * in order with its Latin runs, cutting and wrapping of both scripts, what changes sides in an Arabic menu, and the
 * layouts that follow the length of a translation. With arabic/ui_line.h (test/ui_line.cpp) and sample translations. */
#define MENU_LANG_DATA "test/menu_text_sample.h"
#include "../ui_layout.c"

#include <math.h>

static int g_fail;
#define CHECK(c, ...) do { if (!(c)) { if (g_fail++ < 40) { fprintf(stderr, "FAIL %d: ", __LINE__); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } } while (0)
#define LEN(a) ((int)(sizeof(a) / sizeof *(a)))

static void lang(int l) {
    menu_lang_set(l);
    ui_text_set_rtl(l == ML_AR);
}

/* ---- the order of a line. "\1" .. "\6": six Arabic words; drawn, each is its shaped form */
static const char *const word[7] = { "", "حفظ", "الحالة", "خطأ", "من", "إلى", "سرعة" };

static void put_words(char *out, const char *s) {
    for (; *s; s++) {
        if (*s > 0 && *s < 7) out += sprintf(out, "%s", word[(int)*s]);
        else *out++ = *s;
    }
    *out = 0;
}

/* the glyphs v as text, with the words back in place of their forms */
static void name_words(char *out, const uint16_t *v, int n) {
    for (int i = 0; i < n;) {
        int found = 0;
        for (int k = 1; k < 7 && !found; k++) {
            uint16_t w[16];
            int m = ui_text_visual(word[k], -1, w, 16);
            if (m <= n - i && !memcmp(v + i, w, (size_t)m * sizeof *w)) *out++ = (char)k, i += m, found = 1;
        }
        if (!found) *out++ = v[i] < 0x80 ? (char)v[i] : v[i] == 0x2026 ? '^' : '~', i++;
    }
    *out = 0;
}

static void order(int line, const char *typed, const char *drawn) {
    char s[400], got[400];
    uint16_t v[UI_LINE_UNITS];
    put_words(s, typed);
    name_words(got, v, ui_text_visual(s, -1, v, UI_LINE_UNITS));
    if (strcmp(got, drawn)) {
        g_fail++;
        fprintf(stderr, "FAIL %d: \"", line);
        for (const char *p = typed; *p; p++) fprintf(stderr, *p < 7 ? "<%d>" : "%c", *p);
        fprintf(stderr, "\" is drawn \"");
        for (const char *p = got; *p; p++) fprintf(stderr, *p < 7 ? "<%d>" : "%c", *p);
        fprintf(stderr, "\"\n");
    }
}
#define ORDER(typed, drawn) order(__LINE__, typed, drawn)

/* format with a name put in by UI_NAME for its "$"; the same in what is drawn, where the name is as it is spelled */
static void order_name(int line, const char *format, const char *name, const char *drawn) {
    char typed[400], want[400];
    const char *a = strchr(format, '$'), *b = strchr(drawn, '$');
    snprintf(typed, sizeof typed, "%.*s%s%s", (int)(a - format), format, UI_NAME(name), a + 1);
    snprintf(want, sizeof want, "%.*s%s%s", (int)(b - drawn), drawn, name, b + 1);
    order(line, typed, want);
}
#define ORDER_NAME(format, name, drawn) order_name(__LINE__, format, name, drawn)

static void test_arabic_order(void) {
    lang(ML_AR);
    /* SPEC-menu-language 8 */
    ORDER("\1 \2 120 Hz \3 \4", "\4 \3 120 Hz \2 \1");
    ORDER("\1 1x (400x240)", "1x (400x240) \1");
    ORDER("\1 \2 (F5)", "(F5) \2 \1");
    ORDER("Xbox \1 A \2 \3", "\3 \2 A \1 Xbox");
    ORDER("Enter \1 \2   |   Esc \3", "\3 Esc   |   \2 \1 Enter");
    ORDER("\1 Esc   |   Tab \2", "\2 Tab   |   Esc \1");
    ORDER("B/Start/L3 \1", "\1 B/Start/L3");
    ORDER("\1 1: 2026-12-22 14:05 (\2 \3)", "(\3 \2) 2026-12-22 14:05 :1 \1");
    ORDER("\1: ~/.local/state/albw-port/last-run.log", "~/.local/state/albw-port/last-run.log :\1");
    ORDER("\1: Joy-Con (R) \2", "\2 Joy-Con (R) :\1");
    ORDER("\1 save-sets/ \2", "\2 save-sets/ \1");
    ORDER("\1 = Left Shift, Backspace (\2 \3)", "(\3 \2) Left Shift, Backspace = \1");
    ORDER("\1 \2: cannot write file (No space left on device)", "cannot write file (No space left on device) :\2 \1");
    ORDER("\1 50% \2 150%", "%150 \2 %50 \1");
    /* the percent sign is at the left wherever the number stands, a sign before the number stays with it */
    ORDER("100%", "%100");
    ORDER("Xbox: 50%", "%50 :Xbox");
    ORDER("\1: -5%", "%-5 :\1");
    ORDER("\1 50% \2 (50% Zoom)", "(50% Zoom) \2 %50 \1");
    /* a dot parts as a "|" does: camera distance 110% . P / click; slot 3 . its date ("~": the dot) */
    ORDER("\1 \2 110% \xc2\xb7 P / \3", "\3 / P ~ %110 \2 \1");
    ORDER("\1 3 \xc2\xb7 2026-12-22 14:05", "2026-12-22 14:05 ~ 3 \1");
    /* a run ends where Arabic begins, and the sign between the two parts them */
    ORDER("A/\1", "\1/A");
    ORDER("\1/A", "A/\1");
    ORDER("\1-5 \2", "\2 5-\1");
    /* brackets */
    ORDER("\1 (error 5: Access denied.) \2", "\2 (error 5: Access denied.) \1");
    ORDER("\1 (error 5: \3)", "(\3 :error 5) \1");
    ORDER("disk [C:] full) \1", "\1 (disk [C:] full");
    ORDER("open (file \1", "\1 file) open");
    ORDER("12 / 300  (4%)", "12 / 300  (4%)");
    /* a percent sign stays with a run that has letters */
    ORDER("Emulation speed 100%", "Emulation speed 100%");
    ORDER("\1 Volume 50% to 150% \2", "\2 Volume 50% to 150% \1");
    ORDER("Left/Right Zoom | A Reset 100% | Esc \1", "\1 Esc | A Reset 100% | Left/Right Zoom");
    ORDER("Left Ctrl = 100% (\1)", "(\1) Left Ctrl = 100%");
    /* nothing Arabic: a run of its own */
    ORDER("ALBW Workspace", "ALBW Workspace");
    ORDER("/storage/emulated/0/Android/data/x.y/files", "/storage/emulated/0/Android/data/x.y/files");

    ORDER("\1 _old/x", "_old/x \1");
    /* names of keys, devices and folders, as SDL and the player spell them */
    static const char *const names[] = {
        "[", "]", "/", "\\", "-", ".", "'", ";", "A", "Keypad +", "Keypad -", "Keypad *", "Keypad /", "Keypad .", "Keypad (", "Keypad )",
        "Keypad %", "Keypad <", "Keypad &&", "Keypad |", "Left Shift, [", "], [", "-leftx, lefttrigger&righttrigger", "[USB] Pad", "Pad (2)",
        "(old) 1. a: b", "5", "Speakers (Realtek(R) Audio)",
    };
    for (int i = 0; i < LEN(names); i++) {
        ORDER_NAME("$", names[i], "$");
        ORDER_NAME("\1 = $ (\2 \3)", names[i], "(\3 \2) $ = \1");
        ORDER_NAME("\1: $, \2", names[i], "\2 ,$ :\1");
        ORDER_NAME("$ \1", names[i], "\1 $");
        ORDER_NAME("$/Start/L3 \1", names[i], "\1 $/Start/L3");
        ORDER_NAME("\1 $ | Esc \2", names[i], "\2 Esc | $ \1");
    }
    char buf[16];
    CHECK(ui_name(buf, sizeof buf, word[1]) == word[1], "a name with Arabic letters takes the line's order");
    CHECK(!strcmp(ui_name(buf, sizeof buf, "0123456789"), "\xe2\x81\xa6" "012345678" "\xe2\x81\xa9"), "a name cut to its buffer is closed");
    CHECK(!strcmp(ui_name(buf, sizeof buf, "01234567é"), "\xe2\x81\xa6" "01234567" "\xe2\x81\xa9"), "without half a letter");
    menu_lang_force_english(1);
    CHECK(!strcmp(UI_NAME("["), "["), "the bug report has no marks");
    menu_lang_force_english(0);
    CHECK(ui_text_width(UI_NAME("Keypad +"), 14.0f) == ui_text_width("Keypad +", 14.0f), "the marks have no width");
    ORDER("[\xe2\x81\xa9 = \1", "\1 = [");   /* a line that begins inside a name (ui_text_wrap) */
    ORDER("\1 = \xe2\x81\xa6[", "[ = \1");

    lang(ML_EN);
    CHECK(!strcmp(UI_NAME("["), "["), "marks only in an Arabic menu");
    /* the first letter decides, and the runs have no rule of their own, as in Name Entry */
    ORDER("Auto: \1 \2", "Auto: \2 \1");
    ORDER("\1 (Link)", "(Link) \1");
    uint16_t v[8];
    CHECK(ui_text_visual("Emulation speed 100%", -1, v, 8) == 0, "English text is drawn as it is typed");
    CHECK(ui_text_visual("\xe4\xb8\xad\xe6\x96\x87\xef\xbc\x8c", -1, v, 8) == 0, "Chinese too");
    CHECK(ui_text_visual("", -1, v, 8) == 0 && ui_text_visual(NULL, -1, v, 8) == 0 && ui_text_visual(word[1], 0, v, 8) == 0, "nothing");
    CHECK(ui_text_visual(word[1], 2, v, 8) == 1 && v[0] == 0xFEA1, "the first letter alone: isolated");
    CHECK(ui_text_visual("سلام\nx", -1, v, 8) == 3 && v[1] == 0xFEFC, "a line ends at its line end; lam-alef is one glyph");
    /* the first byte of a letter whose others are not the text's: neither read nor a right-to-left letter's */
    char *one = malloc(1);
    CHECK(one != NULL, "memory");
    *one = (char)0xEF;
    CHECK(ui_text_visual(one, 1, v, 8) == 0 && ui_text_width_n(one, 1, 14.0f) == ui_text_width("?", 14.0f), "one byte");
    free(one);
    CHECK(ui_text_visual("\xef\xac\x9d", 1, v, 8) == 0, "the first byte of U+FB1D");
    CHECK(ui_text_visual("\xef\xac\x9d", 3, v, 8) == 1, "U+FB1D");
    char s[2000];   /* longer than a line can be: cut, nothing written past it */
    uint16_t big[UI_LINE_UNITS + 1];
    big[UI_LINE_UNITS] = 0x5A5A;
    lang(ML_AR);
    for (int i = 0; i < 1998; i++) s[i] = i % 3 ? 'a' : i % 2 ? '|' : ' ';
    s[1998] = 0;
    int n = ui_text_visual(s, -1, big, UI_LINE_UNITS);
    CHECK(n > 500 && n <= UI_LINE_UNITS && big[UI_LINE_UNITS] == 0x5A5A, "%d units of a long line", n);
    /* more letters than a line can have, cut and wrapped: ui_longest_start has a place for UI_LINE_UNITS of them */
    static char letters[2 * 20000 + 1];
    for (int i = 0; i < 20000; i++) memcpy(letters + 2 * i, "\xd8\xb3", 2);
    UiTextFit f;
    ui_text_fit(letters, 14.0f, 1e6f, &f);
    CHECK(!f.cut, "the drawn part of a long text fits");
    ui_text_fit(letters, 14.0f, 300.0f, &f);
    CHECK(f.cut && f.bytes > 20 && f.width <= 300.0f, "a long text cut to %d bytes", f.bytes);
    UiWrapLines l;
    ui_text_wrap(letters, 14.0f, 300.0f, &l);
    CHECK(l.line_count == UI_WRAP_MAX_LINES && l.len[0] > 20 && l.width[0] <= 300.0f, "a long text in %d lines", l.line_count);
    lang(ML_EN);
}

/* ---- which atlas */
static unsigned g_there, g_asked;
static int ready(int atlas) { g_asked |= 1u << atlas; return g_there >> atlas & 1; }

static void test_glyphs(void) {
    static const struct { uint32_t cp; int atlas; } in[] = {
        { 'A', UI_ATLAS_INTER }, { 0x2026, UI_ATLAS_INTER }, { 0x201C, UI_ATLAS_INTER }, { 0x53D6, UI_ATLAS_ZH },
        { 0xFF0C, UI_ATLAS_ZH }, { 0xFEF2, UI_ATLAS_AR }, { 0x061F, UI_ATLAS_AR },
    };
    float mix[3];
    for (int there = 0; there < 8; there += 2) {
        ui_atlas_ready = ready;
        g_there = (unsigned)there;
        for (int i = 0; i < LEN(in); i++) {
            int a = -1, has = !in[i].atlas || (there >> in[i].atlas & 1);
            g_asked = 0;
            const UiGlyph *g = ui_glyph(in[i].cp, &a);
            CHECK(g->cp == (has ? in[i].cp : '?') && a == (has ? in[i].atlas : UI_ATLAS_INTER), "U+%04X with atlases %d", (unsigned)in[i].cp, there);
            CHECK(g_asked == (in[i].atlas ? 1u << in[i].atlas : 0u), "U+%04X asks for %u", (unsigned)in[i].cp, g_asked);
        }
        g_asked = 0;
        int a;
        CHECK(ui_glyph(0x9F98, &a)->cp == '?' && !a && !g_asked, "a character no atlas has loads none");
        if (there == 0) mix[0] = ui_text_width("取消 \xd9\x86", 10.0f);
    }
    ui_atlas_ready = NULL;
    mix[1] = ui_text_width("取消 \xd9\x86", 10.0f);
    mix[2] = ui_text_width("?? ?", 10.0f);
    CHECK(fabsf(mix[0] - mix[2]) < 0.01f && mix[1] > mix[0] + 1.0f, "what cannot be drawn is measured as ? (%.2f %.2f %.2f)", mix[0], mix[1], mix[2]);
}

/* ---- cutting */
static int next_letter(const char *s, int at) {
    const char *p = s + at;
    ui_utf8_next(&p);
    return (int)(p - s);
}

/* a sign that a cut must not leave behind: loose before the cut sign, it would change sides in a right-to-left line */
static int loose(char c) { return c && strchr(" -_.,:;/(|~", c) != NULL; }

static void test_fit(void) {
    static const char *const text[] = {
        "حفظ الحالة 3 من 10 (Xbox Wireless Controller)", "سلام", "خانة فارغة", "أعلى/أسفل: حرف، يمين: إضافة",
        "Reset bindings for all controllers",
        "取消 确定 120 Hz 取消确定", "~/.local/state/albw-port/last-run.log",
    };
    for (int l = ML_EN; l <= ML_AR; l += ML_AR - ML_EN)
        for (int t = 0; t < LEN(text); t++) {
            lang(l);
            const char *s = text[t];
            UiTextFit f;
            float whole = ui_text_width(s, 14.0f), sign = ui_text_width("…", 14.0f);
            ui_text_fit(s, 14.0f, whole, &f);
            CHECK(!f.cut && f.bytes == (int)strlen(s) && f.width == whole, "a text that fits is whole");
            for (float w = 1.0f; w < whole; w += 1.7f) {
                ui_text_fit(s, 14.0f, w, &f);
                CHECK(f.cut && f.bytes >= 0 && f.bytes < (int)strlen(s), "%.1f px of %.1f: cut", w, whole);
                CHECK(f.width <= (f.bytes ? w : sign) + 0.01f, "\"%.*s…\" is %.2f px in %.2f", f.bytes, s, f.width, w);
                char part[200];
                snprintf(part, sizeof part, "%.*s", f.bytes, s);
                ui_utf8_trim(part);
                CHECK((int)strlen(part) == f.bytes, "a letter cut in half");
                UiTextFit more = f;
                while ((l == ML_AR || t < 4) && loose(s[more.bytes])) more.bytes++;
                more.bytes = next_letter(s, more.bytes);
                int lead = 0;
                while (loose(s[lead])) lead++;
                CHECK((l == ML_EN && t >= 4) || f.bytes <= lead || !loose(s[f.bytes - 1]), "\"%s\" ends with a loose sign", part);
                for (;; more.bytes = next_letter(s, more.bytes)) {   /* a longer start can be narrower: "ف" before "ا" */
                    CHECK(ui_cut_width(s, more.bytes, 14.0f) > w - 0.01f, "\"%s\" could have %d bytes in %.1f px", part, more.bytes, w);
                    if (more.bytes == (int)strlen(s)) break;
                }
                uint16_t v[UI_LINE_UNITS];
                int n = ui_text_fit_visual(s, &f, v, UI_LINE_UNITS), atlas;
                CHECK((n > 0) == (l == ML_AR && f.bytes > 0) || t < 4, "visual only in an Arabic menu");
                if (!n) continue;
                CHECK(fabsf(ui_text_u16_width(v, n, 14.0f) - f.width) < 0.01f, "measured as it is drawn");
                CHECK(v[0] == 0x2026, "the cut is at the left end");
                for (int i = 0; i < n; i++) CHECK(ui_glyph(v[i], &atlas)->cp == v[i], "U+%04X has no glyph", v[i]);
            }
        }
    lang(ML_EN);
}

/* ---- the side of a box a text stands on */
static void test_place(void) {
    UiRect r = { 100.0f, 10.0f, 200.0f, 20.0f };
    UiTextFit f;
    float w = ui_text_width("Save", 14.0f);
    CHECK(ui_text_place(r, -1, 8.0f, 14.0f, "Save", &f) == 108.0f, "left");
    CHECK(ui_text_place(r, 1, 8.0f, 14.0f, "Save", &f) == 300.0f - 8.0f - w, "right");
    CHECK(ui_text_place(r, 0, 8.0f, 14.0f, "Save", &f) == 100.0f + (200.0f - w) * 0.5f, "middle");
    float cut = ui_text_place(r, -1, 8.0f, 60.0f, "Save state", &f);
    CHECK(cut == 108.0f && f.cut && f.width <= 184.0f, "cut to the box less its padding");
    ui_text_place(r, 0, 8.0f, 60.0f, "Save state", &f);
    CHECK(f.cut && f.width <= 200.0f && f.width > 100.0f, "in the middle, cut to the box");
    r.w = 6.0f;
    ui_text_place(r, 0, 1.0f, 14.0f, "W", &f);
    CHECK(!f.cut && f.bytes == 1, "a key's letter is not turned into the cut sign");
    r.w = 200.0f;
    lang(ML_AR);
    CHECK(fabsf(ui_text_place(r, -1, 8.0f, 14.0f, "Save", &f) - (292.0f - w)) < 0.01f, "Arabic: the start is at the right");
    CHECK(ui_text_place(r, 1, 8.0f, 14.0f, "Save", &f) == 108.0f, "and the end at the left");
    CHECK(fabsf(ui_text_place(r, 0, 8.0f, 14.0f, "Save", &f) - (100.0f + (200.0f - w) * 0.5f)) < 0.01f, "the middle stays");
    cut = ui_text_place(r, -1, 8.0f, 14.0f, "حفظ الحالة 3 من 10 حفظ الحالة 3 من 10 حفظ الحالة", &f);
    CHECK(f.cut && cut >= 107.99f && cut < 125.0f && fabsf(cut + f.width - 292.0f) < 0.01f, "a cut text begins at the right edge");
    lang(ML_EN);
}

/* ---- wrapping */
/* every line in order inside max_w, as wide as it is drawn, nothing between two lines but spaces */
static void check_lines(const char *s, const UiWrapLines *w, float px, float max_w) {
    int at = 0;
    for (int i = 0; i < w->line_count; i++) {
        for (; at < w->start[i]; at++) CHECK(s[at] == ' ' || s[at] == '\n', "\"%s\": byte %d is in no line", s, at);
        CHECK(w->len[i] > 0 && fabsf(ui_text_width_n(s + w->start[i], w->len[i], px) - w->width[i]) < 0.01f, "line %d's width", i);
        CHECK(w->width[i] <= max_w + 0.01f, "line %d: %.1f px in %.1f", i, w->width[i], max_w);
        at = w->start[i] + w->len[i];
    }
    if (w->line_count < UI_WRAP_MAX_LINES) CHECK(strspn(s + at, " \n") == strlen(s + at), "\"%s\": the end is missing", s);
}

static void test_wrap_arabic(void) {
    static const char s[] = "تشغيل الشاشة بسرعة 120 Hz يجعل الصورة أكثر سلاسة.\nالملفات في ~/.local/share/albw-port/save-sets ثم أعد التشغيل";
    lang(ML_AR);
    for (float px = 12.0f; px <= 30.0f; px += 6.0f)
        for (float w = 60.0f; w < 700.0f; w += 3.0f) {
            UiWrapLines l;
            ui_text_wrap(s, px, w, &l);
            check_lines(s, &l, px, w);
            for (int i = 0; i < l.line_count; i++) {
                int end = l.start[i] + l.len[i];
                /* inside a word only when the word alone is wider than the line */
                if (s[end] && s[end] != ' ' && s[end] != '\n') {
                    int from = l.start[i], to = end;
                    while (s[to] && s[to] != ' ' && s[to] != '\n') to++;
                    CHECK(!memchr(s + from, ' ', (size_t)l.len[i]) && ui_text_width_n(s + from, to - from, px) > w, "%.0f px: a word is cut", w);
                }
                /* the next word would not have fitted */
                if (s[end] == ' ') {
                    int to = end + 1;
                    while (s[to] && s[to] != ' ' && s[to] != '\n') to++;
                    CHECK(ui_text_width_n(s + l.start[i], to - l.start[i], px) > w, "%.0f px: line %d could be longer", w, i);
                }
                uint16_t v[UI_LINE_UNITS];
                int n = ui_text_visual(s + l.start[i], l.len[i], v, UI_LINE_UNITS), a;
                CHECK(n > 0, "a line in order");
                for (int k = 0; k < n; k++)
                    CHECK(!(v[k] >= 0x0621 && v[k] <= 0x064A) && ui_glyph(v[k], &a)->cp == v[k], "U+%04X is asked for", v[k]);
            }
        }
    /* a path wider than the line: every part of it is drawn as it is typed */
    static const char *const path[] = {
        "Android/data/io.github.spacestate1.albwnative/files/share/albw-port/save_sets/_old", "C:\\Users\\a-b\\albw_port\\last-run.log",
        "~/.local/state/albw--port/x__y/files(old)/a[1]/last-run.log", "--------------------------------", "é-é-é-é-é-é-é-é-é-é-é-é-é-é-é-é",
    };
    for (int t = 0; t < LEN(path); t++)
        for (float w = 60.0f; w < 700.0f; w += 1.0f) {
            UiWrapLines l;
            ui_text_wrap(path[t], 14.0f, w, &l);
            check_lines(path[t], &l, 14.0f, w);
            for (int i = 0; i < l.line_count; i++) {
                uint16_t v[UI_LINE_UNITS];
                int n = ui_text_visual(path[t] + l.start[i], l.len[i], v, UI_LINE_UNITS), k = 0;
                const char *p = path[t] + l.start[i];
                while (k < n && ui_utf8_next(&p) == v[k]) k++;
                CHECK(n && k == n, "%.0f px: \"%.*s\" is drawn in another order", w, l.len[i], path[t] + l.start[i]);
            }
        }
    /* a note with a key in it, broken anywhere: the key's sign is never mirrored */
    char note[200];
    snprintf(note, sizeof note, "%s %s = %s (%s)", word[1], word[2], UI_NAME("Keypad (, Left Shift, ["), word[3]);
    for (float w = 50.0f; w < 400.0f; w += 1.0f) {
        UiWrapLines l;
        ui_text_wrap(note, 14.0f, w, &l);
        check_lines(note, &l, 14.0f, w);
        UiTextFit f;   /* cut: the cut sign is at the left end, not at the end of the name */
        uint16_t cut[UI_LINE_UNITS];
        ui_text_fit(note, 14.0f, w, &f);
        CHECK(!f.cut || (ui_text_fit_visual(note, &f, cut, UI_LINE_UNITS) > 1 && cut[0] == 0x2026), "%.0f px: \"%.*s\" and the cut sign", w, f.bytes, note);
        int sign[4] = { 0 };
        for (int i = 0; i < l.line_count; i++) {
            uint16_t v[UI_LINE_UNITS];
            int n = ui_wrap_visual(note, &l, i, v, UI_LINE_UNITS);
            CHECK(fabsf(ui_text_u16_width(v, n, 14.0f) - l.width[i]) < 0.01f, "%.0f px: line %d is as wide as it is drawn", w, i);
            for (int k = 0; k < n; k++) sign[0] += v[k] == '[', sign[1] += v[k] == ']', sign[2] += v[k] == '(', sign[3] += v[k] == ')';
        }
        CHECK(sign[0] == 1 && !sign[1] && sign[2] == 2 && sign[3] == 1, "%.0f px: signs %d %d %d %d", w, sign[0], sign[1], sign[2], sign[3]);
    }
    lang(ML_EN);
    UiWrapLines l;   /* and Arabic in another menu */
    ui_text_wrap(word[2], 14.0f, 500.0f, &l);
    CHECK(l.line_count == 1 && l.width[0] == ui_text_width(word[2], 14.0f), "one word, one line");
}

static uint32_t last_cp(const char *s, int n) {
    int i = n - 1;
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80) i--;
    const char *p = s + i;
    return ui_utf8_next(&p);
}

/* a sample with a character that no atlas has would be measured with "?" in its place */
static void check_glyphs(const char *s) {
    int atlas;
    for (uint32_t cp; (cp = ui_utf8_next(&s)) != 0;)
        CHECK(ui_glyph(cp, &atlas)->cp == cp, "the sample's U+%04X has no glyph", (unsigned)cp);
}

static int ascii_word(char c) { return c > ' ' && c < 0x7F; }   /* char is unsigned on ARM */

/* where the line that ends at s[at] could have ended next: the next space, or the next place between two characters */
static int next_break(const char *s, int at) {
    const char *p = s + at;
    uint32_t prev = ui_utf8_next(&p), cp;
    for (;; prev = cp) {
        int here = (int)(p - s);
        if (!(cp = ui_utf8_next(&p)) || cp == ' ' || (prev != ' ' && ui_zh_break(prev, cp))) return here;
    }
}

static void test_wrap_chinese(void) {
    static const char *const text[] = {
        "启用 120 Hz 显示后，画面更平滑。",
        "备份（save-sets/）放回“ALBW”中，重启后更新……请确认——之后按 Enter：100% 显示！",
        "重启游戏?未保存(100%)进度清除",
        "手柄：上/下选字，右/回退出，按键–文字，关闭",
        "Enter / A：绑定。Delete：清除。Backspace / X：恢复默认。T / 按下右摇杆：打开、关闭“Hold to Run”（按 Shift 停用）。",
    };
    lang(ML_ZH);
    for (int t = 0; t < LEN(text); t++) check_glyphs(text[t]);
    CHECK(!ui_zh_break(0x4E0A, 0xFF0F) && !ui_zh_break(0xFF0F, 0x4E0A), "no break beside a full-width slash (it has no glyph)");
    for (int t = 0; t < LEN(text); t++)
        for (float w = t ? 100.0f : 60.0f; w <= 400.0f; w += 1.0f) {   /* text 1 has a word and its brackets of 97 px */
            UiWrapLines l;
            const char *s = text[t];
            ui_text_wrap(s, 14.0f, w, &l);
            check_lines(s, &l, 14.0f, w);
            for (int i = 0; i < l.line_count; i++) {
                const char *p = s + l.start[i];
                int end = l.start[i] + l.len[i];
                uint32_t first = ui_utf8_next(&p), last = last_cp(s + l.start[i], l.len[i]);
                CHECK(!ui_cp_in(first, "、。，：；！？）》」』】’”—–…·／/%.,:;!?)") || !i || s[l.start[i] - 1] == ' ', "%.0f px: line %d of %d starts with U+%04X", w, i, t, (unsigned)first);
                CHECK(!ui_cp_in(last, "（《「『【‘“(／/") || s[end] == ' ', "%.0f px: line %d of %d ends with U+%04X", w, i, t, (unsigned)last);
                CHECK(i + 1 == l.line_count || !(ascii_word(s[end - 1]) && ascii_word(s[end])), "%.0f px: a word or number is cut in \"%s\"", w, s);
                if (i + 1 == l.line_count) continue;
                int longer = next_break(s, end) - l.start[i];
                CHECK(ui_text_width_n(s + l.start[i], longer, 14.0f) > w - 0.01f, "%.0f px: line %d, \"%.*s\", could be \"%.*s\"", w, i,
                      l.len[i], s + l.start[i], longer, s + l.start[i]);
            }
        }
    lang(ML_EN);
    UiWrapLines l;   /* a word longer than the line is cut, as today */
    ui_text_wrap("abcdefghijklmnopqrstuvwxyz", 14.0f, 60.0f, &l);
    CHECK(l.line_count >= 3, "a long word: %d lines", l.line_count);
    check_lines("abcdefghijklmnopqrstuvwxyz", &l, 14.0f, 60.0f);
    /* without Chinese the space after a word counts too, as before (English must look the same) */
    ui_text_wrap("one two three", 14.0f, ui_text_width("one two", 14.0f) + 1.0f, &l);
    CHECK(l.line_count == 3 && l.len[0] == 3, "English lines as they were: %d", l.line_count);
}

/* ---- the name box in every script */
static Sample g_table[] = {
    { "Space", { [ML_AR] = "مسافة", [ML_ZH] = "空位" } },
    { "Delete", { [ML_DE] = "Entfernen", [ML_AR] = "حذف", [ML_ZH] = "清除" } },
    { "Cancel", { [ML_DE] = "Abbrechen", [ML_AR] = "إلغاء", [ML_ZH] = "取消" } },
    { "OK", { [ML_AR] = "موافق", [ML_ZH] = "确定" } },
    { "Enter Name", { [ML_AR] = "أدخل الاسم", [ML_ZH] = "选择名字" } },
    { "Up/Down letter, Right/%s add, Left/%s del, %s Letters, Start OK",
      { [ML_AR] = "أعلى/أسفل: حرف، يمين/%s: إضافة، يسار/%s: حذف، %s: الحروف، Start: موافق",
        [ML_ZH] = "上/下选择字，右/%s 选取，后/%s 清除，%s 切换，Start 确定" } },
    { "Up/Down letter, Right/%s add, Left/%s del, Start OK",
      { [ML_AR] = "أعلى/أسفل: حرف، يمين/%s: إضافة، يسار/%s: حذف، Start: موافق",
        [ML_ZH] = "上/下选择字，右/%s 选取，后/%s 清除，Start 确定" } },
    { "Shown only in Arabic", { [ML_AR] = "يظهر بالعربية فقط", [ML_ZH] = "语言设置确定后显示" } },
};

static const struct { int w, h; float pd, ds; int scale; } win[] = {
    { 1920, 1080, 1, 1, 100 }, { 1280, 720, 1, 1, 100 }, { 800, 480, 1, 1, 100 }, { 640, 480, 1, 1, 150 }, { 300, 400, 1, 1, 150 },
    { 800, 288, 2, 1, 150 }, { 1080, 2400, 1, 2.625f, 100 }, { 720, 1600, 2, 2, 100 }, { 2400, 1080, 1, 2.625f, 100 },
    { 540, 960, 1, 1, 100 }, { 480, 800, 1, 1, 100 }, { 1000, 700, 1, 1, 100 },
};

/* the ink of s, as ui_ne_button_px takes it, inside r at px */
static void label_inside(const char *s, UiRect r, float px, int l, int i) {
    uint16_t v[64];
    int n = ui_text_visual(s, -1, v, 64), atlas;
    float up = 0.0f, down = 0.0f, half = ui_font_cap_height_em() * 0.5f;
    for (int k = 0; n ? k < n : *s != 0; k++) {
        uint32_t cp = n ? v[k] : ui_utf8_next(&s);
        const UiGlyph *g = ui_glyph(cp, &atlas);
        ui_glyph_ink_y(g, atlas, &up, &down);
    }
    CHECK((up - half) * px <= r.h * 0.5f + 0.01f && (down + half) * px <= r.h * 0.5f + 0.01f, "language %d, window %d: %.1f px in a button %.1f high", l, i, px, r.h);
}

static void test_name_box(void) {
    static const int langs[] = { ML_EN, ML_DE, ML_AR, ML_ZH };
    const char *pad[3] = { "Cross", "Circle", "Triangle" };
    int split = 0;
    for (int k = 0; k < LEN(langs); k++)
        for (int i = 0; i < LEN(win); i++)
            for (int page = UI_NE_LATIN; page <= UI_NE_ARABIC; page++) {
                lang(langs[k]);
                UiMetrics m;
                UiNeLayout l;
                ui_compute_metrics(&m, win[i].w, win[i].h, win[i].pd, win[i].ds, win[i].scale, 0, 0, 0, 0, 0, 0);
                ui_ne_layout_compute_page(&l, &m, page, pad);
                float want = ui_maxf(12.0f * m.scale, 12.0f), px = ui_ne_button_px(&l, want);
                CHECK(px > 0.0f && px <= want, "the buttons' size");
                const char *label[6] = { TRV(UI_NE_BTN_SPACE), TRV(UI_NE_BTN_DELETE), TRV(UI_NE_BTN_CANCEL), TRV(UI_NE_BTN_OK), "ABC", UI_NE_BTN_ARABIC };
                UiRect r[6] = { l.space_btn, l.del_btn, l.cancel_btn, l.ok_btn, l.lang_btn, l.lang_btn };
                for (int b = 0; b < (page == UI_NE_LATIN ? 4 : 6); b++) {
                    CHECK(ui_text_width(label[b], px) <= ui_maxf(r[b].w - 4.0f, r[b].w * 0.5f), "language %d, window %d, page %d: \"%s\" is %.1f px in %.1f",
                          langs[k], i, page, label[b], ui_text_width(label[b], px), r[b].w);
                    label_inside(label[b], r[b], px, langs[k], i);
                }
                if (l.note.w > 0.0f && l.note.y == l.title.y) {   /* title and note side by side */
                    float tpx = ui_maxf(16.0f * m.scale, 14.0f), tw = ui_text_width(TRV(UI_NE_TITLE), tpx);
                    float tx = langs[k] == ML_AR ? l.title.x + l.title.w - tw : l.title.x;
                    CHECK(langs[k] == ML_AR ? l.note.x + l.note.w <= tx : l.note.x >= tx + tw, "the note is on the title");
                }
                if (l.hint.h <= 0.0f) continue;
                char leg[UI_LEGEND_BYTES], one[UI_LEGEND_BYTES];
                float hpx = ui_maxf(ui_text_dp(11.0f) * m.scale, 11.0f), fpx = 0.0f;
                int lines = 0, v = ui_ne_legend(leg, sizeof leg, page != UI_NE_LATIN, 1, pad[0], pad[1], pad[2], hpx, l.hint.w, l.hint_lines, &fpx, &lines);
                if (lines != 2) continue;
                split |= 1 << langs[k];
                CHECK(v == 2, "only the shortest legend is split");
                ui_fmt(one, sizeof one, page == UI_NE_LATIN ? TRFV(UI_NE_LEGEND_PAD) : TRFV(UI_NE_LEGEND_AR_PAD), pad[0], pad[1], pad[2]);
                char *second = strchr(leg, '\n');
                CHECK(second != NULL, "two lines");
                if (!second) continue;
                *second++ = 0;
                size_t a = strlen(leg), b = strlen(second);
                CHECK(ui_text_width(leg, fpx) <= l.hint.w && ui_text_width(second, fpx) <= l.hint.w, "both lines fit");
                CHECK(a && b && !strncmp(one, leg, a) && !strcmp(one + strlen(one) - b, second) &&
                      (a + b == strlen(one) || (a + b + 1 == strlen(one) && one[a] == ' ')), "\"%s\" / \"%s\" is not \"%s\"", leg, second, one);
                CHECK(((unsigned char)*second & 0xC0) != 0x80 && *second != ' ', "the second line starts inside a letter");
            }
    CHECK((split >> ML_EN & 1) && (split >> ML_AR & 1) && (split >> ML_ZH & 1), "languages with a split legend: %x", split);
    lang(ML_EN);
}

/* ---- section names */
static const char *const tabs[][UI_SEC_COUNT] = {
    { "File", "Display", "Screens", "Controls", "Support", "Advanced" },
    { "Spiel", "Grafik", "Bildschirme", "Steuerung", "Support", "Erweitert" },
    { "ملف", "الرسومات", "الشاشات", "التحكم", "الدعم", "خيارات متقدمة" },
    { "文件", "画面", "屏幕", "控制", "支持", "高级" },
};

static void test_tabs(void) {
    static const int langs[] = { ML_EN, ML_DE, ML_AR, ML_ZH };
    int smaller = 0, rows2 = 0;
    for (int k = 0; k < 4; k++)
        for (int i = 0; i < LEN(win); i++) {
            lang(langs[k]);
            UiMetrics m;
            UiWorkspaceLayout wl, old;
            ui_compute_metrics(&m, win[i].w, win[i].h, win[i].pd, win[i].ds, win[i].scale, 0, 0, 0, 0, 0, 0);
            ui_workspace_compute(&old, &m, NULL, 0, 0.0f, 3);
            for (int s = 0; s < UI_SEC_COUNT; s++) m.tab_label_em = ui_maxf(m.tab_label_em, ui_text_width(tabs[k][s], 1.0f));
            ui_workspace_compute(&wl, &m, NULL, 0, 0.0f, 3);
            float px = ui_tab_px(&wl), wish = ui_tab_px(&old);
            CHECK(px <= wish && px >= ui_minf(UI_TAB_MIN_PX, wish), "tab size %.2f of %.2f", px, wish);
            for (int s = 0; s < UI_SEC_COUNT; s++)
                CHECK(ui_text_width(tabs[k][s], px) <= wl.section_tab[s].w || px <= UI_TAB_MIN_PX, "language %d, window %d: \"%s\" at %.1f px in %.1f", langs[k], i, tabs[k][s], px, wl.section_tab[s].w);
            smaller += px < wish;
            rows2 += wl.section_tab[3].y > wl.section_tab[0].y && old.section_tab[3].y == old.section_tab[0].y;
            if (k == 0 && win[i].scale == 100 && win[i].w != 480)
                CHECK(px == wish && !memcmp(wl.section_tab, old.section_tab, sizeof wl.section_tab), "window %d: English tabs as they were", i);
        }
    CHECK(smaller > 0 && rows2 > 0, "%d smaller, %d in two rows", smaller, rows2);
    lang(ML_EN);
}

static void test_sizes(void) {
    static const float en[] = { 10.5f, 11.5f, 12, 13, 14, 15, 16, 18 }, zh[] = { 14, 14, 14, 14, 15, 15, 16, 18 }, ar[] = { 12, 12, 12, 13, 14, 15, 16, 18 };
    UiMetrics a, b;
    ui_compute_metrics(&a, 1280, 720, 1, 1, 100, 0, 0, 0, 0, 0, 0);
    for (int i = 0; i < LEN(en); i++) {
        lang(ML_DE);
        CHECK(ui_text_dp(en[i]) == en[i], "%.1f dp", en[i]);
        lang(ML_AR);
        CHECK(ui_text_dp(en[i]) == ar[i], "%.1f dp is %.1f in Arabic", en[i], ui_text_dp(en[i]));
        lang(ML_ZH);
        CHECK(ui_text_dp(en[i]) == zh[i], "%.1f dp is %.1f in Chinese", en[i], ui_text_dp(en[i]));
    }
    ui_compute_metrics(&b, 1280, 720, 1, 1, 100, 0, 0, 0, 0, 0, 0);
    CHECK(a.body_px == 14.0f && b.body_px == 15.0f, "body %.1f, Chinese %.1f", a.body_px, b.body_px);
    CHECK(ui_slot_px(UI_BOX_TOAST, &b, (UiRect){ 0 }) == 14.0f && ui_slot_px(UI_BOX_BADGE, &b, (UiRect){ 0 }) == 14.0f, "toast and badge");
    lang(ML_EN);
    CHECK(ui_slot_px(UI_BOX_TOAST, &a, (UiRect){ 0 }) == 13.0f && ui_slot_px(UI_BOX_BADGE, &a, (UiRect){ 0 }) == 10.5f, "in English as they were");
}

/* a number beside a slider is not cut because Chinese text is larger; a Chinese value has its 14 dp */
static void test_values(void) {
    for (int i = 0; i < LEN(win); i++) {
        UiMetrics m;
        UiWorkspaceLayout wl;
        UiRowSpec row = { .kind = UI_ROW_SLIDER, .enabled = 1, .has_slider = 1, .has_stepper = 1 };
        ui_compute_metrics(&m, win[i].w, win[i].h, win[i].pd, win[i].ds, win[i].scale, 0, 0, 0, 0, 0, 0);
        ui_workspace_compute(&wl, &m, &row, 1, 0.0f, 3);
        float w = wl.rows[0].value_pill.w, pad;
        lang(ML_EN);
        float en = ui_value_px(&m, "150%", w, &pad);
        int tiny = w < 48.0f * m.scale;   /* 300x400 and 800x288 at 150% */
        CHECK(tiny || (en == ui_maxf(13.0f * m.scale, 13.0f) && ui_text_width("150%", en) <= w - pad * 2.0f + 0.01f), "window %d: English values as they were", i);
        lang(ML_ZH);
        float zh = ui_value_px(&m, "150%", w, &pad);
        CHECK(tiny || (zh >= ui_maxf(13.0f * m.scale, 13.0f) && ui_text_width("150%", zh) <= w - pad * 2.0f + 0.01f), "window %d: 150%% at %.2f px in %.1f", i, zh, w);
        CHECK(ui_value_px(&m, "取消", 1000.0f, &pad) == ui_maxf(14.0f * m.scale, 14.0f) && pad == 8.0f * m.scale, "a Chinese value");
    }
    lang(ML_EN);
}

/* a pill made as wide as its text holds the whole text, at any scale */
static void test_pills(void) {
    static const char s[] = "SLOT 3 \xc2\xb7 2026-12-22 14:05";
    static const UiBoxId id[] = { UI_BOX_TOAST, UI_BOX_ZOOM, UI_BOX_NOTICE, UI_BOX_BADGE, UI_BOX_SLOT_BADGE };
    for (int k = 0; k < LEN(id); k++)
        for (int w = 700; w < 3900; w += 3) {
            UiMetrics m;
            UiSlotBox b;
            UiTextFit f;
            ui_compute_metrics(&m, w, w * 9 / 16, 1, 1, 100, 0, 0, 0, 0, 0, 0);
            UiRect in = { 7.3f, 5.1f, (float)w * 0.9f, (float)w * 0.5f };
            ui_slot_box(&b, id[k], &m, in, ui_text_width(s, ui_slot_px(id[k], &m, in)));
            ui_text_fit(s, b.px, b.text.w, &f);
            CHECK(!f.cut, "box %d, window %d: cut in %.4f of %.4f px", id[k], w, b.text.w, ui_text_width(s, b.px));
        }
}

int main(void) {
    for (int i = 0; i < LEN(g_table); i++) check_glyphs(g_table[i].tr[ML_ZH]);
    sample_table(g_table, LEN(g_table));
    test_arabic_order();
    test_glyphs();
    test_fit();
    test_place();
    test_wrap_arabic();
    test_wrap_chinese();
    test_name_box();
    test_tabs();
    test_sizes();
    test_values();
    test_pills();
    if (g_fail) { fprintf(stderr, "menu_text_test: %d failed\n", g_fail); return 1; }
    puts("menu_text_test: glyphs of three atlases, Arabic order, cutting, wrapping, the name box, tabs and sizes in every script ok");
    return 0;
}
