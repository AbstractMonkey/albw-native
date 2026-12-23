/* The loader of the Chinese and the Arabic atlas (ui_draw.c, ALBW_ATLAS_BLOCK) and the change of the menu's language
 * (menu.c, ALBW_MENU_LANG_BLOCK), the code itself on a mock GL: every way out leaves the GL state as it was, a failure
 * leaves no texture and is not tried again before the context is reset, and a language whose atlas fails is English.
 * tools/run_host_tests.sh cuts the blocks out of the files. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gl.h"
#include "ui_layout.h"

static int g_fail;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; fprintf(stderr, "FAIL %d (%s): ", __LINE__, g_case); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
static const char *g_case = "";

/* ---- the mock */
#define UNITS 16
static struct { GLint active, bound[UNITS], buffer, unpack[4]; } gl, gl0;
static int calls, uploads, live;   /* textures that exist */
static GLenum pending[4];
static int n_pending;
static int no_name, bad_upload, no_memory, bad_data;
static GLuint next_name = 40;
static struct { GLint ifmt; GLsizei w, h; GLenum fmt; int swizzle, filter; unsigned long sum; } up;

static int unpack_at(GLenum e) { return e == 0x0CF5 ? 0 : e == 0x0CF2 ? 1 : e == 0x0CF3 ? 2 : e == 0x0CF4 ? 3 : -1; }
static GLenum m_error(void) {
    calls++;
    if (!n_pending) return 0;
    GLenum e = pending[0];
    memmove(pending, pending + 1, sizeof pending - sizeof *pending);
    n_pending--;
    return e;
}
static void m_get(GLenum e, GLint *v) {
    calls++;
    if (e == 0x8069) *v = gl.bound[gl.active];
    else if (e == 0x88EF) *v = gl.buffer;
    else if (e == 0x84E0) *v = GL_TEXTURE0 + gl.active;
    else if (unpack_at(e) >= 0) *v = gl.unpack[unpack_at(e)];
    else CHECK(0, "glGetIntegerv(0x%X)", e);
}
static void m_store(GLenum e, GLint v) {
    calls++;
    if (unpack_at(e) >= 0) gl.unpack[unpack_at(e)] = v;
    else CHECK(0, "glPixelStorei(0x%X)", e);
}
static void m_gen(GLsizei n, GLuint *t) { calls++; (void)n; *t = no_name ? 0 : next_name++; live += !no_name; }
static void m_delete(GLsizei n, const GLuint *t) {
    calls++; (void)n;
    CHECK(*t, "texture 0 deleted");
    live--;
    for (int i = 0; i < UNITS; i++) if (gl.bound[i] == (GLint)*t) gl.bound[i] = 0;
}
static void m_bind(GLenum e, GLuint t) { calls++; CHECK(e == GL_TEXTURE_2D, "target"); gl.bound[gl.active] = (GLint)t; }
static void m_active(GLenum e) { calls++; gl.active = (GLint)(e - GL_TEXTURE0); }
static void m_buffer(GLenum e, GLuint b) { calls++; CHECK(e == 0x88EC, "buffer target"); gl.buffer = (GLint)b; }
static void m_param(GLenum e, GLenum p, GLint v) {
    calls++; (void)e;
    if (p >= 0x8E42 && p <= 0x8E45) up.swizzle += v == 0x1903;
    if (p == GL_TEXTURE_MIN_FILTER || p == GL_TEXTURE_MAG_FILTER) up.filter += v == GL_LINEAR;
}
static void m_image(GLenum e, GLint level, GLint ifmt, GLsizei w, GLsizei h, GLint border, GLenum fmt, GLenum type, const void *px) {
    calls++; uploads++; (void)e; (void)level; (void)border; (void)type;
    CHECK(!gl.buffer && gl.unpack[0] == 1 && !gl.unpack[1] && !gl.unpack[2] && !gl.unpack[3], "uploaded with the caller's unpack state");
    up.ifmt = ifmt; up.w = w; up.h = h; up.fmt = fmt; up.sum = 0;
    for (int i = 0; i < w * h; i++) up.sum += ((const uint8_t *)px)[i];
    if (bad_upload) pending[n_pending++] = 0x0505;   /* out of memory */
}
#define X(name, fn) __typeof__(name) name = fn;
X(glGetError, m_error) X(glGetIntegerv, m_get) X(glPixelStorei, m_store) X(glGenTextures, m_gen) X(glDeleteTextures, m_delete)
X(glBindTexture, m_bind) X(glActiveTexture, m_active) X(glBindBuffer, m_buffer) X(glTexParameteri, m_param) X(glTexImage2D, m_image)
int g_gl_err_window;
unsigned g_gl_err_seen;

static void *ctx, *current;
static void *SDL_GL_GetCurrentContext(void) { return current; }
static void *test_malloc(size_t n) { return no_memory ? NULL : malloc(n); }
static int test_unpack(int atlas, uint8_t *plane, int bytes) { return !bad_data && ui_atlas_unpack(atlas, plane, bytes); }

#define UI_DRAW_NOINLINE
#define MENU_NOINLINE
#define malloc test_malloc
#define ui_atlas_unpack test_unpack
#include "atlas_block.inc"
#undef malloc
#undef ui_atlas_unpack

static char g_menu_note[8], g_menu_note_live[8];
static int g_osd_count, g_menu_wl_valid;
#include "menu_lang_block.inc"

