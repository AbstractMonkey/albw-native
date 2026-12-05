/* Headless mock-GL unit test for render.c hot-path optimizations:
 *   T1-5: ALBW_EFT_FRAG env caching
 *   T1-6: Per-draw GL state shadowing (FBO, active/bound textures, RT sampler params,
 *         VAO/constant attribs, apply_frag fixed-function state) & all invalidation points
 *   T1-7: spec_program() two-tier memoization & async spec_poll_pending() activation
 *
 * Links directly against real render.c, spec_key.c, prog_cache.c, fraglight.c,
 * prim.c, effects.c, font.c, texdecode.c with a mock GL/SDL driver (no GPU/display required).
 * Compile & run with both -m32 and -m64.
 */
#define _GNU_SOURCE
#include "../render.h"
#include "../fraglight.h"
#include "../spec_key.h"
#include "../prog_cache.h"
#include "../../platform/gl.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

/* ================================================================== test assertions */

static int g_failures;

#define CHECK(cond)                                                                           \
    do {                                                                                      \
        if (!(cond)) {                                                                        \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                   \
            g_failures++;                                                                     \
        }                                                                                     \
    } while (0)

/* ================================================================== mock GL call counters & state */

typedef struct {
    unsigned bind_fbo;
    unsigned bind_fbo_read;
    unsigned bind_fbo_draw;
    unsigned active_tex;
    unsigned bind_tex2d;
    unsigned bind_texcube;
    unsigned tex_param_i;
    unsigned tex_param_f;
    unsigned tex_param_fv;
    unsigned bind_vao;
    unsigned enable_attrib;
    unsigned disable_attrib;
    unsigned attrib4f;
    unsigned use_program;
    unsigned gl_enable;
    unsigned gl_disable;
    unsigned blend_eq;
    unsigned blend_func;
    unsigned blend_color;
    unsigned logic_op;
    unsigned depth_func;
    unsigned depth_mask;
    unsigned color_mask;
    unsigned stencil_func;
    unsigned stencil_op;
    unsigned stencil_mask;
    unsigned front_face;
    unsigned cull_face;
    unsigned depth_range;
    unsigned poly_offset;
    unsigned scissor;
    unsigned viewport;
    unsigned shader_start;
    unsigned prog_start;
    unsigned draw_arrays;
    unsigned draw_elements_bv;
} MockCounts;

static MockCounts g_cnt;

static struct {
    GLuint cur_fbo;
    GLuint cur_prog;
    GLuint cur_vao;
    int active_unit;
    GLuint bound_tex2d[8];
    GLuint bound_texcube[8];
    GLuint last_param_tex;
    int last_param_unit;
    GLenum last_param_pname;
    GLint last_param_val;
    GLint last_vp[4];
    bool enabled_blend;
    bool enabled_logic;
    bool enabled_depth;
    bool enabled_stencil;
    bool enabled_cull;
    bool enabled_poly_offset;
    bool enabled_scissor;
    float attrib4f_val[16][4];
    bool rvao_enabled[16];
    GLuint next_id;
    int parallel_compile;
    int poll_ready;
    GLuint last_spec_prog;
} g_gl = { .next_id = 10 };

static void counts_reset(void) { memset(&g_cnt, 0, sizeof g_cnt); }

/* ================================================================== mock GL core function pointers */

int g_gl_es = 0;

static void m_Clear(GLbitfield m) { (void)m; }
static void m_Flush(void) {}
static void m_ReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, void *p) {
    (void)x; (void)y; (void)w; (void)h; (void)f; (void)t;
    if (f == 0x1902 /* GL_DEPTH_COMPONENT */ && t == GL_FLOAT && p) *(float *)p = 0.75f;
}
static void m_ClearColor(GLclampf r, GLclampf g, GLclampf b, GLclampf a) { (void)r; (void)g; (void)b; (void)a; }
static void m_Viewport(GLint x, GLint y, GLsizei w, GLsizei h) {
    g_gl.last_vp[0] = x; g_gl.last_vp[1] = y; g_gl.last_vp[2] = w; g_gl.last_vp[3] = h;
    g_cnt.viewport++;
}
static void m_Scissor(GLint x, GLint y, GLsizei w, GLsizei h) { (void)x; (void)y; (void)w; (void)h; g_cnt.scissor++; }

