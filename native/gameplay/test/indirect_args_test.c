/* Checks for the dropped third argument of the animation virtual (vtable +0xAC, BOOT_LOG 228):
 * - native/compilefix/func_003103B4.c (Mother Maiamai absorb / spit-out enter, EU 00310390) passes
 *   (this, 5, 0), (this, 6, 0) and (this, 4, 0): r2 = 0 on all three ARM calls (EU 3103C0, 3104C4);
 * - native/robust/robust_npc_walk.h (51 NPC walk-enter functions, EU 006257DC shape) passes
 *   (this, anim, -1) on both the anim >= 4 and the default anim-3 path (EU 625808 mvnge /
 *   625818 mvn), then Random::getU32(*data_007124F0 + 0x660) -> u16 timer 150 + (r * 150 >> 32) at
 *   +0x848, Actor::setPath(this, 0, 0, [+0x857] == 3, 0, [+0x3E8], this + 0x3D0, speed) with speed
 *   [+0x8B8] when (u8)[+0x852] == (s8)[+0x85C], else [+0x8B4], and tail-calls vtable +0x98.
 * Stubs carry the linked definitions' types (native/runtime/cxxabi.c 00100174, Ghidra 00290208 /
 * 005137BC / 0051434C, native/framework 00150A84, native/core sead::Random 00111A64, native/hot
 * 004BFF60). The pool words (DAT_003105xx) are 4-byte words as in gamedata.s. On -m64 the decomp
 * sources are built from tools/ptr32.py --native output, as tools/link64.sh builds them
 * (native/gameplay/test/run_tests.sh), and the vtable / actor words next to the ones the code reads
 * hold non-zero sentinels, so an 8-byte read of a 4-byte game word gives a wrong pointer.
 * A dropped third argument reads whatever the caller left behind: poison() fills the stack below
 * the caller and returns a non-zero rdx (struct in rax:rdx on x86-64) right before every call, so
 * the stale value is never the expected 0 / -1 on either width. */
#include <stdio.h>
#include <string.h>
#include "gameplay.h"
#include "lowmem.h"

uint32_t func_003103B4(int *param_1);
uint32_t func_00625804(char *self);
uint32_t func_0060BC9C(char *self);
uint32_t func_0063A680(char *self);
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
#define W(p) ((uint32_t)(uintptr_t)(p))
#define SENT 0xC1C1C1C1u   /* a word next to one the code reads: never a valid pointer */
#define POISON 0x5EEDF00Du

struct poison2 { uint64_t a, b; };
static __attribute__((noinline)) struct poison2 poison(void) {
    volatile uint32_t pad[1024];
    for (int i = 0; i < 1024; i++) pad[i] = POISON;
    struct poison2 r = { pad[0], ((uint64_t)pad[1] << 32) | pad[2] };
    return r;
}

/* the vtable +0xAC receivers, each with its caller's function type (003103B4: albw_anim_fn, the
 * walk template: albw_npc_anim_fn), and the +0x98 tail target */
static int n_anim; static uint32_t a_self; static int32_t a_anim, a_arg;
static void anim_record(uint32_t self, int32_t anim, int32_t arg) { n_anim++; a_self = self; a_anim = anim; a_arg = arg; }
static void anim_stub_shop(int *self, int32_t anim, int32_t arg) { anim_record(W(self), anim, arg); }
static void anim_stub_npc(char *self, int32_t anim, int32_t arg) { anim_record(W(self), anim, arg); }
static int n_step; static uint32_t s_self;
static uint32_t step_stub(char *self) { n_step++; s_self = W(self); return 0x5A5A0098u; }

/* 003103B4's pool words (4 bytes each, as gamedata.s) and callees */
uint32_t DAT_003105b0, DAT_003105b4, DAT_003105b8, DAT_003105bc, DAT_003105c0, DAT_003105c4;
char s_SE_ShopManKinSta_VACUUM_003105e8[] = "SE_ShopManKinSta_VACUUM";
char s_SE_ShopManKinSta_VACUUM_PLAYER_003105c8[] = "SE_ShopManKinSta_VACUUM_PLAYER";
static int n_guard, n_208, n_se; static uint32_t guard_arg, v_208; static uint32_t se_self, se_vt, se_str; static int se_arg;
#define MAXA 8
static uint32_t got_514[MAXA], got_513[MAXA]; static int n_514, n_513;
int func_00100174(uint32_t *guard) { n_guard++; guard_arg = W(guard); *guard = 1; return 1; }   /* __cxa_guard_acquire */
uint32_t func_00290208(int a) { n_208++; v_208 = (uint32_t)a; return 0; }
uint32_t func_005137BC(int a) { if (n_513 < MAXA) got_513[n_513] = (uint32_t)a; n_513++; return 0; }
uint32_t func_0051434C(int a) { if (n_514 < MAXA) got_514[n_514] = (uint32_t)a; n_514++; return 0; }
int func_00150A84(int *self, int *name, int arg) {
    n_se++; se_self = W(self); se_vt = (uint32_t)name[0]; se_str = (uint32_t)name[1]; se_arg = arg;
    return 0x150A84;
}
/* the actors' vtable[0] type test (actor, DAT_003105c4): accepts when the actor's word +8 is set */
static int n_type; static uint32_t type_ti;
static uint32_t type_stub(char *actor, uint32_t ti) { n_type++; type_ti = ti; return FLD(actor, 8, uint32_t); }

