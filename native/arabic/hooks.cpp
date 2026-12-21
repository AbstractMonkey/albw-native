// nw::font lays text out left to right. These hooks make it native Arabic without touching the text data:
//   rtl_read_char      replaces the UTF-16 char reader (0x004204D8), so every layout pass (print, measure) sees
//                      contextual letter forms, and returns the spaces chosen by the word wrap as newlines. The font
//                      has no zero-width glyph and no lam-alef ligatures: the reader takes harakat together with
//                      their letter, and lam and alef keep their joined forms;
//   rtl_print_glyph    wraps CharWriter::Print (call in PrintImpl) and logs each glyph's pen span and where it sits
//                      in the string;
//   rtl_print_impl     wraps TextWriterBase<wchar_t>::PrintImpl (call in Print). Arabic prose wider than its box is
//                      laid out a second time with line breaks at the last spaces that fit (the engine's own width
//                      limit breaks between any two letters), and every line of glyph records is reordered by the
//                      bidi algorithm (logical record order kept, so a typewriter reveals right to left);
//   rtl_textbox_begin  remembers which TextBox is printing (the TextBox string update, its StartPrint call);
//   rtl_textbox_end    runs after the TextBox laid out its text (its EndPrint call) and mirrors Arabic prose inside
//                      the pane (right alignment).
#include "rtl_core.h"
#include <stdio.h>
#include "../include/gptr.h"

using namespace rtl;

typedef short s16;

extern "C" {
extern int albw_arabic, albw_arabic_trace;
float albw_print_original(void*, const void*, u32, float);
float func_0041E2D8(void*, const void*);
u32 func_00405810__decomp(void*, void*);
}

struct DispBuf;

// nw::font::TextWriter (0x48 bytes: Print hands PrintImpl a copy this size)
struct Writer {
    u32 color0, color1;       // 0x00
    float scale_x, scale_y;   // 0x08
    float cursor_x, cursor_y; // 0x10
    u8 pad1[0x0C];            // 0x18  cursor z, fixed width (0x1C), font height factor (0x20)
    void*ALBW_GP font;               // 0x24
    DispBuf*ALBW_GP buf;             // 0x28
    u8 printing;              // 0x2C  set by StartPrint
    u8 fixed_width;           // 0x2D
    u8 pad2[2];
    float width_limit;        // 0x30  huge: the engine never breaks lines itself
    float char_space;         // 0x34
    float line_space;         // 0x38
    u8 pad3[0x04];
    u32 draw_flags;           // 0x40
    void*ALBW_GP tag_processor;      // 0x44
};
static_assert(__builtin_offsetof(Writer, cursor_x) == 0x10, "Writer::cursor_x");
static_assert(__builtin_offsetof(Writer, font) == 0x24, "Writer::font");
static_assert(__builtin_offsetof(Writer, buf) == 0x28, "Writer::buf");
static_assert(__builtin_offsetof(Writer, width_limit) == 0x30, "Writer::width_limit");
static_assert(__builtin_offsetof(Writer, char_space) == 0x34, "Writer::char_space");
static_assert(__builtin_offsetof(Writer, tag_processor) == 0x44, "Writer::tag_processor");
static_assert(sizeof(Writer) == 0x48, "Writer size");
static const u32 kWriterSize = 0x48;
static const float kNoLimit = 1.0e30f;

// nw::font CharAttribute (CTR): 0x20 bytes of fixed-point fields, stored after the DispStringBuffer header
struct CharAttr {
    s16 w16, h16;             // 0x00  size x16
    s16 x4, y4;               // 0x04  position x4
    u32 color0, color1;       // 0x08
    s16 u0, v0, u1, v1;       // 0x10  texture coordinates x16384
    u8 rest[0x08];            // texture object, sheet, flags
};
static_assert(sizeof(CharAttr) == 0x20, "CharAttribute size");
static_assert(__builtin_offsetof(CharAttr, x4) == 0x04 && __builtin_offsetof(CharAttr, u0) == 0x10 &&
              __builtin_offsetof(CharAttr, u1) == 0x14, "CharAttribute fields");

