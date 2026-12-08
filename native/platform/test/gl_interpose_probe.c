/* LD_PRELOAD probe for GitHub #82: does the executable interpose glGetString?
 *
 * Steam preloads gameoverlayrenderer.so into games it starts (desktop mode); its GL calls bind by name
 * through the global scope, where the executable comes first. v0.4.0's build/albw exported its GL
 * function-pointer variables (native/platform/gl.h) under the GL names, so the overlay's glGetString
 * call jumped into the variable itself: SIGSEGV, "pc == fault address == &glGetString".
 *
 * Built as a shared object and preloaded, the constructor resolves glGetString the way such a library
 * does (its own weak reference, bound at load, and dlsym(RTLD_DEFAULT)) and reports whether the answer
 * lies inside the main program. Environment:
 *   ALBW_PROBE_LOADGL=1  dlopen libGL.so.1 globally first (a real overlay links GL)
 *   ALBW_PROBE_CALL=1    call the resolved glGetString(GL_VENDOR) in a child process and report how it ends
 *   ALBW_PROBE_EXIT=1    exit from the constructor: 0 = clean, 1 = interposed, 2 = probe error,
 *                        3 = unresolved (no object defines glGetString, e.g. no libGL of this width)
 *                        (the program itself never runs: no game file, display or GPU needed) */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <link.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern const unsigned char *glGetString(unsigned int name) __attribute__((weak));

typedef struct { uintptr_t addr; int inside; } Where;

static int in_main_program(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size;
    Where *w = data;
    /* the first object the dynamic linker reports is the main program */
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD) continue;
        uintptr_t lo = info->dlpi_addr + ph->p_vaddr;
        if (w->addr >= lo && w->addr - lo < ph->p_memsz) w->inside = 1;
    }
    return 1;
}

static int is_main_program(const void *p) {
    Where w = {(uintptr_t)p, 0};
    if (p) dl_iterate_phdr(in_main_program, &w);
    return w.inside;
}

static const char *owner(const void *p) {
    Dl_info di;
    if (!p) return "(unresolved)";
    if (is_main_program(p)) return "MAIN PROGRAM";
    if (dladdr(p, &di) && di.dli_fname) return di.dli_fname;
    return "(unknown object)";
}

static volatile uintptr_t g_called;

static void on_segv(int sig, siginfo_t *si, void *uc) {
    (void)uc;
    char msg[160];
    int n = snprintf(msg, sizeof msg, "probe:   child: signal %d, fault address %p%s\n", sig, si->si_addr,
                     (uintptr_t)si->si_addr == g_called ? " == the called address (data, not code)" : "");
    if (n > 0) (void)!write(2, msg, (size_t)n);
    _exit(128 + sig);
}

/* call it like the overlay does, in a child: returns how the child ended */
static int call_in_child(const void *fn) {
    fflush(NULL);
    pid_t pid = fork();
    if (pid == 0) {
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = on_segv;
        sa.sa_flags = SA_SIGINFO;
        sigaction(SIGSEGV, &sa, NULL);
        g_called = (uintptr_t)fn;
        const unsigned char *s = ((const unsigned char *(*)(unsigned int))fn)(0x1F00 /* GL_VENDOR */);
        fprintf(stderr, "probe:   child: glGetString returned %p (no GL context)\n", (const void *)s);
        _exit(0);
    }
    int st = 0;
    if (pid < 0 || waitpid(pid, &st, 0) != pid) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
}

__attribute__((constructor)) static void probe(void) {
    const char *e;
    void *gl = NULL;
    if ((e = getenv("ALBW_PROBE_LOADGL")) && *e == '1') {
        gl = dlopen("libGL.so.1", RTLD_NOW | RTLD_GLOBAL);
        fprintf(stderr, "probe: libGL.so.1 %s\n", gl ? "loaded" : dlerror());
    }
    const void *weak = (const void *)glGetString;
    const void *dflt = dlsym(RTLD_DEFAULT, "glGetString");
    int bad = is_main_program(weak) || is_main_program(dflt);
    /* nothing to judge when no object defines glGetString (no libGL of this width): not "clean" */
    int unresolved = !weak && !dflt;
    fprintf(stderr, "probe: glGetString weak reference -> %p [%s]\n", weak, owner(weak));
    fprintf(stderr, "probe: glGetString dlsym(RTLD_DEFAULT) -> %p [%s]\n", dflt, owner(dflt));
    if ((e = getenv("ALBW_PROBE_CALL")) && *e == '1' && dflt) {
        int r = call_in_child(dflt);
        fprintf(stderr, "probe: calling it: %s (child status %d)\n",
                r == 0 ? "returned normally" : r == 128 + SIGSEGV ? "SIGSEGV" : "failed", r);
        if (!bad && r != 0) bad = 2;
    }
    fprintf(stderr, "probe: verdict: %s\n", bad == 1 ? "INTERPOSED (the executable exports glGetString)" :
                                            bad ? "probe error" :
                                            unresolved ? "unresolved (no object defines glGetString: nothing to check)" :
                                            "clean (no GL symbol from the executable)");
    if ((e = getenv("ALBW_PROBE_EXIT")) && *e == '1') {
        fflush(NULL);
        _exit(bad ? bad : unresolved ? 3 : 0);
    }
}
