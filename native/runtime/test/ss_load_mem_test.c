/* Loads and memory (GitHub #163), and loads of damaged states. The real savestate.c, ss_ctx.c and lowmem.c save and
 * load a made-up game (36 MB of memory), stacks and jumps included; the parts behind them (os, gfx, fs, render) are the
 * stubs below.
 *   - A load gives its memory back: the unpacked state (about 100 MB in the game) is freed before the loaded game goes
 *     on, not at the next load.
 *   - A refused load says why, changes nothing in the game and keeps no memory, whatever is damaged.
 * After every step the process's own address space is what it was after the first save. Blocks over 128 KB are always
 * unmapped by free (mallopt below), so a reader left behind would crash here.
 * Each case is a process of its own: a load that crashes fails its case, and the others still run.
 * Built -m32 and -m64 by tools/run_host_tests.sh, and -m64 with -fsanitize=alignment.
 *   ss_load_mem_test <scratch folder> */
#define _GNU_SOURCE
#include <malloc.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
/* savestate.c's allocations: the one of fail_malloc bytes, or the next calloc, fails once */
static size_t fail_malloc;
static int fail_calloc;
static void *test_malloc(size_t n) { if (n && n == fail_malloc) { fail_malloc = 0; return NULL; } return malloc(n); }
static void *test_calloc(size_t k, size_t n) { if (fail_calloc) { fail_calloc = 0; return NULL; } return calloc(k, n); }
#define malloc test_malloc
#define calloc test_calloc
#include "../savestate.c"
#undef malloc
#undef calloc
#include "../../platform/memstat.h"
#include "../../platform/ui_layout.h"   /* ui_state_note: the toast */
#include "ssbuf_block.inc"   /* the state streams (runtime/pmem.c) */

static const char *T;
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); fails++; } } while (0)

/* ---- the made-up game */
char albw_data[16];
static uint32_t game_value;                /* the one saved range */
static uint8_t heap[2][18u << 20], vram[1u << 20], arena[4096];
static uint8_t os_tls[64];
static int bad_renderer, bad_resize, busy, converted;

/* the main thread's stack: 12 MB with nothing mapped in the 64 MB below it */
#define STACK_HOLE (64u << 20)
#define STACK_SIZE (12u << 20)
static uint8_t *stack_lo;
void *pmem_stack_slot(int slot, void **lo, void **data) {
    if (slot) return NULL;
    if (lo) *lo = stack_lo;
    if (data) *data = NULL;
    return stack_lo + STACK_SIZE;
}

