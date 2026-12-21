// Host-only writer with fixed advances. No game, data files or platform initialisation.
#include "hooks.cpp"
#include "../platform/ui_layout.h"   // UI_NE_BTN_ARABIC_VIS
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>

int albw_arabic = 1, albw_arabic_trace;
static int passes;
static float start_x;
static u32 storage[0x44 / 4 + 128 * 8];

extern "C" float func_0041E2D8(void* p, const void* glyph) {
    Writer* w = (Writer*)p;
    assert(w->buf->count < 128);
    CharAttr& a = w->buf->attrs[w->buf->count++];
    a.x4 = w->cursor_x * 4;
    a.y4 = w->cursor_y * 4;
    a.h16 = 16 * 16;
    a.color0 = *(const u32*)glyph;
    w->cursor_x += 10;
    return 10;
}

extern "C" float albw_print_original(void* p, const void* text, u32 n, float) {
    Writer* w = (Writer*)p;
    Reader reader = {(const u16*)text};
    passes++;
    w->cursor_x = start_x;
    while (reader.p < (const u16*)text + n) {
        u32 ch = func_004204D8(&reader);
        if (ch == 0x0E) {   // the tag processor skips the tag: group, type, size in bytes, parameters
            reader.p += 3 + (reader.p[2] >> 1);
            continue;
        }
        if (ch == '\n') {
            w->cursor_y += 20;
            w->cursor_x = 0;
        } else if (albw_arabic) rtl_print_glyph(w, &ch, ch, reader.p);
        else func_0041E2D8(w, &ch);
    }
    return w->cursor_x;
}

extern "C" u32 func_00405810__decomp(void* p, void* context) {
    TextBox* tb = (TextBox*)p;
    Writer copy = *(Writer*)context;
    func_0068010C(&copy, tb->text, tb->text_len, 0);
    return 42;
}

static DispBuf* layout_n(const u16* text, u32 len, float width, float x = 0) {
    Writer w = {};
    w.width_limit = 3.4e38f;
    w.buf = (DispBuf*)storage;
    w.buf->count = 0;
    TextBox tb = {};
    tb.text = text;
    tb.text_len = (u16)len;
    tb.disp = w.buf;
    tb.width = width;
    tb.height = 200;
    tb.position = 1;
    passes = 0;
    start_x = x;
    assert(func_00405810(&tb, &w) == 42);
    return w.buf;
}

template<unsigned N>
static DispBuf* layout(const char16_t (&text)[N], float width, float x = 0) {
    return layout_n((const u16*)text, N - 1, width, x);
}

// ------------------------------------------------------------- the player's name
// The game inserts the name the software keyboard returned (sdk/services.c: plain UTF-16, logical order) into
// its messages with the player-name tag: the tag handler (USA 00179BC4, case 0) copies at most 10 code units of
// it and 00178AE8 inserts them into the message buffer in place of the tag (decomp, built from the file below).
// The writer then reads the name as part of the message, through the same reader and reorder as all text.
extern "C" u32* func_00178AE8(int msg, u32* at, u32* src, u32 bytes);
extern "C" void* func_0010E3C4(void* d, const void* s, u32 n) { return memcpy(d, s, n); }    // crt_memcpy
extern "C" void* func_0010E74C(void* d, const void* s, u32 n) { return memmove(d, s, n); }   // crt_memmove

// Glyph codes of the records left to right.
static int visual(const DispBuf* b, u32* out) {
    int n = b->count;
    int idx[128];
    for (int i = 0; i < n; i++) idx[i] = i;
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && b->attrs[idx[j]].x4 < b->attrs[idx[j - 1]].x4; j--) { int t = idx[j]; idx[j] = idx[j - 1]; idx[j - 1] = t; }
    for (int i = 0; i < n; i++) out[i] = b->attrs[idx[i]].color0;
    return n;
}

template<unsigned N>
static void expect_visual(const DispBuf* b, const u32 (&want)[N]) {
    u32 got[128];
    int n = visual(b, got);
    if (n != (int)N || memcmp(got, want, sizeof want)) {
        fprintf(stderr, "visual order:");
        for (int i = 0; i < n; i++) fprintf(stderr, " %04X", got[i]);
        fprintf(stderr, "\n");
        assert(!"unexpected visual order");
    }
}