static void set_cap(GLenum cap, bool on) {
    switch (cap) {
    case GL_BLEND: g_gl.enabled_blend = on; break;
    case 0x0BF2 /* GL_COLOR_LOGIC_OP */: g_gl.enabled_logic = on; break;
    case GL_DEPTH_TEST: g_gl.enabled_depth = on; break;
    case 0x0B90 /* GL_STENCIL_TEST */: g_gl.enabled_stencil = on; break;
    case GL_CULL_FACE: g_gl.enabled_cull = on; break;
    case 0x8037 /* GL_POLYGON_OFFSET_FILL */: g_gl.enabled_poly_offset = on; break;
    case GL_SCISSOR_TEST: g_gl.enabled_scissor = on; break;
    default: break;
    }
}
static void m_Enable(GLenum cap) { g_cnt.gl_enable++; set_cap(cap, true); }
static void m_Disable(GLenum cap) { g_cnt.gl_disable++; set_cap(cap, false); }
static void m_BlendFunc(GLenum s, GLenum d) { (void)s; (void)d; }
static void m_DepthFunc(GLenum f) { (void)f; g_cnt.depth_func++; }
static void m_DepthMask(GLboolean m) { (void)m; g_cnt.depth_mask++; }
static const GLubyte *m_GetString(GLenum n) {
    if (n == GL_VENDOR) return (const GLubyte *)"MockVendor";
    if (n == GL_RENDERER) return (const GLubyte *)"MockRenderer";
    return (const GLubyte *)"3.3.0 Mock";
}
static GLenum m_GetError(void) { return 0; }
static void m_GetIntegerv(GLenum p, GLint *v) {
    if (!v) return;
    if (p == 0x0D33 /* GL_MAX_TEXTURE_SIZE */) { *v = 4096; return; }
    if (p == 0x84E0 /* GL_ACTIVE_TEXTURE */) { *v = GL_TEXTURE0 + g_gl.active_unit; return; }
    *v = 0;
}
static void m_PixelStorei(GLenum p, GLint v) { (void)p; (void)v; }
static void m_GenTextures(GLsizei n, GLuint *ids) { for (GLsizei i = 0; i < n; i++) ids[i] = g_gl.next_id++; }
static void m_DeleteTextures(GLsizei n, const GLuint *ids) { (void)n; (void)ids; }
static void m_BindTexture(GLenum target, GLuint tex) {
    if (target == GL_TEXTURE_2D) {
        g_cnt.bind_tex2d++;
        if (g_gl.active_unit >= 0 && g_gl.active_unit < 8) g_gl.bound_tex2d[g_gl.active_unit] = tex;
    } else if (target == 0x8513 /* GL_TEXTURE_CUBE_MAP */) {
        g_cnt.bind_texcube++;
        if (g_gl.active_unit >= 0 && g_gl.active_unit < 8) g_gl.bound_texcube[g_gl.active_unit] = tex;
    }
}
static void m_ActiveTexture(GLenum u) {
    g_cnt.active_tex++;
    g_gl.active_unit = (int)(u - GL_TEXTURE0);
}
static void m_TexImage2D(GLenum t, GLint l, GLint ifmt, GLsizei w, GLsizei h, GLint b, GLenum fmt, GLenum ty, const void *p) {
    (void)t; (void)l; (void)ifmt; (void)w; (void)h; (void)b; (void)fmt; (void)ty; (void)p;
}
static void m_TexSubImage2D(GLenum t, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum fmt, GLenum ty, const void *p) {
    (void)t; (void)l; (void)x; (void)y; (void)w; (void)h; (void)fmt; (void)ty; (void)p;
}
static void m_TexParameteri(GLenum target, GLenum pname, GLint param) {
    g_cnt.tex_param_i++;
    g_gl.last_param_unit = g_gl.active_unit;
    g_gl.last_param_pname = pname;
    g_gl.last_param_val = param;
    if (target == GL_TEXTURE_2D && g_gl.active_unit >= 0 && g_gl.active_unit < 8)
        g_gl.last_param_tex = g_gl.bound_tex2d[g_gl.active_unit];
}
static void m_GenBuffers(GLsizei n, GLuint *ids) { for (GLsizei i = 0; i < n; i++) ids[i] = g_gl.next_id++; }
static void m_DeleteBuffers(GLsizei n, const GLuint *ids) { (void)n; (void)ids; }
static void m_BindBuffer(GLenum t, GLuint b) { (void)t; (void)b; }
static void m_BufferData(GLenum t, GLsizeiptr s, const void *d, GLenum u) { (void)t; (void)s; (void)d; (void)u; }
static void m_BufferSubData(GLenum t, GLintptr o, GLsizeiptr s, const void *d) { (void)t; (void)o; (void)s; (void)d; }
static void m_GenVertexArrays(GLsizei n, GLuint *ids) { for (GLsizei i = 0; i < n; i++) ids[i] = g_gl.next_id++; }
static void m_BindVertexArray(GLuint v) { g_cnt.bind_vao++; g_gl.cur_vao = v; }
static void m_VertexAttribPointer(GLuint i, GLint s, GLenum t, GLboolean n, GLsizei st, const void *p) {
    (void)i; (void)s; (void)t; (void)n; (void)st; (void)p;
}
static void m_EnableVertexAttribArray(GLuint i) {
    g_cnt.enable_attrib++;
    if (i < 16) g_gl.rvao_enabled[i] = true;
}
static void m_DrawArrays(GLenum m, GLint f, GLsizei c) { (void)m; (void)f; (void)c; g_cnt.draw_arrays++; }
static void m_DrawElements(GLenum m, GLsizei c, GLenum t, const void *i) { (void)m; (void)c; (void)t; (void)i; }
static GLuint m_CreateShader(GLenum t) { (void)t; return g_gl.next_id++; }
static void m_ShaderSource(GLuint s, GLsizei c, const GLchar *const *str, const GLint *l) { (void)s; (void)c; (void)str; (void)l; }
static void m_CompileShader(GLuint s) { (void)s; }
static void m_GetShaderiv(GLuint s, GLenum p, GLint *v) { (void)s; (void)p; if (v) *v = 1; }
static void m_GetShaderInfoLog(GLuint s, GLsizei m, GLsizei *l, GLchar *b) { (void)s; (void)m; if (l) *l = 0; if (b && m > 0) b[0] = 0; }
static void m_DeleteShader(GLuint s) { (void)s; }
static GLuint m_CreateProgram(void) { return g_gl.next_id++; }
static void m_AttachShader(GLuint p, GLuint s) { (void)p; (void)s; }
static void m_LinkProgram(GLuint p) { (void)p; }
static void m_GetProgramiv(GLuint p, GLenum pn, GLint *v) { (void)p; (void)pn; if (v) *v = 1; }
static void m_GetProgramInfoLog(GLuint p, GLsizei m, GLsizei *l, GLchar *b) { (void)p; (void)m; if (l) *l = 0; if (b && m > 0) b[0] = 0; }
static void m_UseProgram(GLuint p) { g_cnt.use_program++; g_gl.cur_prog = p; }
static GLint m_GetUniformLocation(GLuint p, const GLchar *name) {
    (void)p;
    if (!name) return -1;
    /* Return deterministic non-negative locations so upload_uniforms & fraglight_upload run fully */
    if (!strcmp(name, "c")) return 1;
    if (!strcmp(name, "b")) return 2;
    if (!strcmp(name, "tev_const")) return 3;
    if (!strcmp(name, "tev_bufcol")) return 4;
    if (!strcmp(name, "alpha_test")) return 5;
    if (!strcmp(name, "tex0")) return 6;
    if (!strcmp(name, "tex1")) return 7;
    if (!strcmp(name, "tex2")) return 8;
    if (!strcmp(name, "fl_l")) return 9;
    if (!strcmp(name, "fl_cfg")) return 10;
    if (!strcmp(name, "fl_in")) return 11;
    if (!strcmp(name, "fl_lut")) return 12;
    return -1;
}
static void m_Uniform2f(GLint l, GLfloat a, GLfloat b) { (void)l; (void)a; (void)b; }
static void m_Uniform3f(GLint l, GLfloat a, GLfloat b, GLfloat c) { (void)l; (void)a; (void)b; (void)c; }
static void m_Uniform1i(GLint l, GLint a) { (void)l; (void)a; }
static void m_Uniform1f(GLint l, GLfloat a) { (void)l; (void)a; }
static void m_Uniform4fv(GLint l, GLsizei c, const GLfloat *v) { (void)l; (void)c; (void)v; }
static void m_UniformMatrix4fv(GLint l, GLsizei c, GLboolean t, const GLfloat *v) { (void)l; (void)c; (void)t; (void)v; }
static void m_GenFramebuffers(GLsizei n, GLuint *ids) { for (GLsizei i = 0; i < n; i++) ids[i] = g_gl.next_id++; }
static void m_BindFramebuffer(GLenum target, GLuint fbo) {
    if (target == GL_FRAMEBUFFER) { g_cnt.bind_fbo++; g_gl.cur_fbo = fbo; }
    else if (target == 0x8CA8 /* GL_READ_FRAMEBUFFER */) { g_cnt.bind_fbo_read++; }
    else if (target == 0x8CA9 /* GL_DRAW_FRAMEBUFFER */) { g_cnt.bind_fbo_draw++; g_gl.cur_fbo = fbo; }
}
static void m_FramebufferTexture2D(GLenum t, GLenum a, GLenum tt, GLuint tex, GLint l) { (void)t; (void)a; (void)tt; (void)tex; (void)l; }
static GLenum m_CheckFramebufferStatus(GLenum t) { (void)t; return GL_FRAMEBUFFER_COMPLETE; }
static void m_GenRenderbuffers(GLsizei n, GLuint *ids) { for (GLsizei i = 0; i < n; i++) ids[i] = g_gl.next_id++; }
static void m_BindRenderbuffer(GLenum t, GLuint r) { (void)t; (void)r; }
static void m_RenderbufferStorage(GLenum t, GLenum f, GLsizei w, GLsizei h) { (void)t; (void)f; (void)w; (void)h; }
static void m_FramebufferRenderbuffer(GLenum t, GLenum a, GLenum rt, GLuint r) { (void)t; (void)a; (void)rt; (void)r; }
static void m_DeleteFramebuffers(GLsizei n, const GLuint *ids) { (void)n; (void)ids; }
static void m_DeleteRenderbuffers(GLsizei n, const GLuint *ids) { (void)n; (void)ids; }

