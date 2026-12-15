// Host-only writer with fixed advances. No game, data files or platform initialisation.
#include "hooks.cpp"
#include <assert.h>
#include <string.h>
#include <sys/mman.h>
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

template<unsigned N>
static DispBuf* layout(const char16_t (&text)[N], float width, float x = 0) {
    Writer w = {};
    w.width_limit = 3.4e38f;
    w.buf = (DispBuf*)storage;
    w.buf->count = 0;
    TextBox tb = {};
    tb.text = (const u16*)text;
    tb.text_len = N-1;
    tb.disp = w.buf;
    tb.width = width;
    tb.height = 200;
    tb.position = 1;
    passes = 0;
    start_x = x;
    assert(func_00405810(&tb, &w) == 42);
    return w.buf;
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

int main() {
    truncated_tag();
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
    puts("Arabic reader, writer, mixed text, positioning and wrapping passed");
}
