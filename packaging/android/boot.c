/* libalbwboot.so: SDL's activity (ALBWActivity.java) loads this instead of the game, and calls its
 * SDL_main. It reserves the game library's link address (tools/link.sh: --image-base=0x60000000),
 * loads libmain.so into that reservation (android_dlopen_ext, ANDROID_DLEXT_RESERVED_ADDRESS) and
 * runs the game's SDL_main. At the same address in every run, the pointers a save state holds into
 * the game's code and data stay valid (native/runtime/savestate.c). If the range is taken, the
 * library loads wherever Android puts it: the game runs, save states do not. */
#include <android/dlext.h>
#include <android/log.h>
#include <dlfcn.h>
#include <errno.h>
#include <string.h>
#include <sys/mman.h>

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

#define GAME_BASE 0x60000000u
#define GAME_SPAN 0x02000000u   /* 32 MiB: the library's segments end below 0x61500000 */

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "albw", __VA_ARGS__)

int SDL_main(int argc, char **argv) {
    void *want = (void *)(unsigned long)GAME_BASE, *h = NULL;
    void *p = mmap(want, GAME_SPAN, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == want) {
        android_dlextinfo ex;
        memset(&ex, 0, sizeof ex);
        ex.flags = ANDROID_DLEXT_RESERVED_ADDRESS;
        ex.reserved_addr = p;
        ex.reserved_size = GAME_SPAN;
        h = android_dlopen_ext("libmain.so", RTLD_NOW, &ex);
        if (!h) {
            LOG("boot: libmain.so not loaded at %#x: %s", GAME_BASE, dlerror());
            munmap(p, GAME_SPAN);
        }
    } else {
        LOG("boot: %#x..%#x is in use (%s): the game loads elsewhere, save states are unavailable", GAME_BASE,
            GAME_BASE + GAME_SPAN, p == MAP_FAILED ? strerror(errno) : "another address");
        if (p != MAP_FAILED) munmap(p, GAME_SPAN);
    }
    if (!h) h = dlopen("libmain.so", RTLD_NOW);
    if (!h) {
        LOG("boot: libmain.so: %s", dlerror());
        return 1;
    }
    int (*game)(int, char **) = (int (*)(int, char **))dlsym(h, "SDL_main");
    if (!game) {
        LOG("boot: no SDL_main in libmain.so");
        return 1;
    }
    return game(argc, argv);
}