/* Define the global GL function pointers declared in platform/gl.h */
#define GL_DEF(ret, name, args) ret (GLPCS *name) args = NULL;
GL_FUNCS(GL_DEF)
#undef GL_DEF

/* Extra RGL proc-address mocks */
static void m_BlitFramebuffer(GLint a, GLint b, GLint c, GLint d, GLint e, GLint f, GLint g, GLint h, GLbitfield m, GLenum fl) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)m; (void)fl;
}
static void m_ColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a) { (void)r; (void)g; (void)b; (void)a; g_cnt.color_mask++; }
static void m_ColorMaski(GLuint i, GLboolean r, GLboolean g, GLboolean b, GLboolean a) { (void)i; (void)r; (void)g; (void)b; (void)a; }
static void m_StencilFunc(GLenum f, GLint r, GLuint m) { (void)f; (void)r; (void)m; g_cnt.stencil_func++; }
static void m_StencilOp(GLenum a, GLenum b, GLenum c) { (void)a; (void)b; (void)c; g_cnt.stencil_op++; }
static void m_StencilMask(GLuint m) { (void)m; g_cnt.stencil_mask++; }
static void m_BlendFuncSeparate(GLenum a, GLenum b, GLenum c, GLenum d) { (void)a; (void)b; (void)c; (void)d; g_cnt.blend_func++; }
static void m_BlendEquationSeparate(GLenum a, GLenum b) { (void)a; (void)b; g_cnt.blend_eq++; }
static void m_BlendColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { (void)r; (void)g; (void)b; (void)a; g_cnt.blend_color++; }
static void m_CullFace(GLenum m) { (void)m; g_cnt.cull_face++; }
static void m_FrontFace(GLenum m) { (void)m; g_cnt.front_face++; }
static void m_PolygonOffset(GLfloat f, GLfloat u) { (void)f; (void)u; g_cnt.poly_offset++; }
static void m_DepthRange(double n, double f) { (void)n; (void)f; g_cnt.depth_range++; }
static void m_LogicOp(GLenum o) { (void)o; g_cnt.logic_op++; }
static void m_ClearBufferfv(GLenum b, GLint i, const GLfloat *v) { (void)b; (void)i; (void)v; }
static void m_ClearBufferfi(GLenum b, GLint i, GLfloat d, GLint s) { (void)b; (void)i; (void)d; (void)s; }
static void m_Uniform1iv(GLint l, GLsizei c, const GLint *v) { (void)l; (void)c; (void)v; }
static void m_Uniform4iv(GLint l, GLsizei c, const GLint *v) { (void)l; (void)c; (void)v; }
static void m_Uniform2i(GLint l, GLint a, GLint b) { (void)l; (void)a; (void)b; }
static void m_Uniform4f(GLint l, GLfloat a, GLfloat b, GLfloat c, GLfloat d) { (void)l; (void)a; (void)b; (void)c; (void)d; }
static void m_VertexAttrib4f(GLuint i, GLfloat a, GLfloat b, GLfloat c, GLfloat d) {
    g_cnt.attrib4f++;
    if (i < 16) { g_gl.attrib4f_val[i][0] = a; g_gl.attrib4f_val[i][1] = b; g_gl.attrib4f_val[i][2] = c; g_gl.attrib4f_val[i][3] = d; }
}
static void m_DisableVertexAttribArray(GLuint i) {
    g_cnt.disable_attrib++;
    if (i < 16) g_gl.rvao_enabled[i] = false;
}
static void m_TexParameterfv(GLenum t, GLenum p, const GLfloat *v) { (void)t; (void)p; (void)v; g_cnt.tex_param_fv++; }
static void m_TexParameterf(GLenum t, GLenum p, GLfloat v) { (void)t; (void)p; (void)v; g_cnt.tex_param_f++; }
static void m_DrawElementsBaseVertex(GLenum m, GLsizei c, GLenum t, const void *i, GLint b) {
    (void)m; (void)c; (void)t; (void)i; (void)b; g_cnt.draw_elements_bv++;
}
static void m_BindAttribLocation(GLuint p, GLuint i, const GLchar *n) { (void)p; (void)i; (void)n; }
static void m_BindFragDataLocation(GLuint p, GLuint i, const GLchar *n) { (void)p; (void)i; (void)n; }
static void m_DrawBuffers(GLsizei n, const GLenum *b) { (void)n; (void)b; }
static void m_GetBooleanv(GLenum p, GLboolean *v) { (void)p; if (v) *v = 0; }
static void m_GetFloatv(GLenum p, GLfloat *v) { (void)p; if (v) *v = 0.0f; }
static GLboolean m_IsEnabled(GLenum c) { (void)c; return 0; }

/* ================================================================== SDL3 / platform / texpack stubs */

void *SDL_GL_GetCurrentContext(void) { return (void *)(uintptr_t)1; }
uint64_t SDL_GetTicksNS(void) { static uint64_t t = 1000000; t += 1000; return t; }
uint64_t plat_ticks_ns(void) { return SDL_GetTicksNS(); }
int plat_prewarm_progress(int done, int total) { (void)done; (void)total; return 0; }
void plat_screen_size(int screen, int *w, int *h) { *w = screen == 0 ? 400 : 320; *h = 240; }
const char *layout_default_path(void) { return "/tmp/w1_b_mock_layout.cfg"; }

int texpack_active(void) { return 0; }
uint8_t *texpack_load(int fmt, int w, int h, const void *src, size_t bytes, int *out_w, int *out_h) {
    (void)fmt; (void)w; (void)h; (void)src; (void)bytes; (void)out_w; (void)out_h;
    return NULL;
}

GLuint gl_program(const char *vs, const char *fs) { (void)vs; (void)fs; return g_gl.next_id++; }
int gl_program_binary_supported(void) { return 0; }
int gl_load_program_binary(GLuint p, GLenum f, const void *d, GLsizei l) { (void)p; (void)f; (void)d; (void)l; return 0; }
int gl_get_program_binary(GLuint p, GLsizei cap, GLsizei *len, GLenum *fmt, void *out) { (void)p; (void)cap; (void)len; (void)fmt; (void)out; return 0; }
void gl_delete_program(GLuint p) { (void)p; }
int gl_has_parallel_compile(void) { return g_gl.parallel_compile; }
GLuint gl_shader_start(GLenum type, const char *src) { (void)type; (void)src; g_cnt.shader_start++; return g_gl.next_id++; }
int gl_shader_finish(GLuint s, const char *src, int fatal) { (void)s; (void)src; (void)fatal; return 1; }
GLuint gl_program_start(GLuint vs, GLuint fs, int retrievable) {
    (void)vs; (void)fs; (void)retrievable;
    g_cnt.prog_start++;
    g_gl.last_spec_prog = g_gl.next_id++;
    return g_gl.last_spec_prog;
}
int gl_program_poll_ready(GLuint p) { (void)p; return g_gl.poll_ready; }
int gl_program_finish(GLuint p, GLuint vs, GLuint fs, int fatal) { (void)p; (void)vs; (void)fs; (void)fatal; return 1; }

