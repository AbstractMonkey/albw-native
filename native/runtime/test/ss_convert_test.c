/* ss_convert.c symbol tables (GitHub #79): an unsized --defsym alias (tools/gen_names.py:
 * `func_004A12E0 sead_Framework_Run` -> STT_NOTYPE, st_size 0) took the span up to the next symbol
 * as its size, alignment padding included: 0x128 in one build, 0x12c in the next, and a state with
 * sead_Framework_Run on a saved stack was refused ("was running and changed in this build").
 *
 * Synthetic ELF32 and ELF64 symbol tables (built on -m32 and -m64 by tools/run_host_tests.sh):
 *   - a sized STT_FUNC (0x124) + co-located unsized aliases (listed BEFORE the function in the
 *     symbol table, so a stable sort keeps them first; STT_NOTYPE as GNU ld writes --defsym, and
 *     STT_FUNC st_size 0 as lld does in build/albw), next function at +0x128 / +0x12c;
 *   - a truly unsized label (no sized symbol at its address): the span to the next symbol;
 *   - an alias at a sized symbol's address but in another section: no inheritance;
 *   - an unsized STT_FUNC next to a sized STT_NOTYPE: only FUNC / OBJECT sizes are inherited;
 *   - an object alias in .rodata.
 * On 32-bit also end to end: the CODE writer's function size (self_func_of) and a return address
 * into the function mapped across the two builds (map_word), from a state whose CODE section
 * recorded the alias span (a build without the fix) and from one that recorded the real size. */
#include "../ss_convert.c"

#include <stdio.h>

/* what ss_convert.c references from the rest of the runtime (only the 32-bit conversion) */
#if UINTPTR_MAX == 0xFFFFFFFFu
const char *albw_exe_path(void) { return "/nonexistent/albw"; }
void ss_section(SsBuf *b, uint32_t tag, const void *p, size_t n) { (void)b; (void)tag; (void)p; (void)n; }
int albw_mem_ss_region(int i, uint8_t **base, uint32_t *committed) { (void)i; (void)base; (void)committed; return -1; }
uint32_t g_ss_fp_tail_frame;
char albw_ss_fp_tail[1];
#endif

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fprintf(stderr, "ss_convert_test:%d: %s\n", __LINE__, #c); fails++; } } while (0)
#define CHECK_EQ(a, b, what) do { checks++; unsigned long long a_ = (a), b_ = (b); \
    if (a_ != b_) { fprintf(stderr, "ss_convert_test:%d: %s: got %#llx, want %#llx\n", __LINE__, what, a_, b_); fails++; } } while (0)

enum { TEXT = 1, RODATA = 2, TEXT2 = 3 };   /* section indices (st_shndx) */
#define TEXT_AT   0x00100000u
#define TEXT2_AT  0x00101000u
#define RODATA_AT 0x00200000u

typedef struct { const char *name; uint32_t value, size; int type, bind, shndx; } Spec;

