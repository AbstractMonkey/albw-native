/* All that draws a text (ui_draw.c, ALBW_UI_BATCH_BLOCK) and the change of the menu's language (menu.c,
 * ALBW_MENU_LANG_BLOCK), the code itself on a mock GL. The loader of the Chinese and the Arabic atlas: every way out leaves
 * the GL state as it was, a failure leaves no texture and is not tried again before the context is reset, and a language
 * whose atlas fails is English. The drawing: each glyph is sampled from its own atlas and looks as Inter's do (the fragment
 * shader itself, run as C++: ui_fs_cpu.cpp), wrapped text is never an older text's lines, and a name keeps its signs over
 * all of them.
 * tools/run_host_tests.sh cuts the blocks and the shader out of the files. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gl.h"
#include "menu_font.h"
#include "ui_layout.h"

static int g_fail;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; fprintf(stderr, "FAIL %d (%s): ", __LINE__, g_case); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
static const char *g_case = "";

/* ---- the mock */
#define UNITS 16
static struct { GLint active, bound[UNITS], buffer, unpack[4]; } gl, gl0;
static int calls, uploads, params, live;   /* textures that exist */
static GLenum pending[4];
static int n_pending;
static int no_name, bad_bind, bad_upload, no_memory, bad_data;   /* bad_bind: 1 with an error, 2 without */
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
    else if (e == 0x8009 || e == 0x883D) *v = 0x8006;   /* the blend equation */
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
static void m_bind(GLenum e, GLuint t) {
    calls++;
    CHECK(e == GL_TEXTURE_2D, "target");
    if (bad_bind && t == next_name - 1) {   /* the new texture: the one before stays bound */
        if (bad_bind == 1) pending[n_pending++] = 0x0502;
        return;
    }
    gl.bound[gl.active] = (GLint)t;
}
static void m_active(GLenum e) { calls++; gl.active = (GLint)(e - GL_TEXTURE0); }
static void m_buffer(GLenum e, GLuint b) { calls++; if (e == 0x88EC) gl.buffer = (GLint)b; else CHECK(e == GL_ARRAY_BUFFER, "buffer target"); }
static void m_param(GLenum e, GLenum p, GLint v) {
    calls++; params++; (void)e;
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
/* ---- the mock of the drawing: what the last picture was drawn with */
#define FLOATS 12   /* of a vertex */
static float buffer[4096][FLOATS];
static struct { float v[4096][FLOATS]; int n, unit[3]; double range[3][2]; GLint bound[UNITS]; } pic;
static int draws, unit_of[3];
static double range_of[3][2];
static void m_uniform1i(GLint at, GLint v) { if (at >= 1 && at <= 3) unit_of[at - 1] = v; }
static void m_uniform2f(GLint at, GLfloat a, GLfloat b) { if (at >= 4 && at <= 6) range_of[at - 4][0] = a, range_of[at - 4][1] = b; }
static GLint m_uniform_at(GLuint p, const GLchar *name) {
    static const char *const names[] = { "u_res", "u_font", "u_font_zh", "u_font_ar", "u_unit_range", "u_unit_range_zh", "u_unit_range_ar" };
    (void)p;
    for (int i = 0; i < 7; i++) if (!strcmp(name, names[i])) return i;
    CHECK(0, "no uniform %s", name);
    return -1;
}
static void m_vertices(GLenum e, GLintptr at, GLsizeiptr n, const void *v) {
    CHECK(e == GL_ARRAY_BUFFER && !at && (size_t)n <= sizeof buffer, "%ld bytes of vertices", (long)n);
    memcpy(buffer, v, (size_t)n);
}
static void m_draw(GLenum e, GLint first, GLsizei n) {
    (void)e;
    CHECK(!first && n <= 4096, "%d vertices from %d", n, first);
    draws++;
    pic.n = n;
    memcpy(pic.v, buffer, sizeof pic.v);
    memcpy(pic.unit, unit_of, sizeof pic.unit);
    memcpy(pic.range, range_of, sizeof pic.range);
    memcpy(pic.bound, gl.bound, sizeof pic.bound);
}
static void m_name(GLsizei n, GLuint *v) { (void)n; *v = 1; }
static void m_names(GLsizei n, const GLuint *v) { (void)n; (void)v; }
static void m_enum(GLenum e) { (void)e; }
static void m_enum2(GLenum a, GLenum b) { (void)a; (void)b; }
static void m_uint(GLuint v) { (void)v; }
static void m_data(GLenum e, GLsizeiptr n, const void *v, GLenum use) { (void)e; (void)n; (void)v; (void)use; }
static void m_attrib(GLuint i, GLint n, GLenum t, GLboolean norm, GLsizei step, const void *at) { (void)i; (void)n; (void)t; (void)norm; (void)step; (void)at; }
static void m_scissor(GLint x, GLint y, GLsizei w, GLsizei h) { (void)x; (void)y; (void)w; (void)h; }
X(glUniform1i, m_uniform1i) X(glUniform2f, m_uniform2f) X(glGetUniformLocation, m_uniform_at) X(glBufferSubData, m_vertices)
X(glDrawArrays, m_draw) X(glGenBuffers, m_name) X(glGenVertexArrays, m_name) X(glDeleteBuffers, m_names) X(glEnable, m_enum)
X(glDisable, m_enum) X(glBlendFunc, m_enum2) X(glBindVertexArray, m_uint) X(glUseProgram, m_uint)
X(glEnableVertexAttribArray, m_uint) X(glBufferData, m_data) X(glVertexAttribPointer, m_attrib) X(glScissor, m_scissor)
static void (*p_glBlendEquationSeparate)(GLenum, GLenum) = m_enum2;
GLuint gl_program(const char *vs, const char *fs) { return vs && fs ? 1 : 0; }
static void gl_delete_program(GLuint p) { (void)p; }
static void plat_qol_gl_reset(void) {}
static GLuint blit_vao, blit_prog;
int g_zoom_preview_active;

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
#include "ui_batch_block.inc"
#undef malloc
#undef ui_atlas_unpack

static char g_menu_note[8], g_menu_note_live[8];
static int g_osd_count, g_menu_wl_valid, g_menu_ensured_sec;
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
    calls = uploads = params = n_pending = no_name = bad_bind = bad_upload = no_memory = bad_data = 0;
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
    no_name = bad_bind = bad_upload = no_memory = bad_data = 0;
    CHECK(!ui_script_atlas_ready(which) && calls == before, "a second try");
    ui_script_atlas_reset();
    CHECK(ui_script_atlas_ready(which) && live == 1 && same_state(), "no new try after the reset");
}