typedef void (*VoidFn)(void);
VoidFn SDL_GL_GetProcAddress(const char *name) {
#define PROC(n) if (!strcmp(name, "gl" #n)) return (VoidFn)m_##n;
    PROC(BlitFramebuffer) PROC(ColorMask) PROC(ColorMaski) PROC(StencilFunc) PROC(StencilOp)
    PROC(StencilMask) PROC(BlendFuncSeparate) PROC(BlendEquationSeparate) PROC(BlendColor)
    PROC(CullFace) PROC(FrontFace) PROC(PolygonOffset) PROC(DepthRange) PROC(LogicOp)
    PROC(ClearBufferfv) PROC(ClearBufferfi) PROC(Uniform1iv) PROC(Uniform4iv) PROC(Uniform2i)
    PROC(Uniform3f) PROC(Uniform4f) PROC(VertexAttrib4f) PROC(DisableVertexAttribArray)
    PROC(TexParameterfv) PROC(TexParameterf) PROC(DeleteFramebuffers) PROC(ReadPixels)
    PROC(DrawElementsBaseVertex) PROC(BindAttribLocation) PROC(BindFragDataLocation)
    PROC(DrawBuffers) PROC(GetBooleanv) PROC(GetFloatv) PROC(IsEnabled)
#undef PROC
    return NULL;
}

static void init_mock_gl(void) {
#define ASSIGN(ret, name, args) name = m_##name;
#define m_glClear m_Clear
#define m_glFlush m_Flush
#define m_glReadPixels m_ReadPixels
#define m_glClearColor m_ClearColor
#define m_glViewport m_Viewport
#define m_glScissor m_Scissor
#define m_glEnable m_Enable
#define m_glDisable m_Disable
#define m_glBlendFunc m_BlendFunc
#define m_glDepthFunc m_DepthFunc
#define m_glDepthMask m_DepthMask
#define m_glGetString m_GetString
#define m_glGetError m_GetError
#define m_glGetIntegerv m_GetIntegerv
#define m_glPixelStorei m_PixelStorei
#define m_glGenTextures m_GenTextures
#define m_glDeleteTextures m_DeleteTextures
#define m_glBindTexture m_BindTexture
#define m_glActiveTexture m_ActiveTexture
#define m_glTexImage2D m_TexImage2D
#define m_glTexSubImage2D m_TexSubImage2D
#define m_glTexParameteri m_TexParameteri
#define m_glGenBuffers m_GenBuffers
#define m_glDeleteBuffers m_DeleteBuffers
#define m_glBindBuffer m_BindBuffer
#define m_glBufferData m_BufferData
#define m_glBufferSubData m_BufferSubData
#define m_glGenVertexArrays m_GenVertexArrays
#define m_glBindVertexArray m_BindVertexArray
#define m_glVertexAttribPointer m_VertexAttribPointer
#define m_glEnableVertexAttribArray m_EnableVertexAttribArray
#define m_glDrawArrays m_DrawArrays
#define m_glDrawElements m_DrawElements
#define m_glCreateShader m_CreateShader
#define m_glShaderSource m_ShaderSource
#define m_glCompileShader m_CompileShader
#define m_glGetShaderiv m_GetShaderiv
#define m_glGetShaderInfoLog m_GetShaderInfoLog
#define m_glDeleteShader m_DeleteShader
#define m_glCreateProgram m_CreateProgram
#define m_glAttachShader m_AttachShader
#define m_glLinkProgram m_LinkProgram
#define m_glGetProgramiv m_GetProgramiv
#define m_glGetProgramInfoLog m_GetProgramInfoLog
#define m_glUseProgram m_UseProgram
#define m_glGetUniformLocation m_GetUniformLocation
#define m_glUniform2f m_Uniform2f
#define m_glUniform3f m_Uniform3f
#define m_glUniform1i m_Uniform1i
#define m_glUniform1f m_Uniform1f
#define m_glUniform4fv m_Uniform4fv
#define m_glUniformMatrix4fv m_UniformMatrix4fv
#define m_glGenFramebuffers m_GenFramebuffers
#define m_glBindFramebuffer m_BindFramebuffer
#define m_glFramebufferTexture2D m_FramebufferTexture2D
#define m_glCheckFramebufferStatus m_CheckFramebufferStatus
#define m_glGenRenderbuffers m_GenRenderbuffers
#define m_glBindRenderbuffer m_BindRenderbuffer
#define m_glRenderbufferStorage m_RenderbufferStorage
#define m_glFramebufferRenderbuffer m_FramebufferRenderbuffer
#define m_glDeleteFramebuffers m_DeleteFramebuffers
#define m_glDeleteRenderbuffers m_DeleteRenderbuffers
    GL_FUNCS(ASSIGN)
#undef ASSIGN
}

/* ================================================================== test data & helpers */

static uint8_t g_color1[240 * 400 * 4];
static uint8_t g_color2[128 * 128 * 4];
static uint8_t g_color3[128 * 128 * 4];
static uint8_t g_depth1[240 * 400 * 4];
static uint8_t g_tex1[16 * 16 * 4];
static uint8_t g_tex2[16 * 16 * 4];
static float g_vtx_pos[3 * 3] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
static float g_vtx_col[3 * 4] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};

static void mock_h3d_defines(int variant, char *out, size_t n) {
    snprintf(out, n, "#define MOCK_VAR %d\n", variant);
}
static const char MOCK_H3D_VS[] = "void main(){ gl_Position = vec4(0.0); }\n";

static RTexUnit make_tex_unit(const void *addr, int w, int h) {
    RTexUnit u;
    memset(&u, 0, sizeof u);
    u.addr = (uintptr_t)addr;
    u.w = (uint16_t)w;
    u.h = (uint16_t)h;
    u.fmt = 0; /* RGBA8 */
    u.min = 3; /* GL_LINEAR */
    u.mag = 1; /* GL_LINEAR */
    u.wrap_s = 0; /* CLAMP_TO_EDGE */
    u.wrap_t = 0; /* CLAMP_TO_EDGE */
    return u;
}

/* ================================================================== tests */

