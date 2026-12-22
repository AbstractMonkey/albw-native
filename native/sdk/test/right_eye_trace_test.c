/* Host test of the right-eye pass trace (ALBW_RIGHT_EYE_TRACE=1: albw_gfx_right_eye_trace, the block
 * between ALBW_RIGHT_EYE_BLOCK_BEGIN and _END in native/sdk/gfx.c; docs/specs/SPEC-low-end-rendering.md
 * 4.1). The trace reads the game's own queue of capture requests, so it must check it first: with an odd
 * base, capacity, first or count it logs the values and follows none of them. The object ends at a page
 * that cannot be read, and signed overflow traps, so a wrong step is a signal, reported here by case.
 * Also checked: the text of the log line (+0x210 included), what is counted, that nothing in the object is
 * written, and that the trace is silent without the switch.
 *
 *   sed -n '/ALBW_RIGHT_EYE_BLOCK_BEGIN/,/ALBW_RIGHT_EYE_BLOCK_END/p' native/sdk/gfx.c > /tmp/right_eye_block.inc
 *   clang -std=gnu11 -O1 -Wall -Wextra -Werror -fsanitize=signed-integer-overflow \
 *         -fsanitize-trap=signed-integer-overflow -I/tmp native/sdk/test/right_eye_trace_test.c \
 *         -o right_eye_trace_test && ./right_eye_trace_test */
#define _GNU_SOURCE
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../gfx_right_eye.h"

static char g_log[512];                      /* every line logged since the last clear */
static void gfx_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void gfx_log(const char *fmt, ...) {
    size_t n = strlen(g_log);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_log + n, sizeof g_log - n, fmt, ap);
    va_end(ap);
    n = strlen(g_log);
    snprintf(g_log + n, sizeof g_log - n, "\n");
}

#include "right_eye_block.inc"

#define OBJ_SIZE 0x220u                      /* up to the last word the pass tests, +0x21c */
#define ENTRIES  0x1d4u                      /* the constructor (0014CEE4): three 0x14-byte entries inside the object */
static int g_fail;
static uint8_t *g_obj, *g_guard;             /* below 4 GB: the game's pointers are 32-bit words */
static uint32_t g_self;
static sigjmp_buf g_jmp;

static void on_signal(int sig) { siglongjmp(g_jmp, sig); }
static void put(uint32_t off, uint32_t v) { memcpy(g_obj + off, &v, 4); }

/* one run of the trace; want: the whole text it must log */
static void run(const char *name, uint32_t base, int32_t cap, int32_t first, int32_t count, int off210, int unmodified,
                const char *want) {
    static uint8_t before[OBJ_SIZE];
    memset(g_obj, 0xEE, OBJ_SIZE);
    for (uint32_t i = 0; i < 3; i++) {       /* entry i: stage i + 1, eye i + 4, so that the order shows */
        g_obj[ENTRIES + i * 0x14 + 0xc] = (uint8_t)(i + 1);
        g_obj[ENTRIES + i * 0x14 + 0xd] = (uint8_t)(i + 4);
    }
    put(0x1c4, base);
    put(0x1c8, (uint32_t)cap);
    put(0x1cc, (uint32_t)first);
    put(0x1d0, (uint32_t)count);
    g_obj[0x210] = (uint8_t)off210;
    memcpy(before, g_obj, OBJ_SIZE);
    g_log[0] = 0;
    int sig = sigsetjmp(g_jmp, 1);
    if (sig == 0) {
        albw_gfx_right_eye_trace(g_self, unmodified);
    } else {
        g_fail++;
        fprintf(stderr, "right_eye_trace_test: %s: signal %d (%s)\n", name, sig, strsignal(sig));
        return;
    }
    if (strcmp(g_log, want) != 0) {
        g_fail++;
        fprintf(stderr, "right_eye_trace_test: %s:\n  logged: %s\n  wanted: %s\n", name, g_log, want);
    }
    if (memcmp(before, g_obj, OBJ_SIZE) != 0) {
        g_fail++;
        fprintf(stderr, "right_eye_trace_test: %s: the object was written\n", name);
    }
}

static const char *odd(int run_no, int unmodified, int total, uint32_t base, int32_t cap, int32_t first, int32_t count) {
    static char s[256];
    snprintf(s, sizeof s, "right-eye: run %d unmodified=%d (%d so far) +0x210=0, odd capture queue, not read: "
             "entries=%#x (expected %#x) capacity=%d first=%d count=%d\n",
             run_no, unmodified, total, base, g_self + ENTRIES, cap, first, count);
    return s;
}

