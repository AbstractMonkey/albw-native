/* Checks for native/compilefix/func_00339B54.c (actor "Notice" effect delegate): the effect start
 * 004A1B9C is the Ghidra one (result pointer as an ordinary first argument, plain return), so the
 * caller must pass &result itself and read the 8-byte handle back from it. Expected values derived
 * by hand from the EU 00339B30 disassembly. */
#include <stdio.h>
#include <string.h>
#include "gameplay.h"
#include "lowmem.h"

uint32_t func_00339B54(uint32_t actor, uint32_t state);
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static int nstart, nkill; static int start_anim, kill_effect; static char start_name[16];
/* the Ghidra 004A1B9C: uint32_t f(int *result, int anim, uint32_t *name) writes two words through result */
uint32_t func_004A1B9C(int *result, int anim, uint32_t *name) {
    nstart++; start_anim = anim; strncpy(start_name, (const char *)name, sizeof start_name - 1);
    result[0] = 0x00ABCDE0; result[1] = 0x77;
    return 0x5151u;
}
void *func_00110848(int effect) { nkill++; kill_effect = effect; return (void *)(uintptr_t)(uint32_t)effect; }

int main(void) {
    char *actor = lowalloc(0xA00), *anim = lowalloc(0x10), *old = lowalloc(0x40);
    uint32_t a = gp_u32(actor);

    /* state != 0: nothing */
    FLD(actor, 0x98C, uint32_t) = 0x1111; FLD(actor, 0x990, uint32_t) = 0x2222;
    CHECK(func_00339B54(a, 3) == 1 && nstart == 0 && FLD(actor, 0x98C, uint32_t) == 0x1111);

    /* no animation object: the handle is cleared */
    CHECK(func_00339B54(a, 0) == 1 && nstart == 0 && nkill == 0);
    CHECK(FLD(actor, 0x98C, uint32_t) == 0 && FLD(actor, 0x990, uint32_t) == 0);

    /* start with no previous effect: the handle comes back through the result pointer */
    FLD(actor, 0x344, uint32_t) = gp_u32(anim);
    for (int i = 0; i < 3; i++) {   /* repeated: a stack imbalance per call would show up here */
        nstart = 0;
        CHECK(func_00339B54(a, 0) == 1 && nstart == 1 && nkill == 0);
        CHECK(start_anim == (int)gp_u32(anim) && strcmp(start_name, "Notice") == 0);
        CHECK(FLD(actor, 0x98C, uint32_t) == 0x00ABCDE0 && FLD(actor, 0x990, uint32_t) == 0x77);
        FLD(actor, 0x98C, uint32_t) = 0;
    }

    /* previous effect still the one we started (generation match): killed first */
    FLD(actor, 0x98C, uint32_t) = gp_u32(old); FLD(actor, 0x990, uint32_t) = 9; FLD(old, 0x1C, uint32_t) = 9;
    func_00339B54(a, 0);
    CHECK(nkill == 1 && kill_effect == (int)gp_u32(old) && FLD(actor, 0x98C, uint32_t) == 0x00ABCDE0);
    /* generation changed (effect slot reused): not killed */
    FLD(actor, 0x98C, uint32_t) = gp_u32(old); FLD(actor, 0x990, uint32_t) = 8;
    func_00339B54(a, 0);
    CHECK(nkill == 1 && FLD(actor, 0x990, uint32_t) == 0x77);

    printf("notice_test: %s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