static void test_fbo_tex_vao_and_frag_shadows(void) {
    render_set_target((uintptr_t)g_color1, RFMT_RGBA8, (uintptr_t)g_depth1, RDEPTH_D24S8, 240, 400);
    render_set_viewport(0, 0, 240, 400);
    render_set_program(RPROG_CLIP);
    render_set_texconfig(1, 0);
    RTexUnit u0 = make_tex_unit(g_tex1, 16, 16);
    render_set_texunit(0, &u0);
    render_disable_attribs();
    render_set_attrib(0, g_vtx_pos, RATTR_FLOAT, 3, 12);
    render_set_attrib(1, g_vtx_col, RATTR_FLOAT, 4, 16);

    /* Draw 1: populates shadows */
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.draw_arrays == 1);
    CHECK(g_cnt.bind_vao == 1);      /* bound R.vao once, NO glBindVertexArray(0) unbind! */
    CHECK(g_cnt.enable_attrib == 2);
    CHECK(g_cnt.disable_attrib == RENDER_MAX_ATTRIBS - 2);
    CHECK(g_cnt.attrib4f == RENDER_MAX_ATTRIBS - 2);
    CHECK(g_cnt.bind_tex2d >= 3);    /* unit 0 tex1 + unit 1/2 bind(0) */

    /* Draw 2: identical state -> ZERO redundant FBO / VAO / attrib / tex / frag GL calls! */
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.draw_arrays == 1);
    CHECK(g_cnt.bind_fbo == 0);
    CHECK(g_cnt.active_tex == 0);
    CHECK(g_cnt.bind_tex2d == 0);
    CHECK(g_cnt.tex_param_i == 0);
    CHECK(g_cnt.tex_param_f == 0);
    CHECK(g_cnt.bind_vao == 0);
    CHECK(g_cnt.enable_attrib == 0);
    CHECK(g_cnt.disable_attrib == 0);
    CHECK(g_cnt.attrib4f == 0);
    CHECK(g_cnt.gl_enable == 0);
    CHECK(g_cnt.gl_disable == 0);
    CHECK(g_cnt.viewport == 0);

    /* Draw 3: change 1 constant attrib -> ONLY 1 VertexAttrib4f, 0 VAO / enable / disable */
    float k5[4] = {0.25f, 0.5f, 0.75f, 1.0f};
    render_set_attrib_const(5, k5);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.attrib4f == 1);
    CHECK(g_cnt.bind_vao == 0);
    CHECK(g_cnt.enable_attrib == 0);
    CHECK(g_cnt.disable_attrib == 0);

    /* Draw 4: change ONLY wrap_s on unit 0 while unit 2 was previously active -> must call ActiveTexture(0)
     * BEFORE glTexParameteri, while STILL skipping glBindTexture! */
    u0.wrap_s = 2; /* GL_REPEAT */
    render_set_texunit(0, &u0);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.bind_tex2d == 0);
    CHECK(g_cnt.tex_param_i == 1);
    CHECK(g_gl.last_param_unit == 0);
    CHECK(g_gl.last_param_pname == GL_TEXTURE_WRAP_S);

    /* Draw 5: external draw (render_draw_bind / render_draw_done) mutates VAO & global attribs */
    counts_reset();
    CHECK(render_draw_bind() == 1);
    CHECK(g_cnt.bind_fbo == 0);
    g_gl.cur_vao = 999; /* simulate h3d binding its own VAO */
    render_draw_done();
    CHECK(g_cnt.bind_vao == 0); /* render_draw_done skips redundant glBindVertexArray(0) */

    /* Draw 6: render_draw after external draw MUST re-bind R.vao, re-sync R.vao enables,
     * and re-upload constant attribs (defensive invalidation in render_draw_bind)! */
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.bind_vao == 1);
    CHECK(g_cnt.attrib4f == RENDER_MAX_ATTRIBS - 2);
    CHECK(g_cnt.enable_attrib == 2);
    CHECK(g_cnt.disable_attrib == RENDER_MAX_ATTRIBS - 2);

    /* Draw 6b (Finding #5): array -> constant transition on attrib 1 MUST re-upload VertexAttrib4f
     * even when the constant value matches what attrib 1 held before it was an array! */
    float k1[4] = {0.1f, 0.2f, 0.3f, 0.4f};
    render_set_attrib_const(1, k1);
    render_draw(RPRIM_TRIANGLES, 0, 3); /* attrib 1 is now constant k1, shadowed */
    render_set_attrib(1, g_vtx_col, RATTR_FLOAT, 4, 16);
    render_draw(RPRIM_TRIANGLES, 0, 3); /* attrib 1 becomes array -> clears g_gl_attr_val_valid bit 1 */
    render_set_attrib_const(1, k1);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3); /* back to constant k1 -> MUST re-issue VertexAttrib4f! */
    CHECK(g_cnt.attrib4f == 1);
    CHECK(g_cnt.disable_attrib == 1);
    /* Restore attrib 1 as array for subsequent assertions */
    render_set_attrib(1, g_vtx_col, RATTR_FLOAT, 4, 16);
    render_draw(RPRIM_TRIANGLES, 0, 3);

    /* Draw 7: apply_frag single-field update (cull only) -> skips all other ~22 GL calls */
    render_frag_state()->cull = 1;
    render_frag_dirty(); /* outside external draw: shadow stays valid */
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.gl_enable == 1);
    CHECK(g_cnt.gl_disable == 0);
    CHECK(g_cnt.front_face == 1);
    CHECK(g_cnt.cull_face == 1);
    CHECK(g_cnt.blend_func == 0);
    CHECK(g_cnt.depth_func == 0);
    CHECK(g_cnt.depth_mask == 0);
    CHECK(g_cnt.color_mask == 0);
    CHECK(g_cnt.viewport == 0);

    /* Draw 8: render_frag_dirty() INSIDE external draw (h3d debug override mutating raw GL state)
     * MUST invalidate g_frag_gl so the next draw re-syncs all frag state! */
    CHECK(render_draw_bind() == 1);
    render_frag_dirty();
    render_draw_done();
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.viewport == 1);
    CHECK(g_cnt.color_mask == 1);
    CHECK(g_cnt.depth_mask == 1);
    CHECK(g_cnt.depth_range == 1);

    /* Draw 9: render_draw_behind only updates polygon offset; next draw restores ONLY polygon offset */
    CHECK(render_draw_bind() == 1);
    counts_reset();
    render_draw_behind(500.0f);
    CHECK(g_cnt.gl_enable == 1);
    CHECK(g_cnt.poly_offset == 1);
    render_draw_done();
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.gl_disable == 1);
    CHECK(g_cnt.gl_enable == 0);
    CHECK(g_cnt.viewport == 0);
    CHECK(g_cnt.color_mask == 0);

    /* Draw 10: render_frame_end() invalidates FBO, tex, VAO, R.vao enables, attribs, and frag shadow */
    render_frame_end();
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.bind_fbo == 1);
    CHECK(g_cnt.bind_vao == 1);
    CHECK(g_cnt.enable_attrib == 2);
    CHECK(g_cnt.disable_attrib == RENDER_MAX_ATTRIBS - 2);
    CHECK(g_cnt.attrib4f == RENDER_MAX_ATTRIBS - 2);
    CHECK(g_cnt.bind_tex2d == 3);
    CHECK(g_cnt.viewport == 1);
}