struct DispBuf {
    u32 max_chars;            // 0x00
    u16 count;                // 0x04
    u8 built;                 // 0x06
    u8 pad[0x44 - 0x07];
    CharAttr attrs[1];        // 0x44
};
static_assert(__builtin_offsetof(DispBuf, count) == 0x04, "DispBuf::count");
static_assert(__builtin_offsetof(DispBuf, attrs) == 0x44, "DispBuf::attrs");

// nw::lyt::TextBox
struct TextBox {
    u8 pad0[0x3C];
    float width, height;      // 0x3C pane size
    u8 pad1[0xA4 - 0x44];
    const u16*ALBW_GP text;          // 0xA4
    u8 pad2[0xCE - 0xA8];
    u16 text_len;             // 0xCE
    u8 position;              // 0xD0 bits 0-1: 0 centre, 1 left, 2 right (bits 2-3 vertical)
    u8 pad3[0xFC - 0xD1];
    DispBuf*ALBW_GP disp;            // 0xFC string buffer the TextBox prints into
};
static_assert(__builtin_offsetof(TextBox, width) == 0x3C, "TextBox::width");
static_assert(__builtin_offsetof(TextBox, text) == 0xA4, "TextBox::text");
static_assert(__builtin_offsetof(TextBox, text_len) == 0xCE, "TextBox::text_len");
static_assert(__builtin_offsetof(TextBox, position) == 0xD0, "TextBox::position");
static_assert(__builtin_offsetof(TextBox, disp) == 0xFC, "TextBox::disp");

static inline float attr_h(const CharAttr& a) { return (float)a.h16 * 0.0625f; }

// ------------------------------------------------------------- per-thread log

struct Glyph { u32 rec; u16 code; u16 line; float x0, x1, y; const u16* at; };
struct Line { u32 first, count; float left, right; u8 rtl; u8 pad[3]; };

static const int kMaxGlyphs = 512;
static const int kMaxLines = 48;
static const int kMaxBreaks = 64;

struct ThreadLog {
    s32 depth;
    s32 n;
    s32 nlines;
    u8 has_rtl;
    u8 pad[3];
    const TextBox* tb;        // the TextBox printing between StartPrint and EndPrint
    float origin_x;           // its writer's line start (the cursor the TextBox set up), the pane's left edge
    const u16* plan_str;      // word wrap of the second layout pass:
    u32 plan_len;             //   string it applies to,
    u32 plan_n;               //   and the ascending offsets of the spaces
    u32 plan_at[kMaxBreaks];  //   the reader returns as line breaks
    Glyph g[kMaxGlyphs];
    Line lines[kMaxLines];
    // scratch for reorder() / plan_wrap()
    u16 codes[kMaxGlyphs];
    u16 order[kMaxGlyphs];
    u8 types[kMaxGlyphs];
    u8 levels[kMaxGlyphs];
    float width[kMaxGlyphs];
    float gap[kMaxGlyphs];
    float x0[kMaxGlyphs];
    float x1[kMaxGlyphs];
    float nx0[kMaxGlyphs];
    float run[kMaxGlyphs];    // pen position along the unwrapped line
    u8 flip[kMaxGlyphs];
};

static thread_local ThreadLog log_state;
static thread_local bool wrapping;
static ThreadLog* log_for_thread() { return &log_state; }

// Is p a space the running layout pass turns into a line break?
static bool planned_break(const u16* p) {
    {
        const ThreadLog& L = log_state;
        if (p < L.plan_str || p >= L.plan_str + L.plan_len) return false;
        u32 off = (u32)(p - L.plan_str);
        u32 lo = 0, hi = L.plan_n;
        while (lo < hi) {
            u32 mid = (lo + hi) >> 1;
            if (L.plan_at[mid] < off) lo = mid + 1; else hi = mid;
        }
        if (lo < L.plan_n && L.plan_at[lo] == off) return true;
    }
    return false;
}

// ------------------------------------------------------------- reader hook

struct Reader { const u16*ALBW_GP p; };

static const int kReaderSlots = 256;
static thread_local ReaderState g_readers[kReaderSlots];
static const ShapeOptions g_opt = {1, 1, 0};

