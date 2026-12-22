/* Host test of the right-eye pass wrapper (native/sdk/right_eye.c, docs/specs/SPEC-low-end-rendering.md
 * 4.1 and row 1 of section 6). The decompiled pass is a mock that records its arguments and the two mask
 * words as it sees them, and takes the waiting captures as the real one does. Checked: the bits set
 * during the call, both words restored after it, ALBW_RIGHT_EYE=1 and a waiting capture leave the words
 * alone, +0x21c bit 0x20 never set, four arguments passed on, nothing else in the object written.
 *
 *   clang -std=gnu11 -O1 -Wall -Wextra -Werror native/sdk/right_eye.c \
 *         native/sdk/test/right_eye_test.c -o right_eye_test && ./right_eye_test */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#include "../gfx_right_eye.h"

void func_0014C804(uint32_t self, uint32_t a, uint32_t b, uint32_t c);

static int g_fail;
#define CHECK(c) do { if (!(c)) { g_fail++; fprintf(stderr, "right_eye_test:%d: %s: %s\n", __LINE__, g_case, #c); } } while (0)
static const char *g_case = "";

#define OBJ_SIZE 0x400
static uint8_t *g_obj;                       /* below 4 GB: the game's pointers are 32-bit words */
static uint32_t *word(uint32_t off) { return (uint32_t *)(void *)(g_obj + off); }

static int g_on;                             /* ALBW_RIGHT_EYE=1 */
static int g_calls, g_traces, g_trace_full;
static uint32_t g_args[4], g_seen218, g_seen21c;

int albw_gfx_right_eye_enabled(void) { return g_on; }
void albw_gfx_right_eye_trace(uint32_t self, int full) {
    CHECK(self == (uint32_t)(uintptr_t)g_obj);
    CHECK(g_calls == 0);                     /* before the pass takes the captures */
    g_traces++;
    g_trace_full = full;
}

void func_0014C804__decomp(uint32_t self, uint32_t a, uint32_t b, uint32_t c);
void func_0014C804__decomp(uint32_t self, uint32_t a, uint32_t b, uint32_t c) {
    g_calls++;
    g_args[0] = self, g_args[1] = a, g_args[2] = b, g_args[3] = c;
    g_seen218 = *word(0x218);
    g_seen21c = *word(0x21c);
    *word(0x1d0) = 0;                        /* the captures are taken */
}

/* one run with the words w218 / w21c, `count` captures waiting; skip: the scene must be left out */
static void run(const char *name, int on, int32_t count, uint32_t w218, uint32_t w21c, int skip) {
    static uint8_t before[OBJ_SIZE];
    g_case = name;
    g_on = on;
    for (int i = 0; i < OBJ_SIZE; i++) g_obj[i] = (uint8_t)(i * 7 + 3);
    *word(0x1d0) = (uint32_t)count;
    *word(0x218) = w218;
    *word(0x21c) = w21c;
    memcpy(before, g_obj, OBJ_SIZE);
    memset(before + 0x1d0, 0, 4);
    g_calls = g_traces = 0;
    func_0014C804((uint32_t)(uintptr_t)g_obj, 0x89ABCDEFu, 0x12345678u, 0xFFFFFFFEu);
    CHECK(g_calls == 1);
    CHECK(g_args[0] == (uint32_t)(uintptr_t)g_obj);
    CHECK(g_args[1] == 0x89ABCDEFu);
    CHECK(g_args[2] == 0x12345678u);
    CHECK(g_args[3] == 0xFFFFFFFEu);
    CHECK(g_seen218 == (skip ? w218 | 7u : w218));
    CHECK(g_seen21c == (skip ? w21c | 7u : w21c));
    CHECK((g_seen21c & 0x20u) == (w21c & 0x20u));
    CHECK(*word(0x218) == w218);
    CHECK(*word(0x21c) == w21c);
    CHECK(memcmp(before, g_obj, OBJ_SIZE) == 0);
    CHECK(g_traces == 1 && g_trace_full == !skip);
}

int main(void) {
#ifdef MAP_32BIT
    int flags = MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT;
#else
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
#endif
    g_obj = mmap(NULL, 4096, PROT_READ | PROT_WRITE, flags, -1, 0);
    if (g_obj == MAP_FAILED || (uint64_t)(uintptr_t)g_obj > 0xFFFFF000u) {
        fprintf(stderr, "right_eye_test: no memory below 4 GB\n");
        return 1;
    }
    /* the scene is left out; bits the game set stay set, bit 0x20 stays as it was */
    run("skip, no bits", 0, 0, 0, 0, 1);
    run("skip, game bits", 0, 0, 0x80000002u, 0x40000104u, 1);
    run("skip, all skip bits already set", 0, 0, 7, 7, 1);
    run("skip, fader bit set by the game", 0, 0, 0, 0x20, 1);
    run("skip, everything set", 0, 0, 0xFFFFFFFFu, 0xFFFFFFFFu, 1);
    run("skip, all but the fader bit", 0, 0, 0xFFFFFFF8u, 0xFFFFFFD8u, 1);
    run("skip, negative count", 0, -1, 0, 0, 1);
    /* captures waiting: the original */
    run("one capture", 0, 1, 0, 0, 0);
    run("two captures, game bits", 0, 2, 1, 0x22, 0);
    run("largest count", 0, INT32_MAX, 0, 0, 0);
    /* ALBW_RIGHT_EYE=1: the original */
    run("switch on", 1, 0, 0, 0, 0);
    run("switch on, game bits", 1, 0, 4, 0x21, 0);
    run("switch on, capture", 1, 1, 0, 0, 0);
    /* the exemption lasts one tick */
    run("skip again after a capture", 0, 0, 0, 0, 1);
    if (g_fail) {
        fprintf(stderr, "right_eye_test: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("right_eye_test: OK\n");
    return 0;
}
