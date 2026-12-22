/* How the name box opens (menu.c ALBW_NE_OPEN_BLOCK with ALBW_NE_EDIT_BLOCK, extracted by tools/run_host_tests.sh):
 * plat_name_entry goes by the font that is mounted (sdk/fs.c albw_name_font), plat_text_entry (the settings search)
 * never does, and only the Arabic font opens on the Arabic keypad and has a switch key. Both ways in: on the thread
 * that draws, and asked from a game thread; the suite also builds this with ThreadSanitizer, which sees whether that
 * request hands over the box's text and font (Codex review F2, F3). A request is the asking thread's own: the settings
 * search may open while one waits, or before its answer is taken, and several threads may ask. The window, the
 * drawing loop (ne_run), the game's scheduler and the mounted font are stand-ins. */
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "name_chars.h"
#include "ui_layout.h"

static int window, context, *win = &window, *ctx = &context;
static _Thread_local int *current;   /* the thread that draws has the context */
static int *SDL_GL_GetCurrentContext(void) { return current; }
static atomic_int waiting;           /* a thread has asked and waits for its answer */
static int ask_wait(pthread_cond_t *cv, pthread_mutex_t *mu) {
    atomic_store_explicit(&waiting, 1, memory_order_relaxed);
    return (pthread_cond_wait)(cv, mu);
}
#define pthread_cond_wait(cv, mu) ask_wait(cv, mu)
static atomic_int hold;              /* an answered thread does not get its core back until this is 0 */
static void albw_sched_block_begin(void) {}
static void albw_sched_block_end(void) { while (atomic_load_explicit(&hold, memory_order_relaxed)) usleep(200); }

static atomic_int mounted, asked;    /* the font of the mounted RomFS; how often it was asked for */
int albw_name_font(void) { asked++; return mounted; }

static char g_ne_text[128], g_ne_old[128];
static unsigned g_ne_max;
static int g_ne_ok, g_ne_fresh, g_ne_font, g_ne_base, g_ne_arabic_ok, g_ne_page;

#include "ne_edit_block.inc"

static int page, switched, runs;     /* the page the box opened on, and the one the switch key gives */
static int append;                   /* only add to the text the box opened with */
static void ne_run(void) {
    runs++;
    if (append) {
        g_ne_fresh = 0;
        ne_type("\xC3\xA9@");        /* a name takes the first one, the settings search the second */
        g_ne_ok = 1;
        return;
    }
    page = g_ne_page;
    ne_switch_page();
    switched = g_ne_page;
    ne_switch_page();
    ne_type("a\xC3\xA9\xD8\xA8@");   /* a, e with acute, beh, at sign */
    if (page == UI_NE_ARABIC) ne_cycle(1), ne_cycle(-1);
    ne_type(" ");
    ne_del();
    g_ne_ok = 1;
}

#include "ne_open_block.inc"

static atomic_int done;
static struct { int search; char out[64]; int ok; } ask;
static void *game_thread(void *arg) {
    (void)arg;
    ask.ok = (ask.search ? plat_text_entry : plat_name_entry)("Link", ask.out, sizeof ask.out, 10);
    atomic_store_explicit(&done, 1, memory_order_relaxed);   /* no order given: the box must not need this one */
    return NULL;
}

static int fails;
static void open_with(int font, int search, int want_page, int want_switched, const char *want) {
    for (int threaded = 0; threaded < 2; threaded++) {
        mounted = font;
        asked = runs = 0;
        page = switched = -1;
        memset(&ask, 0, sizeof ask);
        ask.search = search;
        atomic_store(&done, 0);
        if (threaded) {
            pthread_t t;
            if (pthread_create(&t, NULL, game_thread, NULL)) abort();
            while (!atomic_load_explicit(&done, memory_order_relaxed)) { ne_service(); usleep(200); }
            pthread_join(t, NULL);
        } else {
            game_thread(NULL);
        }
        if (page != want_page || switched != want_switched || strcmp(ask.out, want) || ask.ok != 1 || runs != 1 || asked != !search) {
            fprintf(stderr, "FAIL font %d%s%s: page %d (want %d), after the switch key %d (want %d), \"%s\" (want \"%s\"), "
                    "result %d, box shown %d time(s), font asked for %d time(s)\n", font, search ? ", the settings search" : "",
                    threaded ? ", from a game thread" : "", page, want_page, switched, want_switched, ask.out, want, ask.ok, runs, asked);
            fails++;
        }
    }
}