static inline u32 slot_of(const void* key) {
    u32 k = (u32)(uintptr_t)key;
    return ((k >> 2) ^ (k >> 10)) & (kReaderSlots - 1);
}

extern "C" u32 func_004204D8(Reader* r) {
    if (!albw_arabic) return *r->p++;
    const u16* p = r->p;
    u32 c = *p;

    // One state per reader object; a pass continues while reads are sequential or separated only by complete
    // MSBT tags.
    ReaderState& st = g_readers[slot_of(r)];
    bool continues = st.key == r && (st.next == p || only_tags(st.next, p));
    if (!continues) { st.key = r; st.prev_joins = 0; st.skip_alef = 0; }

    // Harakat cut off from their letter (by a tag) have no glyph to draw: what follows them is read in their place.
    if (is_mark(c)) {
        const u16* q = p + 1;
        while (is_mark(*q)) ++q;
        if (*q) { p = q; c = *q; }
    }
    r->p = p + 1;

    if (c == 0x0E || c == 0x0F) {   // the tag processor will skip the tag body
        st.next = p;
        return c;
    }
    st.next = p + 1;

    if (c < 0x0600 || (c > 0x06FF && c < 0xFB50) || c > 0xFEFC) {
        st.prev_joins = 0;
        st.skip_alef = 0;
        if (c == ' ' && wrapping && planned_break(p)) return '\n';
        return c;
    }
    u32 form = shape_at(st, p, c, g_opt);
    u32 n = consumed_units(st, p, form, g_opt);
    r->p = p + n;
    st.next = p + n;
    return form;
}

// ------------------------------------------------------------- glyph log

// next: PrintImpl's reader position after this glyph's character(s).
extern "C" void rtl_print_glyph(Writer* w, const void* glyph, u32 code, const u16* next) {
    ThreadLog* L = log_for_thread();
    DispBuf* b = w->buf;
    s32 before = b ? (s32)b->count : -1;
    float x0 = w->cursor_x;
    func_0041E2D8(w, glyph);
    if (L && L->depth > 0 && L->n < kMaxGlyphs) {
        s32 after = b ? (s32)b->count : -1;
        Glyph& g = L->g[L->n++];
        g.rec = (b && after > before) ? (u32)before : 0xFFFFFFFFu;
        g.code = (u16)code;
        g.line = 0;
        g.x0 = x0;
        g.x1 = w->cursor_x;
        g.y = w->cursor_y;
        g.at = next ? next - 1 : 0;
    }
}

// ------------------------------------------------------------- word wrap

static const float kMargin = 1.0f;  // keeps wrapped lines clear of the engine's own width limit

static inline bool in_string(const u16* p, const u16* s, s32 len) { return p && p >= s && p < s + len; }

// Text between two glyphs of the string: the last space after any newline, and whether a newline or tag lies there.
static const u16* gap_scan(const u16* a, const u16* b, bool* marked) {
    const u16* space = 0;
    for (const u16* p = a + 1; p < b; ++p) {
        u32 c = *p;
        if (c == ' ') space = p;
        else if (c == '\n') { *marked = true; space = 0; }
        else if (c == 0x0E) { *marked = true; if (p + 3 >= b) break; p += 3 + (p[3] >> 1); }
        else if (c == 0x0F) { *marked = true; p += 2; }
    }
    return space;
}

static float glyph_height(const ThreadLog* L, const DispBuf* b) {
    float h = 0.0f;
    if (!b) return h;
    for (int i = 0; i < L->n; ++i) {
        u32 rec = L->g[i].rec;
        if (rec != 0xFFFFFFFFu && (s32)rec < (s32)b->count && attr_h(b->attrs[rec]) > h) h = attr_h(b->attrs[rec]);
    }
    return h;
}

static bool is_sticky(const TextBox* tb);
static bool looks_like_prose(const u16* s, u32 len);

