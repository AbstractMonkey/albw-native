/* Checks for native/compilefix/func_002A52D8.c and func_00109D78.c: each passes its float in the
 * i386 slot the linked callee reads (the matched sources put it where the ARM's s0 sits relative
 * to the core registers, so the callee read 0x3F000000 as a pointer / a vtable address as a
 * float). Expected values from the EU disassembly (002A52B4..002A5320, 00109D78..00109DD0). */
#include <stdio.h>
#include <string.h>
#include "gameplay.h"
#include "lowmem.h"

int func_002A52D8(uint32_t self, int a1);
uint32_t func_00109D78(uint32_t a0, uint32_t a1, uint32_t a2);
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* 002A52D8's callees */
uint32_t data_0070FB60;
static int found = 1, ready = 1, n917, n128;
static uint32_t k_obj, k_key; static int k_arg;
static uint32_t p_player; static float *p_pos; static int p_flag; static float p_power;
static uint32_t s_p; static int s_v;
int func_0034C8F0(uint32_t obj, uint32_t key, uint32_t arg) { k_obj = obj; k_key = key; k_arg = (int)arg; return found; }
int func_002917A4(uint32_t player_w, float *pos, uint8_t flag, float power) {
    n917++; p_player = player_w; p_pos = pos; p_flag = flag; p_power = power; return 0;
}
unsigned func_002A405C(unsigned self) { return (unsigned)ready; }
void func_00662128(char *sm, uint32_t v) { n128++; s_p = gp_u32(sm); s_v = (int)v; }   /* linked types */

/* 00109D78's callees */
char ro_006D68A0[4];
static uint32_t c4_arg; static uint32_t c8_obj; static float c8_f; static int n864;
uint32_t func_0010C4E4(uint32_t *p) { c4_arg = gp_u32(p); return gp_u32(p); }
uint32_t *func_0010C864(uint32_t *p, float f) { n864++; c8_obj = gp_u32(p); c8_f = f; return p; }

int main(void) {
    char *self = lowalloc(0x1000), *obj = lowalloc(0x40);
    uint32_t s = gp_u32(self);
    FLD(self, 0x43C, uint32_t) = gp_u32(obj); FLD(self, 0xBF4, uint32_t) = 0xBF4BF4;
    data_0070FB60 = 0x00ABCD00;

    found = 0;
    CHECK(func_002A52D8(s, 7) == 0 && n917 == 0 && k_obj == gp_u32(obj) && k_key == 0xBF4BF4 && k_arg == 7);
    found = 1; ready = 1;
    CHECK(func_002A52D8(s, 9) == 1 && n917 == 1);
    CHECK(p_player == 0x00ABCD00 && p_pos == (float *)(obj + 0x14) && p_flag == 0 && p_power == 0.5f);
    CHECK(FLD(self, 0xB98, uint8_t) == 1 && FLD(self, 0xB91, uint8_t) == 0 && n128 == 1);
    CHECK(s_p == s + 0x9E0 && s_v == 4);
    ready = 0; FLD(self, 0xB98, uint8_t) = 0;
    CHECK(func_002A52D8(s, 9) == 1 && n917 == 2 && n128 == 1 && FLD(self, 0xB98, uint8_t) == 0);

    char *t = lowalloc(0x60);
    uint32_t r = func_00109D78(gp_u32(t), 0x11, 0x22);
    CHECK(r == gp_u32(t) && c4_arg == gp_u32(t) && n864 == 1);
    CHECK(c8_obj == gp_u32(t) + 0x28 && c8_f == 1.0f);                 /* s0 = 0x3F800000 */
    CHECK(FLD(t, 0x00, uint32_t) == gp_u32(ro_006D68A0));
    CHECK(FLD(t, 0x14, uint32_t) == 0x11 && FLD(t, 0x18, uint32_t) == 0x22);
    CHECK(FLD(t, 0x1C, float) == 0.0f && FLD(t, 0x20, uint32_t) == 0x3E97C37Du && FLD(t, 0x24, uint32_t) == 0x3E97C37Du);
    CHECK(FLD(t, 0x40, float) == 0.0f && FLD(t, 0x44, float) == 0.0f && FLD(t, 0x48, uint8_t) == 1);

    printf("argorder_test: %s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