/* the answer of one box, with append */
static void answer(const char *what, int ok, const char *got, const char *want) {
    if (ok == 1 && !strcmp(got, want)) return;
    fprintf(stderr, "FAIL %s: result %d, \"%s\" (want \"%s\")\n", what, ok, got, want);
    fails++;
}
static void search(const char *what) {
    char q[64];
    int ok = plat_text_entry("query", q, sizeof q, 24);
    answer(what, ok, q, "query@");
}

/* the settings search opens on the drawing thread while a game thread's request waits (late = 0), or when the request
 * is answered but its thread has not run since (late = 1) */
static void overlap(int late) {
    pthread_t t;
    memset(&ask, 0, sizeof ask);
    atomic_store(&done, 0);
    atomic_store(&waiting, 0);
    atomic_store(&hold, late);
    if (pthread_create(&t, NULL, game_thread, NULL)) abort();
    while (!atomic_load_explicit(&waiting, memory_order_relaxed)) usleep(200);
    if (late) ne_service();
    search(late ? "the search before the answer was taken" : "the search while a request waits");
    atomic_store_explicit(&hold, 0, memory_order_relaxed);
    while (!atomic_load_explicit(&done, memory_order_relaxed)) { ne_service(); usleep(200); }
    pthread_join(t, NULL);
    answer(late ? "the name, answered before the search" : "the name, asked before the search", ask.ok, ask.out, "Link\xC3\xA9");
}

/* two threads, one request after the other each */
enum { ASKERS = 2, TIMES = 100 };
static atomic_int left, wrong;
static void *asker(void *arg) {
    for (int i = 0; i < TIMES; i++) {
        char name[16], want[24], out[64];
        snprintf(name, sizeof name, "%s%d", (const char *)arg, i);
        snprintf(want, sizeof want, "%s\xC3\xA9", name);
        if (plat_name_entry(name, out, sizeof out, 10) != 1 || strcmp(out, want)) atomic_fetch_add(&wrong, 1);
    }
    atomic_fetch_sub(&left, 1);
    return NULL;
}
static void many(void) {
    pthread_t t[ASKERS];
    static char *const names[ASKERS] = {"Link", "Zelda"};
    atomic_store(&left, ASKERS);
    for (int i = 0; i < ASKERS; i++) if (pthread_create(&t[i], NULL, asker, names[i])) abort();
    for (int n = 0; atomic_load(&left); n++) {
        ne_service();
        if (n % 3 == 0) search("the search between requests");
    }
    for (int i = 0; i < ASKERS; i++) pthread_join(t[i], NULL);
    if (atomic_load(&wrong)) fprintf(stderr, "FAIL two askers: %d of %d answers wrong\n", atomic_load(&wrong), ASKERS * TIMES), fails++;
}

int main(void) {
    alarm(120);   /* a request nobody answers ends the test */
    current = ctx;
    open_with(NAME_FONT_STOCK, 0, UI_NE_LATIN, UI_NE_LATIN, "a\xC3\xA9");
    open_with(NAME_FONT_ARABIC, 0, UI_NE_ARABIC, UI_NE_LATIN_SWITCH, "a\xC3\xA9\xD8\xA8");
    open_with(NAME_FONT_REPLACED, 0, UI_NE_LATIN, UI_NE_LATIN, "a");
    for (int font = NAME_FONT_STOCK; font <= NAME_FONT_REPLACED; font++)   /* NAME_FONT_NONE, whatever is mounted */
        open_with(font, 1, UI_NE_LATIN, UI_NE_LATIN, "a@");
    append = 1;
    mounted = NAME_FONT_STOCK;
    overlap(0);
    overlap(1);
    if (fails) return 1;
    many();
    if (fails) return 1;
    puts("name open: the mounted font, the page and the letters, on both threads; overlapping requests: passed");
    return 0;
}
