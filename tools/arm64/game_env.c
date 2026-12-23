/* getenv() for the game-layout sources (tools/arm64/compile.py GAME_SHIMS compiles their getenv calls
 * as albw_game_getenv). They keep a pointer in 32 bits; the environment's strings sit on the process
 * stack or in the C library's heap, above 4 GiB. This returns a copy of the value in the program's own
 * data, which is below 2 GiB (runtime/arm64_layout.h), or NULL when the variable is not set.
 *
 * The copies are found by their text, not by the variable's name, and never change or move: a pointer
 * stays good for the life of the process, and a variable set again gives its new value. The pool is
 * saved in save states like the game's own data (tools/gen_ssmap.py): a pointer the saved game kept
 * still finds its text, and the next call still answers from the running process's environment.
 *
 * A value that does not fit is reported and counts as not set, never cut short. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef GAME_ENV_POOL
#define GAME_ENV_POOL 16384   /* every debug switch at once, at env.txt's 1 KiB line limit */
#endif
static char g_pool[GAME_ENV_POOL];   /* NUL-terminated values, one after the other */
static size_t g_used;
static int g_reported;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;   /* game threads run in parallel */

char *albw_game_getenv(const char *name) {
    char *found = NULL;
    int report = 0;
    pthread_mutex_lock(&g_lock);
    const char *value = getenv(name);
    if (value) {
        size_t size = strlen(value) + 1;
        for (size_t at = 0; at < g_used && !found; at += strlen(g_pool + at) + 1)
            if (!strcmp(g_pool + at, value)) found = g_pool + at;
        if (!found && size <= sizeof g_pool - g_used) {
            found = memcpy(g_pool + g_used, value, size);
            g_used += size;
        }
        if (!found && !g_reported) report = g_reported = 1;   /* (some switches are read every frame) */
    }
    pthread_mutex_unlock(&g_lock);
    if (report)
        fprintf(stderr, "ARM64: %s: no room for its value (%d bytes for all of them), taken as not set\n",
                name, GAME_ENV_POOL);
    return found;
}
