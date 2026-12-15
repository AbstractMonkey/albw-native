/* light_ss_check (native/sdk/light.c, GitHub #119): the LSID section check savestate.c runs before the game
 * state is replaced. Built -m32 and -m64 by tools/run_host_tests.sh from light.c's ALBW_LIGHT_SIDE and
 * ALBW_LIGHT_SSCHECK blocks (light_ss_block.inc), without the rest of light.c. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "light_ss_block.inc"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main(void) {
    uint8_t b[8 + 4 * sizeof(Side)];
    memset(b, 0, sizeof b);
    uint32_t c = 0;
    memcpy(b, "LSD1", 4); memcpy(b + 4, &c, 4);
    CHECK(light_ss_check(b, 8) == 0);
    CHECK(light_ss_check(b, 9) == -1 && light_ss_check(b, 7) == -1 && light_ss_check(NULL, 0) == -1);
    c = 4;
    memcpy(b + 4, &c, 4);
    CHECK(light_ss_check(b, sizeof b) == 0);
    CHECK(light_ss_check(b, sizeof b - 1) == -1);
    /* c * sizeof(Side) == 2^32 + m wraps to m on 32-bit: a check written as n == 8 + c * size took it for a
       section of m bytes */
    int tried = 0;
    for (uint64_t m = 0; m <= 4 * sizeof(Side); m++) {
        if (((1ull << 32) + m) % sizeof(Side)) continue;
        c = (uint32_t)(((1ull << 32) + m) / sizeof(Side));
        memcpy(b + 4, &c, 4);
        CHECK(light_ss_check(b, 8 + (size_t)m) == -1);
        tried++;
    }
    CHECK(tried > 0);
    memcpy(b, "LSD2", 4); c = 0; memcpy(b + 4, &c, 4);
    CHECK(light_ss_check(b, 8) == -1);
    printf("light_ss_check_test (%zu-bit): %s (%d failures)\n", sizeof(void *) * 8, fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