/* one build: padding = where the function after func_004A12E0 starts (0x128 or 0x12c) */
static int specs(Spec *s, uint32_t padding) {
    int n = 0;
    s[n++] = (Spec){"", 0, 0, STT_NOTYPE, STB_LOCAL, SHN_UNDEF};
    s[n++] = (Spec){"framework.cpp", 0, 0, STT_FILE, STB_LOCAL, SHN_ABS};
    /* the aliases first: a stable sort by address alone keeps them before the function */
    s[n++] = (Spec){"sead_Framework_Run", TEXT_AT, 0, STT_NOTYPE, STB_GLOBAL, TEXT};
    s[n++] = (Spec){"sead_Framework_Run_alt", TEXT_AT, 0, STT_NOTYPE, STB_GLOBAL, TEXT};
    /* lld's --defsym alias of a function: STT_FUNC, st_size 0 (build/albw: sead_Framework_Run) */
    s[n++] = (Spec){"sead_Framework_Run_lld", TEXT_AT, 0, STT_FUNC, STB_GLOBAL, TEXT};
    s[n++] = (Spec){"func_004A12E0", TEXT_AT, 0x124, STT_FUNC, STB_GLOBAL, TEXT};
    s[n++] = (Spec){"func_004A1408", TEXT_AT + padding, 0x40, STT_FUNC, STB_GLOBAL, TEXT};
    /* a truly unsized label (asm): up to the next symbol */
    s[n++] = (Spec){"asm_label", TEXT_AT + 0x200, 0, STT_NOTYPE, STB_GLOBAL, TEXT};
    s[n++] = (Spec){"after_label", TEXT_AT + 0x280, 0x10, STT_FUNC, STB_GLOBAL, TEXT};
    /* a sized STT_NOTYPE does not give its size to an unsized STT_FUNC */
    s[n++] = (Spec){"asm_func", TEXT_AT + 0x400, 0, STT_FUNC, STB_GLOBAL, TEXT};
    s[n++] = (Spec){"sized_notype", TEXT_AT + 0x400, 0x8, STT_NOTYPE, STB_GLOBAL, TEXT};
    s[n++] = (Spec){"after_asm_func", TEXT_AT + 0x480, 0x10, STT_FUNC, STB_GLOBAL, TEXT};
    /* the end label of .text (section TEXT) at the start of the next section: not an alias of
     * the sized function there (another section), the span to the next symbol */
    s[n++] = (Spec){"text_end", TEXT2_AT, 0, STT_NOTYPE, STB_GLOBAL, TEXT};
    s[n++] = (Spec){"text2_func", TEXT2_AT, 0x20, STT_FUNC, STB_GLOBAL, TEXT2};
    s[n++] = (Spec){"text2_next", TEXT2_AT + 0x100, 0x20, STT_FUNC, STB_GLOBAL, TEXT2};
    /* an object and its alias in .rodata */
    s[n++] = (Spec){"obj_alias", RODATA_AT, 0, STT_NOTYPE, STB_GLOBAL, RODATA};
    s[n++] = (Spec){"obj_table", RODATA_AT, 0x30, STT_OBJECT, STB_GLOBAL, RODATA};
    s[n++] = (Spec){"str_label", RODATA_AT + 0x40, 0, STT_NOTYPE, STB_GLOBAL, RODATA};
    return n;
}

static char g_strtab[1024];
static uint32_t g_strn;

static uint32_t add_str(const char *s) {
    if (!g_strn) g_strn = 1;   /* index 0: the empty name */
    if (!*s) return 0;
    uint32_t o = g_strn;
    size_t l = strlen(s) + 1;
    memcpy(g_strtab + o, s, l);
    g_strn += (uint32_t)l;
    return o;
}

static void sections(Image *im, uint32_t text_at, uint32_t text2_at) {
    im->nsec = 3;
    im->sec[0] = (Sec){text_at, 0x1000, SHF_ALLOC | SHF_EXECINSTR, ".text"};
    im->sec[1] = (Sec){RODATA_AT, 0x1000, SHF_ALLOC, ".rodata"};
    im->sec[2] = (Sec){text2_at, 0x1000, SHF_ALLOC | SHF_EXECINSTR, ".text.other"};
}

/* an image of one build: ELF32 or ELF64 symbol table; text_at relocates .text (with every
 * symbol in it) - the end-to-end test puts the current build's .text in real memory */
static int build_image(Image *im, int elf64, uint32_t padding, uint32_t text_at) {
    Spec s[32];
    int n = specs(s, padding);
    memset(im, 0, sizeof *im);
    g_strn = 0;
    sections(im, text_at, text_at + (TEXT2_AT - TEXT_AT));
    static Elf32_Sym t32[32];
    static Elf64_Sym t64[32];
    for (int i = 0; i < n; i++) {
        uint32_t v = s[i].value;
        if (v >= TEXT_AT && v < RODATA_AT) v = v - TEXT_AT + text_at;
        uint32_t nm = add_str(s[i].name);
        unsigned char info = (unsigned char)((s[i].bind << 4) | s[i].type);
        if (elf64) t64[i] = (Elf64_Sym){nm, info, 0, (uint16_t)s[i].shndx, v, s[i].size};
        else t32[i] = (Elf32_Sym){nm, v, s[i].size, info, 0, (uint16_t)s[i].shndx};
    }
    char *str = malloc(g_strn);   /* the image's names point into it: kept for the test's life */
    if (!str) return -1;
    memcpy(str, g_strtab, g_strn);
    if (elf64) {
#ifdef SS_CONVERT_HAVE_SYMS64
        return image_syms64(im, t64, (uint32_t)n, str, g_strn);
#else
        fprintf(stderr, "ss_convert_test: no ELF64 symbol tables in this ss_convert.c\n");
        return -1;
#endif
    }
    return image_syms(im, t32, (uint32_t)n, str, g_strn);
}

