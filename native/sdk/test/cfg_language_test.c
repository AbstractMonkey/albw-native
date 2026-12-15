/* The game language (services.c ALBW_CFGLANG_BLOCK, extracted by tools/run_host_tests.sh) and the Esc menu
 * (layout.c) read the same layout.cfg `language` line: they must agree on Arabic. One process per case
 * (cfg_language caches its answer): argv[1] is the layout.cfg value, argv[2] the expected albw_arabic. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "cfgsvc_block.inc"
#include "layout.h"

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    const char *path = getenv("ALBW_LAYOUT_CFG");
    if (!path) return 2;
    FILE *f = fopen(path, "w");
    if (!f) return 2;
    fprintf(f, "language %s\n", argv[1]);
    fclose(f);
    LayoutConfig c;
    layout_defaults(&c);
    if (layout_load(&c, path)) return 2;
    int code = cfg_language(), want = atoi(argv[2]);
    int menu_arabic = c.language == 6;
    if (albw_arabic != want || menu_arabic != want || (want && code != 1)) {
        fprintf(stderr, "cfg_language_test: language %s: game arabic=%d code=%d, menu language=%d, want arabic=%d\n",
                argv[1], albw_arabic, code, c.language, want);
        return 1;
    }
    /* ALBW_LANGUAGE locks the menu's choice when the game would take it */
    const char *e = getenv("ALBW_LANGUAGE");
    if (e && !cfg_language_forced()) {
        fprintf(stderr, "cfg_language_test: ALBW_LANGUAGE=%s not reported as forced\n", e);
        return 1;
    }
    printf("cfg_language_test: language %s ok\n", argv[1]);
    return 0;
}