const char *albw_exe_path(void) { static char p[4096]; snprintf(p, sizeof p, "%s/exe", T); return p; }
int albw_rom_usa(void) { return 0; }
int albw_vram_fixed(void) { return 1; }
int pmem_fixed(void) { return 1; }
void *pmem_area(int area, size_t *size) { (void)area; *size = sizeof arena; return arena; }
size_t pmem_arena_used(void) { return sizeof arena; }
void pmem_arena_restore(const void *p, size_t n) { memcpy(arena, p, n); }
int albw_os_ss_park_all(int ms, char *why, size_t n) { (void)ms; if (busy) snprintf(why, n, "thread 3 is busy: file"); return busy ? -1 : 0; }
void albw_os_ss_release_all(void) {}
int albw_os_ss_persistent(void) { return 1; }
uintptr_t albw_os_ss_canary(void) { return albw_canary_get(); }
size_t albw_os_ss_main_tls_size(void) { return sizeof os_tls; }
void albw_os_ss_main_tls(void *p, size_t n, int restore) { if (restore) memcpy(os_tls, p, n); else memcpy(p, os_tls, n); }
void albw_os_ss_thr_layout(uint32_t *a, uint32_t *b, uint32_t *c) { *a = *b = *c = 0; }
void albw_os_ss_write(SsBuf *b) { ss_section(b, 1, os_tls, sizeof os_tls); }
int albw_os_ss_check(SsBuf *b, char *why, size_t n) {
    size_t k;
    if (ss_get_section(b, 1, &k)) return 0;
    snprintf(why, n, "damaged state (threads)");
    return -1;
}
void albw_os_ss_load(SsBuf *b) { size_t k; memcpy(os_tls, ss_get_section(b, 1, &k), sizeof os_tls); }
void albw_gfx_vram(uint8_t **p, size_t *n) { *p = vram; *n = sizeof vram; }
void albw_gfx_ss_write(SsBuf *b) { (void)b; }
int albw_gfx_ss_check(SsBuf *b, char *why, size_t n) { (void)b; (void)why; (void)n; return 0; }
void albw_gfx_ss_load(SsBuf *b) { (void)b; }
void albw_fs_ss_write(SsBuf *b) { (void)b; }
int albw_fs_ss_check(SsBuf *b, char *why, size_t n) { (void)b; (void)why; (void)n; return 0; }
void albw_fs_ss_load(SsBuf *b) { (void)b; }
/* bad_resize: this run's memory is a page smaller than the state's and cannot grow */
int albw_mem_ss_region(int i, uint8_t **p, uint32_t *n) { *p = heap[i]; *n = sizeof heap[i] - (bad_resize ? 4096 : 0); return 0; }
int albw_mem_ss_resize(int i, uint32_t n) { (void)i; (void)n; return -1; }
static size_t export8(void **out) { *out = calloc(1, 8); return 8; }
size_t light_ss_export(void **out) { return export8(out); }
int light_ss_check(const void *p, size_t n) { (void)p; (void)n; return 0; }
int light_ss_import(const void *p, size_t n) { (void)p; (void)n; return 0; }
size_t render_pool_export(void **out) { return export8(out); }
int render_pool_check(const void *p, size_t n) { (void)p; (void)n; return bad_renderer ? -1 : 0; }
int render_pool_import(const void *p, size_t n) { (void)p; (void)n; return 0; }
size_t fraglight_export(void **out) { return export8(out); }
int fraglight_check(const void *p, size_t n) { (void)p; (void)n; return 0; }
int fraglight_import(const void *p, size_t n) { (void)p; (void)n; return 0; }
size_t h3d_ss_state(void *p, size_t n, int restore) { (void)p; (void)n; (void)restore; return 8; }
void render_ss_loaded(void) {}
/* another build's state: ss_convert puts a new buffer in place of the one read */
int ss_convert(SsBuf *b, const SsLayout *l, const SsRangeInfo *r, int n, char *why, size_t wl) {
    (void)l; (void)r; (void)n; (void)why; (void)wl;
    uint8_t *p = malloc(b->n);
    if (!p) return -1;
    memcpy(p, b->p, b->n);
    free(b->p);
    b->p = p;
    converted++;
    return 0;
}
void ss_convert_write_trailer(SsBuf *b, const SsLayout *l, const SsRangeInfo *r, int n) { (void)b; (void)l; (void)r; (void)n; }
/* the state repairs find nothing to repair in the made-up memory: no ROM is read */
const char *albw_rom_path(void) { return ""; }
int albw_fs_romfs_read(uint64_t off, void *p, size_t n) { (void)off; (void)p; (void)n; return -1; }
void runtime_fatal(const char *fmt, ...) { puts(fmt); exit(3); }

/* ---- the steps. A load goes on from the saved step's frame: what must outlive it is static and volatile. */
/* s save, S save with 6 MB of stack in use, l load, o make it another build's, b / g bad / good renderer data,
 * r / R the memory cannot / can grow, w / q a thread keeps / no longer keeps every request waiting, v the table of saved
 * ranges is too small for the next request (again: not any more), u the range list could not be read (again), m no memory for the next load's copy of the main thread's stack, c the next calloc
 * fails, and what damages a state (damage()): L G C W P T O */
typedef struct { char op; int slot; const char *want; } Step;
typedef struct { const char *name; int converted; Step steps[24]; } Case;
#define STACK_WHY "Cannot load state 2: damaged state (the main thread's stack)"
/* state 1 loads, state 2 (its op: SAVE) is damaged and refused, state 1 loads again */
#define REFUSED(SAVE, DAMAGE, WHY) {{'s', 0, "Saved"}, {'l', 0, "Loaded state 1"}, {SAVE, 1, "Saved"}, {DAMAGE, 1, NULL}, \
                                    {'l', 1, WHY}, {'l', 0, "Loaded state 1"}}