/* the walk-enter callees */
uint32_t data_007124F0[1];
static uint32_t rnd_arg, rnd_val;
uint32_t func_00111A64(void *random) { rnd_arg = W(random); return rnd_val; }
static int n_path; static uint32_t p_self, p_a, p_b, p_c, p_d, p_e, p_p; static float p_f;
int func_004BFF60(uint32_t self_w, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t p, float f) {
    n_path++; p_self = self_w; p_a = a; p_b = b; p_c = c; p_d = d; p_e = e; p_p = p; p_f = f; return 0;
}

static uint32_t tested;   /* the guarded static (*DAT_003105c4) */

static void shop(char *o, uint8_t absorb, int32_t kind, int32_t want_anim, const char *want_se) {
    FLD(o, 0xAE8, uint8_t) = absorb; FLD(o, 0xAD8, int32_t) = kind; FLD(o, 0xAC4, uint32_t) = 0x77;
    int na = n_anim, ns = n_se;
    a_arg = 0x1234;
    poison();
    uint32_t r = func_003103B4((int *)o);
    CHECK(r == 0x150A84);
    CHECK(n_anim == na + 1 && a_self == W(o) && a_anim == want_anim && a_arg == 0);
    CHECK(n_se == ns + 1 && se_self == W(o) && se_vt == 0x006F5988u && se_str == W(want_se) && se_arg == 0);
    CHECK(FLD(o, 0xAC4, uint32_t) == (absorb ? 0u : 0x77u));
}

static void walk(uint32_t (*fn)(char *), char *o, uint8_t k857, int8_t s85c, uint8_t u852, int32_t want_anim,
                 float want_speed, uint32_t want_c) {
    FLD(o, 0x857, uint8_t) = k857; FLD(o, 0x85C, int8_t) = s85c; FLD(o, 0x852, uint8_t) = u852;
    int na = n_anim, np = n_path, nst = n_step;
    a_arg = 0x1234;
    poison();
    uint32_t r = fn(o);
    CHECK(r == 0x5A5A0098u);
    CHECK(n_anim == na + 1 && a_self == W(o) && a_anim == want_anim && a_arg == -1);
    CHECK(rnd_arg == data_007124F0[0] + 0x660);
    CHECK(FLD(o, 0x848, uint16_t) == (uint16_t)(150 + (uint32_t)(((uint64_t)rnd_val * 150) >> 32)));
    CHECK(n_path == np + 1 && p_self == W(o) && p_a == 0 && p_b == 0 && p_c == want_c && p_d == 0);
    CHECK(p_e == 0xE3E8E3E8u && p_p == W(o) + 0x3D0 && p_f == want_speed);
    CHECK(n_step == nst + 1 && s_self == W(o));
}