// Width to wrap at: Arabic prose in a TextBox wraps at the pane width, other Arabic text at the writer's own width
// limit. Latin text, labels, boxes with room for a single line and anchor panes narrower than a few glyphs keep
// the engine layout. *rows: how many lines the TextBox can hold (0: unknown).
static float wrap_limit(const ThreadLog* L, const Writer* w, int* rows) {
    *rows = 0;
    int n = L->n;
    if (n < 2 || n >= kMaxGlyphs) return 0.0f;
    bool rtl = false;
    for (int i = 0; i < n && !rtl; ++i) rtl = is_rtl_char(L->g[i].code);
    if (!rtl) return 0.0f;
    float limit = w->width_limit;
    const TextBox* tb = L->tb;
    if (tb && tb->disp == w->buf) {
        float h = glyph_height(L, w->buf);
        bool one_line = true;
        for (int i = 1; i < n && one_line; ++i) one_line = L->g[i].y == L->g[0].y;
        if (one_line) {
            if (!looks_like_prose(tb->text, tb->text_len) && !is_sticky(tb)) return 0.0f;
            if (h > 0.0f && tb->height < 1.8f * h) return 0.0f;
        }
        if (h > 0.0f) {
            if (tb->width < 4.0f * h) return 0.0f;
            *rows = (int)(tb->height / h);
            if (*rows < 1) *rows = 1;
        }
        if (tb->width > 0.0f && tb->width < limit) limit = tb->width;
    }
    return limit < kNoLimit ? limit : 0.0f;
}

// Greedy word wrap over the logged first pass: a glyph that ends past the width breaks the line at the last space
// before it. Lines the engine broke itself (width limit, no newline in the text) are joined again first.
static bool plan_wrap(ThreadLog* L, const Writer* w, const u16* str, s32 len, float limit, int* lines_out) {
    int n = L->n;
    bool engine_breaks = w->width_limit < kNoLimit;
    float* run = L->run;
    u32 nb = 0;
    int line = 0;
    float start = 0.0f;         // run position where the output line starts
    s32 cand = -1;              // offset of the last space that can end the line
    int resume = 0;             // first glyph after that space
    const u16* prev_at = 0;     // previous glyph of this string (not of an inserted value)
    for (int k = 0; k < n; ++k) {
        const Glyph& g = L->g[k];
        bool own = in_string(g.at, str, len);
        bool marked = false;
        const u16* space = (own && prev_at && g.at > prev_at) ? gap_scan(prev_at, g.at, &marked) : 0;
        if (k == 0) {
            run[k] = 0.0f;
        } else {
            const Glyph& p = L->g[k - 1];
            if (g.y == p.y) {
                run[k] = run[k - 1] + (g.x0 - p.x0);
            } else if (engine_breaks && own && prev_at && !marked) {
                run[k] = run[k - 1] + (p.x1 - p.x0) + w->char_space;
            } else {                    // the text's own line break
                run[k] = 0.0f;
                start = 0.0f;
                cand = -1;
                space = 0;
                ++line;
            }
        }
        if (space && run[k] > start) { cand = (s32)(space - str); resume = k; }
        if (own && g.code == ' ') {
            if (run[k] > start) { cand = (s32)(g.at - str); resume = k + 1; }
        } else {
            float lim = limit - kMargin;
            if (run[k] + (g.x1 - g.x0) - start > lim && cand >= 0 && resume <= k) {
                if (nb < (u32)kMaxBreaks && (nb == 0 || L->plan_at[nb - 1] < (u32)cand)) L->plan_at[nb++] = (u32)cand;
                start = run[resume];
                cand = -1;
                ++line;
            }
        }
        if (own) prev_at = g.at;
    }
    L->plan_n = nb;
    *lines_out = line + 1;
    return nb > 0;
}

// ------------------------------------------------------------- reordering

// Records hold positions in quarter units: moves are rounded to the nearest quarter.
static void move_record(DispBuf* b, u32 rec, float dx, bool flip) {
    if (!b || rec == 0xFFFFFFFFu || (s32)rec >= (s32)b->count) return;
    CharAttr& a = b->attrs[rec];
    float d = dx * 4.0f;
    a.x4 = (s16)(a.x4 + (s32)(d >= 0.0f ? d + 0.5f : d - 0.5f));
    if (flip) { s16 t = a.u0; a.u0 = a.u1; a.u1 = t; }
}

