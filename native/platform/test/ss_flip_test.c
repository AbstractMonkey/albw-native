/* Single-screen SCREEN flip decision (platform.c ALBW_SSFLIP_BLOCK, extracted by tools/run_host_tests.sh). */
#include <stdio.h>

#include "ssflip_block.inc"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "ss_flip_test: %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main(void)
{
    /* title / file select: SCREEN flips between the screens, not while the game's Pause is up */
    CHECK(ss_screen_flips(1, 0, 0, 0, 0));
    CHECK(ss_screen_flips(1, 0, 1, 0, 0));
    CHECK(!ss_screen_flips(1, 1, 0, 0, 0));
    /* field, top screen shown: SCREEN opens the bottom menu instead (albw_menu_input) */
    CHECK(!ss_screen_flips(0, 0, 0, 0, 0));
    /* field, bottom screen shown by hand (Tab at the title, the Esc menu's preview): SCREEN brings the
     * top screen back; the bottom menu would otherwise never let it go */
    CHECK(ss_screen_flips(0, 0, 1, 0, 0));
    /* ... but not while the bottom menu is open (SCREEN closes it), nor while the file-select switch
     * owns the bottom screen (it returns by itself), nor in the Pause */
    CHECK(!ss_screen_flips(0, 0, 1, 0, 1));
    CHECK(!ss_screen_flips(0, 0, 1, 1, 0));
    CHECK(!ss_screen_flips(0, 1, 1, 0, 0));
    if (failures) return 1;
    puts("ss_flip_test: ok");
    return 0;
}