int main(void) {
    char *vt = lowalloc(0x100), *npc_vt = lowalloc(0x100);
    for (int off = 0; off < 0x100; off += 4) FLD(vt, off, uint32_t) = FLD(npc_vt, off, uint32_t) = SENT;
    FLD(vt, 0xAC, uint32_t) = W(anim_stub_shop);
    FLD(npc_vt, 0xAC, uint32_t) = W(anim_stub_npc);
    FLD(npc_vt, 0x98, uint32_t) = W(step_stub);

    /* Mother Maiamai: the actor list [*DAT_003105b0 + 0x3DBC0, + 0x3DBC8) holds an accepted actor,
     * a null entry, a rejected actor and a second accepted actor */
    char *o = lowalloc(0x1000), *mgr = lowalloc(0x3DC00), *list = lowalloc(0x20), *avt = lowalloc(0x10);
    FLD(o, 0, uint32_t) = W(vt); FLD(o, 4, uint32_t) = SENT;
    FLD(avt, 0, uint32_t) = W(type_stub); FLD(avt, 4, uint32_t) = SENT; FLD(avt, 8, uint32_t) = SENT;
    char *act[3];
    for (int i = 0; i < 3; i++) {
        act[i] = lowalloc(0x20);
        FLD(act[i], 0, uint32_t) = W(avt); FLD(act[i], 4, uint32_t) = SENT; FLD(act[i], 8, uint32_t) = i != 1;
    }
    FLD(list, 0, uint32_t) = W(act[0]); FLD(list, 4, uint32_t) = 0; FLD(list, 8, uint32_t) = W(act[1]);
    FLD(list, 12, uint32_t) = W(act[2]); FLD(list, 16, uint32_t) = SENT;
    FLD(mgr, 0x3DBC0, uint32_t) = W(list); FLD(mgr, 0x3DBC4, uint32_t) = SENT; FLD(mgr, 0x3DBC8, uint32_t) = W(list) + 16;
    static uint32_t mgr_word, sm_word = 0x0070FB60, guard;
    mgr_word = W(mgr);
    DAT_003105b0 = W(&mgr_word); DAT_003105b4 = W(&guard); DAT_003105b8 = 0x006F5988; DAT_003105bc = 0x006F6314;
    DAT_003105c0 = W(&sm_word); DAT_003105c4 = W(&tested);

    guard = 0;                                                       /* first use: the guarded init runs */
    shop(o, 1, 0, 5, s_SE_ShopManKinSta_VACUUM_PLAYER_003105c8);     /* absorb */
    CHECK(n_208 == 1 && v_208 == 0x0070FB60);
    CHECK(n_guard == 1 && guard_arg == W(&guard) && guard == 1 && tested == 0x006F6314u);
    CHECK(n_type == 3 && type_ti == W(&tested));                     /* the null entry is not tested */
    CHECK(n_514 == 2 && got_514[0] == W(act[0]) && got_514[1] == W(act[2]) && n_513 == 0);

    tested = 0x77777777u;                                            /* guard set: no second init */
    shop(o, 0, 2, 6, s_SE_ShopManKinSta_VACUUM_003105e8);            /* spit out, [+0xAD8] == 2 */
    CHECK(n_guard == 1 && tested == 0x77777777u);
    CHECK(n_513 == 2 && got_513[0] == W(act[0]) && got_513[1] == W(act[2]) && n_514 == 2);
    shop(o, 0, 1, 4, s_SE_ShopManKinSta_VACUUM_003105e8);            /* spit out, the item-upgrade path */
    CHECK(n_513 == 4 && got_513[2] == W(act[0]) && got_513[3] == W(act[2]));
    CHECK(n_208 == 1 && n_type == 9);

    FLD(mgr, 0x3DBC8, uint32_t) = W(list);                           /* empty list */
    shop(o, 0, 1, 4, s_SE_ShopManKinSta_VACUUM_003105e8);
    CHECK(n_type == 9 && n_513 == 4);

    /* NPC walk-enter template */
    char *n = lowalloc(0x1000), *single = lowalloc(0x1000);
    FLD(n, 0, uint32_t) = W(npc_vt); FLD(n, 4, uint32_t) = SENT;
    data_007124F0[0] = W(single);
    FLD(n, 0x3E8, uint32_t) = 0xE3E8E3E8u; FLD(n, 0x8B4, float) = 1.25f; FLD(n, 0x8B8, float) = 2.5f;
    rnd_val = 0x80000000u;                                          /* timer 150 + 75 */
    walk(func_00625804, n, 2, 5, 5, 5, 2.5f, 0);                    /* anim >= 4 path, (u8)852 == (s8)85C */
    walk(func_00625804, n, 2, 4, 9, 4, 1.25f, 0);
    walk(func_00625804, n, 2, 3, 3, 3, 2.5f, 0);                    /* anim < 4 -> 3 */
    rnd_val = 0xFFFFFFFFu;                                          /* timer 150 + 149 */
    walk(func_00625804, n, 3, 6, 6, 3, 2.5f, 1);                    /* [+0x857] == 3: default anim, flag */
    walk(func_00625804, n, 2, -1, 0xFF, 3, 1.25f, 0);               /* s8 -1 < 4; 255 != -1 */
    rnd_val = 0;
    walk(func_0060BC9C, n, 2, 7, 1, 7, 1.25f, 0);                   /* first and last template members */
    walk(func_0063A680, n, 1, 7, 7, 3, 2.5f, 0);

    printf("indirect_args_test: %s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
