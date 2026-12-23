/* Runs what a game-layout source does with getenv (tools/tests/arm64_tools_test.py GameGetenv: the game
 * half is lowered by the layout bridge) against tools/arm64/game_env.c. The environment's strings are on
 * the process stack, above 4 GiB: a pointer cut to 32 bits reads other memory. */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int game_flag(void);
int game_margin(void);
int game_player(void);
int game_unset(void);
char *albw_game_getenv(const char *name);

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "game_env_test: line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static void *reader(void *out) {
    for (int i = 0; i < 2000; i++) {
        char *p = albw_game_getenv("TEST_SHARED");
        if (!p || strcmp(p, "shared value")) return NULL;
        *(char **)out = p;
    }
    return out;
}

int main(void) {
    char *fs = getenv("ALBW_FS_LOG");   /* set by the test, before the process starts */
    CHECK(fs && (uintptr_t)fs > UINT32_MAX);   /* else this proves nothing */
    CHECK(game_flag() == 1);
    CHECK(game_margin() == 37);
    CHECK(game_player() == 1);
    CHECK(game_unset() == 1);

    char *first = albw_game_getenv("ALBW_CULL_MARGIN");
    CHECK(first && (uintptr_t)first < 0x80000000u);
    CHECK(first == albw_game_getenv("ALBW_CULL_MARGIN"));
    setenv("ALBW_CULL_MARGIN", "5", 1);
    CHECK(game_margin() == 5);                  /* set again: the new value */
    CHECK(!strcmp(first, "37"));                /* and the old copy as it was */
    unsetenv("ALBW_CULL_MARGIN");
    CHECK(game_margin() == 15);                 /* not set any more: the game's default */
    setenv("ALBW_CULL_MARGIN", "", 1);
    CHECK((first = albw_game_getenv("ALBW_CULL_MARGIN")) && !*first);   /* empty is set */

    setenv("TEST_SHARED", "shared value", 1);
    pthread_t t[8];
    char *got[8] = {0};
    for (int i = 0; i < 8; i++) CHECK(!pthread_create(&t[i], NULL, reader, &got[i]));
    for (int i = 0; i < 8; i++) { void *ok; pthread_join(t[i], &ok); CHECK(ok && got[i] == got[0]); }

    /* the pool (GAME_ENV_POOL, 256 bytes here): a long value whole, one that does not fit: not set */
    char value[257];
    memset(value, 'x', 256);
    value[256] = 0;
    setenv("TEST_LONG", value, 1);
    CHECK(!albw_game_getenv("TEST_LONG"));      /* reported on stderr, not cut short */
    setenv("TEST_LONG", value + 156, 1);
    char *whole = albw_game_getenv("TEST_LONG");
    CHECK(whole && strlen(whole) == 100);
    if (!failures) puts("game_env_test ok");
    return failures != 0;
}