int main(void) {
#ifdef MAP_32BIT
    int flags = MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT;
#else
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
#endif
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    uint8_t *m = mmap(NULL, page * 2, PROT_READ | PROT_WRITE, flags, -1, 0);
    if (m == MAP_FAILED || (uint64_t)(uintptr_t)m > 0xFFFFFFFFu - page * 2 || mprotect(m + page, page, PROT_NONE) != 0) {
        fprintf(stderr, "right_eye_trace_test: no memory below 4 GB\n");
        return 1;
    }
    g_guard = m + page;
    g_obj = g_guard - OBJ_SIZE;
    g_self = (uint32_t)(uintptr_t)g_obj;
    const uint32_t E = g_self + ENTRIES, guard = (uint32_t)(uintptr_t)g_guard;
    const int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGTRAP};
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    for (size_t i = 0; i < sizeof sigs / sizeof sigs[0]; i++) sigaction(sigs[i], &sa, NULL);
    alarm(30);                               /* a walk over a huge count ends the test, not hangs it */

    /* without the switch: silent, whatever the queue holds. The switch is read once, so in a child */
    unsetenv("ALBW_RIGHT_EYE");
    unsetenv("ALBW_RIGHT_EYE_TRACE");
    fflush(NULL);
    pid_t pid = fork();
    if (pid == 0) {
        run("trace off", E, 3, 0, 2, 0, 1, "");
        run("trace off, odd queue", guard, 3, 0, 2, 0, 1, "");
        _exit(g_fail != 0);
    }
    int st = 1;
    if (pid < 0 || waitpid(pid, &st, 0) != pid || st != 0) g_fail++;

    setenv("ALBW_RIGHT_EYE_TRACE", "1", 1);
    run("first run, nothing waiting", E, 3, 0, 0, 0, 0, "right-eye: trace on, ALBW_RIGHT_EYE=0\n");
    /* a good queue */
    run("one capture", E, 3, 0, 1, 0, 1,
        "right-eye: run 2 unmodified=1 (1 so far) +0x210=0, captures waiting: stage=1 eye=4\n");
    run("two captures, the pass draws no scene", E, 3, 0, 2, 1, 1,
        "right-eye: run 3 unmodified=1 (2 so far) +0x210=1, captures waiting: stage=1 eye=4 stage=2 eye=5\n");
    run("nothing waiting, +0x210 set", E, 3, 0, 0, 1, 0, "");
    run("full queue, round the end", E, 3, 2, 3, 255, 1,
        "right-eye: run 5 unmodified=1 (3 so far) +0x210=255, captures waiting: stage=3 eye=6 stage=1 eye=4 stage=2 eye=5\n");
    /* odd queues: logged, not followed */
    run("base outside the object", guard, 3, 0, 1, 0, 1, odd(6, 1, 4, guard, 3, 0, 1));
    run("base 0", 0, 3, 0, 1, 0, 1, odd(7, 1, 5, 0, 3, 0, 1));
    run("base one byte off", E + 1, 3, 0, 1, 0, 1, odd(8, 1, 6, E + 1, 3, 0, 1));
    run("capacity 0", E, 0, 0, 1, 0, 1, odd(9, 1, 7, E, 0, 0, 1));
    run("capacity -1", E, -1, 0, 1, 0, 1, odd(10, 1, 8, E, -1, 0, 1));
    run("capacity 4, last entry past the object", E, 4, 3, 2, 0, 1, odd(11, 1, 9, E, 4, 3, 2));
    run("largest capacity and first", E, INT32_MAX, INT32_MAX, 2, 0, 1, odd(12, 1, 10, E, INT32_MAX, INT32_MAX, 2));
    run("first 3", E, 3, 3, 1, 0, 1, odd(13, 1, 11, E, 3, 3, 1));
    run("first -1", E, 3, -1, 1, 0, 1, odd(14, 1, 12, E, 3, -1, 1));
    run("largest first", E, 3, INT32_MAX, 3, 0, 1, odd(15, 1, 13, E, 3, INT32_MAX, 3));
    run("smallest first", E, 3, INT32_MIN, 1, 0, 1, odd(16, 1, 14, E, 3, INT32_MIN, 1));
    run("count 4", E, 3, 0, 4, 0, 1, odd(17, 1, 15, E, 3, 0, 4));
    run("largest count", E, 3, 0, INT32_MAX, 0, 1, odd(18, 1, 16, E, 3, 0, INT32_MAX));
    run("count -1", E, 3, 0, -1, 0, 0, odd(19, 0, 16, E, 3, 0, -1));
    run("base outside, nothing waiting", guard, 3, 0, 0, 0, 0, odd(20, 0, 16, guard, 3, 0, 0));
    /* and a good one again */
    run("good queue after the odd ones", E, 3, 1, 1, 0, 1,
        "right-eye: run 21 unmodified=1 (17 so far) +0x210=0, captures waiting: stage=2 eye=5\n");
    if (g_fail) {
        fprintf(stderr, "right_eye_trace_test: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("right_eye_trace_test: OK\n");
    return 0;
}