static const Case cases[] = {
    {"loads give their memory back", 1, {
        {'s', 0, "Saved"}, {'l', 0, "Loaded state 1"}, {'l', 0, "Loaded state 1"},              /* a load straight after a load */
        {'s', 1, "Saved"}, {'l', 1, "Loaded state 2"}, {'s', 1, "Saved"}, {'l', 0, "Loaded state 1"},   /* save straight after, slots */
        {'l', 2, "Cannot load state 3: empty"}, {'l', 1, "Loaded state 2"},
        {'b', 0, NULL}, {'l', 1, "Cannot load state 2: damaged state (renderer)"}, {'g', 0, NULL},      /* refused once unpacked */
        {'l', 1, "Loaded state 2"}, {'o', 0, NULL}, {'l', 0, "Loaded state 1"}, {'s', 0, "Saved"}, {'l', 0, "Loaded state 1"}}},
    /* the main thread's part itself */
    {"a stack 20 MB too long, over the sections after it", 0, REFUSED('s', 'L', STACK_WHY)},
    {"a stack that starts below the main thread's", 0, REFUSED('s', 'G', STACK_WHY)},
    {"a stack that ends short of its base", 0, REFUSED('s', 'C', STACK_WHY)},
    {"a stack that starts above its base", 0, REFUSED('s', 'W', STACK_WHY)},
    {"a stack pointer outside the saved stack", 0, REFUSED('s', 'P', STACK_WHY)},
    /* a good stack of 6 MB, refused for what comes later: its copy is not kept */
    {"damage right after the main thread's part", 0, REFUSED('S', 'T', "Cannot load state 2: damaged state (main thread)")},
    {"damage in the last section", 0, REFUSED('S', 'O', "Cannot load state 2: damaged state (threads)")},
    {"memory that cannot grow", 0, {
        {'s', 0, "Saved"}, {'l', 0, "Loaded state 1"}, {'S', 1, "Saved"}, {'r', 0, NULL},
        {'l', 1, "Cannot load state 2: memory resize failed"}, {'R', 0, NULL}, {'l', 0, "Loaded state 1"}}},
    {"no memory for the main thread's stack", 0, {
        {'s', 0, "Saved"}, {'l', 0, "Loaded state 1"}, {'S', 1, "Saved"}, {'m', 1, NULL},
        {'l', 1, "Cannot load state 2: out of memory"}, {'l', 0, "Loaded state 1"}}},
    /* a request that never ran: the slot and the game stay as they are */
    {"a thread that does not stop, ranges that do not fit", 0, {
        {'s', 0, "Saved"}, {'w', 0, NULL}, {'s', 0, "Cannot save state 1 now: thread 3 is busy: file"},
        {'l', 0, "Cannot load state 1 now: thread 3 is busy: file"}, {'q', 0, NULL}, {'l', 0, "Loaded state 1"},
        {'v', 0, NULL}, {'s', 0, "Cannot save state 1: range table overflow (1 dropped, limit "},
        {'l', 0, "Cannot load state 1: range table overflow (1 dropped, limit "}, {'v', 0, NULL},
        {'u', 0, NULL}, {'s', 0, "Save states unavailable: no list"}, {'l', 0, "Save states unavailable: no list"}, {'u', 0, NULL},
        {'l', 0, "Loaded state 1"}}},
    {"no memory to convert another build's state", 1, {
        {'s', 0, "Saved"}, {'o', 0, NULL}, {'c', 0, NULL}, {'l', 0, "Cannot load state 1: out of memory"}, {'l', 0, "Loaded state 1"}}},
};
static const Case *volatile cs;
static volatile int at;
static volatile long base_kb;
static volatile uint32_t slot_value[SS_SLOTS];

