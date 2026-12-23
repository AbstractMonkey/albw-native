/* Made-up menu code for tools/tests/gen_menu_lang_test.py and native/platform/test/menu_lang_test.c: every macro of
 * menu_lang.h once, nothing the check objects to. Never compiled. */
#include "menu_lang.h"

/* TR: %s is the confirm button's name, e.g. "Cross" */
#define UI_NE_LEGEND NF_(NAME, "Right/%s add")
#define UI_NE_TITLE  N_(NAME, "Enter Name")

static const char *const UI_SEC_NAMES[2] = { N_(TAB, "File"), N_(TAB, "Display") };

static const char *menu_help(int i) {
#ifdef ALBW_ANDROID
    if (i == 1) return TR(HELP, "Copy the files to Android/data/x.y/files, then restart.");
#else
    if (i == 1) return TR(HELP, "Copy the files to the folder "
                                "save-sets/, then restart.");
#endif
    return TR(HELP, "Brightness of the picture (50% to 150%).");
}

static void menu_describe_row(int i, char *lbl, size_t ln, char *val, size_t vn) {
    static const char *const nm[] = {
        N_(VALUE, "Off"),
        /* TR: where the FPS number shows: in the window's title */
        NC_(VALUE, "show fps", "Title"),
    };
    ui_fmt(lbl, ln, "%s", TR(LABEL, "Save state (F6)"));
    ui_fmt(val, vn, "%s", i ? TRV(nm[i & 1]) : TRC(VALUE, "bug report", "Save"));
    ui_fmt(val, vn, TRF(VALUE, "Slot %d"), i + 1);
    ui_fmt(val, vn, "%d%%", i);
    if (!strcmp(getenv("SAMPLE"), "Not shown")) fprintf(stderr, "menu: %s\n", UI_SEC_NAMES[0]);
}

/* in English, also for the log: TRV() where it is shown */
static const char *size_name(int n) {
    static const char *const N[] = { N_(PILL, "Off"), /* sizes */ N_(BADGE, "Display") };
    return N[n & 1];
}
static const char *sample_state(int n) { return n ? TR(BADGE, "Off") : TR(PILL, "Display"); }

static void sample_actions(int on, const char *err) {
    /* TR: %s is a file error, e.g. "disk full" */
    menu_set_note(TRF(NOTE, "Cannot save: %s"), err);
    menu_set_note(on ? TRF(NOTE, "Zoom %d%% saved") : /* TR: %s is a folder, e.g. "~/save-sets" */ TRF(NOTE, "No sets in %s"), on);
    menu_set_note("%s", TR(NOTE, "Lost on \"Reset\": are you sure?"));
    ui_osd_toast(N_(TOAST, "Save state (F6)"), TR(TOAST, "Off"), 1, 1500);
    ui_osd_toast(on ? N_(TOAST, "Screenshot") : N_(TOAST, "Picture"), err, 1, 1500);   /* one word in French */
    static const char *const sent[] = { NF_(VALUE, "Slot %d") };
    const char *const note[] = { TRV(UI_NE_TITLE), "%d" };
    const char *what = on ? TR(PILL, "Off") : sample_state(on);
    ui_fmt(g_legend, sizeof g_legend, TRFV(sent[0]), on);
    ui_text(0, 0, 0, 0, sdl_name() ? sdl_name() : TR(VALUE, "Controller"));
    g_s.err = N_(PILL, "Off");
    ui_text(0, 0, 0, 0, TRV(g_s.err));
    ui_text(0, 0, 0, 0, note[0]);
    ui_text(0, 0, 0, 0, what);
    ui_text(0, 0, 0, 0, TRV(size_name(on)));
    fprintf(stderr, "sample: %s, %d of them\n", size_name(on), (int)(sizeof sent / sizeof *sent));
    ui_text(0, 0, 0, 0, TRV(UI_NE_TITLE));
    ui_fmt(g_legend, sizeof g_legend, TRFV(UI_NE_LEGEND), "A");
    ui_text(0, 0, 0, 0, TRV(UI_SEC_NAMES[on]));
}