static void reorder(ThreadLog* L, DispBuf* buf) {
    L->nlines = 0;
    L->has_rtl = 0;
    int n = L->n;
    if (n <= 0 || !buf) return;

    u16* codes = L->codes;
    for (int i = 0; i < n; ++i) codes[i] = L->g[i].code;
    for (int i = 0; i < n; ++i) if (is_rtl_char(codes[i])) { L->has_rtl = 1; break; }
    if (!L->has_rtl) return;
    int para = first_strong(codes, n) == 0 ? 0 : 1;

    u8* types = L->types;
    u8* levels = L->levels;
    u16* order = L->order;
    int i = 0;
    while (i < n && L->nlines < kMaxLines) {
        int j = i + 1;
        while (j < n && L->g[j].y == L->g[i].y) ++j;
        Line& ln = L->lines[L->nlines++];
        ln.first = (u32)i;
        ln.count = (u32)(j - i);
        ln.left = L->g[i].x0;
        ln.right = L->g[j - 1].x1;
        ln.rtl = 0;
        for (int k = i; k < j; ++k) {
            L->g[k].line = (u16)(L->nlines - 1);
            if (L->g[k].x0 < ln.left) ln.left = L->g[k].x0;
            if (L->g[k].x1 > ln.right) ln.right = L->g[k].x1;
        }

        int m = j - i;
        for (int k = 0; k < m; ++k) { L->x0[k] = L->g[i + k].x0; L->x1[k] = L->g[i + k].x1; }
        LineScratch s = {types, levels, order, L->width, L->gap};
        if (reorder_line(codes + i, L->x0, L->x1, m, para, s, L->nx0, L->flip)) {
            ln.rtl = 1;
            for (int k = 0; k < m; ++k) {
                Glyph& g = L->g[i + k];
                move_record(buf, g.rec, L->nx0[k] - g.x0, L->flip[k]);
                g.x1 = L->nx0[k] + (g.x1 - g.x0);
                g.x0 = L->nx0[k];
            }
        }
        i = j;
    }
}

// Store each result at its call site. The i386 x87 link checker cannot
// follow a forwarded float across a jump to a shared return block and
// otherwise inserts a second pop, including on the stock-language path.
static float print_original(Writer* w, const u16* s, u32 n, float arg) {
    volatile float width = albw_print_original(w, s, n, arg);
    return width;
}

static float rtl_print_impl(Writer* w, const u16* str, s32 len, float arg) {
    auto orig = [arg](Writer* w, const u16* s, s32 n) {
        return print_original(w, s, n, arg);
    };
    ThreadLog* L = log_for_thread();
    if (!L) return orig(w, str, len);
    if (L->depth > 0) {             // nested print of an inserted value: same log
        L->depth++;
        float r = orig(w, str, len);
        L->depth--;
        return r;
    }
    L->n = 0; L->nlines = 0; L->has_rtl = 0;
    u8 saved[kWriterSize];
    __builtin_memcpy(saved, w, kWriterSize);
    u16 count0 = w->buf ? w->buf->count : 0;

    L->depth++;
    float ret = orig(w, str, len);
    L->depth--;

    // Too wide: print again from the same state with the planned breaks; the engine measures, aligns and places
    // the new lines itself. Only when the wrapped text still fits the box's rows: a line that cannot be wrapped
    // inside the rows keeps the engine layout, as an English line wider than its box does.
    int rows = 0, lines = 0;
    float limit = wrap_limit(L, w, &rows);
    if (limit > 0.0f && str && len > 0 && plan_wrap(L, w, str, len, limit, &lines) && (rows == 0 || lines <= rows)) {
        __builtin_memcpy(w, saved, kWriterSize);
        if (w->buf) w->buf->count = count0;
        L->n = 0;
        L->plan_str = str;
        L->plan_len = (u32)len;
        wrapping = true;
        L->depth++;
        ret = orig(w, str, len);
        L->depth--;
        wrapping = false;
        L->plan_n = 0;
    }
    reorder(L, w->buf);
    if (albw_arabic_trace && L->has_rtl) {
        fprintf(stderr, "arabic: units=%d glyphs=%d lines=%d limit=%.1f rows=%d planned=%d pane=%.1fx%.1f\n",
                len, L->n, L->nlines, limit, rows, lines,
                L->tb ? L->tb->width : 0.f, L->tb ? L->tb->height : 0.f);
        for (int i = 0; i < L->nlines; i++)
            fprintf(stderr, "arabic: line=%d width=%.2f rtl=%d\n", i,
                    L->lines[i].right - L->lines[i].left, L->lines[i].rtl);
    }
    return ret;
}