static const Sym *by_name(const Image *im, const char *name) {
    for (int i = 0; i < im->nsym; i++)
        if (!strcmp(im->sym[i].name, name)) return &im->sym[i];
    return NULL;
}

static uint32_t size_of(const Image *im, const char *name) {
    const Sym *s = by_name(im, name);
    return s ? s->size : 0xDEADu;
}

/* what the CODE writer and the stack conversion see at address a: the first executable symbol
 * that holds a (self_func_of / map_word walk sym_at's aliases in order) */
static const Sym *func_at(const Image *im, uint32_t a) {
    int f, k = sym_at(im, a, &f);
    for (int i = 0; i < k; i++) {
        const Sym *s = &im->sym[f + i];
        if (s->exec && a - s->addr < s->size) return s;
    }
    return NULL;
}

static void free_image(Image *im) {
    free(im->sym);
    free(im->hash);
    im->sym = NULL;
    im->hash = NULL;
}

static void test_tables(int elf64) {
    const char *cls = elf64 ? "ELF64" : "ELF32";
    Image a, b;
    if (build_image(&a, elf64, 0x128, TEXT_AT) || build_image(&b, elf64, 0x12c, TEXT_AT)) {
        fprintf(stderr, "ss_convert_test: %s: image_syms failed\n", cls);
        fails++;
        return;
    }
    /* the aliases have the function's own size in both builds, not 0x128 / 0x12c */
    CHECK_EQ(size_of(&a, "func_004A12E0"), 0x124, "func_004A12E0 size (padding 0x128)");
    CHECK_EQ(size_of(&a, "sead_Framework_Run"), 0x124, "sead_Framework_Run size (padding 0x128)");
    CHECK_EQ(size_of(&b, "sead_Framework_Run"), 0x124, "sead_Framework_Run size (padding 0x12c)");
    CHECK_EQ(size_of(&a, "sead_Framework_Run_alt"), 0x124, "second alias size (padding 0x128)");
    CHECK_EQ(size_of(&b, "sead_Framework_Run_alt"), 0x124, "second alias size (padding 0x12c)");
    CHECK_EQ(size_of(&a, "sead_Framework_Run_lld"), 0x124, "STT_FUNC st_size 0 alias (padding 0x128)");
    CHECK_EQ(size_of(&b, "sead_Framework_Run_lld"), 0x124, "STT_FUNC st_size 0 alias (padding 0x12c)");
    CHECK_EQ(size_of(&a, "sead_Framework_Run"), size_of(&b, "sead_Framework_Run"), "alias size across builds");
    /* the function's symbol comes first at its address, whatever the symbol-table order */
    const Sym *fa = func_at(&a, TEXT_AT + 0x11), *fb = func_at(&b, TEXT_AT + 0x11);
    CHECK(fa && fb);
    if (fa && fb) {
        CHECK(!strcmp(fa->name, "func_004A12E0"));
        CHECK_EQ(fa->size, 0x124, "function at a return address (padding 0x128)");
        CHECK_EQ(fb->size, 0x124, "function at a return address (padding 0x12c)");
    }
    /* the padding after the function belongs to no function */
    CHECK(func_at(&a, TEXT_AT + 0x125) == NULL);
    CHECK(func_at(&b, TEXT_AT + 0x128) == NULL);
    /* the symbols at one address: the sized one, then the aliases in symbol-table order */
    int f, k = sym_at(&a, TEXT_AT + 4, &f);
    CHECK_EQ(k, 4, "symbols at func_004A12E0");
    if (k == 4) {
        CHECK(!strcmp(a.sym[f].name, "func_004A12E0"));
        CHECK(!strcmp(a.sym[f + 1].name, "sead_Framework_Run"));
        CHECK(!strcmp(a.sym[f + 2].name, "sead_Framework_Run_alt"));
        CHECK(!strcmp(a.sym[f + 3].name, "sead_Framework_Run_lld"));
    }
    /* truly unsized: the span to the next symbol */
    CHECK_EQ(size_of(&a, "asm_label"), 0x80, "unsized label (no sized symbol at its address)");
    /* only STT_FUNC / STT_OBJECT sizes are inherited */
    CHECK_EQ(size_of(&a, "sized_notype"), 0x8, "sized STT_NOTYPE keeps its size");
    CHECK_EQ(size_of(&a, "asm_func"), 0x80, "unsized STT_FUNC beside a sized STT_NOTYPE");
    /* another section: no inheritance */
    CHECK_EQ(size_of(&a, "text2_func"), 0x20, "text2_func size");
    CHECK_EQ(size_of(&a, "text_end"), 0x100, "label of another section at text2_func's address");
    /* an object alias */
    CHECK_EQ(size_of(&a, "obj_alias"), 0x30, "object alias size");
    const Sym *oa = by_name(&a, "obj_alias");
    CHECK(oa && oa->sized);
    CHECK_EQ(size_of(&a, "str_label"), 0x1000 - 0x40, "unsized label up to the section end");
    /* aliases are still found by name (the conversion maps by name + file) */
    Sym key = {0};
    key.name = "sead_Framework_Run";
    const Sym *ka = find_key(&a, &key), *kb = find_key(&b, &key);
    CHECK(ka && kb && ka->size == kb->size);
    free_image(&a);
    free_image(&b);
}