/* ---- */
static void begin(const char *name) {
    g_case = name;
    memset(&gl, 0, sizeof gl);
    gl.active = 3;
    for (int i = 0; i < UNITS; i++) gl.bound[i] = 100 + i;
    gl.buffer = 7;
    gl.unpack[0] = 2; gl.unpack[1] = 5; gl.unpack[2] = 1; gl.unpack[3] = 9;
    gl0 = gl;
    ui_script_atlas_reset();
    memset(&up, 0, sizeof up);
    calls = uploads = n_pending = no_name = bad_upload = no_memory = bad_data = 0;
    live = 0;
}
static int same_state(void) { return !memcmp(&gl, &gl0, sizeof gl); }

static void failure(int which, int tried) {
    CHECK(!ui_script_atlas_ready(which), "ready");
    CHECK(same_state(), "the GL state is not as it was");
    CHECK(live == 0, "%d textures left", live);
    CHECK((calls > 0) == tried, "%d GL calls", calls);
    CHECK(!n_pending, "an error is left for the next one who looks");
    int before = calls;
    no_name = bad_upload = no_memory = bad_data = 0;
    CHECK(!ui_script_atlas_ready(which) && calls == before, "a second try");
    ui_script_atlas_reset();
    CHECK(ui_script_atlas_ready(which) && live == 1 && same_state(), "no new try after the reset");
}

int main(void) {
    static const int which[2] = { UI_ATLAS_ZH, UI_ATLAS_AR };
    ctx = current = &gl;
    for (int k = 0; k < 2; k++) {
        UiAtlasInfo a;
        ui_atlas_info(which[k], &a);
        begin("all well");
        CHECK(ui_script_atlas_ready(which[k]) && uploads == 1 && live == 1 && same_state(), "loaded");
        CHECK(up.ifmt == 0x8229 && up.fmt == 0x1903 && up.w == a.w && up.h == a.h && up.swizzle == 4 && up.filter == 2 && up.sum > 100000, "an R8 texture that reads as four channels");
        int before = calls;
        CHECK(ui_script_atlas_ready(which[k]) && calls == before, "loaded once");
        CHECK(ui_atlas_unit(which[k]) == 7 + which[k] && ui_atlas_unit(which[1 - k]) == 0 && ui_atlas_unit(UI_ATLAS_INTER) == 0, "units");
        ui_script_atlas_bind();
        CHECK(gl.active == 0 && gl.bound[7 + which[k]] == (GLint)g_ui_script[which[k]].tex && gl.bound[7 + which[1 - k]] == 100 + 7 + which[1 - k] &&
              gl.bound[0] == 100, "bound to its own unit, unit 0 active");
        ui_script_atlas_reset();
        CHECK(live == 0, "gone with the context");

        begin("an older error"); pending[n_pending++] = 0x0502;
        CHECK(ui_script_atlas_ready(which[k]) && live == 1 && same_state(), "an error that was there before is not the atlas'");
        begin("the data is damaged"); bad_data = 1; failure(which[k], 0);
        begin("no memory"); no_memory = 1; failure(which[k], 0);
        begin("no texture name"); no_name = 1; failure(which[k], 1);
        begin("the upload fails"); bad_upload = 1; failure(which[k], 1);

        begin("no context");
        ctx = NULL;
        CHECK(!ui_script_atlas_ready(which[k]) && !calls, "tried without a context");
        ctx = &gl; current = NULL;
        CHECK(!ui_script_atlas_ready(which[k]) && !calls, "tried on a thread without it");
        current = &gl;
        CHECK(ui_script_atlas_ready(which[k]) && live == 1, "asked again when there is one");
    }

    static const struct { int lang, zh, ar; } langs[] = { { ML_EN, 0, 0 }, { ML_FR, 0, 0 }, { ML_AR, 0, 1 }, { ML_ZH, 1, 0 }, { ML_PT, 0, 0 } };
    for (size_t i = 0; i < sizeof langs / sizeof *langs; i++) {
        begin("menu_lang_apply");
        strcpy(g_menu_note, "x"); strcpy(g_menu_note_live, "x");
        g_osd_count = g_menu_wl_valid = 1;
        menu_lang_apply(langs[i].lang);
        CHECK(menu_lang_get() == langs[i].lang && ui_text_rtl() == (langs[i].lang == ML_AR), "language %d", langs[i].lang);
        CHECK(!!g_ui_script[UI_ATLAS_ZH].tex == langs[i].zh && !!g_ui_script[UI_ATLAS_AR].tex == langs[i].ar, "language %d: its own atlas and no other", langs[i].lang);
        CHECK(!g_menu_note[0] && !g_menu_note_live[0] && !g_osd_count && !g_menu_wl_valid, "texts of the old language");
        CHECK(same_state(), "the GL state");
        int atlas;
        CHECK(ui_glyph(0x53D6, &atlas)->cp == 0x53D6 && atlas == UI_ATLAS_ZH && g_ui_script[UI_ATLAS_ZH].tex, "the other atlas when a text needs it");
        if (langs[i].lang < ML_AR) continue;
        begin("a language that cannot be drawn"); bad_upload = 1;
        menu_lang_apply(langs[i].lang);
        CHECK(menu_lang_get() == (langs[i].zh || langs[i].ar ? ML_EN : langs[i].lang) && !ui_text_rtl(), "English for this run");
        CHECK(langs[i].lang == ML_PT || ui_glyph(langs[i].zh ? 0x53D6 : 0xFEF2, &atlas)->cp == '?', "measured as it is drawn: ?");
    }
    if (g_fail) return 1;
    printf("menu_atlas_test: ok (%d-bit)\n", (int)sizeof(void *) * 8);
    return 0;
}