// ------------------------------------------------------------- TextBox prose

static const int kStickySlots = 256;
static thread_local const TextBox* g_sticky[kStickySlots];

static inline u32 sticky_hash(const TextBox* tb) { return (((u32)(uintptr_t)tb >> 4) ^ ((u32)(uintptr_t)tb >> 12)) & (kStickySlots - 1); }

static bool is_sticky(const TextBox* tb) {
    u32 h = sticky_hash(tb);
    for (int i = 0; i < 8; ++i) {
        const TextBox* v = g_sticky[(h + i) & (kStickySlots - 1)];
        if (v == tb) return true;
        if (!v) return false;
    }
    return false;
}

static void make_sticky(const TextBox* tb) {
    u32 h = sticky_hash(tb);
    for (int i = 0; i < 8; ++i) {
        const TextBox*& v = g_sticky[(h + i) & (kStickySlots - 1)];
        if (v == tb) return;
        if (!v) { v = tb; return; }
    }
    g_sticky[h] = tb;
}

// Sentence-like text: ends with . ! ? ؟ (not an ellipsis) or has five words.
static bool looks_like_prose(const u16* s, u32 len) {
    if (!s) return false;
    u32 words = 0;
    bool in_word = false;
    u32 last = 0, before_last = 0, third = 0;
    for (u32 i = 0; i < len && s[i]; ++i) {
        u32 c = s[i];
        if (c == 0x0E) { if (i + 3 >= len) break; i += 3 + (s[i + 3] >> 1); continue; }
        if (c == 0x0F) { i += 2; continue; }
        bool space = c == ' ' || c == '\n' || c == '\r' || c == 0x3000;
        if (!space && c >= 0x20) {
            if (!in_word) ++words;
            third = before_last; before_last = last; last = c;
        }
        in_word = !space;
    }
    if (words >= 5) return true;
    while (last == 0x00BB || last == 0x00AB || last == '"' || last == ')') { last = before_last; before_last = third; third = 0; }
    if (last == '.') return !(before_last == '.');
    return last == '!' || last == '?' || last == 0x061F;
}

// The writer draws the text block inside the pane by the TextBox's text position (left, centre or right), so the
// pane's edges in writer coordinates follow from the block's own extent: a left-placed block starts at the pane's
// left edge, a right-placed one ends at its right edge, a centred one is centred in it.
static void rtl_textbox_end(Writer* w, const TextBox* tb) {
    ThreadLog* L = log_for_thread();
    if (L) {
        L->tb = 0;
        if (L->depth == 0 && L->has_rtl && L->nlines > 0 && w->buf) {
            bool prose = L->nlines > 1 || looks_like_prose(tb->text, tb->text_len) || is_sticky(tb);
            if (prose) {
                make_sticky(tb);
                float lo = L->lines[0].left, hi = L->lines[0].right;
                for (int li = 1; li < L->nlines; ++li) {
                    if (L->lines[li].left < lo) lo = L->lines[li].left;
                    if (L->lines[li].right > hi) hi = L->lines[li].right;
                }
                float width = tb->width;
                float pane_l, pane_r;
                switch (tb->position & 3) {
                // left: the pane starts at the writer's line start. Not at the block's own left edge: a message whose
                // lines are all placed by a position control (group 1 type 17, the big centred words such as
                // «استيقظ») starts further right, and would be mirrored out of the box.
                case 1: pane_l = L->origin_x; pane_r = pane_l + width; break;
                case 2: pane_r = hi; pane_l = hi - width; break;                 // right
                default: { float c = 0.5f * (lo + hi); pane_l = c - 0.5f * width; pane_r = c + 0.5f * width; break; }
                }
                float sum = pane_l + pane_r;
                for (int li = 0; li < L->nlines; ++li) {
                    Line& ln = L->lines[li];
                    float dx = sum - (ln.left + ln.right);
                    for (u32 k = ln.first; k < ln.first + ln.count; ++k)
                        move_record(w->buf, L->g[k].rec, dx, false);
                }
            }
            L->nlines = 0;
        }
    }
}