#if UINTPTR_MAX == 0xFFFFFFFFu
/* the function's bytes: push ebp; mov ebp, esp; sub $0x10, esp; ...; call rel32 at +0x0c
 * (return address +0x11); nops up to 0x124, int3 padding after */
static void fill_code(uint8_t *p, uint32_t len) {
    static const uint8_t pro[] = {0x55, 0x89, 0xE5, 0x83, 0xEC, 0x10};
    memset(p, 0xCC, len);
    memset(p, 0x90, 0x124);
    memcpy(p, pro, sizeof pro);
    p[0x0C] = 0xE8;
    uint32_t rel = 0x7000;   /* a callee no symbol covers: callsite_map has nothing to go by */
    memcpy(p + 0x0D, &rel, 4);
    p[0x123] = 0xC3;
}

/* the CODE writer: the function's size, not the alias span */
static void test_code_writer(void) {
    Image a;
    if (build_image(&a, 0, 0x128, TEXT_AT)) { fails++; return; }
    g_self = a;
    g_self_ok = 1;
    uint32_t st = 0, sz = self_func_of(TEXT_AT + 0x11, &st);
    CHECK_EQ(st, TEXT_AT, "self_func_of start");
    CHECK_EQ(sz, 0x124, "self_func_of size (the CODE section's bytes)");
    free_image(&g_self);
    g_self_ok = -1;
}

/* a return address into func_004A12E0 on a saved stack, old build padding 0x128, current build
 * padding 0x12c (in real memory: same_code reads the current code); recorded: the CODE size the
 * old build's writer used (0x128 = an unfixed build's alias span, 0x124 = the function) */
static void test_return_address(uint32_t recorded) {
    static uint8_t cur_mem[0x3000] __attribute__((aligned(16)));
    uint32_t cur_text = (uint32_t)(uintptr_t)cur_mem;
    Conv c;
    memset(&c, 0, sizeof c);
    Image cur;
    if (build_image(&c.old, 0, 0x128, TEXT_AT) || build_image(&cur, 0, 0x12c, cur_text)) { fails++; return; }
    c.cur = &cur;
    c.old_lo = TEXT_AT;
    c.old_hi = TEXT2_AT + 0x1000;
    fill_code(cur_mem, 0x200);
    uint8_t rec[8 + 0x128];
    memcpy(rec, &(uint32_t){TEXT_AT}, 4);
    memcpy(rec + 4, &recorded, 4);
    fill_code(rec + 8, 0x128);
    c.old.code = rec;
    c.old.code_n = 8 + recorded;
    uint8_t slot[4];
    uint32_t v = TEXT_AT + 0x11, w = map_word(&c, slot, v, P_STACK);
    char what[96];
    snprintf(what, sizeof what, "return address mapped (CODE recorded %#x bytes)", recorded);
    CHECK_EQ(w, cur_text + 0x11, what);
    CHECK_EQ(c.err, 0, "no refusal");
    if (c.err) fprintf(stderr, "  refused: %s\n", c.why);
    free_image(&c.old);
    free_image(&cur);
}
#endif

int main(void) {
    test_tables(0);
    test_tables(1);
#if UINTPTR_MAX == 0xFFFFFFFFu
    test_code_writer();
    test_return_address(0x128);
    test_return_address(0x124);
#endif
    if (fails) {
        fprintf(stderr, "ss_convert_test (%d-bit): %d of %d checks FAILED\n", (int)(sizeof(void *) * 8), fails, checks);
        return 1;
    }
    printf("ss_convert_test (%d-bit): %d checks ok\n", (int)(sizeof(void *) * 8), checks);
    return 0;
}
