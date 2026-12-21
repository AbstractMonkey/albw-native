/* Arabic recipes' instructions (arabic/archive.c apply_ops): literal bytes, copies from the player's archive and, in the
 * American ROM's recipes, copies from the European recipe's instructions (FROM_EU | offset), with the exact bytes they
 * write, and every out-of-bounds stream refused. Made-up streams, no ROM needed (Codex review F2: check_recipes.py
 * only checks the bounds, and the file-system tests use stand-ins for archive.c). Run from the repository root:
 *   clang native/arabic/test/archive_ops_test.c native/assets/yaz0.c -lz */
#include "../archive.c"
#include <assert.h>
#include <stdio.h>

static uint8_t ops[256];
static uint32_t n_ops;
/* one instruction: len bytes from off; a literal's bytes follow it (strlen, which a damaged stream makes less than len) */
static void op(uint32_t len, uint32_t off, const char *literal) {
    memcpy(ops + n_ops, &len, 4);
    memcpy(ops + n_ops + 4, &off, 4);
    n_ops += 8;
    if (literal) memcpy(ops + n_ops, literal, strlen(literal)), n_ops += (uint32_t)strlen(literal);
}

/* apply ops to src "ABCDEFGH" and pool "0123456789" (NULL = none), into out bytes; 0 = done, with dst written */
static const uint8_t src[] = "ABCDEFGH", pool10[] = "0123456789";
static int run(const uint8_t *pool, uint32_t out, uint8_t *dst) {
    memset(dst, '.', 32);
    return apply_ops(ops, n_ops, src, 8, pool, pool ? 10 : 0, dst, out);
}

int main(void) {
    uint8_t dst[32];

    /* a European recipe: a literal, then a copy from the player's archive */
    n_ops = 0;
    op(3, UINT32_MAX, "xyz");
    op(4, 2, NULL);
    assert(!run(NULL, 7, dst) && !memcmp(dst, "xyzCDEF.", 8));

    /* an American recipe: all three, the pool copy from byte 4 of the European recipe's instructions */
    n_ops = 0;
    op(2, 6, NULL);
    op(3, FROM_EU | 4, NULL);
    op(1, UINT32_MAX, "!");
    op(2, FROM_EU | 8, NULL);   /* the pool's last bytes */
    assert(!run(pool10, 8, dst) && !memcmp(dst, "GH456!89.", 9));

    /* FROM_EU in a European recipe (no pool) */
    n_ops = 0;
    op(1, FROM_EU, NULL);
    assert(run(NULL, 1, dst));
    /* an offset past the pool, and a length past its end */
    n_ops = 0;
    op(1, FROM_EU | 11, NULL);
    assert(run(pool10, 1, dst));
    n_ops = 0;
    op(3, FROM_EU | 8, NULL);
    assert(run(pool10, 3, dst));
    n_ops = 0;
    op(0, FROM_EU | 10, NULL);   /* empty, at the end: allowed */
    op(1, FROM_EU | 9, NULL);
    assert(!run(pool10, 1, dst) && dst[0] == '9');
    /* the player's archive: past its end */
    n_ops = 0;
    op(2, 7, NULL);
    assert(run(NULL, 2, dst));
    /* a literal longer than the stream, a truncated instruction, more output than the archive holds, less */
    n_ops = 0;
    op(5, UINT32_MAX, "ab");
    assert(run(NULL, 5, dst));
    n_ops = 0;
    op(1, 0, NULL);
    n_ops -= 1;
    assert(run(NULL, 1, dst));
    n_ops = 0;
    op(4, 0, NULL);
    assert(run(NULL, 3, dst));
    n_ops = 0;
    op(2, 0, NULL);
    assert(run(NULL, 3, dst));

    puts("archive_ops_test: ok");
    return 0;
}