/* ---- drawing */
void test_shade(const float vtx[FLOATS], const double fw[2], const int unit[3], const double range[3][2], double rgba[4]);
static int sampled;   /* the unit the shader read */
static double texel[4];
void test_texture(int unit, double u, double v, double rgba[4]) { (void)u; (void)v; sampled = unit; memcpy(rgba, texel, sizeof texel); }

static void begin_picture(const char *name) {
    begin(name);
    ui_gl_reset();
    memset(gl.unpack, 0, sizeof gl.unpack);   /* as plat_init leaves it */
    gl.unpack[0] = 1;
    gl.buffer = 0;
    live = draws = 0;
}

/* the last picture's quads from `quad` on are the glyphs of cp: each has its place in its own atlas, samples that atlas'
 * texture, and gets the colour that Inter's path of the shader gives for the same texel */
static void check_glyphs(int quad, const uint32_t *cp, int n, int halo) {
    static const double texels[][4] = { { 0.47, 0.52, 0.53, 0.30 }, { 0.2, 0.2, 0.2, 0.2 }, { 0.44, 0.44, 0.44, 0.44 }, { 0.9, 0.8, 0.7, 0.9 } };
    const double fw[2] = { 0.0008, 0.0021 };
    for (int i = 0; i < n; i++, quad++) {
        const float *v = pic.v[6 * quad];
        int k;
        const UiGlyph *g = ui_glyph(cp[i], &k);
        GLuint tex = k ? g_ui_script[k].tex : g_ui_font_tex;
        CHECK(g->cp == cp[i] && tex, "U+%04X has a glyph and a texture", (unsigned)cp[i]);
        CHECK(v[2] == g->al && v[3] == g->at, "U+%04X: another place of the atlas", (unsigned)cp[i]);
        for (size_t t = 0; t < sizeof texels / sizeof *texels; t++) {
            double got[4], want[4];
            memcpy(texel, texels[t], sizeof texel);
            sampled = -1;
            test_shade(v, fw, pic.unit, (const double (*)[2])pic.range, got);
            CHECK(sampled >= 0 && sampled < UNITS && pic.bound[sampled] == (GLint)tex, "U+%04X samples unit %d, which has texture %d, not %d",
                  (unsigned)cp[i], sampled, sampled < 0 ? -1 : pic.bound[sampled], (int)tex);
            UiAtlasInfo a;
            ui_atlas_info(k, &a);
            float as_inter[FLOATS];   /* a distance field of 4 texels in every atlas (SPEC-menu-language 5.2) */
            const double range[3][2] = { { 4.0f / (float)a.w, 4.0f / (float)a.h } };
            memcpy(as_inter, v, sizeof as_inter);
            as_inter[11] = halo ? 4.0f : 3.0f;
            test_shade(as_inter, fw, pic.unit, range, want);
            for (int c = 0; c < 4; c++)
                CHECK(fabs(got[c] - want[c]) < 1e-6, "U+%04X%s, texel %d: colour %d is %.4f, not %.4f", (unsigned)cp[i], halo ? " with a halo" : "", (int)t, c, got[c], want[c]);
        }
    }
}