// A message "<before>[name tag]<after>" after the tag handler ran: the name inserted where the tag was.
template<unsigned A, unsigned B, unsigned C>
static DispBuf* say(const char16_t (&before)[A], const char16_t (&name)[B], const char16_t (&after)[C]) {
    static u16 msg[96];
    struct { u8 pad[8]; u32 start; u8 pad2[0x14]; u16 bytes; u16 pad3; } m = {};
    static_assert(__builtin_offsetof(decltype(m), start) == 8 && __builtin_offsetof(decltype(m), bytes) == 0x20, "message");
    memcpy(msg, before, (A - 1) * 2);
    memcpy(msg + A - 1, after, (C - 1) * 2);
    m.start = (u32)(uintptr_t)msg;
    m.bytes = (u16)((A - 1 + C - 1) * 2);
    u32* end = func_00178AE8((int)(uintptr_t)&m, (u32*)(msg + A - 1), (u32*)name, (B - 1) * 2);
    u32 units = m.bytes / 2;
    assert(end == (u32*)(msg + A - 1 + B - 1) && units == A + B + C - 3);
    assert(!memcmp(msg + A - 1, name, (B - 1) * 2) && !memcmp(msg + A + B - 2, after, (C - 1) * 2));
    return layout_n(msg, units, 300);
}

static void player_name() {
    // in dialogue: "يا <name>!" shaped as its own word, the whole line right to left, "!" at the left end
    expect_visual(say(u"يا ", u"هشام", u"!"), {'!', 0xFEE1, 0xFE8E, 0xFEB8, 0xFEEB, ' ', 0xFE8E, 0xFEF3});
    // lam-alef: lam and alef keep their joined forms (the game's font has no ligature)
    expect_visual(say(u"يا ", u"لانا", u"!"), {'!', 0xFE8E, 0xFEE7, 0xFE8E, 0xFEDF, ' ', 0xFE8E, 0xFEF3});
    // taa marbuta and alef maksura end the name in their final forms
    expect_visual(say(u"يا ", u"فاطمة", u"!"), {'!', 0xFE94, 0xFEE4, 0xFEC3, 0xFE8E, 0xFED3, ' ', 0xFE8E, 0xFEF3});
    expect_visual(say(u"يا ", u"منى", u"!"), {'!', 0xFEF0, 0xFEE8, 0xFEE3, ' ', 0xFE8E, 0xFEF3});
    // a long name (the game keeps ten code units) at the start of the message
    expect_visual(say(u"", u"عبدالرحمن", u"!"),
                  {'!', 0xFEE6, 0xFEE4, 0xFEA3, 0xFEAE, 0xFEDF, 0xFE8D, 0xFEAA, 0xFE92, 0xFECB});
    // Arabic punctuation right after the name, then more text
    expect_visual(say(u"", u"هشام", u"، تعال"),
                  {0xFEDD, 0xFE8E, 0xFECC, 0xFE97, ' ', 0x060C, 0xFEE1, 0xFE8E, 0xFEB8, 0xFEEB});
    expect_visual(say(u"أأنت ", u"هشام", u"؟"),
                  {0x061F, 0xFEE1, 0xFE8E, 0xFEB8, 0xFEEB, ' ', 0xFE96, 0xFEE7, 0xFE83, 0xFE83});
    // a Latin name keeps its order inside the Arabic line; Latin and Arabic in one name
    expect_visual(say(u"يا ", u"Link", u"!"), {'!', 'L', 'i', 'n', 'k', ' ', 0xFE8E, 0xFEF3});
    expect_visual(say(u"يا ", u"Ali علي", u"!"),
                  {'!', 0xFEF2, 0xFEE0, 0xFECB, ' ', 'A', 'l', 'i', ' ', 0xFE8E, 0xFEF3});
    // a tag right after the name (the messages' waits) does not change its forms or order
    static const char16_t wait[] = {0x0E, 1, 0, 2, 90, '!', 0};
    expect_visual(say(u"يا ", u"هشام", wait), {'!', 0xFEE1, 0xFE8E, 0xFEB8, 0xFEEB, ' ', 0xFE8E, 0xFEF3});
    // the file-select name bar: a TextBox holding the name alone
    expect_visual(layout(u"هشام", 300), {0xFEE1, 0xFE8E, 0xFEB8, 0xFEEB});
    expect_visual(layout(u"لانا", 300), {0xFE8E, 0xFEE7, 0xFE8E, 0xFEDF});
    // alef maksura before a letter (Name Entry takes it anywhere): final or isolated, never U+FBE8 / U+FBE9, which
    // the game's fonts do not have (Codex review F3)
    expect_visual(layout(u"ىب", 300), {0xFE8F, 0xFEEF});
    expect_visual(layout(u"بىب", 300), {0xFE8F, 0xFEF0, 0xFE91});
    expect_visual(say(u"يا ", u"منىب", u"!"), {'!', 0xFE8F, 0xFEF0, 0xFEE8, 0xFEE3, ' ', 0xFE8E, 0xFEF3});
}

