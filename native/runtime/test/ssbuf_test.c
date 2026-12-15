/* State byte streams (native/runtime/pmem.c, ALBW_SSBUF_BLOCK): bounds checks that a huge length from a
 * damaged or crafted state file cannot get past by wrapping size_t (GitHub #119). Built -m32 and -m64 by
 * tools/run_host_tests.sh with the block extracted into ssbuf_block.inc. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t *p; size_t n, cap, rd; int err; } SsBuf;
#include "ssbuf_block.inc"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static SsBuf buf_of(size_t n, size_t rd) {
    SsBuf b = {0};
    b.p = calloc(n ? n : 1, 1);
    b.n = b.cap = n;
    b.rd = rd;
    return b;
}

int main(void) {
    /* ordinary reads */
    {
        SsBuf b = {0};
        ss_put_u32(&b, 0x11223344u);
        ss_section(&b, 0x41424344u, "hello", 5);
        CHECK(!b.err && b.n == 4 + 8 + 5);
        CHECK(ss_get_u32(&b) == 0x11223344u);
        size_t n = 0;
        const char *s = ss_get_section(&b, 0x41424344u, &n);
        CHECK(s && n == 5 && !memcmp(s, "hello", 5) && !b.err && b.rd == b.n);
        char c = 'x';
        CHECK(ss_get(&b, &c, 1) == -1 && b.err && c == 0);   /* one past the end */
        free(b.p);
    }
    /* ss_get: rd + n wraps to a small value (n = SIZE_MAX - rd + 1 + small) */
    {
        SsBuf b = buf_of(64, 16);
        uint8_t dst[8];
        CHECK(ss_get(&b, NULL, SIZE_MAX - 15) == -1);   /* 16 + (SIZE_MAX - 15) wraps to 0 */
        CHECK(b.err && b.rd == 16);
        (void)dst;
        free(b.p);
    }
    /* ss_peek: the same wrap must return NULL, not a pointer with rd moved backwards */
    {
        SsBuf b = buf_of(64, 16);
        const void *p = ss_peek(&b, SIZE_MAX - 7);   /* 16 + (SIZE_MAX - 7) wraps to 8 */
        CHECK(p == NULL && b.err && b.rd == 16);
        free(b.p);
    }
    /* ss_get_section with a 32-bit length near 4 GiB: on 32-bit size_t the sum used to wrap */
    {
        SsBuf b = {0};
        ss_put_u32(&b, 0x46524c32u);   /* tag */
        ss_put_u32(&b, 0xFFFFFFF8u);   /* length: rd (8) + len wraps on 32-bit */
        ss_put(&b, "abcdefgh", 8);
        size_t n = 0;
        const void *p = ss_get_section(&b, 0x46524c32u, &n);
        CHECK(p == NULL && b.err);
        free(b.p);
    }
    /* exactly the rest still reads */
    {
        SsBuf b = buf_of(64, 16);
        CHECK(ss_peek(&b, 48) != NULL && !b.err && b.rd == 64);
        CHECK(ss_peek(&b, 0) != NULL && !b.err);
        CHECK(ss_peek(&b, 1) == NULL && b.err);
        free(b.p);
    }
    printf("ssbuf_test (%zu-bit): %s (%d failures)\n", sizeof(size_t) * 8, fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