static void test_rt_sampler_shadow(void) {
    /* Create a second colour surface g_color2 (128x128), then sample it on unit 0 while drawing to g_color1 */
    render_set_target((uintptr_t)g_color2, RFMT_RGBA8, 0, 0, 128, 128);
    render_set_target((uintptr_t)g_color1, RFMT_RGBA8, (uintptr_t)g_depth1, RDEPTH_D24S8, 240, 400);
    render_set_program(RPROG_CLIP);
    render_set_texconfig(1, 0);
    RTexUnit rt = make_tex_unit(g_color2, 128, 128);
    render_set_texunit(0, &rt);

    /* First sample of RT with CLAMP_TO_EDGE + LINEAR matches surface_alloc defaults:
     * surface_alloc just bound g_color2->tex on unit 0 so bind_tex2d skips re-binding (0 binds),
     * 0 glTexParameteri calls, 1 glTexParameterf (LOD_BIAS). */
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.bind_tex2d == 0);
    CHECK(g_cnt.tex_param_i == 0);
    CHECK(g_cnt.tex_param_f == 1);

    /* Second sample of same RT with identical params: 0 bind, 0 active_tex, 0 param calls! */
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.bind_tex2d == 0);
    CHECK(g_cnt.active_tex == 0);
    CHECK(g_cnt.tex_param_i == 0);
    CHECK(g_cnt.tex_param_f == 0);

    /* Switch unit 0 away to g_tex1 and back to RT g_color2: 1 bind, 0 param calls! */
    RTexUnit t1 = make_tex_unit(g_tex1, 16, 16);
    render_set_texunit(0, &t1);
    render_draw(RPRIM_TRIANGLES, 0, 3);
    render_set_texunit(0, &rt);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.bind_tex2d == 1);
    CHECK(g_cnt.tex_param_i == 0);
    CHECK(g_cnt.tex_param_f == 0);

    /* Change ONLY wrap_t on RT: 1 glTexParameteri, 0 bind, 0 LOD_BIAS */
    rt.wrap_t = 2; /* GL_REPEAT */
    render_set_texunit(0, &rt);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.bind_tex2d == 0);
    CHECK(g_cnt.tex_param_i == 1);
    CHECK(g_cnt.tex_param_f == 0);
    CHECK(g_gl.last_param_pname == GL_TEXTURE_WRAP_T);

    /* Recreate RT surface with new format -> must forget old sampler shadow and re-apply wrap_t=REPEAT */
    render_set_target((uintptr_t)g_color2, RFMT_RGB8, 0, 0, 128, 128);
    render_set_target((uintptr_t)g_color1, RFMT_RGBA8, (uintptr_t)g_depth1, RDEPTH_D24S8, 240, 400);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.bind_tex2d == 0); /* surface_alloc bound the newly created RT texture on unit 0 */
    CHECK(g_cnt.tex_param_i == 1); /* wrap_t = REPEAT differs from surface_alloc's CLAMP_TO_EDGE */
    CHECK(g_cnt.tex_param_f == 1); /* lod_bias re-initialized */
}

static void test_eft_stencil_and_env_cache(void) {
    /* T1-5: set ALBW_EFT_FRAG BEFORE first RPROG_EFT draw, verify cached once */
    setenv("ALBW_EFT_FRAG", "b", 1);

    render_set_target((uintptr_t)g_color1, RFMT_RGBA8, (uintptr_t)g_depth1, RDEPTH_D24S8, 240, 400);
    render_frag_state()->stencil_test = 1;
    render_frag_state()->blend_enable = 1;
    render_frag_dirty();
    render_set_program(RPROG_CLIP);
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_gl.enabled_stencil == true);
    CHECK(g_gl.enabled_blend == true);

    /* EFT draw 1: disables stencil AND blend (from cached ALBW_EFT_FRAG="b") */
    render_set_program(RPROG_EFT);
    counts_reset();
    CHECK(render_draw_bind() == 1);
    CHECK(g_gl.enabled_stencil == false);
    CHECK(g_gl.enabled_blend == false);
    render_draw_done();

    /* Now mutate env to "" -> cached eft_frag_mask() must STILL hold "b" (no per-draw getenv!) */
    setenv("ALBW_EFT_FRAG", "", 1);

    /* Consecutive EFT draw 2: ZERO frag GL state calls (no enable/disable ping-pong!) */
    counts_reset();
    CHECK(render_draw_bind() == 1);
    CHECK(g_gl.enabled_stencil == false);
    CHECK(g_gl.enabled_blend == false);
    CHECK(g_cnt.gl_enable == 0);
    CHECK(g_cnt.gl_disable == 0);
    CHECK(g_cnt.viewport == 0);
    render_draw_done();

    /* Next non-EFT draw: restores ONLY stencil + blend (2 glEnable calls, 0 viewport/colormask/etc.) */
    render_set_program(RPROG_CLIP);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_gl.enabled_stencil == true);
    CHECK(g_gl.enabled_blend == true);
    CHECK(g_cnt.gl_enable == 2);
    CHECK(g_cnt.gl_disable == 0);
    CHECK(g_cnt.viewport == 0);
    CHECK(g_cnt.color_mask == 0);

    /* Clean up frag state */
    render_frag_state()->stencil_test = 0;
    render_frag_state()->blend_enable = 0;
    render_frag_dirty();
}