// rtl_visual_line: the Name Entry overlay's own line (lam-alef ligatures, harakat dropped, mirrored brackets)
template<unsigned N, unsigned M>
static void overlay(const char16_t (&text)[N], int want_rtl, const u16 (&want)[M]) {
    u16 out[64];
    int rtl = -1, n = rtl_visual_line((const u16*)text, N - 1, out, 64, &rtl);
    if (n != (int)M || memcmp(out, want, sizeof want) || rtl != want_rtl) {
        fprintf(stderr, "rtl_visual_line: rtl %d:", rtl);
        for (int i = 0; i < n; i++) fprintf(stderr, " %04X", out[i]);
        fprintf(stderr, "\n");
        assert(!"unexpected overlay line");
    }
}

static void overlay_line() {
    overlay(u"هشام", 1, {0xFEE1, 0xFE8E, 0xFEB8, 0xFEEB});
    overlay(u"لانا", 1, {0xFE8E, 0xFEE7, 0xFEFB});
    overlay(u"سلام", 1, {0xFEE1, 0xFEFC, 0xFEB3});
    overlay(u"فاطمة", 1, {0xFE94, 0xFEE4, 0xFEC3, 0xFE8E, 0xFED3});
    overlay(u"منى", 1, {0xFEF0, 0xFEE8, 0xFEE3});
    overlay(u"مُنى", 1, {0xFEF0, 0xFEE8, 0xFEE3});
    overlay(u"Ali علي", 0, {'A', 'l', 'i', ' ', 0xFEF2, 0xFEE0, 0xFECB});
    overlay(u"(علي)", 1, {'(', 0xFEF2, 0xFEE0, 0xFECB, ')'});
    overlay(u"Link", 0, {'L', 'i', 'n', 'k'});
    overlay(u"ء", 1, {0xFE80});
    // alef maksura joins only to the letter before it (Codex review F3): the game's fonts have no initial or medial
    // form (U+FBE8 / U+FBE9), and a name typed here must look the same in the game
    overlay(u"ىب", 1, {0xFE8F, 0xFEEF});
    overlay(u"بىب", 1, {0xFE8F, 0xFEF0, 0xFE91});
    // Name Entry's letter switch, "Arabic": ui_layout.h's UI_NE_BTN_ARABIC_VIS, which menu.c draws and
    // ui_ne_button_px measures, is this line's (Codex review round 3 Q2; round 4 W2: the constant itself, not a copy)
    static const u16 switch_label[] = UI_NE_BTN_ARABIC_VIS;
    overlay(u"عربي", 1, switch_label);
    u16 out[4];
    assert(rtl_visual_line((const u16*)u"هشام", 4, out, 2, 0) == 2 && out[0] == 0xFEE1 && out[1] == 0xFE8E);
    assert(rtl_visual_line(0, 4, out, 4, 0) == 0);
    // every letter Name Entry takes, in every position, comes out as an Arabic Presentation Forms-B code point (the
    // forms menu_font_ar.h has: ui_layout_test checks them), never alef maksura's U+FBE8 / U+FBE9 (not in the game's fonts)
    for (u32 c = 0x0621; c <= 0x064A; c++) {
        if (c > 0x063A && c < 0x0641) continue;
        const u16 ctx[4][3] = {{(u16)c}, {0x0628, (u16)c}, {(u16)c, 0x0628}, {0x0628, (u16)c, 0x0628}};
        const int len[4] = {1, 2, 2, 3};
        for (int k = 0; k < 4; k++) {
            int rtl, n = rtl_visual_line(ctx[k], len[k], out, 4, &rtl);
            assert(rtl == 1 && n == len[k]);
            for (int i = 0; i < n; i++) assert(out[i] >= 0xFE80 && out[i] <= 0xFEFC);
        }
    }
}