static void test_draw(void) {
    static const uint32_t cp[] = { 'A', 0x53D6, 0x061F, 'b' };   /* one of each atlas, and Inter again */
    static const char s[] = "A\xe5\x8f\x96\xd8\x9f" "b";
    const UiCol c = { 0.9f, 0.8f, 0.7f, 1.0f }, red = { 0.8f, 0.1f, 0.2f, 1.0f };
    begin_picture("three scripts in a picture");
    for (int round = 0; round < 2; round++) {
        CHECK(ui_begin(640, 480), "drawing");
        ui_rect((UiRect){ 0, 0, 10, 10 }, c);
        ui_text(10, 50, 20, c, s);
        ui_text_halo(10, 90, 20, c, s);
        ui_text_outlined(10, 130, 20, c, red, s);
        gl.active = 3, gl.bound[0] = 77;   /* left by who drew before */
        ui_end();
        CHECK(draws == round + 1, "%d batches", draws);
        CHECK(pic.n == 6 * 13, "%d vertices", pic.n);
        check_glyphs(1, cp, 4, 0);
        check_glyphs(5, cp, 4, 1);
        check_glyphs(9, cp, 4, 1);
    }
    CHECK(live == 3, "%d textures", live);

    begin_picture("English alone");
    CHECK(ui_begin(640, 480), "drawing");
    ui_text(10, 50, 20, c, "Ab");
    ui_end();
    check_glyphs(0, (const uint32_t[]){ 'A', 'b' }, 2, 0);
    CHECK(live == 1 && uploads == 1, "%d textures: Inter's alone", live);

    begin_picture("a new context");
    menu_lang_apply(ML_ZH);
    CHECK(ui_begin(640, 480) && live == 2, "%d textures: Inter's and the Chinese one", live);
    ui_end();
    ui_gl_reset();
    CHECK(live == 0 && !g_ui_script[UI_ATLAS_ZH].tex, "%d textures left with the old context", live);
    CHECK(menu_lang_get() == ML_ZH && ui_gl_init() && g_ui_script[UI_ATLAS_ZH].tex && live == 2, "the language's atlas is there again");
    menu_lang_apply(ML_EN);
}

