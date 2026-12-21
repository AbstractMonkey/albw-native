/* GitHub #175 (BOOT_LOG 235): Game Over -> Continue calls the event manager through USA 004CE004, an ARM
 * `b 4CD4AC` thunk to 004CD4D4. run_tests.sh links this test the way the game is linked: the snapshot's
 * ghidra_fallback .../004/func_004CE004.c (a stale copy of the unfixed 004CD4D4 body) compiled and
 * objcopied as tools/build_decomp.py does (func_004CE004 a weak alias of the local copy), plus the
 * native/compilefix files for both addresses that exist. The next queued event's start virtual (+0x10)
 * must get the element taken from the queue as `this`, through either name; the stale alias passed the
 * empty list head (manager + 0x14) and 002FDCEC jumped into the heap.
 * Stubs: 0049F688 (pop list 1) hands out one element, 0049F634 (pop list 2) and 0010F1F8 are never
 * reached. -m32 only: the build objects of the shipped i386 game. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

void func_004CD4D4(int mgr);
void func_004CE004(int mgr);

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
#define W(p) ((uint32_t)(uintptr_t)(p))

static uint8_t mgr[0x60], elem[0x20];
static uint32_t vt[8];
static int n_pop1, n_start, n_update;
static uint32_t pop1_arg, start_this, update_this;

int func_0049F688(int list) { n_pop1++; pop1_arg = (uint32_t)list; return (int)W(elem); }
int func_0049F634(uint32_t *list) { printf("FAIL list 2 popped\n"); fails++; return 0; }
void func_0010F1F8(int *node, float f) { printf("FAIL 0010F1F8 called\n"); fails++; }
/* the types native/compilefix/func_004CD4D4.c calls the two virtuals through */
static int start_stub(int *self) { n_start++; start_this = W(self); return 0; }
static int update_stub(int *self) { n_update++; update_this = W(self); return 0; }

static void put(uint8_t *b, int off, uint32_t v) { memcpy(b + off, &v, 4); }
static uint32_t get(const uint8_t *b, int off) { uint32_t v; memcpy(&v, b + off, 4); return v; }

/* manager: both lists empty (self-pointing heads, node offsets 0), no current event (+0x44), no
 * list-2 entries (+0x2C), one list-1 entry (+0x1C) */
static void reset(void) {
    memset(mgr, 0, sizeof mgr); memset(elem, 0, sizeof elem);
    put(mgr, 0x18, W(mgr + 0x14)); put(mgr, 0x14, W(mgr + 0x14));
    put(mgr, 0x28, W(mgr + 0x24)); put(mgr, 0x24, W(mgr + 0x24));
    put(mgr, 0x1C, 1);
    put(elem, 0, W(vt));
    n_pop1 = n_start = n_update = 0; pop1_arg = start_this = update_this = 0;
}

static void check(void (*fn)(int), const char *name) {
    reset();
    fn((int)W(mgr));
    int f0 = fails;
    CHECK(n_pop1 == 1 && pop1_arg == W(mgr + 0x14));
    CHECK(get(mgr, 0x44) == W(elem));
    CHECK(n_start == 1 && start_this == W(elem));
    CHECK(n_update == 1 && update_this == W(elem));
    if (fails != f0)
        printf("  (%s: start this %#x, element %#x, list head %#x)\n", name, start_this, W(elem), W(mgr + 0x14));
}

int main(void) {
    vt[0x10 / 4] = W((void *)start_stub);
    vt[0x1C / 4] = W((void *)update_stub);
    check(func_004CD4D4, "func_004CD4D4");
    check(func_004CE004, "func_004CE004");
    if (fails) { printf("thunk_alias: %d failures\n", fails); return 1; }
    printf("thunk_alias: ok\n");
    return 0;
}