// A tag cut off by the end of the text (0x0E without its size word) is not read past
// the end, like gap_scan and shape_string. The page ends right after the terminator.
static void truncated_tag() {
    long page = sysconf(_SC_PAGESIZE);
    char* m = (char*)mmap(0, 2 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(m != MAP_FAILED && !mprotect(m + page, page, PROT_NONE));
    u16* s = (u16*)(m + page) - 3;
    s[0] = 'a'; s[1] = 0x0E; s[2] = 0;
    assert(!looks_like_prose(s, 2));
    const u16* volatile from = s + 1;   // opaque, as the reader's pointers are
    const u16* volatile to = s + 2;
    assert(!only_tags(from, to));
    munmap(m, 2 * page);
}

// rtl_visual_line reads s[0..n) only (Codex review F1): Name Entry (menu.c) passes unterminated text, its name
// in a stack array, one keypad key, a keypad row. A letter after the end must not change the last letter's form,
// and nothing past the end is read (the page after the letter is not readable).
static void unterminated_line() {
    u16 two[2] = {0x0628, 0x0628}, out[4];
    int rtl = -1, n = rtl_visual_line(two, 1, out, 4, &rtl);
    if (n != 1 || out[0] != 0xFE8F) fprintf(stderr, "rtl_visual_line(beh, 1) with beh after the end: n %d, %04X\n", n, out[0]);
    assert(n == 1 && out[0] == 0xFE8F && rtl == 1);   // isolated beh, not the initial form U+FE91
    long page = sysconf(_SC_PAGESIZE);
    char* m = (char*)mmap(0, 2 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(m != MAP_FAILED && !mprotect(m + page, page, PROT_NONE));
    u16* s = (u16*)(m + page) - 1;
    s[0] = 0x0628;
    const u16* volatile p = s;
    n = rtl_visual_line(p, 1, out, 4, &rtl);
    assert(n == 1 && out[0] == 0xFE8F);
    munmap(m, 2 * page);
}

// A control unit in Name Entry's text (a crafted save name, initial text or ALBW_PLAYER_NAME: typed input has
// none) is not read as an MSBT tag: 0x0E would make the shaper's look-ahead jump by its size word, here 0xFE8F >> 1
// units (~64 KB) past rtl_visual_line's local copy. The call runs on its own 32 KB stack with 128 KB of PROT_NONE
// above it, so such a jump faults instead of reading the caller's stack.
static u16 ctl_out[8];
static int ctl_n[2], ctl_rtl[2];
static void control_units_on_stack() {
    static const u16 tag[] = {0x0628, 0x000E, 0x0628, 0x0628, 0xFE8F};   // size word 0xFE8F in the text itself
    static const u16 tag15[] = {0x0628, 0x000F};
    ctl_n[0] = rtl_visual_line(tag, 5, ctl_out, 8, &ctl_rtl[0]);
    ctl_n[1] = rtl_visual_line(tag15, 2, ctl_out + 5, 3, &ctl_rtl[1]);
}

static void control_units() {
    enum { kStack = 32 << 10, kGuard = 128 << 10 };
    char* m = (char*)mmap(0, kStack + kGuard, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(m != MAP_FAILED && !mprotect(m + kStack, kGuard, PROT_NONE));
    static ucontext_t main_ctx, ctl_ctx;
    assert(!getcontext(&ctl_ctx));
    ctl_ctx.uc_stack.ss_sp = m;
    ctl_ctx.uc_stack.ss_size = kStack;
    ctl_ctx.uc_link = &main_ctx;
    makecontext(&ctl_ctx, control_units_on_stack, 0);
    assert(!swapcontext(&main_ctx, &ctl_ctx));
    munmap(m, kStack + kGuard);
    // the control unit shows as U+FFFD and joins nothing: isolated beh, then initial, medial, final beh
    static const u16 want[] = {0xFE90, 0xFE92, 0xFE91, 0xFFFD, 0xFE8F, 0xFFFD, 0xFE8F};
    if (ctl_n[0] != 5 || ctl_n[1] != 2 || memcmp(ctl_out, want, sizeof want) || ctl_rtl[0] != 1 || ctl_rtl[1] != 1) {
        fprintf(stderr, "rtl_visual_line with control units: n %d %d:", ctl_n[0], ctl_n[1]);
        for (int i = 0; i < 7; i++) fprintf(stderr, " %04X", ctl_out[i]);
        fprintf(stderr, "\n");
        assert(!"control unit read as a tag");
    }
}

int main() {
    truncated_tag();
    unterminated_line();
    control_units();
    albw_arabic = 0;
    auto b = layout(u"مرحبا", 300);
    assert(b->attrs[0].color0 == 0x645 && b->attrs[4].x4 == 160 && passes == 1);
    albw_arabic = 1;
    b = layout(u"مَرحبا", 300);
    assert(b->count == 5 && b->attrs[0].color0 == 0xfee3);
    for (int i = 0; i < 5; i++) assert(b->attrs[i].x4 == 40 * (4-i));
    b = layout(u"قال Link 12", 300);
    int expected[] = {100,90,80,70,0,10,20,30,40,50,60};
    for (int i = 0; i < 11; i++) assert(b->attrs[i].x4 == expected[i] * 4);
    b = layout(u"استيقظ!", 300, 90);
    assert(b->attrs[0].x4 == 200 * 4);
    b = layout(u"هذه جملة عربية طويلة تلتف عند المسافات.", 100);
    assert(passes == 2);
    int lines = 0;
    for (int i = 0; i < b->count; i++) {
        assert(b->attrs[i].x4 >= 0 && b->attrs[i].x4 <= 360);
        if (!i || b->attrs[i-1].y4 != b->attrs[i].y4) {
            assert(b->attrs[i].x4 == 360);
            lines++;
        }
    }
    assert(lines == 5);
    player_name();
    overlay_line();
    puts("Arabic reader, writer, mixed text, positioning, wrapping, player name and Name Entry line passed");
}
