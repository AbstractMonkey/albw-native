/* Checks for native/compilefix/func_00383DF8.c: the selector (ARM r1 at entry) reaches 003838A8
 * (the matched source passed an uninitialised `in_r1` instead), and the call sequence follows the
 * EU 00383DD4 disassembly: 003838A8, 002C11E8 -> 0016898C(+0x1C), 002C11E8 -> 0016898C(+0x20),
 * 00169A80(+0x1C), 00168E9C(+0x1C, [+0x14], 0), 00169A80(+0x20), 00168E9C(+0x20, [+0x14], 0).
 * The stubs have the linked definitions' types (Ghidra 003838A8; native/robust 002C11E8 and
 * 00168E9C; native/hot 0016898C and 00169A80): int / uint32_t word results, not pointers. */
#include <stdio.h>
#include <string.h>
#include "gameplay.h"
#include "lowmem.h"

void func_00383DF8(int param_1, unsigned int param_2);
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static char log_[512];
static void logf_(const char *s, uint32_t a, uint32_t b, uint32_t c) {
    char t[64]; snprintf(t, sizeof t, "%s(%x,%x,%x) ", s, a, b, c); strncat(log_, t, sizeof log_ - strlen(log_) - 1);
}
#define SELRES 0x5E1u            /* 003838A8's integer result (r0) */
static char *seen_buf[2]; static int nconv;
int func_003838A8(int self, int sel) { logf_("A8", (uint32_t)self, (uint32_t)sel, 0); return (int)SELRES; }
uint32_t func_002C11E8(char *self, uint32_t first, uint32_t v54, uint8_t v58) {
    logf_("E8", first, v54, v58); if (nconv < 2) seen_buf[nconv] = self; nconv++;
    return (uint32_t)(uintptr_t)self;                       /* returns this (r0) */
}
int func_0016898C(uint32_t self_w, uint32_t req_w) {
    logf_("8C", self_w, req_w == (uint32_t)(uintptr_t)seen_buf[nconv - 1], 0); return 0;
}
int func_00169A80(uint32_t self_w, uint32_t u1, uint32_t u2, uint32_t u3) { logf_("80", self_w, 0, 0); return 0; }
void func_00168E9C(char *self, char *model, int force) { logf_("9C", gp_u32(self), gp_u32(model), (uint32_t)force); }

int main(void) {
    char *self = lowalloc(0x40);
    FLD(self, 0x14, uint32_t) = 0x1400; FLD(self, 0x1C, uint32_t) = 0x1C00; FLD(self, 0x20, uint32_t) = 0x2000;
    char want[512];
    for (unsigned sel = 0; sel <= 0x18; sel += 0x18) {
        log_[0] = 0; nconv = 0;
        func_00383DF8((int)gp_u32(self), sel);
        snprintf(want, sizeof want, "A8(%x,%x,0) E8(5e1,1,0) 8C(1c00,1,0) E8(5e1,1,0) 8C(2000,1,0) 80(1c00,0,0) "
                 "9C(1c00,1400,0) 80(2000,0,0) 9C(2000,1400,0) ", gp_u32(self), sel);
        CHECK(strcmp(log_, want) == 0);
        if (strcmp(log_, want)) printf("  got  %s\n  want %s\n", log_, want);
        CHECK(nconv == 2 && seen_buf[0] == seen_buf[1]);   /* one frame buffer, reused */
    }
    printf("selector383_test: %s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
