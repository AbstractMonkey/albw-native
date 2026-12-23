// One line of text for the port's own UI (platform/ui_layout.c, Name Entry): the glyphs to draw from left to right.
// Part of hooks.cpp; the host tests compile it alone (test/ui_line.cpp).
#pragma once
#include "rtl_core.h"

namespace rtl {

enum {
    kLineMax = 512,                 // the longest line; what is over is not drawn
    kLineRoom = kLineMax + 3 * 64,  // with the marks beside its Latin runs
    kLrm = 0x200E, kRlm = 0x200F,
    kLri = 0x2066, kPdi = 0x2069,   // around a name (ui_layout.h UI_NAME)
    kName = 0xE000                  // stands for each character of a name while the line is ordered: left to right
};

inline u32 mirror_of(u32 c) {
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

// ---------------------------------------------------------------- Latin runs in a right-to-left line
// (docs/specs/SPEC-menu-language.md 5.4). The bidi rules alone turn "120 Hz" after an Arabic word into "Hz 120" and a
// date into "22-12-2026".

inline bool run_letter(u32 c) { Bidi b = bidi_class(c); return (b == L && c != kLrm) || b == EN; }
inline bool run_space(u32 c) { return c == 0x00A0 || bidi_class(c) == WS; }
inline bool run_arabic(u32 c) {   // letters, digits, marks and punctuation of the right-to-left scripts
    return (c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFE);
}
inline bool run_lead(u32 c) {   // a sign that belongs to the word after it: ~/.local, -5, #82, _old
    return c == '/' || c == '~' || c == '.' || c == '\\' || c == '-' || c == '+' || c == '@' || c == '#' || c == '_';
}
inline bool run_tail(u32 c) { return c == '/' || c == '\\' || c == '+' || c == '*'; }

// Where the run that starts at c[i] ends; i when none starts there.
inline int run_end(const u16* c, int n, int i) {
    int k = i;
    if (run_lead(c[k]) && i && (run_arabic(c[i - 1]) || run_letter(c[i - 1]))) return i;   // inside a word
    while (k < n && run_lead(c[k])) ++k;
    if (k == n || !run_letter(c[k])) return i;
    enum { kDepth = 8 };
    u32 close[kDepth];
    int depth = 0, end = i;
    u32 around = i ? closing_bracket(c[i - 1]) : 0;   // the run is what a bracket holds: a sentence stays whole
    for (; k < n; ++k) {
        u32 ch = c[k];
        if (run_letter(ch)) {
            if (!depth) end = k + 1;   // what stands in an open bracket counts when that is closed
            continue;
        }
        if (ch == '|' || ch == 0x00B7 || run_arabic(ch)) break;
        if (!depth && !around && (ch == '.' || ch == ':' || ch == ';') && k + 1 < n && run_space(c[k + 1])) break;
        if (u32 cl = closing_bracket(ch)) {
            if (depth == kDepth) break;
            close[depth++] = cl;
        } else if (ch == ')' || ch == ']' || ch == '}' || ch == 0xFF09 || ch == 0xFF3D) {
            if (!depth && ch == around) return k;
            if (!depth || close[depth - 1] != ch) break;
            if (!--depth) end = k + 1;
        }
    }
    bool letters = false;   // "Speed 100%" keeps its percent sign, digits alone do not (mark_runs)
    for (k = i; k < end; ++k) letters = letters || bidi_class(c[k]) == L;
    int tail = end;
    while (tail < n && (run_tail(c[tail]) || (letters && c[tail] == '%'))) ++tail;
    return tail < n && run_arabic(c[tail]) ? end : tail;   // "A/" before an Arabic letter: the sign parts the two
}

// in[0..n) with U+200E before each Latin run and U+200E U+200F after it (the U+200F keeps two runs with only a "|"
// between them apart). Digits alone need none, but a percent sign after them is held on their left. glyph[0..n), what
// is drawn for in[], goes with it into drawn[]. out and drawn have room for kLineRoom; the runs of a line that need more
// get no marks.
inline int mark_runs(const u16* in, const u16* glyph, int n, u16* out, u16* drawn) {
    int m = 0;
    for (int i = 0; i < n;) {
        int e = run_end(in, n, i);
        if (e == i) { drawn[m] = glyph[i]; out[m++] = in[i++]; continue; }
        bool digits = true;
        for (int k = i; k < e; ++k) digits = digits && bidi_class(in[k]) == EN;
        bool room = m + (e - i) + 3 + (n - e) <= kLineRoom;
        if (!digits && room) out[m++] = kLrm;
        for (; i < e; ++i) { drawn[m] = glyph[i]; out[m++] = in[i]; }
        if (!digits && room) out[m++] = kLrm;
        if (room && (!digits || (e < n && in[e] == '%'))) out[m++] = kRlm;
    }
    return m;
}

}  // namespace rtl

// The port draws text with its own fonts, which have the presentation forms but no shaping: s[0..n) (logical order, no
// MSBT tags) becomes the glyphs to draw from left to right in out[0..cap): contextual forms with lam-alef ligatures,
// harakat dropped, bidi visual order, mirrored brackets in RTL runs swapped. para: 0 a left-to-right paragraph, 1 a
// right-to-left one, -1 by the first strong character (RTL when there is none). runs: in an RTL paragraph a Latin run
// keeps its own order (above), and what stands between U+2066 and U+2069 is one, whatever its signs (a line that begins
// or ends inside such a name has one of the two). Returns the glyph count; *rtl: 1 for an RTL paragraph.
extern "C" int rtl_ui_line(const u16* s, int n, int para, int runs, u16* out, int cap, int* rtl) {
    using namespace rtl;
    u16 src[kLineMax + 1], shaped[kLineMax], marked[kLineRoom], drawn[kLineRoom], order[kLineRoom];
    u8 types[kLineRoom], levels[kLineRoom];
    if (rtl) *rtl = 0;
    if (!s || !out || n <= 0 || cap <= 0) return 0;
    if (n > kLineMax) n = kLineMax;
    // shape_at looks ahead until a NUL (it reads the game's terminated strings), so shape a terminated copy of s[0..n).
    // A control unit (a crafted save name, initial text or ALBW_PLAYER_NAME) becomes U+FFFD, or 0x0E / 0x0F would be
    // read as a tag and the look-ahead would jump by its size word past the copy
    for (int i = 0; i < n; ++i) src[i] = s[i] < 0x20 ? 0xFFFD : s[i];
    src[n] = 0;
    static const ShapeOptions opt = {1, 0, 1};
    shape_string(src, (u32)n, shaped, opt);
    bool name = false;
    for (int i = 0; runs && i < n; ++i)
        if (src[i] == kLri || src[i] == kPdi) { name = src[i] == kPdi; break; }
    int m = 0;   // shaped[0..m): the glyphs; src[0..m): what orders them
    for (int i = 0; i < n; ++i) {
        u16 c = src[i], g = shaped[i];
        if (runs && (c == kLri || c == kPdi)) { name = c == kLri; continue; }
        if (g == kZwsp && c != kZwsp) continue;   // keep a typed U+200B, drop marks / alefs
        src[m] = name ? (u16)kName : g;
        shaped[m++] = g;
    }
    if (para < 0) para = first_strong(shaped, m) == 0 ? 0 : 1;
    if (rtl) *rtl = para;
    const u16 *codes = shaped, *glyphs = shaped;
    runs = runs && para;
    if (runs) m = mark_runs(src, shaped, m, marked, drawn), codes = marked, glyphs = drawn;
    int maxl = m ? resolve_levels(codes, m, para, types, levels) : 0;
    if (maxl) visual_order(levels, m, maxl, order);
    int k = 0;
    for (int v = 0; v < m && k < cap; ++v) {
        int i = maxl ? order[v] : v;
        if (runs && (codes[i] == kLrm || codes[i] == kRlm)) continue;
        out[k++] = (u16)(maxl && (levels[i] & 1) ? mirror_of(glyphs[i]) : glyphs[i]);
    }
    return k;
}