/* the vertices of a wrapped text */
static int wrapped(float (*v)[FLOATS], const char *s, float px, float w) {
    CHECK(ui_begin(1280, 720), "drawing");
    pic.n = 0;
    ui_draw_wrapped_text((UiRect){ 20, 20, w, 600 }, px, (UiCol){ 1, 1, 1, 1 }, s, 2);
    ui_end();
    memcpy(v, pic.v, sizeof pic.v);
    return pic.n;
}

/* the lines are kept from picture to picture: after a change of the text, size, width or language they are new ones */
static void test_wrapped(void) {
    static float was[4096][FLOATS], got[4096][FLOATS], want[4096][FLOATS];
    static const char zh[] = "\xe5\x8f\x96\xe6\xb6\x88\xe5\x8f\x96\xe6\xb6\x88 \xe5\x8f\x96\xe6\xb6\x88\xe5\x8f\x96\xe6\xb6\x88 Enter a b";
    static char a[1200], b[1200];   /* longer than what is kept, different at the end only */
    for (int i = 0; i < 1100; i++) a[i] = b[i] = i % 60 == 59 ? ' ' : i > 120 && i < 1000 ? ' ' : 'x';
    memcpy(b + 1050, "yy yy", 5);
    static const struct { const char *s, *s2; float px, px2, w, w2; int lang, lang2; } T[] = {
        { zh, zh, 14, 20, 90, 90, ML_EN, ML_EN },
        { zh, zh, 14, 14, 90, 200, ML_EN, ML_EN },
        { zh, zh, 14, 14, 90, 90, ML_EN, ML_AR },   /* in an Arabic menu only at spaces */
        { zh, "Enter", 14, 14, 90, 90, ML_EN, ML_EN },
        { a, b, 14, 14, 900, 900, ML_EN, ML_EN },
    };
    begin_picture("wrapped text");
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
        menu_lang_apply(T[i].lang2);
        wrapped(want, "another text", 14, 90);
        int n = wrapped(want, T[i].s2, T[i].px2, T[i].w2);
        menu_lang_apply(T[i].lang);
        wrapped(was, "another text", 14, 90);
        int n0 = wrapped(was, T[i].s, T[i].px, T[i].w);
        menu_lang_apply(T[i].lang2);
        int n1 = wrapped(got, T[i].s2, T[i].px2, T[i].w2);
        CHECK(n && n0 && (n != n0 || memcmp(want, was, (size_t)n * sizeof *want)), "%d: the two do not differ", (int)i);
        CHECK(n == n1 && !memcmp(want, got, (size_t)n * sizeof *want), "%d: lines of the text before", (int)i);
        n1 = wrapped(got, T[i].s2, T[i].px2, T[i].w2);
        CHECK(n == n1 && !memcmp(want, got, (size_t)n * sizeof *want), "%d: another picture the second time", (int)i);
    }
    menu_lang_apply(ML_EN);
}

/* the name of a key over many lines of an Arabic menu's text: "[" is drawn as "[" in each (the lines between the first and
 * the last hold neither mark of UI_NAME) */
static void test_wrapped_name(void) {
    begin_picture("a name over many lines");
    menu_lang_apply(ML_AR);
    const char *s = UI_NAME("[ [ [ [ [ [ [ [ [ [ [ [");
    const UiGlyph *open = ui_font_glyph('['), *close = ui_font_glyph(']');
    for (int w = 20; w < 100; w += 8) {
        static float v[4096][FLOATS];
        int n = wrapped(v, s, 14, (float)w), right = 0, wrong = 0, lines = 1;
        for (int i = 0; i < n; i += 6) {
            right += v[i][2] == open->al && v[i][3] == open->at;
            wrong += v[i][2] == close->al && v[i][3] == close->at;
            lines += i && v[i][1] != v[i - 6][1];
        }
        CHECK(right == 12 && !wrong && lines >= 2 && (w > 40 || lines > 2), "%d px, %d lines: %d of 12 brackets, %d the wrong way round", w, lines, right, wrong);
    }
    menu_lang_apply(ML_EN);
}