/* the last load's copy of the main thread's part (g_lmh, g_lmain), as it was before this load: a refused one leaves it */
static MainHdr kept_h;
static uint8_t *kept_p;
static uint32_t kept_sum;
static uint32_t copy_sum(void) {
    uint32_t v = 0;
    for (uint32_t i = 0; g_lmain && i < g_lmh.len; i++) v = v * 31 + g_lmain[i];
    return v;
}

static long vm_kb(void) { MemStat m; return mem_stat(&m) ? -1 : m.vm_kb; }

/* one value in every part of the made-up game that a state holds */
static void set_game(uint32_t v) { game_value = v; heap[0][5] = heap[1][5] = vram[5] = arena[5] = os_tls[5] = (uint8_t)v; }
static int game_is(uint32_t v) {
    uint8_t c = (uint8_t)v;
    return game_value == v && heap[0][5] == c && heap[1][5] == c && vram[5] == c && arena[5] == c && os_tls[5] == c;
}

static void quit(const char *why) { puts(why); fflush(stdout); _exit(2); }

static void other_build(int slot) {   /* the file's build number changed (FileHdr) */
    char p[4096];
    FILE *f = albw_ss_slot_path(slot, p, sizeof p) ? NULL : fopen(p, "r+b");
    if (!f || fseek(f, offsetof(FileHdr, build), SEEK_SET) || fputc('x', f) == EOF || fclose(f)) quit("cannot edit the state");
}

/* a state's bytes changed in one place and written back; returns the length of its main thread's stack ('m': only that) */
static uint32_t damage(int slot, char op) {
    enum { MORE = 20u << 20 };
    char p[4096];
    FileHdr h;
    MainHdr m;
    FILE *f = albw_ss_slot_path(slot, p, sizeof p) ? NULL : fopen(p, "rb");
    if (!f || fread(&h, sizeof h, 1, f) != 1) quit("cannot read the state");
    uLongf n = (uLongf)h.raw, zn = compressBound((uLong)h.raw + MORE);
    uint8_t *z = malloc(zn), *b = malloc(n + MORE);
    if (!z || !b || fread(z, 1, (size_t)h.packed, f) != h.packed || fclose(f) || uncompress(b, &n, z, (uLong)h.packed) != Z_OK)
        quit("cannot unpack the state");
    memcpy(&m, b + 4, sizeof m);
    uint32_t len = m.len;
    uint8_t *stack = b + 4 + sizeof m, *end = stack + m.len;   /* MTLS follows */
    uintptr_t *ctx_sp = NULL;
    for (size_t i = 0; i < sizeof m.ctx.r / sizeof *m.ctx.r; i++) if (m.ctx.r[i] == albw_ctx_sp(&m.ctx)) ctx_sp = &m.ctx.r[i];
    switch (op) {
    case 'L': m.len += MORE; break;                       /* the length alone */
    case 'G':                                             /* longer at its low end, every field to match */
        memmove(stack + MORE, stack, n - (size_t)(stack - b));
        memset(stack, 0, MORE);
        n += MORE; m.len += MORE; m.sp -= MORE; *ctx_sp -= MORE;
        break;
    case 'C': memmove(end - 64, end, n - (size_t)(end - b)); n -= 64; m.len -= 64; break;   /* its last 64 bytes gone */
    case 'W': m.sp = m.base + 4096; *ctx_sp = m.sp + REDZONE; m.len = (uint32_t)(m.base - m.sp); break;   /* wraps */
    case 'P': *ctx_sp -= 1u << 20; break;
    case 'T': *end ^= 1; break;                           /* MTLS's tag */
    case 'O': b[n - sizeof os_tls - 8] ^= 2; break;       /* the OS part's tag */
    }
    memcpy(b + 4, &m, sizeof m);
    if (op != 'm') {
        if (compress2(z, &zn, b, n, 1) != Z_OK) quit("cannot pack the state");
        h.raw = n;
        h.packed = zn;
        if (!(f = fopen(p, "wb")) || fwrite(&h, sizeof h, 1, f) != 1 || fwrite(z, 1, zn, f) != zn || fclose(f)) quit("cannot write the state");
    }
    free(z);
    free(b);
    return len;
}

