/* runtime/emutls.c at thread exit (PR #188 review F3). sdk/os.c's thread_finished is a pthread key
 * destructor that reads the ending thread's t_sched (sched_release: the next ready game thread runs). glibc
 * clears every key of the thread, the emulated thread-locals' one too, before it runs the destructors: a
 * thread-local read there finds no copies and gets a fresh zero, the scheduler is never released and the
 * game freezes (the Linux ARM64 freeze). emutls.c keeps the copies on glibc Linux ARM64
 * (ALBW_EMUTLS_KEEP_AT_EXIT); this runs that on the host's glibc, as the game does: the emulated
 * thread-locals' key made first (the main thread uses them before sdk/os.c makes its thread key).
 *
 *   clang -femulated-tls -DALBW_EMUTLS_KEEP_AT_EXIT=1 emutls_exit_test.c -lpthread    (exit 0: kept)
 *   clang -femulated-tls -DALBW_EMUTLS_KEEP_AT_EXIT=0 -DEXPECT_LOST ... (exit 0: glibc clears it, the bug) */
#define ALBW_ARM64_LAYOUT 1
#include "../emutls.c"
#include <stdio.h>

static _Thread_local void *t_sched;     /* sdk/os.c's: through __emutls_get_address above */
static pthread_key_t g_thread_key;      /* sdk/os.c's g_thread_key */
static void *volatile g_seen = (void *)&g_seen;
static int g_rec;                       /* the game thread's SchedRec */

static void thread_finished(void *p) {
    (void)p;
    g_seen = t_sched;                   /* sched_release(): SchedRec *r = t_sched */
}

static void *game_thread(void *arg) {
    t_sched = arg;
    pthread_setspecific(g_thread_key, arg);
    return NULL;
}

int main(void) {
    t_sched = NULL;   /* the main thread's first use: the emulated thread-locals' key exists from here */
    if (pthread_key_create(&g_thread_key, thread_finished)) return 2;
    pthread_t t;
    if (pthread_create(&t, NULL, game_thread, &g_rec) || pthread_join(t, NULL)) return 2;
#ifdef EXPECT_LOST
    if (g_seen != NULL) {
        fprintf(stderr, "emutls_exit_test: without the copies kept, the destructor still read %p\n", g_seen);
        return 1;
    }
    printf("emutls_exit_test: copies not kept: the destructor reads a fresh zero (the freeze)\n");
#else
    if (g_seen != &g_rec) {
        fprintf(stderr, "emutls_exit_test: thread_finished read t_sched = %p, not the thread's %p: "
                        "the scheduler would never be released\n", g_seen, (void *)&g_rec);
        return 1;
    }
    printf("emutls_exit_test: thread_finished reads the ending thread's t_sched\n");
#endif
    return 0;
}