/* "Paused" stays at the right of the preview card, its badge at the left, in an Arabic menu too */
static void test_at_right(void) {
    static const char *const s[2] = { "Paused", "\xd8\xa5\xd9\x8a\xd9\x82\xd8\xa7\xd9\x81 \xd9\x85\xd8\xa4\xd9\x82\xd8\xaa" };
    for (int ar = 0; ar < 2; ar++) {
        begin_picture(ar ? "at the right, Arabic" : "at the right");
        menu_lang_apply(ar ? ML_AR : ML_EN);
        CHECK(ui_begin(640, 480), "drawing");
        pic.n = 0;
        ui_text_at_right((UiRect){ 100, 20, 300, 20 }, 14, (UiCol){ 1, 1, 1, 1 }, s[ar]);
        ui_end();
        float right = 0, left = 640;
        for (int i = 0; i < pic.n; i++) right = fmaxf(right, pic.v[i][0]), left = fminf(left, pic.v[i][0]);
        CHECK(pic.n && right > 390 && right < 410 && left > 250, "from %.0f to %.0f in a box from 100 to 400", left, right);
    }
    menu_lang_apply(ML_EN);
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
        for (int silent = 0; silent < 2; silent++) {
            begin("the new texture cannot be bound"); bad_bind = 1 + silent;
            CHECK(!ui_script_atlas_ready(which[k]) && !params && !uploads, "%d parameters and %d uploads for another one's texture", params, uploads);
            begin("the new texture cannot be bound"); bad_bind = 1 + silent; failure(which[k], 1);
        }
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
        g_osd_count = g_menu_wl_valid = g_menu_ensured_sec = 1;
        menu_lang_apply(langs[i].lang);
        CHECK(menu_lang_get() == langs[i].lang && ui_text_rtl() == (langs[i].lang == ML_AR), "language %d", langs[i].lang);
        CHECK(!!g_ui_script[UI_ATLAS_ZH].tex == langs[i].zh && !!g_ui_script[UI_ATLAS_AR].tex == langs[i].ar, "language %d: its own atlas and no other", langs[i].lang);
        CHECK(!g_menu_note[0] && !g_menu_note_live[0] && !g_osd_count && !g_menu_wl_valid, "texts of the old language");
        CHECK(g_menu_ensured_sec == -1, "the selected row, higher now, is not brought into view");
        CHECK(same_state(), "the GL state");
        int atlas;
        CHECK(ui_glyph(0x53D6, &atlas)->cp == 0x53D6 && atlas == UI_ATLAS_ZH && g_ui_script[UI_ATLAS_ZH].tex, "the other atlas when a text needs it");
        if (langs[i].lang < ML_AR) continue;
        begin("a language that cannot be drawn"); bad_upload = 1;
        menu_lang_apply(langs[i].lang);
        CHECK(menu_lang_get() == (langs[i].zh || langs[i].ar ? ML_EN : langs[i].lang) && !ui_text_rtl(), "English for this run");
        CHECK(langs[i].lang == ML_PT || ui_glyph(langs[i].zh ? 0x53D6 : 0xFEF2, &atlas)->cp == '?', "measured as it is drawn: ?");
    }
    test_draw();
    test_wrapped();
    test_wrapped_name();
    test_at_right();
    if (g_fail) return 1;
    printf("menu_atlas_test: ok (%d-bit)\n", (int)sizeof(void *) * 8);
    return 0;
}