static __attribute__((noinline)) void run(int op, int slot) { albw_ss_request(op, slot); albw_ss_frame_point(); }
static __attribute__((noinline)) void run_deep(int op, int slot) {
    uint8_t deep[6u << 20];
    __asm__ volatile("" : : "r"(deep) : "memory");   /* (the whole array stays) */
    run(op, slot);
    __asm__ volatile("" : : "r"(deep) : "memory");
}

/* the last request as the menu gets it: albw_ss_note_kind, and the slot's albw_ss_slot_when */
static void note_is(char op, int slot, int refused) {
    int k, got = -1, older = -1, want = refused ? SS_NOTE_LOAD_FAILED : op == 'l' ? SS_NOTE_LOADED : SS_NOTE_SAVED;
    const char *note = albw_ss_note();
    if (refused && !strncmp(note, "Save states", 11)) want = SS_NOTE_UNAVAILABLE;
    else if (refused && strstr(note, " now: ")) want = op == 'l' ? SS_NOTE_LOAD_NOT_NOW : SS_NOTE_SAVE_NOT_NOW;
    else if (refused && op != 'l') want = !strncmp(note, "Cannot", 6) ? SS_NOTE_SAVE_REFUSED : SS_NOTE_SAVE_FAILED;
    int64_t when = -1;
    const char *why = NULL;
    k = albw_ss_note_kind(&got, &why);
    if (refused && !strcmp(why, "empty")) want = SS_NOTE_LOAD_EMPTY;   /* the menu has a word of its own for it */
    CHECK(k == want && got == slot, "step %d: note kind %d of slot %d, not %d of %d", at, k, got, want, slot);
    /* the toast in English is the log's sentence, red for a request that failed */
    char toast[UI_TOAST_VALUE_BYTES];
    int kind = ui_state_note(toast, sizeof toast, k, got, why);
    CHECK(kind == (refused ? 2 : 1) && !strcmp(toast, note), "step %d: the toast is \"%s\" (%d), the note \"%s\"", at, toast, kind, note);
    if (refused) CHECK(!strcmp(why, strstr(albw_ss_note(), ": ") + 2), "step %d: reason \"%s\"", at, why);
    else if (op == 'l') CHECK(!why[0], "step %d: reason \"%s\"", at, why);
    else CHECK(strstr(albw_ss_note(), why) && strstr(why, " MB") && strlen(why) < 8, "step %d: size \"%s\"", at, why);
    k = albw_ss_slot_when(slot, &when, &older);
    if (refused && !strcmp(why, "empty")) CHECK(k == 0 && !when && !older, "step %d: an empty slot gives %d", at, k);
    else if (k != 1 || llabs((long long)(when - time(NULL))) > 600) CHECK(0, "step %d: slot %d gives %d, date %lld", at, slot + 1, k, (long long)when);
    else if (op != 'l') CHECK(!older, "step %d: a state just saved is another build's", at);
}