// Keep the original TextBox method. Its Print passes a writer copy sharing
// the display buffer. Finish moving records before it calls EndPrint.
static thread_local const TextBox* current_box;
extern "C" u32 func_00405810(TextBox* tb, void* context) {
    if (!albw_arabic) return func_00405810__decomp(tb, context);
    const TextBox* outer = current_box;
    current_box = tb;
    u32 result = func_00405810__decomp(tb, context);
    current_box = outer;
    return result;
}

extern "C" float func_0068010C(Writer* w, const u16* s, u32 len, float arg) {
    if (!albw_arabic) return print_original(w, s, len, arg);
    const TextBox* tb = current_box;
    bool layout = tb && !log_state.depth && tb->disp == w->buf;
    if (layout) {
        log_state.tb = tb;
        log_state.origin_x = w->cursor_x;
    }
    float result = rtl_print_impl(w, s, len, arg);
    if (layout) rtl_textbox_end(w, tb);
    return result;
}

// ------------------------------------------------------------- one line for the port's own UI

static u32 mirror_of(u32 c) {
    switch (c) {
    case '(': return ')';      case ')': return '(';
    case '[': return ']';      case ']': return '[';
    case '{': return '}';      case '}': return '{';
    case '<': return '>';      case '>': return '<';
    case 0x00AB: return 0x00BB; case 0x00BB: return 0x00AB;
    case 0x2039: return 0x203A; case 0x203A: return 0x2039;
    }
    return c;
}

// The Name Entry overlay (platform/menu.c) draws the typed name with the port's own font, which has the
// presentation forms but no shaping: s[0..n) (logical order, no MSBT tags) becomes the glyphs to draw from left
// to right in out[0..cap): contextual forms with lam-alef ligatures, harakat dropped, bidi visual order (the
// paragraph direction from the first strong character, RTL when there is none, as reorder() above), mirrored
// brackets in RTL runs swapped. Returns the glyph count; *rtl: 1 for an RTL paragraph.
extern "C" int rtl_visual_line(const u16* s, int n, u16* out, int cap, int* rtl) {
    enum { kMax = 128 };
    u16 src[kMax + 1], shaped[kMax], codes[kMax], order[kMax];
    u8 types[kMax], levels[kMax];
    if (rtl) *rtl = 0;
    if (!s || !out || n <= 0 || cap <= 0) return 0;
    if (n > kMax) n = kMax;
    // shape_at looks ahead until a NUL (it reads the game's terminated strings); Name Entry's text is not
    // terminated, so shape a terminated copy of s[0..n). Name Entry's text has no MSBT tags: a control unit (a
    // crafted save name, initial text or ALBW_PLAYER_NAME) becomes U+FFFD, or 0x0E / 0x0F would be read as a tag
    // and the look-ahead would jump by its size word past the copy
    for (int i = 0; i < n; ++i) src[i] = s[i] < 0x20 ? 0xFFFD : s[i];
    src[n] = 0;
    s = src;
    static const ShapeOptions opt = {1, 0, 1};
    shape_string(s, (u32)n, shaped, opt);
    int m = 0;
    for (int i = 0; i < n; ++i)
        if (shaped[i] != kZwsp || s[i] == kZwsp) codes[m++] = shaped[i];   // keep a typed U+200B, drop marks / alefs
    int para = first_strong(codes, m) == 0 ? 0 : 1;
    if (rtl) *rtl = para;
    int maxl = m ? resolve_levels(codes, m, para, types, levels) : 0;
    if (maxl == 0) {
        for (int i = 0; i < m && i < cap; ++i) out[i] = codes[i];
        return m < cap ? m : cap;
    }
    visual_order(levels, m, maxl, order);
    int k = 0;
    for (int v = 0; v < m && k < cap; ++v) {
        int i = order[v];
        out[k++] = (u16)((levels[i] & 1) ? mirror_of(codes[i]) : codes[i]);
    }
    return k;
}