static void test_spec_memo_and_async_activation(void) {
    /* Enable parallel compile with poll_ready=0 so first draw queues async spec */
    g_gl.parallel_compile = 1;
    g_gl.poll_ready = 0;

    render_set_target((uintptr_t)g_color1, RFMT_RGBA8, (uintptr_t)g_depth1, RDEPTH_D24S8, 240, 400);
    render_set_program(RPROG_GR_DEFAULT);
    render_set_texconfig(1, 0);
    RTexUnit u0 = make_tex_unit(g_tex2, 16, 16);
    render_set_texunit(0, &u0);
    RTev tev;
    memset(&tev, 0, sizeof tev);
    for (int i = 0; i < 6; i++) tev.stage[i].src_rgb[0] = tev.stage[i].src_a[0] = (i == 0) ? 3 : 15;
    render_set_tev(&tev);

    /* Draw 1: queues async spec compile, returns base program */
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.prog_start == 1);
    GLuint queued_prog = g_gl.last_spec_prog;
    GLuint base_prog = g_gl.cur_prog;
    CHECK(base_prog != 0 && base_prog != queued_prog);

    /* Draw 2 (same state): Tier 1 memo hit -> returns base immediately, 0 compiles, 0 glUseProgram */
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.prog_start == 0);
    CHECK(g_cnt.use_program == 0);
    CHECK(g_gl.cur_prog == base_prog);

    /* Async compile finishes -> render_frame_end() calls spec_poll_pending() -> bumps g_spec_cache_gen! */
    g_gl.poll_ready = 1;
    render_frame_end();

    /* Draw 3 (same state): memo invalidated by spec_poll_pending() -> activates specialized program! */
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.prog_start == 0);
    CHECK(g_gl.cur_prog == queued_prog);

    /* Draw 4: tev_const change ONLY (uniform, not SpecKey) -> Tier 1 memo hit, stays on queued_prog! */
    uint8_t krgba[4] = {10, 20, 30, 40};
    render_set_tev_const(1, krgba);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.prog_start == 0);
    CHECK(g_cnt.use_program == 0);
    CHECK(g_gl.cur_prog == queued_prog);

    /* Draw 5: direct mutation of render_texunit(0)->type = 3 (like h3d.c H3D_TEXPARAM) -> tc2 changed!
     * Must NOT hit stale Tier 1 memo; must trigger a new specialized program! */
    g_gl.parallel_compile = 0; /* sync compile for immediate switch */
    render_texunit(0)->type = 3; /* projective */
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.prog_start == 1);
    GLuint proj_prog = g_gl.last_spec_prog;
    CHECK(proj_prog != queued_prog);
    CHECK(g_gl.cur_prog == proj_prog);

    /* Draw 6a: texconfig change on unused units (t1/t2 dead in TEV) -> canonicalizes identically ->
     * Tier 2 memo hit (0 compiles, stays on proj_prog)! */
    render_set_texconfig(3, 1);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.prog_start == 0);
    CHECK(g_gl.cur_prog == proj_prog);

    /* Draw 6b: live t1 in TEV + texconfig toggle -> g_spec_state_gen bumped -> compiles new specialized program */
    tev.stage[1].src_rgb[0] = 15; /* prev */
    tev.stage[1].src_rgb[1] = 4;  /* t1 */
    tev.stage[1].combine_rgb = 1; /* modulate */
    render_set_tev(&tev);
    render_set_texconfig(1, 0);
    render_draw(RPRIM_TRIANGLES, 0, 3);
    GLuint t1_off_prog = g_gl.cur_prog;
    render_set_texconfig(3, 0);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.prog_start == 1);
    CHECK(g_gl.cur_prog != t1_off_prog);

    /* Restore stage 1 pass-through */
    tev.stage[1].src_rgb[1] = 0;
    tev.stage[1].combine_rgb = 0;

    /* Draw 7: ROP_FL (FL_ENV) on an FL H3D variant -> g_spec_state_gen bumped -> switches spec program! */
    RenderExt ext;
    memset(&ext, 0, sizeof ext);
    ext.h3d_vs_body = MOCK_H3D_VS;
    ext.h3d_defines = mock_h3d_defines;
    render_set_ext(&ext);
    render_set_program_variant(RPROG_H3D_DEFAULT, 0);
    render_set_texconfig(1, 0);
    render_texunit(0)->type = 0;
    /* Stage 0 reads fprim (src 1) so fragment lighting is live in canonicalized SpecKey */
    tev.stage[0].src_rgb[0] = 1;
    render_set_tev(&tev);

    /* FL off draw */
    render_draw(RPRIM_TRIANGLES, 0, 3);
    GLuint fl_off_prog = g_gl.cur_prog;
    CHECK(fl_off_prog != 0);

    /* Enable FL via ROP_FL(FL_ENV) -> must invalidate spec memo and build/switch to FL_ON spec! */
    FLEnv env;
    memset(&env, 0, sizeof env);
    env.enable = 1;
    env.nlights = 1;
    ROp flop = fraglight_op(FL_ENV, &env, sizeof env);
    render_exec_op(&flop);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.prog_start == 1);
    GLuint fl_on_prog = g_gl.cur_prog;
    CHECK(fl_on_prog != fl_off_prog);

    /* Finding #7: identical ROP_TEV / ROP_TEV_STAGES (and konst/buf_color-only updates) must NOT
     * trigger recompiles or lose the memoized specialized program! */
    ROp tev_op;
    memset(&tev_op, 0, sizeof tev_op);
    tev_op.type = ROP_TEV;
    tev_op.u.tev = tev;
    render_exec_op(&tev_op);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.prog_start == 0);
    CHECK(g_cnt.use_program == 0);
    CHECK(g_gl.cur_prog == fl_on_prog);

    /* Konst-only / buf_color-only ROP_TEV_STAGES keeps same specialized program */
    tev.stage[0].konst[0] = 77;
    tev.buf_color[1] = 88;
    ROp st_op;
    memset(&st_op, 0, sizeof st_op);
    st_op.type = ROP_TEV_STAGES;
    st_op.flags = 0x3F;
    st_op.unit = 3; /* flags: buf_update + buf_color */
    st_op.u.tev = tev;
    render_exec_op(&st_op);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.prog_start == 0);
    CHECK(g_cnt.use_program == 0);
    CHECK(g_gl.cur_prog == fl_on_prog);

    /* Identical ROP_TEV_STAGES again: no-op */
    render_exec_op(&st_op);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.prog_start == 0);
    CHECK(g_cnt.use_program == 0);
    CHECK(g_gl.cur_prog == fl_on_prog);

    /* Actual topology change via ROP_TEV_STAGES DOES bump g_spec_state_gen and compiles a new spec */
    st_op.u.tev.stage[0].combine_rgb = 1; /* modulate */
    st_op.u.tev.stage[0].src_rgb[1] = 3;  /* t0 */
    render_exec_op(&st_op);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.prog_start == 1);
    CHECK(g_gl.cur_prog != fl_on_prog);
}

static void test_external_gl_invalidation_between_cmds_and_fill(void) {
    /* Finding #1: simulate plat_poll() -> Qt fegl_rebind() / SDL plat_screenshot_now()
     * issuing raw glBindFramebuffer + glViewport between command lists and before render_fill/transfer/copy. */
    render_set_target((uintptr_t)g_color1, RFMT_RGBA8, (uintptr_t)g_depth1, RDEPTH_D24S8, 240, 400);
    render_set_viewport(0, 0, 240, 400);
    render_set_program(RPROG_CLIP);
    render_set_texconfig(0, 0);

    /* render_exec_cmds requires command buffer addresses < 4 GiB */
    uint32_t *cmd = NULL;
    bool cmd_mapped = false;
#if defined(__x86_64__) && defined(MAP_32BIT)
    void *m = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (m != MAP_FAILED) { cmd = (uint32_t *)m; cmd_mapped = true; }
#endif
    static uint32_t cmd_fallback[8];
    if (!cmd) cmd = cmd_fallback;
    ROp draw_op;
    memset(&draw_op, 0, sizeof draw_op);
    draw_op.type = ROP_DRAW;
    draw_op.u.draw.prim = RPRIM_TRIANGLES;
    draw_op.u.draw.first = 0;
    draw_op.u.draw.count = 3;
    uint32_t *end = render_rec(cmd, &draw_op);
    uint32_t cmd_bytes = (uint32_t)((uint8_t *)end - (uint8_t *)cmd);

    /* Command list #1: draws with FBO = R.cur_fbo and viewport = (0,0,240,400) */
    CHECK(render_exec_cmds(cmd, cmd_bytes) == 1);
    GLuint expected_fbo = g_gl.cur_fbo;
    CHECK(expected_fbo != 0);
    CHECK(g_gl.last_vp[2] == 240 && g_gl.last_vp[3] == 400);

    /* External raw GL mutation between command lists (Qt fegl_rebind / SDL screenshot) */
    glBindFramebuffer(GL_FRAMEBUFFER, 777);
    glViewport(0, 0, 1280, 720);

    /* Command list #2 (NO new TARGET or VIEWPORT op!): MUST re-bind expected_fbo AND restore viewport! */
    counts_reset();
    CHECK(render_exec_cmds(cmd, cmd_bytes) == 1);
    CHECK(g_cnt.bind_fbo >= 1);
    CHECK(g_gl.cur_fbo == expected_fbo);
    CHECK(g_cnt.viewport >= 1);
    CHECK(g_gl.last_vp[0] == 0 && g_gl.last_vp[1] == 0 && g_gl.last_vp[2] == 240 && g_gl.last_vp[3] == 400);
    if (cmd_mapped) munmap(cmd, 4096);

    /* External raw glBindFramebuffer before render_fill: MUST re-bind surface FBO (not clear 888!) */
    glBindFramebuffer(GL_FRAMEBUFFER, 888);
    counts_reset();
    CHECK(render_fill(g_color1, sizeof g_color1, 0x112233FFu, 32) == 1);
    CHECK(g_cnt.bind_fbo >= 2); /* bind s->fbo + restore R.cur_fbo */
    CHECK(g_gl.cur_fbo == expected_fbo);

    /* External raw glBindFramebuffer before render_transfer & render_block_copy: MUST restore expected_fbo */
    glBindFramebuffer(GL_FRAMEBUFFER, 889);
    counts_reset();
    CHECK(render_transfer(g_color1, 128, 128, RFMT_RGBA8, g_color2, 128, 128, RFMT_RGBA8, 0, 0) == 1);
    CHECK(g_cnt.bind_fbo >= 1);
    CHECK(g_gl.cur_fbo == expected_fbo);

    glBindFramebuffer(GL_FRAMEBUFFER, 890);
    counts_reset();
    render_block_copy(g_color2, g_color3, sizeof g_color2);
    CHECK(g_cnt.bind_fbo >= 1);
    CHECK(g_gl.cur_fbo == expected_fbo);
}