static __attribute__((noinline)) int frames(void *arg) {
    (void)arg;
    albw_ss_set_main_base((uintptr_t)__builtin_frame_address(0));
    for (; cs->steps[at].op; at++) {
        const Step *s = &cs->steps[at];
        if (s->op == 'b' || s->op == 'g') bad_renderer = s->op == 'b';
        else if (s->op == 'r' || s->op == 'R') bad_resize = s->op == 'r';
        else if (s->op == 'w' || s->op == 'q') busy = s->op == 'w';
        else if (s->op == 'v') g_ranges_overflow = !g_ranges_overflow;
        else if (s->op == 'u') g_ranges_ok = !g_ranges_ok, snprintf(g_ranges_err, sizeof g_ranges_err, "no list");
        else if (s->op == 'o') {
            int64_t when;
            int older = 0;
            other_build(s->slot);
            CHECK(albw_ss_slot_when(s->slot, &when, &older) == 1 && older, "step %d: not another build's state", at);
        }
        else if (s->op == 'c') fail_calloc = 1;
        else if (s->op == 'm') fail_malloc = damage(s->slot, 'm');
        else if (!strchr("sSl", s->op)) damage(s->slot, s->op);
        else {
            int refused = !!strncmp(s->want, "Saved", 5) && !!strncmp(s->want, "Loaded", 6);
            if (s->op != 'l' && !refused) slot_value[s->slot] = 1000 + (uint32_t)at;
            set_game(s->op == 'l' || refused ? 7 : slot_value[s->slot]);
            kept_h = g_lmh, kept_p = g_lmain, kept_sum = copy_sum();
            if (s->op == 'S') run_deep(SS_SAVE, s->slot);
            else run(s->op == 'l' ? SS_LOAD : SS_SAVE, s->slot);
            s = &cs->steps[at];   /* a load comes back here in the frame of the step that saved */
            refused = !!strncmp(s->want, "Saved", 5) && !!strncmp(s->want, "Loaded", 6);
            CHECK(!strncmp(albw_ss_note(), s->want, strlen(s->want)), "step %d: \"%s\", not \"%s\"", at, albw_ss_note(), s->want);
            note_is(s->op, s->slot, refused);
            CHECK(game_is(refused ? 7 : slot_value[s->slot]), "step %d: the game's memory is %u", at, game_value);
            if (refused)
                CHECK(g_lmain == kept_p && !memcmp(&g_lmh, &kept_h, sizeof kept_h) && copy_sum() == kept_sum,
                      "step %d: a refused load changed the last load's copy of the main thread's stack", at);
            long vm = vm_kb();
            if (!at) base_kb = vm;   /* after a first save: its one-time allocations are made */
            CHECK(vm > 0 && vm - base_kb < 4096, "step %d (%c %d): %ld MB of address space more than after the first save",
                  at, s->op, s->slot + 1, (vm - base_kb) / 1024);
        }
    }
    CHECK(converted == cs->converted, "%d states converted, not %d", converted, cs->converted);
    return fails;
}

int main(int argc, char **argv) {
    char p[4096];
    if (argc != 2) return 2;
    T = argv[1];
    setenv("ALBW_STATE_DIR", T, 1);
    setenv("ALBW_SS_NO_ROMFS_REPAIR", "1", 1);   /* no mounted RomFS in albw_data */
    mallopt(M_MMAP_THRESHOLD, 128 << 10);        /* fixed: glibc raises it after a large free, and keeps that block */
    snprintf(p, sizeof p, "%s.ssmap", albw_exe_path());
    FILE *f = fopen(p, "w");
    if (!f || fprintf(f, "albw_data %lx\n%lx %lx game\n", (unsigned long)(uintptr_t)albw_data,
                      (unsigned long)(uintptr_t)&game_value, (unsigned long)sizeof game_value) < 0 || fclose(f)) return 2;
    if (!(f = fopen(albw_exe_path(), "w")) || fclose(f)) return 2;
    uint8_t *m = mmap(NULL, STACK_HOLE + STACK_SIZE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (m == MAP_FAILED || mprotect(m + STACK_HOLE, STACK_SIZE, PROT_READ | PROT_WRITE)) return 2;
    stack_lo = m + STACK_HOLE;
    srand(1);
    for (size_t i = 0; i < sizeof heap[0]; i += 4096) heap[0][i] = (uint8_t)rand();
    int bad = 0;
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        fflush(stdout);
        pid_t pid = fork();
        if (!pid) {
            cs = &cases[i];
            int r = albw_run_on_low_stack(frames, NULL, STACK_SIZE);
            fflush(stdout);
            _exit(r != 0);
        }
        int st = 0;
        if (pid < 0 || waitpid(pid, &st, 0) != pid) return 2;
        if (WIFSIGNALED(st)) printf("FAIL: crashed (signal %d)\n", WTERMSIG(st));
        if (st) { printf("FAILED case: %s\n", cases[i].name); bad++; }
    }
    printf("ss_load_mem_test (%zu-bit): %s (%d of %zu cases failed)\n", sizeof(size_t) * 8, bad ? "FAILED" : "ok", bad,
           sizeof cases / sizeof *cases);
    return bad != 0;
}
