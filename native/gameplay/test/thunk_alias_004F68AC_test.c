/* BOOT_LOG 236 (follow-up of #175): USA 00217C80 and 002B3830 are ARM `b 4F6884` thunks to 004F68AC.
 * run_tests.sh links this test the way the game is linked: the snapshot's ghidra_fallback
 * .../002/func_00217C80.c (a stale copy of the unfixed 004F68AC body) compiled and objcopied as
 * tools/build_decomp.py does (func_00217C80 a weak alias of the local copy), plus the native/compilefix
 * files for both addresses that exist. On the param_2 == 0 path with the 0x4000000 flag set and both
 * delegates present, virtual slot 0 of the objects at +0x800 and +0x804 must get that object as `this`,
 * through either name (BOOT_LOG 147: the stale body calls them with no argument, and the game's delegate
 * invoker 0068ACB0 then jumps to 5.0f). Stubs: 0014E138 (the base update, its result returned),
 * 00520FC0 / 001DDDE8 / 004F5588 / 004F5BD8 / 0026171C are not reached. -m32 only: the build objects of
 * the shipped i386 game. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

int func_004F68AC(int self, int mode, uint32_t a3, float *a4);
int func_00217C80(int self, int mode, uint32_t a3, float *a4);

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
#define W(p) ((uint32_t)(uintptr_t)(p))

/* the literal-pool words of 004F68AC (DAT_004f6ae0..) */
uint32_t DAT_004f6ae0;
int *DAT_004f6ae4, *DAT_004f6af4, *DAT_004f6af8;
float DAT_004f6ae8, DAT_004f6aec, DAT_004f6af0, DAT_004f6afc;

static int n_base, n_other;
static uint32_t base_self, base_mode;
int func_0014E138(int self, int mode) { n_base++; base_self = (uint32_t)self; base_mode = (uint32_t)mode; return 0x5A; }
int func_00520FC0(void) { n_other++; return 0; }
int func_001DDDE8(int a, float *b, int c, float d) { n_other++; return 0; }
void func_004F5588(int self) { n_other++; }
int func_004F5BD8(int self, uint32_t *a, int **b, float *c) { n_other++; return 0; }
int func_0026171C(int a, float *b, uint32_t *c, float *d) { n_other++; return 0; }

/* two delegates: slot 0 of each records the `this` it got */
static uint32_t got[2];
static int n_slot[2];
static void slot_a(uint32_t self) { n_slot[0]++; got[0] = self; }
static void slot_b(uint32_t self) { n_slot[1]++; got[1] = self; }
static uint32_t vt_a[4], vt_b[4];

/* a fresh actor and delegate pair per run (a stack slot left over from the run before cannot hold the
 * pointer this run expects) */
static uint8_t actor[2][0x900], dele[2][2][0x10];
static uint8_t world[0x10], timer[0x60];

static void put(uint8_t *b, int off, uint32_t v) { memcpy(b + off, &v, 4); }

static __attribute__((noinline)) void scrub_stack(void) {
    volatile uint8_t junk[4096];
    for (unsigned i = 0; i < sizeof junk; i++) junk[i] = 0xA5;
}

static void check(int (*fn)(int, int, uint32_t, float *), const char *name, int run) {
    uint8_t *a = actor[run], *d0 = dele[run][0], *d1 = dele[run][1];
    memset(a, 0, sizeof actor[run]);
    memset(world, 0, sizeof world); memset(timer, 0, sizeof timer);
    put(world, 0, W(timer));                   /* *DAT_004f6ae4: a block with a float at +0x20 */
    put(timer, 0x44, 1);                       /* *DAT_004f6af8 + 0x44 != 0: the delegate branch */
    DAT_004f6ae4 = DAT_004f6af8 = (int *)world;
    put(a, 0x59C, 0x4000000);                  /* the delegate branch too */
    a[0x848] = 1;                              /* no height nudge */
    put(a, 0x800, W(d0)); put(d0, 0, W(vt_a));
    put(a, 0x804, W(d1)); put(d1, 0, W(vt_b));
    put(a, 0x888, W(a + 0x884));               /* empty child list (offset 0 at +0x890) */
    n_base = n_other = 0; n_slot[0] = n_slot[1] = 0; got[0] = got[1] = 0;
    scrub_stack();
    int r = fn((int)W(a), 0, 0, 0);
    int f0 = fails;
    CHECK(n_slot[0] == 1 && got[0] == W(d0));
    CHECK(n_slot[1] == 1 && got[1] == W(d1));
    CHECK(n_base == 1 && base_self == W(a) && base_mode == 0);
    CHECK(n_other == 0);
    CHECK(r == 0x5A);
    if (fails != f0)
        printf("  (%s: slot 0 this %#x / %#x, delegates %#x / %#x)\n", name, got[0], got[1], W(d0), W(d1));
}

int main(void) {
    vt_a[0] = W((void *)slot_a);
    vt_b[0] = W((void *)slot_b);
    check(func_004F68AC, "func_004F68AC", 0);
    check(func_00217C80, "func_00217C80", 1);
    if (fails) { printf("thunk_alias_004F68AC: %d failures\n", fails); return 1; }
    printf("thunk_alias_004F68AC: ok\n");
    return 0;
}