static void test_dropped_h3d_draw_vao_invalidation(void) {
    /* Finding #3: h3d ibuf_upload/vtx_upload binds VAO 0 before render_draw_bind(), then
     * render_draw_bind() returns 0 because there is no render target. Next draw MUST re-bind R.vao! */
    render_set_target((uintptr_t)g_color1, RFMT_RGBA8, (uintptr_t)g_depth1, RDEPTH_D24S8, 240, 400);
    render_set_viewport(0, 0, 240, 400);
    render_set_program(RPROG_CLIP);
    render_draw(RPRIM_TRIANGLES, 0, 3);
    GLuint r_vao = g_gl.cur_vao;
    CHECK(r_vao != 0);

    /* Clear R.cur_c / R.cur_d / R.cur_fbo via invalid target dimensions (surface_get returns NULL) */
    render_set_target(1, RFMT_RGBA8, 1, RDEPTH_D24S8, 9999, 9999);

    /* Simulate h3d ibuf_upload/vtx_upload leaving VAO 0 bound, then early-returning render_draw_bind() */
    glBindVertexArray(0);
    CHECK(g_gl.cur_vao == 0);
    CHECK(render_draw_bind() == 0);

    /* Restore valid render target and issue a core draw -> MUST re-bind R.vao! */
    render_set_target((uintptr_t)g_color1, RFMT_RGBA8, (uintptr_t)g_depth1, RDEPTH_D24S8, 240, 400);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.bind_vao == 1);
    CHECK(g_gl.cur_vao == r_vao);
}

static int run_no_glshadow_child(void) {
    /* Finding #4: ALBW_NO_GLSHADOW=1 must be a complete kill-switch for T1-6 */
    setenv("ALBW_NO_PROGRAM_CACHE", "1", 1);
    setenv("ALBW_NO_PROGRAM_BIN", "1", 1);
    setenv("ALBW_NO_PREWARM", "1", 1);
    setenv("ALBW_NO_GLSHADOW", "1", 1);
    unsetenv("ALBW_EFT_FRAG");

    init_mock_gl();
    CHECK(render_ready() == 1);

    /* Set up RT g_color2 + main target g_color1 */
    render_set_target((uintptr_t)g_color2, RFMT_RGBA8, 0, 0, 128, 128);
    render_set_target((uintptr_t)g_color1, RFMT_RGBA8, (uintptr_t)g_depth1, RDEPTH_D24S8, 240, 400);
    render_set_viewport(0, 0, 240, 400);
    render_set_program(RPROG_CLIP);
    render_set_texconfig(1, 0);
    RTexUnit rt = make_tex_unit(g_color2, 128, 128);
    render_set_texunit(0, &rt);
    render_disable_attribs();
    render_set_attrib(0, g_vtx_pos, RATTR_FLOAT, 3, 12);

    /* Draw 1 */
    render_draw(RPRIM_TRIANGLES, 0, 3);

    /* Draw 2 (identical state): with ALBW_NO_GLSHADOW=1, EVERY shadowed call must still run:
     * FBO bind, tex binds + RT sampler params (4 glTexParameteri + 1 LOD bias),
     * VAO bind + unbind(0) = 2 bind_vao calls, and all attrib enables/disables/4f! */
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.bind_fbo == 1);
    CHECK(g_cnt.bind_tex2d == 3);
    CHECK(g_cnt.tex_param_i == 4);
    CHECK(g_cnt.tex_param_f == 1);
    CHECK(g_cnt.bind_vao == 2); /* R.vao + unbind(0) */
    CHECK(g_gl.cur_vao == 0);
    CHECK(g_cnt.enable_attrib == 1);
    CHECK(g_cnt.disable_attrib == RENDER_MAX_ATTRIBS - 1);
    CHECK(g_cnt.attrib4f == RENDER_MAX_ATTRIBS - 1);

    /* EFT draw with stencil_test == 0: ALBW_NO_GLSHADOW=1 must still re-arm R.frag_dirty=1
     * unconditionally AND render_draw_done() must unbind VAO 0! */
    render_frag_state()->stencil_test = 0;
    render_frag_dirty();
    render_draw(RPRIM_TRIANGLES, 0, 3);

    render_set_program(RPROG_EFT);
    counts_reset();
    CHECK(render_draw_bind() == 1);
    g_gl.cur_vao = 555;
    render_draw_done();
    CHECK(g_cnt.bind_vao == 1);
    CHECK(g_gl.cur_vao == 0);

    /* Next non-EFT draw: because EFT unconditionally re-armed R.frag_dirty, apply_frag() runs full state! */
    render_set_program(RPROG_CLIP);
    counts_reset();
    render_draw(RPRIM_TRIANGLES, 0, 3);
    CHECK(g_cnt.viewport == 1);
    CHECK(g_cnt.color_mask == 1);
    CHECK(g_cnt.depth_mask == 1);
    CHECK(g_cnt.depth_range == 1);

    return g_failures ? 1 : 0;
}

static void test_no_glshadow_kill_switch(void) {
    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) _exit(run_no_glshadow_child());
    int status = 0;
    CHECK(waitpid(pid, &status, 0) == pid);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

int main(void) {
    /* Run ALBW_NO_GLSHADOW=1 kill-switch suite in an isolated forked child BEFORE init */
    test_no_glshadow_kill_switch();

    /* Ensure clean env (no disk cache I/O, specialization enabled) */
    setenv("ALBW_NO_PROGRAM_CACHE", "1", 1);
    setenv("ALBW_NO_PROGRAM_BIN", "1", 1);
    setenv("ALBW_NO_PREWARM", "1", 1);
    unsetenv("ALBW_NO_SPEC");
    unsetenv("ALBW_NO_ASYNC_SPEC");
    unsetenv("ALBW_NO_GLSHADOW");

    init_mock_gl();
    CHECK(render_ready() == 1);

    test_fbo_tex_vao_and_frag_shadows();
    test_rt_sampler_shadow();
    test_eft_stencil_and_env_cache();
    test_spec_memo_and_async_activation();
    test_external_gl_invalidation_between_cmds_and_fill();
    test_dropped_h3d_draw_vao_invalidation();

    if (g_failures) {
        fprintf(stderr, "render_shadow_test (%zu-bit): %d FAILED\n", sizeof(void *) * 8, g_failures);
        return 1;
    }
    printf("render_shadow_test (%zu-bit): ALL PASSED\n", sizeof(void *) * 8);
    return 0;
}
