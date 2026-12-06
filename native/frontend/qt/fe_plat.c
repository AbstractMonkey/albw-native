/* native/platform/platform.h implemented on the Qt frontend, so the game (and the platform demo /
 * asset viewer) link against this library instead of platform.c without source changes. */
#include "frontend.h"
#include "../../platform/platform.h"
#include "../../platform/pacing.h"

_Static_assert(FE_SCREEN_TOP == SCREEN_TOP && FE_SCREEN_BOTTOM == SCREEN_BOTTOM, "screen ids");

int plat_init(const char *title, const PlatConfig *c) {
    FeConfig f = {c ? c->scale : 2, c ? c->render_scale : 1, c ? c->vsync : 1};
    return fe_init(title, &f);
}
void plat_shutdown(void) { fe_shutdown(); }
int plat_poll(void) { return fe_poll(); }
const PlatInput *plat_input(void) { return (const PlatInput *)fe_input(); }
void plat_begin_screen(int screen) { fe_begin_screen(screen); }
void plat_screen_size(int screen, int *w, int *h) { fe_screen_size(screen, w, h); }
void plat_end_frame(void) { fe_end_frame(); }
uint64_t plat_ticks_ns(void) { return fe_ticks_ns(); }
int plat_prewarm_progress(int done, int total) { (void)done; (void)total; return 0; }

/* the vblank counter: an exact 60 Hz grid on the frontend's clock (the frontend paces its own frames);
 * never re-anchored, so it needs no lock */
static const PaceClock g_clk = {0, 0, 100};
uint64_t plat_vblank_count(void) { return pace_clock_count(&g_clk, fe_ticks_ns()); }
uint64_t plat_vblank_until(uint64_t n) {
    uint64_t now = fe_ticks_ns();
    if (pace_clock_count(&g_clk, now) > n) return 0;
    uint64_t t = pace_clock_time(&g_clk, n + 1);
    return t > now ? t - now : 1;
}
