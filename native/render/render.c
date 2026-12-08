/* Native OpenGL 3.3 core renderer (see render.h for the model: native ops recorded by the
 * replaced GPU-state producers, executed in nngx request order; no PICA word is ever decoded).
 *
 * ---------------------------------------------------------------- conventions
 * Render targets ("surfaces") are GL textures keyed by the game address of the colour / depth
 * buffer. GL row y = PICA window y (the PICA viewport origin is the bottom-left corner, like GL).
 * In 3DS memory a tiled colour buffer stores the TOP window row first, a DisplayTransfer keeps
 * the memory row order (flip = mirror rows), and the LCD shows linear memory rotated: LCD pixel
 * (x from the left, y from the top) = buffer pixel (column 239 - y, row x) for the 240-wide top
 * buffer (3dbrew "Framebuffers"). Display images are therefore kept in the same GL orientation
 * as surfaces (plain blit for a transfer) and the rotation happens only in render_scanout:
 *     texel(X = W-1 - lcd_y, Y = H-1 - lcd_x)        (W = 240, H = 400 or 320)
 * Textures decoded from memory use the same orientation (texdecode.c, row 0 = bottom = t 0), so
 * render-to-texture surfaces and memory textures are sampled identically.
 * PICA clip space has z in [-w, 0] (0 = near); the hand-written vertex programs output
 * gl_Position.z = -(2 z + w) so GL's [-w, w] range maps onto it, then glDepthRange(near, far)
 * applies the depth-map scale/offset the game programmed (ROP_DEPTHMAP).
 * ALBW_SCANOUT=direct|rot|rotflip overrides the scan-out orientation for debugging.
 */
#define _GNU_SOURCE
#include "render.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "../platform/platform.h"
#include "../platform/layout.h"
#include "fraglight.h"
#include "effects.h"
#include "prim.h"
#include "prog_cache.h"
#include "spec_key.h"
#include "texdecode.h"
#include "texpack.h"

/* the asynchronous texture-pack entry points (texpack.c, T2-4) are weak here: a harness that links render.c
   with stubs of texpack_active / texpack_load only still links, and then the renderer loads synchronously */
extern int texpack_async_enabled(void) __attribute__((weak));
extern int texpack_request(int fmt, int w, int h, const void *raw, size_t rawsize, uint64_t tag, uint32_t seq)
    __attribute__((weak));
extern int texpack_poll(TexpackResult *out) __attribute__((weak));

/* ================================================================== GL functions beyond gl.h */

#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_COLOR 0x1800
#define GL_DEPTH_STENCIL 0x84F9
#define GL_DEPTH_COMPONENT 0x1902
#define GL_UNSIGNED_INT_24_8 0x84FA
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_STENCIL_TEST 0x0B90
#define GL_POLYGON_OFFSET_FILL 0x8037
#define GL_COLOR_LOGIC_OP 0x0BF2
#define GL_TEXTURE_CUBE_MAP 0x8513
#define GL_TEXTURE_CUBE_MAP_POSITIVE_X 0x8515
#define GL_TEXTURE_SWIZZLE_A 0x8E45
#define GL_TEXTURE_BORDER_COLOR 0x1004
#define GL_TEXTURE_MIN_LOD 0x813A
#define GL_TEXTURE_MAX_LOD 0x813B
#define GL_TEXTURE_BASE_LEVEL 0x813C
#define GL_TEXTURE_MAX_LEVEL 0x813D
#define GL_TEXTURE_LOD_BIAS 0x8501
#define GL_CLAMP_TO_BORDER 0x812D
#define GL_REPEAT 0x2901
#define GL_MIRRORED_REPEAT 0x8370
#define GL_NEAREST_MIPMAP_NEAREST 0x2700
#define GL_LINEAR_MIPMAP_NEAREST 0x2701
#define GL_NEAREST_MIPMAP_LINEAR 0x2702
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_ONE 1
#define GL_ZERO 0
#define GL_TRIANGLE_FAN 0x0006
#define GL_BYTE 0x1400
#define GL_SHORT 0x1402
#define GL_FRONT 0x0404
#define GL_BACK 0x0405
#define GL_CW 0x0900
#define GL_CCW 0x0901
#define GL_KEEP 0x1E00
#define GL_REPLACE 0x1E01
#define GL_INCR 0x1E02
#define GL_DECR 0x1E03
#define GL_INVERT 0x150A
#define GL_INCR_WRAP 0x8507
#define GL_DECR_WRAP 0x8508
#define GL_NEVER 0x0200
#define GL_EQUAL 0x0202
#define GL_GREATER 0x0204
#define GL_NOTEQUAL 0x0205
#define GL_GEQUAL 0x0206
#define GL_ALWAYS 0x0207
#define GL_FUNC_ADD 0x8006
#define GL_FUNC_SUBTRACT 0x800A
#define GL_FUNC_REVERSE_SUBTRACT 0x800B
#define GL_MIN 0x8007
#define GL_MAX 0x8008
#define GL_SRC_COLOR 0x0300
#define GL_ONE_MINUS_SRC_COLOR 0x0301
#define GL_DST_ALPHA 0x0304
#define GL_ONE_MINUS_DST_ALPHA 0x0305
#define GL_DST_COLOR 0x0306
#define GL_ONE_MINUS_DST_COLOR 0x0307
#define GL_SRC_ALPHA_SATURATE 0x0308
#define GL_CONSTANT_COLOR 0x8001
#define GL_ONE_MINUS_CONSTANT_COLOR 0x8002
#define GL_CONSTANT_ALPHA 0x8003
#define GL_ONE_MINUS_CONSTANT_ALPHA 0x8004
#define GL_CLEAR 0x1500
#define GL_UNSIGNED_INT 0x1405
#define GL_RG 0x8227
#define GL_RG32F 0x8230

#define RGL_FUNCS(X) \
    X(void, BlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum)) \
    X(void, ColorMask, (GLboolean, GLboolean, GLboolean, GLboolean)) \
    X(void, ColorMaski, (GLuint, GLboolean, GLboolean, GLboolean, GLboolean)) \
    X(void, StencilFunc, (GLenum, GLint, GLuint)) \
    X(void, StencilOp, (GLenum, GLenum, GLenum)) \
    X(void, StencilMask, (GLuint)) \
    X(void, BlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum)) \
    X(void, BlendEquationSeparate, (GLenum, GLenum)) \
    X(void, BlendColor, (GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, CullFace, (GLenum)) \
    X(void, FrontFace, (GLenum)) \
    X(void, PolygonOffset, (GLfloat, GLfloat)) \
    X(void, DepthRange, (double, double)) \
    X(void, LogicOp, (GLenum)) \
    X(void, ClearBufferfv, (GLenum, GLint, const GLfloat *)) \
    X(void, ClearBufferfi, (GLenum, GLint, GLfloat, GLint)) \
    X(void, Uniform1iv, (GLint, GLsizei, const GLint *)) \
    X(void, Uniform4iv, (GLint, GLsizei, const GLint *)) \
    X(void, Uniform2i, (GLint, GLint, GLint)) \
    X(void, Uniform3f, (GLint, GLfloat, GLfloat, GLfloat)) \
    X(void, Uniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, VertexAttrib4f, (GLuint, GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, DisableVertexAttribArray, (GLuint)) \
    X(void, TexParameterfv, (GLenum, GLenum, const GLfloat *)) \
    X(void, TexParameterf, (GLenum, GLenum, GLfloat)) \
    X(void, DeleteFramebuffers, (GLsizei, const GLuint *)) \
    X(void, ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *)) \
    X(void, DrawElementsBaseVertex, (GLenum, GLsizei, GLenum, const void *, GLint)) \
    X(void, BindAttribLocation, (GLuint, GLuint, const GLchar *)) \
    X(void, BindFragDataLocation, (GLuint, GLuint, const GLchar *)) \
    X(void, DrawBuffers, (GLsizei, const GLenum *)) \
    X(void, GetBooleanv, (GLenum, GLboolean *)) \
    X(void, GetFloatv, (GLenum, GLfloat *)) \
    X(GLboolean, IsEnabled, (GLenum))

#define RGL_DEFINE(ret, name, args) static ret(GLPCS *rgl##name) args;
RGL_FUNCS(RGL_DEFINE)
#undef RGL_DEFINE

/* ================================================================== small helpers */

extern int g_dbg_fog_off __attribute__((weak));   /* platform.c: Debug > Fog off */
static bool g_trace;
static void rlog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void rlog(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fputs("render: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}
#define WARN_ONCE(...) do { static bool once_; if (!once_) { once_ = true; rlog(__VA_ARGS__); } } while (0)

static pthread_mutex_t g_lock = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
static void lock(void) { pthread_mutex_lock(&g_lock); }
static void unlock(void) { pthread_mutex_unlock(&g_lock); }

static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) { rlog("out of memory"); abort(); }
    return q;
}

#define VEC_PUSH(arr, n, cap) do { if ((n) == (cap)) { (cap) = (cap) ? (cap) * 2 : 16; \
    (arr) = xrealloc((arr), (cap) * sizeof *(arr)); } } while (0)

static int fmt_bytes(int rfmt) {
    switch (rfmt) {
    case RFMT_RGBA8: return 4;
    case RFMT_RGB8: return 3;
    default: return 2;
    }
}
static int depth_bytes(int dfmt) { return dfmt == RDEPTH_D16 ? 2 : dfmt == RDEPTH_D24 ? 3 : 4; }

/* ================================================================== state */

typedef struct {
    uintptr_t addr;
    size_t bytes;
    int w, h, fmt;       /* logical size (3DS pixels) and RFMT_* / RDEPTH_* */
    bool depth;
    GLuint tex;          /* GL_RGBA8 or GL_DEPTH24_STENCIL8 texture, (w*scale) x (h*scale) */
    GLuint fbo;          /* single-attachment FBO (clears, blits) */
    int ph;              /* physical rows (logical units): h, or wider for top-screen buffers in widescreen */
} Surface;

/* ================================================================== widescreen
 * The top screen is a 240x400 buffer stored rotated (GL rows = the 400-pixel long side). In
 * widescreen every surface of that shape (colour, depth, display image) gets g_ws_rows physical
 * rows instead of 400; viewports and copies that cover the whole 400 rows are stretched onto them,
 * and the game's projections are widened by the same factor (albw_ws_factor,
 * gameplay/view_projection.c and compilefix 001312BC): more of the scene to the sides, nothing stretched. Passes that use a part
 * of such a buffer (the bottom screen draws 240x320 into the shared 0x1F000080 buffer) stay 1:1.
 * A separate static (not a field of R): save states restore static data by symbol. */
static int g_ws_rows = 400;
/* portrait 5:3 = the top screen's shape (240x400, and the 480x800 sources of anti-aliased
 * transfers): every projection with the top screen's aspect is widened (0057F6C0), so every target
 * of that shape is drawn wide too */
static int surf_wide_shape(const Surface *s) { return s->w >= 120 && s->w * 5 == s->h * 3; }
static int sph(const Surface *s) { return s->ph > 0 ? s->ph : s->h; }
/* what each program last received (upload_uniforms skips unchanged uniforms: every GL call costs
 * a TLS lookup in the driver, which glibc makes expensive on i386 - BOOT_LOG 160ad). Not in
 * Program: R is part of save states, its layout must stay. Index: progs, then variants. */
typedef struct {
    uint8_t sh_valid;
    float sh_c[RENDER_VS_FLOATS * 4];
    GLint sh_b, sh_src[24], sh_cmb[24], sh_buf[2], sh_at[4], sh_fog[2], sh_tc[4];
    float sh_k[24], sh_bufcol[4], sh_fogc[3], sh_ws;
} UniShadow;
static UniShadow *g_ush;   /* RPROG_COUNT + RENDER_PROG_VARIANTS entries, allocated on first use */
static float g_cur_fy = 1.0f;
static GLuint g_glprog_bound;   /* the program bound by the renderer (0 = unknown; use_program) */   /* stretch of the viewport last applied (apply_frag) */
/* Outside R (not serialized in save states): O(1) index for R.tex and per-TexEnt LOD-bias cache */
static uint32_t *g_tex_ht;
static size_t g_tex_ht_cap, g_tex_ht_ntex;
static float *g_tex_lodbias;
static size_t g_tex_lodbias_cap;

/* Outside R (not serialized in save states): per-draw GL state shadow (T1-6) */
static int g_no_glshadow = -1;
static int glshadow_disabled(void) {
    if (g_no_glshadow < 0) g_no_glshadow = getenv("ALBW_NO_GLSHADOW") != NULL;
    return g_no_glshadow;
}

static bool g_gl_fbo_valid;
static GLuint g_gl_fbo;

static bool g_gl_active_tex_valid;
static int g_gl_active_tex;
static bool g_gl_tex2d_valid[8];
static GLuint g_gl_tex2d[8];
static bool g_gl_texcube3_valid;
static GLuint g_gl_texcube3;

typedef struct {
    GLuint tex;
    int ws, wt, mi, ma;
    float lod_bias;
} RtSamplerShadow;
static RtSamplerShadow *g_rt_samp;
static size_t g_nrt_samp, g_caprt_samp;

static bool g_gl_vao_valid;
static GLuint g_gl_vao;
static bool g_gl_rvao_enabled_valid;
static uint16_t g_gl_rvao_enabled;
static uint16_t g_gl_attr_val_valid;
static float g_gl_attr_val[RENDER_MAX_ATTRIBS][4];
static bool g_in_ext_draw;

typedef struct {
    bool valid;
    bool blend_en;
    bool blend_params_valid;
    GLenum eq_rgb, eq_a;
    GLenum src_rgb, dst_rgb, src_a, dst_a;
    bool blend_color_valid;
    uint8_t blend_color[4];
    bool logic_en;
    bool logic_op_valid;
    GLenum logic_op;
    bool depth_test_en;
    bool depth_func_valid;
    GLenum depth_func;
    bool depth_write;
    uint8_t color_mask;
    bool stencil_en;
    bool stencil_params_valid;
    GLenum stencil_func;
    uint8_t stencil_ref, stencil_mask, stencil_write;
    GLenum stencil_fail, stencil_zfail, stencil_zpass;
    bool cull_en;
    bool cull_params_valid;
    GLenum cull_face;
    double depth_near, depth_far;
    bool poly_offset_en;
    bool poly_offset_valid;
    float poly_offset_units;
    bool scissor_en;
    bool scissor_rect_valid;
    int sc[4];
    int vp[4];
} FragGLShadow;
static FragGLShadow g_frag_gl;

static void invalidate_fbo(void) { g_gl_fbo_valid = false; }
static void bind_fbo(GLuint fbo) {
    if (!glshadow_disabled() && g_gl_fbo_valid && g_gl_fbo == fbo) return;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    g_gl_fbo = fbo;
    g_gl_fbo_valid = true;
}

static void invalidate_tex_bindings(void) {
    g_gl_active_tex_valid = false;
    memset(g_gl_tex2d_valid, 0, sizeof g_gl_tex2d_valid);
    g_gl_texcube3_valid = false;
}
static void invalidate_tex_id(GLuint tex) {
    if (!tex) return;
    for (int u = 0; u < 8; u++)
        if (g_gl_tex2d_valid[u] && g_gl_tex2d[u] == tex) g_gl_tex2d_valid[u] = false;
    if (g_gl_texcube3_valid && g_gl_texcube3 == tex) g_gl_texcube3_valid = false;
}
static void set_active_tex(int unit) {
    if (!glshadow_disabled() && g_gl_active_tex_valid && g_gl_active_tex == unit) return;
    glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
    g_gl_active_tex = unit;
    g_gl_active_tex_valid = true;
}
static void bind_tex2d(int unit, GLuint tex) {
    if (!glshadow_disabled() && g_gl_tex2d_valid[unit] && g_gl_tex2d[unit] == tex) return;
    set_active_tex(unit);
    glBindTexture(GL_TEXTURE_2D, tex);
    g_gl_tex2d[unit] = tex;
    g_gl_tex2d_valid[unit] = true;
}
static void bind_texcube3(GLuint tex) {
    if (!glshadow_disabled() && g_gl_texcube3_valid && g_gl_texcube3 == tex) return;
    set_active_tex(3);
    glBindTexture(GL_TEXTURE_CUBE_MAP, tex);
    g_gl_texcube3 = tex;
    g_gl_texcube3_valid = true;
}

static void rt_samp_forget(GLuint tex) {
    if (!tex) return;
    for (size_t i = 0; i < g_nrt_samp; i++) {
        if (g_rt_samp[i].tex == tex) {
            g_rt_samp[i] = g_rt_samp[--g_nrt_samp];
            return;
        }
    }
}
static void rt_samp_init(GLuint tex) {
    if (!tex) return;
    for (size_t i = 0; i < g_nrt_samp; i++) {
        if (g_rt_samp[i].tex == tex) {
            g_rt_samp[i] = (RtSamplerShadow){tex, 0, 0, 3, 1, -1e9f};
            return;
        }
    }
    VEC_PUSH(g_rt_samp, g_nrt_samp, g_caprt_samp);
    g_rt_samp[g_nrt_samp++] = (RtSamplerShadow){tex, 0, 0, 3, 1, -1e9f};
}
static RtSamplerShadow *rt_samp_get(GLuint tex) {
    for (size_t i = 0; i < g_nrt_samp; i++)
        if (g_rt_samp[i].tex == tex) return &g_rt_samp[i];
    VEC_PUSH(g_rt_samp, g_nrt_samp, g_caprt_samp);
    RtSamplerShadow *rs = &g_rt_samp[g_nrt_samp++];
    *rs = (RtSamplerShadow){tex, -1, -1, -1, -1, -1e9f};
    return rs;
}

static void bind_vao(GLuint vao) {
    if (!glshadow_disabled() && g_gl_vao_valid && g_gl_vao == vao) return;
    glBindVertexArray(vao);
    g_gl_vao = vao;
    g_gl_vao_valid = true;
}

static void invalidate_frag_gl(void) {
    g_frag_gl.valid = false;
    g_frag_gl.blend_params_valid = false;
    g_frag_gl.blend_color_valid = false;
    g_frag_gl.logic_op_valid = false;
    g_frag_gl.depth_func_valid = false;
    g_frag_gl.stencil_params_valid = false;
    g_frag_gl.cull_params_valid = false;
    g_frag_gl.poly_offset_valid = false;
    g_frag_gl.scissor_rect_valid = false;
}

static void gl_shadow_invalidate_all(void) {
    g_glprog_bound = 0;
    invalidate_fbo();
    invalidate_tex_bindings();
    g_gl_vao_valid = false;
    g_gl_attr_val_valid = 0;
    invalidate_frag_gl();
}

enum {
    EFT_FRAG_DEPTH = 1 << 0,
    EFT_FRAG_ALPHA = 1 << 1,
    EFT_FRAG_BLEND = 1 << 2,
    EFT_FRAG_CULL = 1 << 3,
    EFT_FRAG_STENCIL = 1 << 4,
};
static int g_eft_frag_mask = -1;
static int eft_frag_mask(void) {
    if (g_eft_frag_mask < 0) {
        const char *e = getenv("ALBW_EFT_FRAG");
        int m = 0;
        if (e) {
            if (strchr(e, 'd')) m |= EFT_FRAG_DEPTH;
            if (strchr(e, 'a')) m |= EFT_FRAG_ALPHA;
            if (strchr(e, 'b')) m |= EFT_FRAG_BLEND;
            if (strchr(e, 'c')) m |= EFT_FRAG_CULL;
            if (strchr(e, 's')) m |= EFT_FRAG_STENCIL;
        }
        g_eft_frag_mask = m;
    }
    return g_eft_frag_mask;
}
float albw_ws_factor(void) { return (float)g_ws_rows / 400.0f; }

typedef struct { GLuint fbo; Surface *c, *d; } FboEnt;

typedef struct {
    uintptr_t mem;
    size_t bytes;
    int w, h, fmt;
    Surface *img;        /* GL image (a colour surface not in the surface list) */
    bool valid;          /* received a transfer */
} Display;

typedef struct { uintptr_t start, end; uint32_t value; int bits; } PendingFill;

typedef struct {
    uintptr_t addr;
    int w, h, fmt, levels;
    bool cube;
    uintptr_t faces[6];
    GLuint tex;
    bool dirty;
    uint64_t hash;
    uint32_t checked_frame, used_frame;
    int p_wrap_s, p_wrap_t, p_min, p_mag; /* last sampler params set */
    int p_maxl, p_minl;                   /* last per-draw LOD range set (-1 none) */
    int up_levels;                        /* levels tex_upload actually stored (<= levels: stops under 8x8) */
    uint8_t pre;                          /* uploaded ahead (tex_prewarm): re-hash all of level 0 at the first real use */
} TexEnt;

typedef struct {
    GLuint prog;
    GLint c, b, tev_src, tev_cmb, tev_const, tev_buf, tev_bufcol, alpha, texcfg, tex[3], texcube, scale;
    GLint ws;   /* u_ws: widescreen stretch of the current viewport (layout shader keeps HUD 1:1) */
    GLint fog, fog_color, fog_lut;
    bool fl;           /* fragment lighting compiled in */
    FLLoc fll;
} Program;

typedef struct { uintptr_t key; int prog, variant; } ProgAlias;

static struct {
    bool ready, failed;
    int scale;                       /* internal resolution multiplier */
    int scanout_mode;                /* 0 auto, 1 direct, 2 rot, 3 rotflip */

    Surface **surf; size_t nsurf, capsurf;
    FboEnt *fbos; size_t nfbo, capfbo;
    Display *disp; size_t ndisp, capdisp;
    PendingFill pend[16]; unsigned pend_next;
    TexEnt *tex; size_t ntex, captex;

    /* current pipeline state */
    Surface *cur_c, *cur_d;
    GLuint cur_fbo;
    int vp[4];
    bool scissor; int sc[4];
    RFragState frag; bool frag_dirty;
    struct { uint8_t mode, flip; float rgb[3]; uint32_t key, tex_key; GLuint tex; } fog;
    RTexUnit unit[3]; int tex_enable, tex2_tc1;
    RTev tev; bool tev_dirty;
    int prog_id;
    float vsf[RENDER_VS_FLOATS * 4]; bool vsf_dirty;
    uint16_t vsb;
    struct { uintptr_t ptr; int type, count, stride; bool array; float k[4]; } attr[RENDER_MAX_ATTRIBS];

    Program progs[RPROG_COUNT];
    Program variants[RENDER_PROG_VARIANTS];  /* RPROG_H3D_DEFAULT variants (extension GLSL) */
    int prog_variant;
    RenderExt ext;
    ProgAlias *alias; size_t nalias, capalias;
    GLuint scan_prog, vao, vbo, ibo;
    size_t vbo_off, ibo_off;
    GLint scan_rot;

    uint32_t frame;
    RStats st;
} R = {.scale = 1};

#define STREAM_BYTES (8u << 20)

/* ================================================================== GLSL */

/* Common fragment program: PICA fixed-function fragment pipeline as uniforms
 * (6 texture-combiner stages + combiner buffer, alpha test). Programs built with FL = 1 (the
 * nw::h3d DefaultShader variants) also evaluate the 3DS fragment lighting (fraglight.c, hand-written
 * GLSL) into the combiner sources fragment primary / secondary; in the others both are 0. */
static const char FS_HEAD[] =
    "in vec4 v_color; in vec4 v_tc0; in vec2 v_tc1; in vec2 v_tc2; in vec3 v_normal; in vec3 v_view;\n"
    "out vec4 o_color;\n"
    "uniform sampler2D tex0, tex1, tex2; uniform samplerCube texcube0;\n"
    "uniform vec4 tev_const[6]; uniform vec4 tev_bufcol; uniform ivec4 alpha_test;\n"
    "#ifndef SPEC\n"   /* a specialised program (spec_program) has these as constants */
    "uniform ivec4 tev_src[6]; uniform ivec4 tev_cmb[6]; uniform ivec2 tev_buf; uniform ivec4 texcfg;\n"
    "#endif\n"
    "uniform ivec2 fog; uniform vec3 fog_color; uniform sampler2D fog_lut;\n";
static const char FS_TEV[] =
    "vec4 t0 = vec4(0.0), t1 = vec4(0.0), t2 = vec4(0.0), prev = vec4(0.0), buf = vec4(0.0), k = vec4(0.0);\n"
    "vec4 fprim = vec4(0.0), fsec = vec4(0.0);\n"
    "vec4 src(int s){\n"
    "  if (s == 0) return clamp(v_color, 0.0, 1.0);\n"
    "  if (s == 1) return fprim; if (s == 2) return fsec;\n"
    "  if (s == 3) return t0; if (s == 4) return t1; if (s == 5) return t2;\n"
    "  if (s == 13) return buf; if (s == 14) return k; if (s == 15) return prev;\n"
    "  return vec4(0.0);\n"
    "}\n"
    "vec3 op_rgb(int o, vec4 v){\n"
    "  if (o == 0) return v.rgb; if (o == 1) return 1.0 - v.rgb;\n"
    "  if (o == 2) return vec3(v.a); if (o == 3) return vec3(1.0 - v.a);\n"
    "  if (o == 4) return vec3(v.r); if (o == 5) return vec3(1.0 - v.r);\n"
    "  if (o == 8) return vec3(v.g); if (o == 9) return vec3(1.0 - v.g);\n"
    "  if (o == 12) return vec3(v.b); if (o == 13) return vec3(1.0 - v.b);\n"
    "  return v.rgb;\n"
    "}\n"
    "float op_a(int o, vec4 v){\n"
    "  if (o == 0) return v.a; if (o == 1) return 1.0 - v.a; if (o == 2) return v.r; if (o == 3) return 1.0 - v.r;\n"
    "  if (o == 4) return v.g; if (o == 5) return 1.0 - v.g; if (o == 6) return v.b; if (o == 7) return 1.0 - v.b;\n"
    "  return v.a;\n"
    "}\n"
    "vec3 cmb3(int c, vec3 a, vec3 b, vec3 d){\n"
    "  if (c == 0) return a; if (c == 1) return a * b; if (c == 2) return min(a + b, 1.0);\n"
    "  if (c == 3) return clamp(a + b - 0.5, 0.0, 1.0); if (c == 4) return a * d + b * (1.0 - d);\n"
    "  if (c == 5) return max(a - b, 0.0); if (c == 6 || c == 7) return vec3(clamp(4.0 * dot(a - 0.5, b - 0.5), 0.0, 1.0));\n"
    "  if (c == 8) return min(a * b + d, 1.0); if (c == 9) return min(a + b, 1.0) * d;\n"
    "  return a;\n"
    "}\n"
    "float cmb1(int c, float a, float b, float d){\n"
    "  if (c == 0) return a; if (c == 1) return a * b; if (c == 2) return min(a + b, 1.0);\n"
    "  if (c == 3) return clamp(a + b - 0.5, 0.0, 1.0); if (c == 4) return a * d + b * (1.0 - d);\n"
    "  if (c == 5) return max(a - b, 0.0); if (c == 8) return min(a * b + d, 1.0); if (c == 9) return min(a + b, 1.0) * d;\n"
    "  return a;\n"
    "}\n"
    "bool test(int f, int a, int r){\n"
    "  if (f == 0) return false; if (f == 1) return true; if (f == 2) return a == r; if (f == 3) return a != r;\n"
    "  if (f == 4) return a < r; if (f == 5) return a <= r; if (f == 6) return a > r; return a >= r;\n"
    "}\n"
    "void main(){\n"
    "  t0 = vec4(0.0); t1 = vec4(0.0); t2 = vec4(0.0);\n"
    "  if ((texcfg.x & 1) != 0) {\n"
    "    if (texcfg.z == 1) t0 = texture(texcube0, v_tc0.xyz);\n"
    "    else if (texcfg.z == 2) t0 = textureProj(tex0, v_tc0.xyw);\n"
    "    else t0 = texture(tex0, v_tc0.xy);\n"
    "  }\n"
    "  if ((texcfg.x & 2) != 0) t1 = texture(tex1, v_tc1);\n"
    "  if ((texcfg.x & 4) != 0) t2 = texture(tex2, texcfg.y != 0 ? v_tc1 : v_tc2);\n"
    "#if FL\n"
    "  fl_compute(t0, t1, t2, fprim, fsec);\n"
    "#endif\n"
    "  prev = vec4(0.0); buf = tev_bufcol; vec4 next = tev_bufcol;\n"   /* the buffer starts as the buffer colour (0xFD), stage 0 included */
    "  for (int i = 0; i < 6; i++) {\n"
    "    ivec4 s = tev_src[i]; ivec4 m = tev_cmb[i]; k = tev_const[i];\n"
    "    vec3 a = op_rgb(s.z & 15, src(s.x & 15)), b = op_rgb(s.z >> 4 & 15, src(s.x >> 4 & 15)),\n"
    "         c = op_rgb(s.z >> 8 & 15, src(s.x >> 8 & 15));\n"
    "    float aa = op_a(s.w & 15, src(s.y & 15)), ab = op_a(s.w >> 4 & 15, src(s.y >> 4 & 15)),\n"
    "          ac = op_a(s.w >> 8 & 15, src(s.y >> 8 & 15));\n"
    "    vec3 rgb = min(cmb3(m.x, a, b, c) * float(1 << m.z), 1.0);\n"
    "    float al = (m.x == 7) ? rgb.r : min(cmb1(m.y, aa, ab, ac) * float(1 << m.w), 1.0);\n"
    "    prev = vec4(rgb, al);\n"
    "    buf = next;\n"
    "    if (i < 4 && ((tev_buf.x >> i) & 1) != 0) next.rgb = prev.rgb;\n"
    "    if (i < 4 && ((tev_buf.y >> i) & 1) != 0) next.a = prev.a;\n"
    "  }\n"
    "  if (alpha_test.x != 0 && !test(alpha_test.y, int(prev.a * 255.0 + 0.5), alpha_test.z)) discard;\n"
    /* PICA fog (register 0xE0 mode 5): factor from the 128-entry LUT indexed by the window depth
       (flipped when 0xE0 bit 16 is set), colour = mix(fog colour, colour, factor); alpha kept */
    "  if (fog.x == 5) {\n"
    "    float z = clamp(fog.y != 0 ? 1.0 - gl_FragCoord.z : gl_FragCoord.z, 0.0, 1.0) * 128.0;\n"
    "    float zi = min(floor(z), 127.0);\n"
    "    vec2 e = texelFetch(fog_lut, ivec2(int(zi), 0), 0).rg;\n"
    "    prev.rgb = mix(fog_color, prev.rgb, clamp(e.x + e.y * (z - zi), 0.0, 1.0));\n"
    "  }\n"
    "  o_color = prev;\n"
    /* debug (ALBW_FS_DEBUG): 1 texture 0, 2 vertex colour, 3 fragment-lighting diffuse */
    "#if DBGOUT == 1 && FL\n  if (texcfg.x != 0) o_color = vec4(t0.rgb, 1.0);\n#elif DBGOUT == 2 && FL\n  if (texcfg.x != 0) o_color = vec4(v_color.rgb, 1.0);\n"
    "#elif DBGOUT == 4 && FL\n  if (texcfg.x != 0) o_color = vec4(fract(v_tc0.xy), 0.0, 1.0);\n#elif DBGOUT == 5 && FL\n  if (texcfg.x != 0) o_color = vec4(t0.aaa, 1.0);\n"
    "#elif DBGOUT == 6 && FL\n  if (texcfg.x != 0) o_color = vec4(fsec.rgb, 1.0);\n"
    "#elif DBGOUT == 7 && FL\n  if (texcfg.x != 0) o_color = vec4(vec3(fract(gl_FragCoord.z * 256.0)), 1.0);\n"
    "#elif DBGOUT == 3 && FL\n  if (texcfg.x != 0) o_color = vec4(fprim.rgb, 1.0);\n#endif\n"
    "}\n";

/* Vertex programs: same interface as the PICA shaders they stand for (see SHADERS.md): float
 * uniform registers c[0..95] (rows of matrices as the game uploads them), bool uniforms b, input
 * registers v0..v11. pica_out() converts PICA clip space (z in [-w, 0]) to GL. */
#define VS_HEAD \
    "#version 330 core\n" \
    "layout(location = 0) in vec4 v0; layout(location = 1) in vec4 v1; layout(location = 2) in vec4 v2;\n" \
    "layout(location = 3) in vec4 v3; layout(location = 4) in vec4 v4; layout(location = 5) in vec4 v5;\n" \
    "layout(location = 6) in vec4 v6; layout(location = 7) in vec4 v7;\n" \
    "uniform vec4 c[96]; uniform int b;\n" \
    "out vec4 v_color; out vec4 v_tc0; out vec2 v_tc1; out vec2 v_tc2; out vec3 v_normal; out vec3 v_view;\n" \
    "vec4 pica_out(vec4 p){ return vec4(p.x, p.y, -(2.0 * p.z + p.w), p.w); }\n" \
    "vec4 m4(int r, vec4 v){ return vec4(dot(c[r], v), dot(c[r + 1], v), dot(c[r + 2], v), dot(c[r + 3], v)); }\n" \
    "vec3 m3(int r, vec4 v){ return vec3(dot(c[r], v), dot(c[r + 1], v), dot(c[r + 2], v)); }\n"

/* RPROG_CLIP: v0 clip position, v1 colour (0..1), v2 uv0 */
static const char VS_CLIP[] = VS_HEAD
    "void main(){ gl_Position = pica_out(v0); v_color = v1; v_tc0 = vec4(v2.xy, 0.0, 1.0);\n"
    "  v_tc1 = v2.xy; v_tc2 = v2.xy; v_normal = vec3(0.0, 0.0, 1.0); v_view = vec3(0.0); }\n";

/* Generic "projection (c0-c3) x modelview (c4-c6, 3x4)" program: provisional body for the game
 * programs until each one is written by hand from SHADERS.md. v0 position, v1 colour (0..255
 * bytes or 0..1 floats: c7.x = colour scale, 0 means 1), v2 uv0, v3 uv1. */
static const char VS_MVP[] = VS_HEAD
    "void main(){ vec4 p = vec4(m3(4, vec4(v0.xyz, 1.0)), 1.0); gl_Position = pica_out(m4(0, p));\n"
    "  float cs = c[7].x != 0.0 ? c[7].x : 1.0; v_color = v1 * cs; v_tc0 = vec4(v2.xy, 0.0, 1.0);\n"
    "  v_tc1 = v3.xy; v_tc2 = v3.xy; v_normal = vec3(0.0, 0.0, 1.0); v_view = -p.xyz; }\n";

static const char *VS_SRC[RPROG_COUNT] = { /* RPROG_H3D_DEFAULT: extension GLSL when registered */
    [RPROG_CLIP] = VS_CLIP,
    [RPROG_GR_DEFAULT] = VS_MVP,
    [RPROG_FONT_RECT] = RENDER_VS_FONT_RECT,
    [RPROG_H3D_DEFAULT] = VS_MVP,
    [RPROG_PRIMITIVE] = RENDER_VS_PRIMITIVE,   /* prim.c */
    [RPROG_EFT] = RENDER_VS_EFT,               /* effects.c */
};

/* ================================================================== GL setup */

void h3d_init(void) __attribute__((weak));   /* render/h3d.c: eager registration before startup prewarm */

static int g_fs_debug = -1;
static int fs_debug_mode(void) {
    if (g_fs_debug < 0) {
        const char *e = getenv("ALBW_FS_DEBUG");
        g_fs_debug = e ? atoi(e) : 0;
    }
    return g_fs_debug;
}

static int g_desktop_fl_on_only = -1;
static int spec_desktop_fl_on_only(void) {
    if (g_desktop_fl_on_only < 0)
        g_desktop_fl_on_only = (!g_gl_es && !getenv("ALBW_SPEC_FULL_FL")) ? 1 : 0;
    return g_desktop_fl_on_only;
}

/* fragment program source (FL: with the fragment-lighting GLSL; spec: constants of a specialised
 * program, spec_program, or NULL) */
static char *fs_source(bool fl, const char *spec) {
    size_t n = strlen(FS_HEAD) + strlen(FS_TEV) + strlen(RENDER_FS_FRAGLIGHT) + (spec ? strlen(spec) : 0) + 64;
    char *s = xrealloc(NULL, n);
    snprintf(s, n, "#version 330 core\n#define FL %d\n#define DBGOUT %d\n%s%s%s%s", fl ? 1 : 0, fs_debug_mode(),
             spec ? spec : "", FS_HEAD, fl ? RENDER_FS_FRAGLIGHT : "", FS_TEV);
    return s;
}

#define FL_LUT_UNIT 4   /* texture unit of the fragment-lighting LUT texture */
#define FOG_LUT_UNIT 6  /* texture unit of the fog LUT (128 x 1 RG32F) */

typedef struct SpecProg SpecProg;
static UniShadow *spec_shadow(const Program *p);
static UniShadow *ush_of(const Program *p) {
    UniShadow *sp = spec_shadow(p);
    if (sp) return sp;
    if (!g_ush) {
        g_ush = calloc(RPROG_COUNT + RENDER_PROG_VARIANTS, sizeof *g_ush);
        if (!g_ush) abort();
    }
    ptrdiff_t i = p - R.progs;
    if (i < 0 || i >= RPROG_COUNT) i = RPROG_COUNT + (p - R.variants);
    return &g_ush[i];
}

static void program_init_locs(Program *p, GLuint prog, bool fl) {
    p->prog = prog;
    p->fl = fl;
    GLuint g = p->prog;
    glUseProgram(g);
    g_glprog_bound = g;
    ush_of(p)->sh_valid = 0;
    p->c = glGetUniformLocation(g, "c");
    p->b = glGetUniformLocation(g, "b");
    p->tev_src = glGetUniformLocation(g, "tev_src");
    p->tev_cmb = glGetUniformLocation(g, "tev_cmb");
    p->tev_const = glGetUniformLocation(g, "tev_const");
    p->tev_buf = glGetUniformLocation(g, "tev_buf");
    p->tev_bufcol = glGetUniformLocation(g, "tev_bufcol");
    p->alpha = glGetUniformLocation(g, "alpha_test");
    p->texcfg = glGetUniformLocation(g, "texcfg");
    p->scale = glGetUniformLocation(g, "res_scale");
    p->ws = glGetUniformLocation(g, "u_ws");
    p->fog = glGetUniformLocation(g, "fog");
    p->fog_color = glGetUniformLocation(g, "fog_color");
    p->fog_lut = glGetUniformLocation(g, "fog_lut");
    if (p->fog_lut >= 0) glUniform1i(p->fog_lut, FOG_LUT_UNIT);
    static const char *tn[3] = {"tex0", "tex1", "tex2"};
    for (int i = 0; i < 3; i++) {
        p->tex[i] = glGetUniformLocation(g, tn[i]);
        if (p->tex[i] >= 0) glUniform1i(p->tex[i], i);
    }
    p->texcube = glGetUniformLocation(g, "texcube0");
    if (p->texcube >= 0) glUniform1i(p->texcube, 3);
    if (fl) {
        fraglight_locations(g, &p->fll);
        if (p->fll.lut >= 0) glUniform1i(p->fll.lut, FL_LUT_UNIT);
    }
}

unsigned long render_variant_builds;   /* h3d program variants compiled so far (frame-time debug) */
static char *g_variant_vs[RENDER_PROG_VARIANTS];   /* their vertex sources */
static GLuint g_base_vs_obj[RPROG_COUNT + RENDER_PROG_VARIANTS];   /* reusable compiled VS objects per base_id */

/* Persistent compiled GL program binary cache (programs.bin, sibling of programs.cache) */
static ProgCache *g_prog_cache;
static char g_prog_bin_path[1100];
static uint64_t g_prog_env_hash;
static uint8_t *g_bin_scratch;
static size_t g_bin_scratch_cap;

_Static_assert(1 + sizeof(SpecKey) == 265, "spec binary cache key must be 265 bytes");

static void prog_bin_key_base(uint8_t out[5], int32_t base_id) {
    uint32_t u = (uint32_t)base_id;
    out[0] = 0;
    out[1] = (uint8_t)(u & 0xFFu);
    out[2] = (uint8_t)((u >> 8) & 0xFFu);
    out[3] = (uint8_t)((u >> 16) & 0xFFu);
    out[4] = (uint8_t)((u >> 24) & 0xFFu);
}

static void prog_bin_key_spec(uint8_t out[1 + sizeof(SpecKey)], const SpecKey *k) {
    out[0] = 1;
    memcpy(out + 1, k, sizeof *k);
}

static uint64_t hash_mix(uint64_t acc, const void *data, size_t len) {
    uint64_t pair[2] = {acc, prog_cache_fnv1a(data, len)};
    return prog_cache_fnv1a(pair, sizeof pair);
}

static uint64_t hash_mix_str(uint64_t acc, const char *s) {
    if (!s) s = "";
    return hash_mix(acc, s, strlen(s) + 1);
}

static void spec_fs_defines(const SpecKey *k, bool has_fl, int desktop_fl_on_only, char *spec, size_t cap);

static uint64_t compute_prog_env_hash(void) {
    uint64_t h = 0xCBF29CE484222325ULL;
    h = hash_mix_str(h, FS_HEAD);
    h = hash_mix_str(h, FS_TEV);
    h = hash_mix_str(h, RENDER_FS_FRAGLIGHT);
    for (int i = 0; i < RPROG_COUNT; i++) h = hash_mix_str(h, VS_SRC[i]);
    if (R.ext.h3d_vs_body) h = hash_mix_str(h, R.ext.h3d_vs_body);
    else h = hash_mix_str(h, "<no-h3d-vs>");
    if (R.ext.h3d_defines) {
        char def[512];
        for (int p = 0; p < 4; p++)
            for (int l = 0; l < 3; l++)
                for (int s = 0; s < 5; s++) {
                    int v = s | (l << 3) | (p << 5);
                    if (v >= RENDER_PROG_VARIANTS) continue;
                    int32_t vi = (int32_t)v;
                    h = hash_mix(h, &vi, sizeof vi);
                    def[0] = '\0';
                    R.ext.h3d_defines(v, def, sizeof def);
                    h = hash_mix_str(h, def);
                }
    } else {
        h = hash_mix_str(h, "<no-h3d-def>");
    }
    /* Hash actual generated fragment sources (base + FL-off spec + FL-on spec) so edits to
     * fs_source() or spec_fs_defines() invalidate programs.bin automatically without relying
     * on a hand-bumped tag. */
    int fl_on_only = spec_desktop_fl_on_only();
    char *sample_src = fs_source(false, NULL);
    h = hash_mix_str(h, sample_src);
    free(sample_src);
    SpecKey sample_key;
    memset(&sample_key, 0, sizeof sample_key);
    sample_key.src[0] = 0x3F0;
    sample_key.cmb[0] = 1;
    sample_key.buf[0] = 0x3;
    sample_key.tc[0] = 0x7;
    char sample_def[1536];
    spec_fs_defines(&sample_key, true, fl_on_only, sample_def, sizeof sample_def);
    sample_src = fs_source(true, sample_def);
    h = hash_mix_str(h, sample_src);
    free(sample_src);
    sample_key.fl[0] = 1;
    sample_key.fl[1] = 0x3F;
    sample_key.fl[2] = 0x157;
    sample_key.fl[3] = 0x15;
    sample_key.fl[4] = 1;
    spec_fs_defines(&sample_key, true, fl_on_only, sample_def, sizeof sample_def);
    sample_src = fs_source(true, sample_def);
    h = hash_mix_str(h, sample_src);
    free(sample_src);
    h = hash_mix_str(h, ALBW_ES_REWRITE_VER);
    int32_t cfg[5] = {
        (int32_t)fl_on_only,
        (int32_t)(g_gl_es ? 1 : 0),
        (int32_t)fs_debug_mode(),
        (int32_t)RPROG_COUNT,
        (int32_t)RENDER_PROG_VARIANTS,
    };
    h = hash_mix(h, cfg, sizeof cfg);
    const char *vendor = (const char *)glGetString(GL_VENDOR);
    const char *renderer = (const char *)glGetString(GL_RENDERER);
    const char *version = (const char *)glGetString(GL_VERSION);
    return prog_cache_env_hash(vendor, renderer, version, h);
}

static GLuint prog_cache_try_load(const void *key, uint32_t key_len, int *out_rejected) {
    if (out_rejected) *out_rejected = 0;
    if (!g_prog_cache || !gl_program_binary_supported()) return 0;
    uint32_t fmt = 0, blen = 0;
    const uint8_t *blob = prog_cache_find(g_prog_cache, key, key_len, &fmt, &blen);
    if (!blob || blen == 0) return 0;
    GLuint p = glCreateProgram();
    if (!p) return 0;   /* GL OOM / context error: do not invalidate or count as driver rejection */
    if (!gl_load_program_binary(p, (GLenum)fmt, blob, (GLsizei)blen)) {
        gl_delete_program(p);
        prog_cache_invalidate(g_prog_cache, key, key_len);
        if (out_rejected) *out_rejected = 1;
        return 0;
    }
    return p;
}

static void prog_cache_save_program(GLuint prog, const void *key, uint32_t key_len) {
    if (!g_prog_cache || !prog || !gl_program_binary_supported()) return;
    if (!g_bin_scratch_cap) {
        g_bin_scratch_cap = 256u * 1024u;
        g_bin_scratch = xrealloc(NULL, g_bin_scratch_cap);
    }
    GLsizei len = 0;
    GLenum fmt = 0;
    if (!gl_get_program_binary(prog, (GLsizei)g_bin_scratch_cap, &len, &fmt, g_bin_scratch)) {
        if (len <= 0 || (uint32_t)len > PROG_CACHE_MAX_BIN_LEN) return;
        if ((size_t)len > g_bin_scratch_cap) {
            size_t nc = g_bin_scratch_cap;
            while (nc < (size_t)len) nc *= 2;
            g_bin_scratch = xrealloc(g_bin_scratch, nc);
            g_bin_scratch_cap = nc;
        }
        if (!gl_get_program_binary(prog, (GLsizei)g_bin_scratch_cap, &len, &fmt, g_bin_scratch)) return;
    }
    if (len > 0) prog_cache_add(g_prog_cache, key, key_len, (uint32_t)fmt, g_bin_scratch, (uint32_t)len);
}

static int g_prog_cache_reset_tried;

static void prog_cache_maybe_reset(int *bin_hits, int *bin_fails) {
    if (!g_prog_cache || !bin_hits || !bin_fails || g_prog_cache_reset_tried) return;
    if (*bin_hits != 0 || *bin_fails < 8) return;
    g_prog_cache_reset_tried = 1;
    rlog("program binary cache rejected by driver (%d fails, 0 hits): resetting %s", *bin_fails, g_prog_bin_path);
    prog_cache_close(g_prog_cache);
    g_prog_cache = NULL;
    (void)remove(g_prog_bin_path);
    g_prog_cache = prog_cache_open(g_prog_bin_path, g_prog_env_hash, 0, NULL);
    if (!g_prog_cache) return;
    if (prog_cache_count(g_prog_cache) > 0) {
        /* Unwritable/read-only file could not be replaced; disable binary cache for this run. */
        prog_cache_close(g_prog_cache);
        g_prog_cache = NULL;
        return;
    }
    *bin_fails = 0;
    uint8_t bkey[5];
    for (int i = 0; i < RPROG_COUNT; i++) {
        if (!R.progs[i].prog) continue;
        prog_bin_key_base(bkey, i);
        prog_cache_save_program(R.progs[i].prog, bkey, sizeof bkey);
    }
    for (int v = 0; v < RENDER_PROG_VARIANTS; v++) {
        if (!R.variants[v].prog) continue;
        prog_bin_key_base(bkey, RPROG_COUNT + v);
        prog_cache_save_program(R.variants[v].prog, bkey, sizeof bkey);
    }
}

static const char *variant_vs_src(int v) {
    if (v < 0 || v >= RENDER_PROG_VARIANTS) return NULL;
    if (!g_variant_vs[v]) {
        if (!R.ext.h3d_vs_body || !R.ext.h3d_defines) return NULL;
        char def[512];
        R.ext.h3d_defines(v, def, sizeof def);
        size_t n = strlen(def) + strlen(R.ext.h3d_vs_body) + 32;
        char *src = xrealloc(NULL, n);
        snprintf(src, n, "#version 330 core\n%s\n%s", def, R.ext.h3d_vs_body);
        g_variant_vs[v] = src;
    }
    return g_variant_vs[v];
}

static const char *base_vs_by_id(int base_id) {
    if (base_id >= 0 && base_id < RPROG_COUNT) return VS_SRC[base_id];
    if (base_id >= RPROG_COUNT && base_id < RPROG_COUNT + RENDER_PROG_VARIANTS)
        return variant_vs_src(base_id - RPROG_COUNT);
    return NULL;
}

static GLuint base_vs_obj(int base_id) {
    if (base_id < 0 || base_id >= RPROG_COUNT + RENDER_PROG_VARIANTS) return 0;
    if (g_base_vs_obj[base_id]) return g_base_vs_obj[base_id];
    const char *vs = base_vs_by_id(base_id);
    if (!vs) return 0;
    GLuint s = gl_shader_start(GL_VERTEX_SHADER, vs);
    gl_shader_finish(s, vs, 1);
    g_base_vs_obj[base_id] = s;
    return s;
}

static void program_build(int id, int *bin_hits, int *bin_fails) {
    uint8_t bkey[5];
    prog_bin_key_base(bkey, id);
    int rejected = 0;
    GLuint prog = prog_cache_try_load(bkey, sizeof bkey, &rejected);
    if (prog) {
        program_init_locs(&R.progs[id], prog, false);
        if (bin_hits) (*bin_hits)++;
        return;
    }
    if (rejected && bin_fails) {
        (*bin_fails)++;
        prog_cache_maybe_reset(bin_hits, bin_fails);
    }
    GLuint vs_obj = base_vs_obj(id);
    char *fs_src = fs_source(false, NULL);
    GLuint fs_obj = gl_shader_start(GL_FRAGMENT_SHADER, fs_src);
    gl_shader_finish(fs_obj, fs_src, 1);
    free(fs_src);
    prog = gl_program_start(vs_obj, fs_obj, g_prog_cache != NULL);
    gl_program_finish(prog, vs_obj, fs_obj, 1);
    program_init_locs(&R.progs[id], prog, false);
    prog_cache_save_program(prog, bkey, sizeof bkey);
}

/* Async in-flight H3D base variant compile (1 at a time in variant_prewarm_step) */
static int g_var_pend_v = -1;
static GLuint g_var_pend_prog;
static GLuint g_var_pend_fs;

static void variant_finalize_pending(void) {
    int v = g_var_pend_v;
    GLuint prog = g_var_pend_prog;
    GLuint fs_obj = g_var_pend_fs;
    g_var_pend_v = -1;
    g_var_pend_prog = 0;
    g_var_pend_fs = 0;
    if (v < 0 || v >= RENDER_PROG_VARIANTS || !prog) {
        if (fs_obj) glDeleteShader(fs_obj);
        return;
    }
    GLuint vs_obj = base_vs_obj(RPROG_COUNT + v);
    gl_shader_finish(fs_obj, NULL, 1);
    gl_program_finish(prog, vs_obj, fs_obj, 1);
    program_init_locs(&R.variants[v], prog, true);
    uint8_t bkey[5];
    prog_bin_key_base(bkey, RPROG_COUNT + v);
    prog_cache_save_program(prog, bkey, sizeof bkey);
    render_variant_builds++;
    if (g_trace) rlog("built h3d program variant %d (async)", v);
}

static Program *build_variant(int v);
/* the program for the current prog id / variant (extension variants compiled on first use) */
static void use_program(GLuint prog) {
    if (prog != g_glprog_bound) { glUseProgram(prog); g_glprog_bound = prog; }
}

static Program *cur_program(void) {
    if (R.prog_id != RPROG_H3D_DEFAULT || !R.ext.h3d_vs_body || !R.ext.h3d_defines) return &R.progs[R.prog_id];
    int v = R.prog_variant >= 0 && R.prog_variant < RENDER_PROG_VARIANTS ? R.prog_variant : 0;
    return build_variant(v);
}

/* compile h3d program variant v if not done yet (first use, or the per-frame pre-build) */
static Program *build_variant(int v) {
    Program *p = &R.variants[v];
    if (p->prog) return p;
    if (g_var_pend_v == v && g_var_pend_prog) {
        variant_finalize_pending();
        return p;
    }
    uint8_t bkey[5];
    prog_bin_key_base(bkey, RPROG_COUNT + v);
    GLuint prog = prog_cache_try_load(bkey, sizeof bkey, NULL);
    if (prog) {
        program_init_locs(p, prog, true);
        render_variant_builds++;
        if (g_trace) rlog("loaded h3d program variant %d from binary cache", v);
        return p;
    }
    GLuint vs_obj = base_vs_obj(RPROG_COUNT + v);
    char *fs_src = fs_source(true, NULL);
    GLuint fs_obj = gl_shader_start(GL_FRAGMENT_SHADER, fs_src);
    gl_shader_finish(fs_obj, fs_src, 1);
    free(fs_src);
    prog = gl_program_start(vs_obj, fs_obj, g_prog_cache != NULL);
    gl_program_finish(prog, vs_obj, fs_obj, 1);
    program_init_locs(p, prog, true);
    prog_cache_save_program(prog, bkey, sizeof bkey);
    render_variant_builds++;
    if (g_trace) rlog("built h3d program variant %d", v);
    return p;
}

static __attribute__((noinline)) void variant_prewarm_step(void) {
    static int off = -1, next;
    if (off < 0) off = getenv("ALBW_NO_PREWARM") != NULL;
    if (off || !R.ext.h3d_vs_body || !R.ext.h3d_defines) return;

    if (g_var_pend_v >= 0 && g_var_pend_prog) {
        if (!gl_program_poll_ready(g_var_pend_prog)) return;
        variant_finalize_pending();
        glUseProgram(0);
        g_glprog_bound = 0;
    }

    while (next < 5 * 3 * 4) {
        int skin = next % 5, light = (next / 5) % 3, prog_idx = next / 15;
        next++;
        int v = skin | light << 3 | prog_idx << 5;
        if (v >= RENDER_PROG_VARIANTS || R.variants[v].prog) continue;
        if (gl_has_parallel_compile()) {
            uint8_t bkey[5];
            prog_bin_key_base(bkey, RPROG_COUNT + v);
            GLuint bin_prog = prog_cache_try_load(bkey, sizeof bkey, NULL);
            if (bin_prog) {
                program_init_locs(&R.variants[v], bin_prog, true);
                render_variant_builds++;
                glUseProgram(0);
                g_glprog_bound = 0;
                break;
            }
            GLuint vs_obj = base_vs_obj(RPROG_COUNT + v);
            if (!vs_obj) break;
            char *fs_src = fs_source(true, NULL);
            GLuint fs_obj = gl_shader_start(GL_FRAGMENT_SHADER, fs_src);
            free(fs_src);
            if (!fs_obj) break;
            GLuint prog = gl_program_start(vs_obj, fs_obj, g_prog_cache != NULL);
            if (!prog) {
                glDeleteShader(fs_obj);
                break;
            }
            g_var_pend_v = v;
            g_var_pend_prog = prog;
            g_var_pend_fs = fs_obj;
            break;
        } else {
            build_variant(v);
            glUseProgram(0);
            g_glprog_bound = 0;
            break;
        }
    }
}

/* ---------------------------------------------------------------- specialised fragment programs
 * The common fragment program evaluates the six combiner stages from uniforms, with a branch per
 * source / operand / combiner choice for every pixel. On tiling mobile GPUs (Adreno) that program
 * was nearly all of the frame's GPU time: AYN Thor / Retroid Pocket 5 gameplay, 1x, 76% GPU busy,
 * 4% with a fragment program that only samples texture 0. A specialised program has the stage
 * set-up (sources, operands, combiners, scales, buffer updates) and the texture configuration as
 * constants, so the compiler unrolls the stages and drops the branches (as Citra / Azahar generate
 * a program per combiner set-up). On desktop GL (unless ALBW_SPEC_FULL_FL=1), active fragment
 * lighting collapses into one FL_ON variant per TEV set-up with fl_cfg/fl_in kept as uniforms,
 * cutting shader permutations dramatically; on GL ES (or ALBW_SPEC_FULL_FL=1) fl_cfg/fl_in are
 * baked as constants too. Colours, lights, the alpha test, fog and the vertex side stay uniforms.
 * ALBW_NO_SPEC=1 keeps the common ubershader. */
struct SpecProg {
    Program p;      /* first: a Program * of a specialised program points at its SpecProg */
    UniShadow sh;
    const Program *base;
    SpecKey key;
    SpecKey disk_key;
    GLuint pending_prog;
    GLuint pending_fs;
    SpecProg *next;
};
#define SPEC_BUCKETS 2048
static SpecProg *g_spec[SPEC_BUCKETS];
static SpecProg **g_spec_pending;
static size_t g_spec_npending, g_spec_cappending;
unsigned long render_spec_builds;   /* compiled so far (frame-time debug) */

/* Outside R and Program (not serialized in save states): per-base-program memoization for spec_program() (T1-7).
 * Tier 1 checks monotonic state/cache generations + live R.unit[0].type (skips key build/canon/hash).
 * Tier 2 checks last canonicalized SpecKey per base_id (skips hash + bucket walk when ops re-emit identical TEV/FL). */
typedef struct {
    uint64_t state_gen;
    uint64_t cache_gen;
    int32_t tc2;
    Program *resolved;
    SpecKey run_key;
    bool key_valid;
} SpecMemo;
static SpecMemo g_spec_memo[RPROG_COUNT + RENDER_PROG_VARIANTS];
static uint64_t g_spec_state_gen = 1;
static uint64_t g_spec_cache_gen = 1;

static UniShadow *spec_shadow(const Program *p) {
    if ((p >= R.progs && p < R.progs + RPROG_COUNT) || (p >= R.variants && p < R.variants + RENDER_PROG_VARIANTS)) return NULL;
    return &((SpecProg *)p)->sh;
}

/* the stage set-up as the common program's uniforms carry it (upload_uniforms) */
static void spec_state(int32_t src[24], int32_t cmb[24], int32_t buf[2], int32_t tc[3]) {
    for (int i = 0; i < 6; i++) {
        const RTevStage *t = &R.tev.stage[i];
        src[i * 4 + 0] = t->src_rgb[0] | t->src_rgb[1] << 4 | t->src_rgb[2] << 8;
        src[i * 4 + 1] = t->src_a[0] | t->src_a[1] << 4 | t->src_a[2] << 8;
        src[i * 4 + 2] = t->op_rgb[0] | t->op_rgb[1] << 4 | t->op_rgb[2] << 8;
        src[i * 4 + 3] = t->op_a[0] | t->op_a[1] << 4 | t->op_a[2] << 8;
        cmb[i * 4 + 0] = t->combine_rgb;
        cmb[i * 4 + 1] = t->combine_a;
        cmb[i * 4 + 2] = t->scale_rgb;
        cmb[i * 4 + 3] = t->scale_a;
    }
    buf[0] = R.tev.buf_update_rgb;
    buf[1] = R.tev.buf_update_a;
    tc[0] = R.tex_enable;
    tc[1] = R.tex2_tc1;
    tc[2] = (R.unit[0].type == 1 || R.unit[0].type == 4) ? 1 : R.unit[0].type == 3 ? 2 : 0;
}

/* base program <-> a number that stays the same between runs (the program cache file) */
static int spec_base_id(const Program *base) {
    if (base >= R.variants && base < R.variants + RENDER_PROG_VARIANTS) return RPROG_COUNT + (int)(base - R.variants);
    return (int)(base - R.progs);
}

static Program *spec_base_from_id(int base_id) {
    if (base_id >= 0 && base_id < RPROG_COUNT) return &R.progs[base_id];
    if (base_id >= RPROG_COUNT && base_id < RPROG_COUNT + RENDER_PROG_VARIANTS)
        return &R.variants[base_id - RPROG_COUNT];
    return NULL;
}

static void spec_fs_defines(const SpecKey *k, bool has_fl, int desktop_fl_on_only, char *spec, size_t cap) {
    int n = snprintf(spec, cap, "#define SPEC 1\nconst ivec4 tev_src[6] = ivec4[6](");
    for (int i = 0; i < 6; i++)
        n += snprintf(spec + n, cap - (size_t)n, "%sivec4(%d,%d,%d,%d)", i ? "," : "",
                      k->src[i * 4], k->src[i * 4 + 1], k->src[i * 4 + 2], k->src[i * 4 + 3]);
    n += snprintf(spec + n, cap - (size_t)n, ");\nconst ivec4 tev_cmb[6] = ivec4[6](");
    for (int i = 0; i < 6; i++)
        n += snprintf(spec + n, cap - (size_t)n, "%sivec4(%d,%d,%d,%d)", i ? "," : "",
                      k->cmb[i * 4], k->cmb[i * 4 + 1], k->cmb[i * 4 + 2], k->cmb[i * 4 + 3]);
    n += snprintf(spec + n, cap - (size_t)n,
                  ");\nconst ivec2 tev_buf = ivec2(%d,%d);\nconst ivec4 texcfg = ivec4(%d,%d,%d,0);\n",
                  k->buf[0], k->buf[1], k->tc[0], k->tc[1], k->tc[2]);
    if (has_fl) {
        if (k->fl[0] == 0) {
            snprintf(spec + n, cap - (size_t)n,
                     "#define SPEC_FL 1\nconst ivec4 fl_cfg = ivec4(0,0,0,0);\n"
                     "const ivec4 fl_in[2] = ivec4[2](ivec4(0,0,0,0),ivec4(0,0,0,0));\n");
        } else if (!desktop_fl_on_only) {
            snprintf(spec + n, cap - (size_t)n,
                     "#define SPEC_FL 1\nconst ivec4 fl_cfg = ivec4(%d,%d,%d,%d);\n"
                     "const ivec4 fl_in[2] = ivec4[2](ivec4(%d,%d,%d,%d),ivec4(%d,%d,%d,%d));\n",
                     k->fl[0], k->fl[1], k->fl[2], k->fl[3],
                     k->fl[4], k->fl[5], k->fl[6], k->fl[7],
                     k->fl[8], k->fl[9], k->fl[10], k->fl[11]);
        }
        /* else: k->fl[0] != 0 && desktop_fl_on_only -> omit #define SPEC_FL so fl_cfg/fl_in stay uniforms */
    }
}

static SpecProg *spec_find_entry(const SpecKey *key, SpecProg ***out_head) {
    uint64_t h = spec_key_hash(key);
    SpecProg **head = &g_spec[h & (SPEC_BUCKETS - 1)];
    if (out_head) *out_head = head;
    for (SpecProg *e = *head; e; e = e->next)
        if (spec_key_equal(&e->key, key)) return e;
    return NULL;
}

static void spec_record_key(const SpecKey *k);

static void spec_finalize_pending(SpecProg *e) {
    GLuint prog = e->pending_prog;
    GLuint fs_obj = e->pending_fs;
    e->pending_prog = 0;
    e->pending_fs = 0;
    if (!prog) {
        if (fs_obj) glDeleteShader(fs_obj);
        return;
    }
    GLuint vs_obj = base_vs_obj(e->key.base_id);
    int fs_ok = gl_shader_finish(fs_obj, NULL, 0);
    int link_ok = gl_program_finish(prog, vs_obj, fs_obj, 0);
    if (fs_ok && link_ok) {
        program_init_locs(&e->p, prog, e->base->fl);
        g_spec_cache_gen++;   /* activate newly finalized specialized program on the next draw */
        spec_record_key(&e->disk_key);
        uint8_t bkey[1 + sizeof(SpecKey)];
        prog_bin_key_spec(bkey, &e->key);
        prog_cache_save_program(prog, bkey, sizeof bkey);
        render_spec_builds++;
        if (g_trace) rlog("specialised fragment program %lu for base %p (async ready)", render_spec_builds, (const void *)e->base);
    } else if (link_ok) {
        gl_delete_program(prog);
    }
}

static __attribute__((noinline)) void spec_poll_pending(void) {
    if (g_spec_npending == 0) return;
    uint64_t t0 = plat_ticks_ns();
    int finalized = 0;
    bool touched = false;
    for (size_t i = 0; i < g_spec_npending;) {
        SpecProg *e = g_spec_pending[i];
        if (!e->pending_prog) {
            if (i + 1 < g_spec_npending)
                memmove(&g_spec_pending[i], &g_spec_pending[i + 1],
                        (g_spec_npending - i - 1) * sizeof *g_spec_pending);
            g_spec_npending--;
            continue;
        }
        if (gl_program_poll_ready(e->pending_prog)) {
            if (i + 1 < g_spec_npending)
                memmove(&g_spec_pending[i], &g_spec_pending[i + 1],
                        (g_spec_npending - i - 1) * sizeof *g_spec_pending);
            g_spec_npending--;
            spec_finalize_pending(e);
            touched = true;
            finalized++;
            if (finalized >= 1 && (plat_ticks_ns() - t0) >= 2000000ull)
                break;
        } else {
            i++;
        }
    }
    if (touched) {
        g_spec_cache_gen++;
        glUseProgram(0);
        g_glprog_bound = 0;
    }
}

static __attribute__((noinline)) Program *spec_program(Program *base) {
    static int off = -1;
    static int no_async = -1;
    if (off < 0) off = getenv("ALBW_NO_SPEC") != NULL;
    if (no_async < 0) no_async = getenv("ALBW_NO_ASYNC_SPEC") != NULL;
    if (off || !base || !base->prog) return base;
    int base_id = spec_base_id(base);
    if (base_id < 0 || base_id >= RPROG_COUNT + RENDER_PROG_VARIANTS) return base;
    if (!base_vs_by_id(base_id)) return base;

    int32_t tc2 = (R.unit[0].type == 1 || R.unit[0].type == 4) ? 1 : R.unit[0].type == 3 ? 2 : 0;
    SpecMemo *m = &g_spec_memo[base_id];
    if (m->state_gen == g_spec_state_gen && m->cache_gen == g_spec_cache_gen &&
        m->tc2 == tc2 && m->resolved) {
        return m->resolved;
    }

    SpecKey disk_key;
    memset(&disk_key, 0, sizeof disk_key);
    disk_key.base_id = base_id;
    spec_state(disk_key.src, disk_key.cmb, disk_key.buf, disk_key.tc);
    if (base->fl) {
        int fl_cfg[4], fl_in[8];
        fraglight_config(fl_cfg, fl_in);
        for (int i = 0; i < 4; i++) disk_key.fl[i] = fl_cfg[i];
        for (int i = 0; i < 8; i++) disk_key.fl[4 + i] = fl_in[i];
    }

    int dbg = fs_debug_mode();
    int fl_on_only = spec_desktop_fl_on_only();
    if (dbg == 0) spec_key_canonicalize(&disk_key, base->fl ? 1 : 0, 0);
    SpecKey run_key = disk_key;
    if (dbg == 0 && fl_on_only) spec_key_canonicalize(&run_key, base->fl ? 1 : 0, 1);

    if (m->key_valid && m->cache_gen == g_spec_cache_gen &&
        spec_key_equal(&m->run_key, &run_key) && m->resolved) {
        m->state_gen = g_spec_state_gen;
        m->tc2 = tc2;
        return m->resolved;
    }

    SpecProg **head = NULL;
    SpecProg *e = spec_find_entry(&run_key, &head);
    if (e) {
        Program *res = e->p.prog ? &e->p : base;
        m->state_gen = g_spec_state_gen;
        m->cache_gen = g_spec_cache_gen;
        m->tc2 = tc2;
        m->resolved = res;
        m->run_key = run_key;
        m->key_valid = true;
        return res;
    }

    uint8_t bkey[1 + sizeof(SpecKey)];
    prog_bin_key_spec(bkey, &run_key);
    GLuint bin_prog = prog_cache_try_load(bkey, sizeof bkey, NULL);
    if (bin_prog) {
        e = calloc(1, sizeof *e);
        if (!e) abort();
        e->base = base;
        e->key = run_key;
        e->disk_key = disk_key;
        program_init_locs(&e->p, bin_prog, base->fl);
        spec_record_key(&disk_key);
        e->next = *head;
        *head = e;
        render_spec_builds++;
        if (g_trace) rlog("specialised fragment program %lu for base %p (bin hit)", render_spec_builds, (const void *)base);
        m->state_gen = g_spec_state_gen;
        m->cache_gen = g_spec_cache_gen;
        m->tc2 = tc2;
        m->resolved = &e->p;
        m->run_key = run_key;
        m->key_valid = true;
        return &e->p;
    }

    GLuint vs_obj = base_vs_obj(base_id);
    if (!vs_obj) return base;

    char spec[1536];
    spec_fs_defines(&run_key, base->fl, fl_on_only, spec, sizeof spec);
    char *fs_src = fs_source(base->fl, spec);

    if (gl_has_parallel_compile() && !no_async && base->prog) {
        GLuint fs_obj = gl_shader_start(GL_FRAGMENT_SHADER, fs_src);
        free(fs_src);
        if (!fs_obj) return base;
        GLuint prog = gl_program_start(vs_obj, fs_obj, g_prog_cache != NULL);
        if (!prog) {
            glDeleteShader(fs_obj);
            return base;
        }
        e = calloc(1, sizeof *e);
        if (!e) abort();
        e->base = base;
        e->key = run_key;
        e->disk_key = disk_key;
        e->pending_prog = prog;
        e->pending_fs = fs_obj;
        e->next = *head;
        *head = e;
        VEC_PUSH(g_spec_pending, g_spec_npending, g_spec_cappending);
        g_spec_pending[g_spec_npending++] = e;
        if (g_trace) rlog("specialised fragment program queued async for base %p", (const void *)base);
        m->state_gen = g_spec_state_gen;
        m->cache_gen = g_spec_cache_gen;
        m->tc2 = tc2;
        m->resolved = base;
        m->run_key = run_key;
        m->key_valid = true;
        return base;
    }

    GLuint fs_obj = gl_shader_start(GL_FRAGMENT_SHADER, fs_src);
    if (!fs_obj) {
        free(fs_src);
        return base;
    }
    int fs_ok = gl_shader_finish(fs_obj, fs_src, 0);
    free(fs_src);
    if (!fs_ok) {
        glDeleteShader(fs_obj);
        e = calloc(1, sizeof *e);
        if (!e) abort();
        e->base = base;
        e->key = run_key;
        e->disk_key = disk_key;
        e->next = *head;
        *head = e;
        m->state_gen = g_spec_state_gen;
        m->cache_gen = g_spec_cache_gen;
        m->tc2 = tc2;
        m->resolved = base;
        m->run_key = run_key;
        m->key_valid = true;
        return base;
    }
    GLuint prog = gl_program_start(vs_obj, fs_obj, g_prog_cache != NULL);
    if (!prog) {
        glDeleteShader(fs_obj);
        return base;
    }
    int link_ok = gl_program_finish(prog, vs_obj, fs_obj, 0);
    e = calloc(1, sizeof *e);
    if (!e) abort();
    e->base = base;
    e->key = run_key;
    e->disk_key = disk_key;
    e->next = *head;
    *head = e;
    if (!link_ok) {
        m->state_gen = g_spec_state_gen;
        m->cache_gen = g_spec_cache_gen;
        m->tc2 = tc2;
        m->resolved = base;
        m->run_key = run_key;
        m->key_valid = true;
        return base;
    }
    program_init_locs(&e->p, prog, base->fl);
    spec_record_key(&disk_key);
    prog_cache_save_program(prog, bkey, sizeof bkey);
    render_spec_builds++;
    if (g_trace) rlog("specialised fragment program %lu for base %p", render_spec_builds, (const void *)base);
    m->state_gen = g_spec_state_gen;
    m->cache_gen = g_spec_cache_gen;
    m->tc2 = tc2;
    m->resolved = &e->p;
    m->run_key = run_key;
    m->key_valid = true;
    return &e->p;
}

/* ---------------------------------------------------------------- program cache file
 * Every canonicalised specialised set-up compiled is appended once to programs.cache (ALBWSPC2,
 * next to layout.cfg) and its compiled binary to programs.bin (ALBWBIN1). At start-up,
 * startup_prewarm() loads binaries from programs.bin and batch-compiles any misses with a
 * progress bar, then frees binary payload RAM while keeping the append handle open.
 * Env overrides: ALBW_NO_SPEC, ALBW_NO_PROGRAM_CACHE, ALBW_NO_PROGRAM_BIN, ALBW_NO_PREWARM,
 * ALBW_NO_STARTUP_PREWARM, ALBW_NO_ASYNC_SPEC, ALBW_SPEC_FULL_FL, ALBW_PROGRAM_CACHE,
 * ALBW_PROGRAM_BIN. */
static FILE *g_spec_file;   /* open for appending (NULL: off or not writable) */
static int g_spec_file_state;   /* 0 not opened yet, 1 opened / tried */
static SpecKey *g_spec_pre;     /* canonicalised records to prewarm */
static SpecSet g_spec_recorded; /* dedup set of keys already on disk */
static SpecCacheStats g_spec_load_stats;
static int g_spec_npre, g_spec_next, g_spec_nfile;
unsigned long render_spec_prewarmed;   /* compiled/loaded ahead from the file so far */

static void spec_cache_path(char *out, size_t n) {
    const char *e = getenv("ALBW_PROGRAM_CACHE");
    if (e && *e) { snprintf(out, n, "%s", e); return; }
    const char *cfg = layout_default_path();
    const char *sl = strrchr(cfg, '/');
    const char *bs = strrchr(cfg, '\\');
    if (bs && (!sl || bs > sl)) sl = bs;
    int d = sl ? (int)(sl - cfg) : 0;
    snprintf(out, n, "%.*s%sprograms.cache", d, cfg, d ? "/" : "");
}

static void prog_bin_path(char *out, size_t n) {
    const char *e = getenv("ALBW_PROGRAM_BIN");
    if (e && *e) { snprintf(out, n, "%s", e); return; }
    char sc[1100];
    spec_cache_path(sc, sizeof sc);
    const char *sl = strrchr(sc, '/');
    const char *bs = strrchr(sc, '\\');
    if (bs && (!sl || bs > sl)) sl = bs;
    int d = sl ? (int)(sl - sc) : 0;
    int dbg = fs_debug_mode();
    if (dbg != 0)
        snprintf(out, n, "%.*s%sprograms-dbg%d.bin", d, sc, d ? "/" : "", dbg);
    else
        snprintf(out, n, "%.*s%sprograms.bin", d, sc, d ? "/" : "");
}

/* read the file (once): lossless canonicalise, dedup, compact to ALBWSPC2 if needed, open for appending */
static void spec_cache_open(void) {
    if (g_spec_file_state) return;
    g_spec_file_state = 1;
    if (getenv("ALBW_NO_PROGRAM_CACHE") || getenv("ALBW_NO_SPEC")) return;
    char path[1100];
    spec_cache_path(path, sizeof path);
    int dbg = fs_debug_mode();
    int fl_on_only = spec_desktop_fl_on_only();
    SpecKey *disk_keys = NULL;
    size_t ndisk = 0;
    SpecCacheStats stats;
    memset(&stats, 0, sizeof stats);
    /* Always load with lossless canonicalization (desktop_fl_on_only = 0) so full-lighting
     * details on disk are preserved for GL ES and ALBW_SPEC_FULL_FL=1 runs. */
    int loaded = spec_cache_load(path, RPROG_COUNT, RENDER_PROG_VARIANTS,
                                 dbg == 0 ? 1 : 0, 0, &disk_keys, &ndisk, &stats);
    if (loaded < 0) { rlog("out of memory loading %s", path); abort(); }
    g_spec_load_stats = stats;
    g_spec_next = 0;
    g_spec_nfile = (int)ndisk;

    if (!spec_set_init(&g_spec_recorded, ndisk ? ndisk * 2 : 64)) {
        rlog("out of memory initializing spec set");
        abort();
    }
    for (size_t i = 0; i < ndisk; i++) {
        if (spec_set_insert(&g_spec_recorded, &disk_keys[i]) < 0) {
            rlog("out of memory populating spec set");
            abort();
        }
    }

    int32_t hdr[2] = {RPROG_COUNT, RENDER_PROG_VARIANTS};
    if (loaded == 1) {
        int skip_compact = (dbg != 0);
        int need_compact = (stats.version == 1 || stats.dup_records || stats.invalid_records ||
                            stats.truncated_tail || stats.changed_by_canon);
        int compacted_ok = 0;
        if (need_compact && !skip_compact) {
            compacted_ok = spec_cache_compact(path, RPROG_COUNT, RENDER_PROG_VARIANTS, disk_keys, ndisk);
        }
        /* Never append onto a misaligned/truncated tail if compaction did not run or failed. */
        if (stats.truncated_tail && !compacted_ok) {
            g_spec_file = NULL;
        } else {
            g_spec_file = fopen(path, "ab");
        }
    } else {
        g_spec_file = fopen(path, "wb");
        if (g_spec_file) {
            fwrite(SPEC_CACHE_MAGIC_V2, 1, 8, g_spec_file);
            fwrite(hdr, sizeof hdr, 1, g_spec_file);
            fflush(g_spec_file);
        }
    }

    /* Build in-memory prewarm worklist (collapsed to FL_ON-only on desktop GL when dbg == 0). */
    if (dbg == 0 && fl_on_only && ndisk > 0) {
        SpecSet pre_seen;
        if (!spec_set_init(&pre_seen, ndisk * 2)) {
            rlog("out of memory initializing prewarm set");
            abort();
        }
        SpecKey *pre = xrealloc(NULL, ndisk * sizeof *pre);
        size_t npre = 0;
        for (size_t i = 0; i < ndisk; i++) {
            SpecKey rk = disk_keys[i];
            spec_key_canonicalize(&rk, rk.base_id >= RPROG_COUNT ? 1 : 0, 1);
            int ins = spec_set_insert(&pre_seen, &rk);
            if (ins < 0) {
                rlog("out of memory building prewarm list");
                abort();
            }
            if (ins == 1) pre[npre++] = rk;
        }
        spec_set_free(&pre_seen);
        free(disk_keys);
        g_spec_pre = pre;
        g_spec_npre = (int)npre;
    } else {
        g_spec_pre = disk_keys;
        g_spec_npre = (int)ndisk;
    }

    if (g_trace)
        rlog("program cache %s: %d disk (%zu raw), %d prewarm%s", path, g_spec_nfile, stats.raw_records,
             g_spec_npre, g_spec_file ? "" : " (file not writable)");
}

static void spec_record_key(const SpecKey *k) {
    spec_cache_open();
    if (!g_spec_file || g_spec_nfile >= SPEC_KEY_MAX_RECS) return;
    if (spec_set_insert(&g_spec_recorded, k) != 1) return;
    if (fwrite(k, sizeof *k, 1, g_spec_file) == 1) {
        fflush(g_spec_file);   /* kept if the game is closed or crashes */
        g_spec_nfile++;
    }
}

#define PREWARM_BATCH 32

/* platform.c: layout.cfg shader_loading (1 = start, the default); this default when there is no platform
 * (render tests). A weak definition, not a bare weak declaration: tools/gen_stubs.py (AGENTS.md 1). */
__attribute__((weak)) int plat_shader_startup(void) { return 1; }

static void startup_prewarm(int *bin_hits, int *bin_fails) {
    spec_cache_open();
    if (getenv("ALBW_NO_SPEC") || getenv("ALBW_NO_PREWARM")) {
        if (g_prog_cache) prog_cache_free_blobs(g_prog_cache);
        return;
    }
    /* Esc > Video > Shader loading: While playing (layout.cfg shader_loading play), or ALBW_NO_STARTUP_PREWARM:
     * no build here; spec_prewarm builds the recorded set-ups a few per frame in play, as before v0.2.30 */
    if (getenv("ALBW_NO_STARTUP_PREWARM") || !plat_shader_startup()) {
        if (g_spec_npre == 0 && g_prog_cache) prog_cache_free_blobs(g_prog_cache);
        rlog("shader prewarm: at start-up off (Esc > Video > Shader loading: While playing); %d set-ups built during play",
             g_spec_npre);
        return;
    }

    uint64_t t0 = plat_ticks_ns();
    int fl_on_only = spec_desktop_fl_on_only();
    int base_var_ready = 0;
    int spec_bin_hits = 0;
    int spec_compiled = 0;
    int user_quit = 0;
    int total = g_spec_npre;
    int base_done = 0;
    int prog_total = total;

    /* Base H3D variants: load any of the 60 valid variants that hit programs.bin, plus
     * batch-compile any variants referenced by loaded keys that missed programs.bin. */
    if (R.ext.h3d_vs_body && R.ext.h3d_defines) {
        uint8_t need_var[RENDER_PROG_VARIANTS];
        memset(need_var, 0, sizeof need_var);
        for (int i = 0; i < g_spec_npre; i++) {
            int bid = g_spec_pre[i].base_id;
            if (bid >= RPROG_COUNT && bid < RPROG_COUNT + RENDER_PROG_VARIANTS)
                need_var[bid - RPROG_COUNT] = 1;
        }

        for (int p = 0; p < 4; p++) {
            for (int l = 0; l < 3; l++) {
                for (int s = 0; s < 5; s++) {
                    int v = s | (l << 3) | (p << 5);
                    if (v >= RENDER_PROG_VARIANTS || R.variants[v].prog) continue;
                    uint8_t bkey[5];
                    prog_bin_key_base(bkey, RPROG_COUNT + v);
                    int rejected = 0;
                    GLuint prog = prog_cache_try_load(bkey, sizeof bkey, &rejected);
                    if (prog) {
                        program_init_locs(&R.variants[v], prog, true);
                        render_variant_builds++;
                        (*bin_hits)++;
                        base_var_ready++;
                    } else if (rejected) {
                        (*bin_fails)++;
                        prog_cache_maybe_reset(bin_hits, bin_fails);
                    }
                }
            }
        }

        int miss_vars[RENDER_PROG_VARIANTS];
        int nmiss_vars = 0;
        for (int v = 0; v < RENDER_PROG_VARIANTS; v++) {
            if (need_var[v] && !R.variants[v].prog) miss_vars[nmiss_vars++] = v;
        }
        prog_total = nmiss_vars + total;
        if (prog_total > 0 && plat_prewarm_progress(0, prog_total)) user_quit = 1;

        char *base_fl_fs = (nmiss_vars > 0 && !user_quit) ? fs_source(true, NULL) : NULL;
        for (int off = 0; off < nmiss_vars && !user_quit; off += PREWARM_BATCH) {
            int cnt = nmiss_vars - off;
            if (cnt > PREWARM_BATCH) cnt = PREWARM_BATCH;
            struct {
                int v;
                GLuint vs_obj, fs_obj, prog;
                int started_vs;
                const char *vs_src;
            } batch[PREWARM_BATCH];
            for (int j = 0; j < cnt; j++) {
                int v = miss_vars[off + j];
                int bid = RPROG_COUNT + v;
                batch[j].v = v;
                batch[j].started_vs = 0;
                batch[j].vs_src = variant_vs_src(v);
                if (!g_base_vs_obj[bid]) {
                    g_base_vs_obj[bid] = gl_shader_start(GL_VERTEX_SHADER, batch[j].vs_src);
                    batch[j].started_vs = 1;
                }
                batch[j].vs_obj = g_base_vs_obj[bid];
                batch[j].fs_obj = gl_shader_start(GL_FRAGMENT_SHADER, base_fl_fs);
                batch[j].prog = gl_program_start(batch[j].vs_obj, batch[j].fs_obj, g_prog_cache != NULL);
            }
            for (int j = 0; j < cnt; j++) {
                int v = batch[j].v;
                if (batch[j].started_vs) gl_shader_finish(batch[j].vs_obj, batch[j].vs_src, 1);
                gl_shader_finish(batch[j].fs_obj, base_fl_fs, 1);
                gl_program_finish(batch[j].prog, batch[j].vs_obj, batch[j].fs_obj, 1);
                program_init_locs(&R.variants[v], batch[j].prog, true);
                uint8_t bkey[5];
                prog_bin_key_base(bkey, RPROG_COUNT + v);
                prog_cache_save_program(batch[j].prog, bkey, sizeof bkey);
                render_variant_builds++;
                base_var_ready++;
            }
            base_done += cnt;
            if (plat_prewarm_progress(base_done, prog_total)) { user_quit = 1; break; }
        }
        free(base_fl_fs);
    } else if (prog_total > 0 && plat_prewarm_progress(0, prog_total)) {
        user_quit = 1;
    }

    int done = 0;
    uint8_t *ready_flag = total > 0 ? calloc((size_t)total, 1) : NULL;
    if (total > 0 && !ready_flag) abort();

    /* Pass 1: fast binary load from programs.bin */
    for (int i = 0; i < total && !user_quit; i++) {
        const SpecKey *k = &g_spec_pre[i];
        Program *base = spec_base_from_id(k->base_id);
        if (!base || !base->prog || !base_vs_by_id(k->base_id)) {
            ready_flag[i] = 1;
            continue;
        }
        SpecProg **head = NULL;
        if (spec_find_entry(k, &head)) {
            ready_flag[i] = 1;
            done++;
            continue;
        }
        if (g_prog_cache) {
            uint8_t bkey[1 + sizeof(SpecKey)];
            prog_bin_key_spec(bkey, k);
            int rejected = 0;
            GLuint prog = prog_cache_try_load(bkey, sizeof bkey, &rejected);
            if (prog) {
                SpecProg *e = calloc(1, sizeof *e);
                if (!e) abort();
                e->base = base;
                e->key = *k;
                program_init_locs(&e->p, prog, base->fl);
                e->next = *head;
                *head = e;
                ready_flag[i] = 1;
                spec_bin_hits++;
                (*bin_hits)++;
                done++;
                render_spec_builds++;
                render_spec_prewarmed++;
                if (plat_prewarm_progress(base_done + done, prog_total)) { user_quit = 1; break; }
            } else if (rejected) {
                (*bin_fails)++;
                prog_cache_maybe_reset(bin_hits, bin_fails);
            }
        }
    }

    /* Pass 2: batched parallel compile for remaining misses */
    int cursor = 0;
    while (cursor < total && !user_quit) {
        struct {
            int idx;
            Program *base;
            GLuint vs_obj, fs_obj, prog;
            char *fs_src;
            int started_vs;
            const char *vs_src;
        } batch[PREWARM_BATCH];
        int cnt = 0;
        while (cursor < total && cnt < PREWARM_BATCH) {
            int i = cursor++;
            if (ready_flag[i]) continue;
            const SpecKey *k = &g_spec_pre[i];
            Program *base = spec_base_from_id(k->base_id);
            const char *vs_src = base_vs_by_id(k->base_id);
            if (!base || !base->prog || !vs_src) continue;
            batch[cnt].idx = i;
            batch[cnt].base = base;
            batch[cnt].started_vs = 0;
            batch[cnt].vs_src = vs_src;
            if (!g_base_vs_obj[k->base_id]) {
                g_base_vs_obj[k->base_id] = gl_shader_start(GL_VERTEX_SHADER, vs_src);
                batch[cnt].started_vs = 1;
            }
            batch[cnt].vs_obj = g_base_vs_obj[k->base_id];
            char def[1536];
            spec_fs_defines(k, base->fl, fl_on_only, def, sizeof def);
            batch[cnt].fs_src = fs_source(base->fl, def);
            batch[cnt].fs_obj = batch[cnt].vs_obj ? gl_shader_start(GL_FRAGMENT_SHADER, batch[cnt].fs_src) : 0;
            batch[cnt].prog = (batch[cnt].vs_obj && batch[cnt].fs_obj)
                                  ? gl_program_start(batch[cnt].vs_obj, batch[cnt].fs_obj, g_prog_cache != NULL)
                                  : 0;
            if (!batch[cnt].prog && batch[cnt].fs_obj) {
                glDeleteShader(batch[cnt].fs_obj);
                batch[cnt].fs_obj = 0;
            }
            cnt++;
        }
        if (cnt == 0) break;
        for (int j = 0; j < cnt; j++) {
            const SpecKey *k = &g_spec_pre[batch[j].idx];
            if (batch[j].started_vs) gl_shader_finish(batch[j].vs_obj, batch[j].vs_src, 1);
            int fs_ok = batch[j].fs_obj ? gl_shader_finish(batch[j].fs_obj, batch[j].fs_src, 0) : 0;
            free(batch[j].fs_src);
            int link_ok = batch[j].prog
                              ? gl_program_finish(batch[j].prog, batch[j].vs_obj, batch[j].fs_obj, 0)
                              : 0;
            if (!batch[j].prog && batch[j].fs_obj) glDeleteShader(batch[j].fs_obj);
            if (fs_ok && link_ok) {
                SpecProg **head = NULL;
                if (!spec_find_entry(k, &head)) {
                    SpecProg *e = calloc(1, sizeof *e);
                    if (!e) abort();
                    e->base = batch[j].base;
                    e->key = *k;
                    program_init_locs(&e->p, batch[j].prog, batch[j].base->fl);
                    e->next = *head;
                    *head = e;
                    uint8_t bkey[1 + sizeof(SpecKey)];
                    prog_bin_key_spec(bkey, k);
                    prog_cache_save_program(batch[j].prog, bkey, sizeof bkey);
                    spec_compiled++;
                    render_spec_builds++;
                    render_spec_prewarmed++;
                } else {
                    gl_delete_program(batch[j].prog);
                }
            } else if (link_ok) {
                gl_delete_program(batch[j].prog);
            }
            done++;
        }
        if (plat_prewarm_progress(base_done + done, prog_total)) { user_quit = 1; break; }
    }

    free(ready_flag);
    if (!user_quit && prog_total > 0) (void)plat_prewarm_progress(prog_total, prog_total);
    g_spec_next = g_spec_npre;

    if (g_prog_cache) prog_cache_free_blobs(g_prog_cache);

    double elapsed_ms = (double)(plat_ticks_ns() - t0) / 1e6;
    rlog("shader prewarm: %d/%d ready (%d bin, %d compiled, %d base variants) in %.1f ms (cache %zu->%d disk, %d prewarm, fl_on_only=%d)%s",
         done, total, spec_bin_hits, spec_compiled, base_var_ready, elapsed_ms,
         g_spec_load_stats.raw_records, g_spec_nfile, g_spec_npre, fl_on_only, user_quit ? " [interrupted]" : "");
}

/* fallback incremental prewarm when ALBW_NO_STARTUP_PREWARM=1 (up to ~4 ms per frame) */
static __attribute__((noinline)) void spec_prewarm(void) {
    static int no_prewarm = -1;
    if (no_prewarm < 0) no_prewarm = getenv("ALBW_NO_PREWARM") != NULL;
    if (no_prewarm) return;
    spec_cache_open();
    if (g_spec_next >= g_spec_npre) return;
    uint64_t t0 = plat_ticks_ns();
    int fl_on_only = spec_desktop_fl_on_only();
    bool touched = false;
    while (g_spec_next < g_spec_npre) {
        const SpecKey *k = &g_spec_pre[g_spec_next];
        int id = k->base_id;
        Program *base;
        if (id >= RPROG_COUNT) {
            if (!R.ext.h3d_vs_body || !R.ext.h3d_defines) break;   /* h3d not registered yet: next frame */
            base = build_variant(id - RPROG_COUNT);
        } else {
            base = &R.progs[id];
        }
        g_spec_next++;
        if (!base || !base->prog || !base_vs_by_id(id)) continue;
        SpecProg **head = NULL;
        if (spec_find_entry(k, &head)) continue;
        uint8_t bkey[1 + sizeof(SpecKey)];
        prog_bin_key_spec(bkey, k);
        GLuint prog = prog_cache_try_load(bkey, sizeof bkey, NULL);
        if (!prog) {
            GLuint vs_obj = base_vs_obj(id);
            if (!vs_obj) continue;
            char spec[1536];
            spec_fs_defines(k, base->fl, fl_on_only, spec, sizeof spec);
            char *fs_src = fs_source(base->fl, spec);
            GLuint fs_obj = gl_shader_start(GL_FRAGMENT_SHADER, fs_src);
            if (!fs_obj) {
                free(fs_src);
                continue;
            }
            int fs_ok = gl_shader_finish(fs_obj, fs_src, 0);
            free(fs_src);
            if (!fs_ok) {
                glDeleteShader(fs_obj);
                continue;
            }
            prog = gl_program_start(vs_obj, fs_obj, g_prog_cache != NULL);
            if (!prog) {
                glDeleteShader(fs_obj);
                continue;
            }
            if (!gl_program_finish(prog, vs_obj, fs_obj, 0)) continue;
            prog_cache_save_program(prog, bkey, sizeof bkey);
        }
        SpecProg *e = calloc(1, sizeof *e);
        if (!e) abort();
        e->base = base;
        e->key = *k;
        program_init_locs(&e->p, prog, base->fl);
        e->next = *head;
        *head = e;
        render_spec_builds++;
        render_spec_prewarmed++;
        touched = true;
        if (plat_ticks_ns() - t0 > 4000000ull) break;
    }
    if (touched) {
        g_spec_cache_gen++;
        glUseProgram(0);
        g_glprog_bound = 0;
    }
    if (g_spec_next >= g_spec_npre) {
        if (g_prog_cache) prog_cache_free_blobs(g_prog_cache);
        rlog("program cache: %lu set-ups compiled ahead", render_spec_prewarmed);
    }
}

static const char *SCAN_VS =
    "#version 330 core\n"
    "out vec2 uv;\n"
    "void main(){ vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1); uv = p;\n"
    "  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }\n";
static const char *SCAN_FS =
    "#version 330 core\n"
    "in vec2 uv; out vec4 o; uniform sampler2D img; uniform int rot;\n"
    "void main(){ vec2 t = rot == 0 ? uv : rot == 1 ? vec2(uv.y, 1.0 - uv.x) : vec2(uv.y, uv.x);\n"
    "  o = vec4(texture(img, t).rgb, 1.0); }\n";

static void (GLPCS *rgl_depth_rangef)(GLfloat, GLfloat);
static void *(GLPCS *rgl_map_range)(GLenum, GLintptr, GLsizeiptr, GLbitfield);
static GLboolean (GLPCS *rgl_unmap)(GLenum);
static void GLPCS depth_range_es(double n, double f) { rgl_depth_rangef((GLfloat)n, (GLfloat)f); }
static int rgl_es_optional(const char *name) {
    return !strcmp(name, "glLogicOp") || !strcmp(name, "glBindFragDataLocation") ||
           !strcmp(name, "glDepthRange") || !strcmp(name, "glColorMaski");
}

static void reset_state(void);
static int g_light_trace;
static uint64_t g_light_digest;
static unsigned g_light_draws;
static long g_dump_frame = -1, g_dump_last = -1;   /* ALBW_RENDER_DUMP=<frame>[-<last>] (see dumping()) */
/* OpenGL leaves glPolygonOffset's minimum resolvable depth step r implementation-defined (e.g.
 * NVIDIA uses 2 * 2^-24 on GL_DEPTH24_STENCIL8 rather than 1 * 2^-24), whereas PICA200
 * GPUREG_DEPTHMAP_OFFSET (0x4E) shifts in 1-step 24-bit increments. Measure r once at GL start-up
 * so polygon-offset units always map 1:1 to 24-bit depth steps across drivers. */
static float g_polyofs_unit_scale = 1.0f;

static void calibrate_poly_offset(void) {
    if (g_gl_es) return;   /* ES3 forbids glReadPixels(GL_DEPTH_COMPONENT); keep 1.0x fallback */
    GLint prev_vp[4] = {0}, prev_active_tex = GL_TEXTURE0, prev_tex0 = 0;
    GLint prev_draw_fbo = 0, prev_read_fbo = 0, prev_prog = 0, prev_vao = 0, prev_depth_func = GL_LESS;
    GLboolean prev_depth_mask = GL_TRUE, prev_color_mask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
    GLfloat prev_depth_range[2] = {0.0f, 1.0f}, prev_po_factor = 0.0f, prev_po_units = 0.0f;
    glGetIntegerv(0x0BA2 /* GL_VIEWPORT */, prev_vp);
    glGetIntegerv(0x84E0 /* GL_ACTIVE_TEXTURE */, &prev_active_tex);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(0x8069 /* GL_TEXTURE_BINDING_2D */, &prev_tex0);
    glGetIntegerv(0x8CA6 /* GL_DRAW_FRAMEBUFFER_BINDING */, &prev_draw_fbo);
    glGetIntegerv(0x8CAA /* GL_READ_FRAMEBUFFER_BINDING */, &prev_read_fbo);
    glGetIntegerv(0x8B8D /* GL_CURRENT_PROGRAM */, &prev_prog);
    glGetIntegerv(0x85B5 /* GL_VERTEX_ARRAY_BINDING */, &prev_vao);
    glGetIntegerv(0x0B74 /* GL_DEPTH_FUNC */, &prev_depth_func);
    rglGetBooleanv(0x0B72 /* GL_DEPTH_WRITEMASK */, &prev_depth_mask);
    rglGetBooleanv(0x0C23 /* GL_COLOR_WRITEMASK */, prev_color_mask);
    rglGetFloatv(0x0B70 /* GL_DEPTH_RANGE */, prev_depth_range);
    rglGetFloatv(0x8038 /* GL_POLYGON_OFFSET_FACTOR */, &prev_po_factor);
    rglGetFloatv(0x2A00 /* GL_POLYGON_OFFSET_UNITS */, &prev_po_units);
    GLboolean prev_scissor = rglIsEnabled(GL_SCISSOR_TEST);
    GLboolean prev_cull = rglIsEnabled(GL_CULL_FACE);
    GLboolean prev_stencil = rglIsEnabled(GL_STENCIL_TEST);
    GLboolean prev_depth_test = rglIsEnabled(GL_DEPTH_TEST);
    GLboolean prev_poly_offset = rglIsEnabled(GL_POLYGON_OFFSET_FILL);

    GLuint col_tex = 0, dep_tex = 0, fbo = 0;
    glGenTextures(1, &col_tex);
    glBindTexture(GL_TEXTURE_2D, col_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glGenTextures(1, &dep_tex);
    glBindTexture(GL_TEXTURE_2D, dep_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, 4, 4, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0); /* never bind a texture while attached to fbo */

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, col_tex, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, dep_tex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
        glViewport(0, 0, 4, 4);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_STENCIL_TEST);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_ALWAYS);
        glDepthMask(GL_TRUE);
        rglColorMaski(0, 0, 0, 0, 0);
        rglDepthRange(0.5, 1.0); /* SCAN_VS z=0 lands at 0.75, safe from clamping when offset negative */
        glUseProgram(R.scan_prog);
        glBindVertexArray(R.vao);

        rglClearBufferfi(GL_DEPTH_STENCIL, 0, 1.0f, 0);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        float d0 = -1.f;
        rglReadPixels(2, 2, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d0);

        rglClearBufferfi(GL_DEPTH_STENCIL, 0, 1.0f, 0);
        glEnable(GL_POLYGON_OFFSET_FILL);
        rglPolygonOffset(0.f, -1024.f);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        float d1 = -1.f;
        rglReadPixels(2, 2, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d1);

        if (d0 > 0.7f && d0 < 0.8f && d1 < d0) {
            float steps = (d0 - d1) * 16777215.0f;
            if (steps >= 256.0f && steps <= 16384.0f)
                g_polyofs_unit_scale = 1024.0f / steps;
        }
    }
    if (prev_poly_offset) glEnable(GL_POLYGON_OFFSET_FILL); else glDisable(GL_POLYGON_OFFSET_FILL);
    if (prev_depth_test) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (prev_stencil) glEnable(GL_STENCIL_TEST); else glDisable(GL_STENCIL_TEST);
    if (prev_cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    rglPolygonOffset(prev_po_factor, prev_po_units);
    glDepthFunc((GLenum)prev_depth_func);
    glDepthMask(prev_depth_mask);
    rglColorMaski(0, prev_color_mask[0], prev_color_mask[1], prev_color_mask[2], prev_color_mask[3]);
    rglDepthRange((double)prev_depth_range[0], (double)prev_depth_range[1]);
    glBindVertexArray((GLuint)prev_vao);
    glUseProgram((GLuint)prev_prog);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)prev_draw_fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)prev_read_fbo);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex0);
    glActiveTexture((GLenum)prev_active_tex);
    glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    rglDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &col_tex);
    glDeleteTextures(1, &dep_tex);
}

/* experiment: ALBW_POLYOFS_SCALE=<f> multiplies every material depth offset relative to 3DS baseline */
static float polyofs_user_scale(void) {
    static float ps = -1e9f;
    if (ps == -1e9f) {
        const char *e = getenv("ALBW_POLYOFS_SCALE");
        ps = e ? (float)atof(e) : 1.0f;
    }
    return ps;
}

int render_ready(void) {
    if (R.ready) return 1;
    if (R.failed || !SDL_GL_GetCurrentContext()) return 0;
    if (h3d_init) h3d_init();
    lock();
    if (R.ready) { unlock(); return 1; }
    g_trace = getenv("ALBW_RENDER_TRACE") != NULL;
    int missing = 0;
    /* OpenGL ES: no glLogicOp / glBindFragDataLocation (not called there), glDepthRangef for glDepthRange */
#define RGL_LOAD(ret, name, args) \
    rgl##name = (ret(GLPCS *) args)SDL_GL_GetProcAddress("gl" #name); \
    if (!rgl##name && !(g_gl_es && rgl_es_optional("gl" #name))) { rlog("GL: missing gl%s", #name); missing++; }
    RGL_FUNCS(RGL_LOAD)
#undef RGL_LOAD
    if (g_gl_es) {
        rgl_map_range = (void *(GLPCS *)(GLenum, GLintptr, GLsizeiptr, GLbitfield))SDL_GL_GetProcAddress("glMapBufferRange");
        rgl_unmap = (GLboolean (GLPCS *)(GLenum))SDL_GL_GetProcAddress("glUnmapBuffer");
        if (!rgl_unmap) rgl_map_range = NULL;
        rgl_depth_rangef = (void (GLPCS *)(GLfloat, GLfloat))SDL_GL_GetProcAddress("glDepthRangef");
        if (!rgl_depth_rangef) { rlog("GL: missing glDepthRangef"); missing++; }
        rglDepthRange = depth_range_es;
    }
    if (missing) {
        R.failed = true;
        unlock();
        return 0;
    }
    const char *s = getenv("ALBW_RENDER_SCALE");
    if (s && atoi(s) >= 1 && atoi(s) <= 8) R.scale = atoi(s);
    g_light_trace = getenv("ALBW_LIGHT_TRACE") != NULL;
    s = getenv("ALBW_RENDER_DUMP");
    if (s) { char *e; g_dump_frame = strtol(s, &e, 10); g_dump_last = *e == '-' ? atol(e + 1) : g_dump_frame; }
    s = getenv("ALBW_SCANOUT");
    R.scanout_mode = !s ? 0 : !strcmp(s, "direct") ? 1 : !strcmp(s, "rot") ? 2 : !strcmp(s, "rotflip") ? 3 : 0;
    int bin_hits = 0, bin_fails = 0;
    if (!getenv("ALBW_NO_PROGRAM_CACHE") && !getenv("ALBW_NO_PROGRAM_BIN") && gl_program_binary_supported()) {
        g_prog_env_hash = compute_prog_env_hash();
        prog_bin_path(g_prog_bin_path, sizeof g_prog_bin_path);
        int bin_reset = 0;
        g_prog_cache = prog_cache_open(g_prog_bin_path, g_prog_env_hash, 0, &bin_reset);
        if (g_trace && g_prog_cache)
            rlog("program binary cache %s: %d entries%s", g_prog_bin_path, prog_cache_count(g_prog_cache),
                 bin_reset ? " (reset)" : "");
    }
    for (int i = 0; i < RPROG_COUNT; i++) program_build(i, &bin_hits, &bin_fails);
    R.scan_prog = gl_program(SCAN_VS, SCAN_FS);
    glUseProgram(R.scan_prog);
    glUniform1i(glGetUniformLocation(R.scan_prog, "img"), 0);
    R.scan_rot = glGetUniformLocation(R.scan_prog, "rot");
    glGenVertexArrays(1, &R.vao);
    glGenBuffers(1, &R.vbo);
    glGenBuffers(1, &R.ibo);
    glBindVertexArray(R.vao);
    glBindBuffer(GL_ARRAY_BUFFER, R.vbo);
    glBufferData(GL_ARRAY_BUFFER, STREAM_BYTES, NULL, GL_STREAM_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, R.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, STREAM_BYTES / 4, NULL, GL_STREAM_DRAW);
    glBindVertexArray(0);
    calibrate_poly_offset();
    startup_prewarm(&bin_hits, &bin_fails);
    glUseProgram(0);
    g_glprog_bound = 0;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    gl_shadow_invalidate_all();
    g_gl_rvao_enabled_valid = false;
    g_spec_cache_gen++;
    reset_state();
    R.ready = true;
    rlog("OpenGL renderer ready (internal scale %d, polyofs scale %.3f)", R.scale, (double)g_polyofs_unit_scale);
    unlock();
    return 1;
}

/* ================================================================== surfaces */

static void surface_alloc(Surface *s) {
    s->ph = surf_wide_shape(s) ? (int)((long)s->h * g_ws_rows / 400) : s->h;
    int W = s->w * R.scale, H = s->ph * R.scale;
    glGenTextures(1, &s->tex);
    bind_tex2d(0, s->tex);
    if (s->depth) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, W, H, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, NULL);
    } else {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        /* framebuffer formats without alpha read back alpha = 1 when sampled */
        if (s->fmt == RFMT_RGB8 || s->fmt == RFMT_RGB565) glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    rt_samp_init(s->tex);
    glGenFramebuffers(1, &s->fbo);
    bind_fbo(s->fbo);
    if (s->depth) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, s->tex, 0);
        GLenum none = 0;
        rglDrawBuffers(1, &none);
    } else {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s->tex, 0);
    }
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        rlog("surface %#lx (%dx%d %s) FBO incomplete", (unsigned long)s->addr, s->w, s->h, s->depth ? "depth" : "colour");
    bind_fbo(R.cur_fbo);
    R.st.surfaces++;
}

static void surface_free(Surface *s) {
    if (s->fbo) {
        rglDeleteFramebuffers(1, &s->fbo);
        invalidate_fbo();
    }
    if (s->tex) {
        rt_samp_forget(s->tex);
        invalidate_tex_id(s->tex);
        glDeleteTextures(1, &s->tex);
    }
    s->fbo = s->tex = 0;
}

static void fbo_forget(Surface *s) {
    for (size_t i = 0; i < R.nfbo;) {
        if (R.fbos[i].c == s || R.fbos[i].d == s) {
            if (R.fbos[i].fbo == R.cur_fbo) R.cur_fbo = 0;
            rglDeleteFramebuffers(1, &R.fbos[i].fbo);
            invalidate_fbo();
            R.fbos[i] = R.fbos[--R.nfbo];
        } else {
            i++;
        }
    }
    if (R.cur_c == s) R.cur_c = NULL;
    if (R.cur_d == s) R.cur_d = NULL;
}

/* surface whose memory range contains addr (exact start preferred) */
static Surface *surface_at(uintptr_t addr, int depth) {
    Surface *best = NULL;
    for (size_t i = 0; i < R.nsurf; i++) {
        Surface *s = R.surf[i];
        if (depth >= 0 && s->depth != (depth != 0)) continue;
        if (s->addr == addr) return s;
        if (!best && addr > s->addr && addr < s->addr + s->bytes) best = s;
    }
    return best;
}

static void clear_surface(Surface *s, uint32_t value, int bits);

/* surface at addr with this size/format, (re)created as needed */
static Surface *surface_get(uintptr_t addr, int w, int h, int fmt, bool depth) {
    if (!addr || w <= 0 || h <= 0 || w > 4096 || h > 4096) return NULL;
    for (size_t i = 0; i < R.nsurf; i++) {
        Surface *s = R.surf[i];
        if (s->addr != addr || s->depth != depth) continue;
        if (s->w == w && s->h == h && s->fmt == fmt) return s;
        /* same memory, new shape: recreate */
        fbo_forget(s);
        surface_free(s);
        s->w = w; s->h = h; s->fmt = fmt;
        s->bytes = (size_t)w * h * (depth ? depth_bytes(fmt) : fmt_bytes(fmt));
        surface_alloc(s);
        return s;
    }
    Surface *s = calloc(1, sizeof *s);
    if (!s) abort();
    s->addr = addr; s->w = w; s->h = h; s->fmt = fmt; s->depth = depth;
    s->bytes = (size_t)w * h * (depth ? depth_bytes(fmt) : fmt_bytes(fmt));
    surface_alloc(s);
    VEC_PUSH(R.surf, R.nsurf, R.capsurf);
    R.surf[R.nsurf++] = s;
    if (g_trace) rlog("new %s surface %#lx %dx%d fmt %d", depth ? "depth" : "colour", (unsigned long)addr, w, h, fmt);
    /* a fill that happened before the surface existed, else a defined start (black / far) */
    unsigned k = 1;
    for (; k <= 16; k++) {
        const PendingFill *f = &R.pend[(R.pend_next - k) % 16];
        if (f->end && addr >= f->start && addr < f->end) { clear_surface(s, f->value, f->bits); break; }
    }
    if (k > 16) {
        clear_surface(s, depth ? 0x00FFFFFFu : 0x000000FFu, 32);
        R.st.fills--; /* not a game fill */
    }
    return s;
}

static GLuint fbo_for(Surface *c, Surface *d) {
    if (c && !d) return c->fbo;
    if (d && !c) return d->fbo;
    if (!c) return 0;
    for (size_t i = 0; i < R.nfbo; i++)
        if (R.fbos[i].c == c && R.fbos[i].d == d) return R.fbos[i].fbo;
    if (c->w != d->w || c->h != d->h) {
        WARN_ONCE("colour %dx%d and depth %dx%d buffers differ in size: depth ignored", c->w, c->h, d->w, d->h);
        return c->fbo;
    }
    FboEnt e = {0, c, d};
    glGenFramebuffers(1, &e.fbo);
    bind_fbo(e.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, c->tex, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, d->tex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) rlog("combined FBO incomplete");
    VEC_PUSH(R.fbos, R.nfbo, R.capfbo);
    R.fbos[R.nfbo++] = e;
    return e.fbo;
}

/* ================================================================== fills */

/* fill pattern -> colour, as packed by the game's clear code (003CB588 / 003CB5F0) */
static void fill_color(int fmt, uint32_t v, int bits, float c[4]) {
    if (fmt < 0) fmt = bits == 32 ? RFMT_RGBA8 : bits == 24 ? RFMT_RGB8 : RFMT_RGB565;
    switch (fmt) {
    case RFMT_RGBA8: c[0] = (v >> 24 & 255) / 255.f; c[1] = (v >> 16 & 255) / 255.f; c[2] = (v >> 8 & 255) / 255.f; c[3] = (v & 255) / 255.f; break;
    case RFMT_RGB8: c[0] = (v >> 16 & 255) / 255.f; c[1] = (v >> 8 & 255) / 255.f; c[2] = (v & 255) / 255.f; c[3] = 1; break;
    case RFMT_RGB565: c[0] = (v >> 11 & 31) / 31.f; c[1] = (v >> 5 & 63) / 63.f; c[2] = (v & 31) / 31.f; c[3] = 1; break;
    case RFMT_RGB5A1: c[0] = (v >> 11 & 31) / 31.f; c[1] = (v >> 6 & 31) / 31.f; c[2] = (v >> 1 & 31) / 31.f; c[3] = (float)(v & 1); break;
    default: c[0] = (v >> 12 & 15) / 15.f; c[1] = (v >> 8 & 15) / 15.f; c[2] = (v >> 4 & 15) / 15.f; c[3] = (v & 15) / 15.f; break;
    }
}

static void clear_surface(Surface *s, uint32_t value, int bits) {
    bind_fbo(s->fbo);
    glDisable(GL_SCISSOR_TEST);
    g_frag_gl.scissor_en = false;
    if (s->depth) {
        float depth;
        int stencil = 0;
        if (s->fmt == RDEPTH_D16) depth = (value & 0xFFFF) / 65535.f;
        else depth = (value & 0xFFFFFF) / 16777215.f;
        if (s->fmt == RDEPTH_D24S8) stencil = (int)(value >> 24);
        glDepthMask(GL_TRUE);
        g_frag_gl.depth_write = true;
        rglStencilMask(0xFF);
        g_frag_gl.stencil_params_valid = false;
        rglClearBufferfi(GL_DEPTH_STENCIL, 0, depth, stencil);
    } else {
        float c[4];
        fill_color(s->fmt, value, bits, c);
        rglColorMask(1, 1, 1, 1);
        g_frag_gl.color_mask = 15;
        rglClearBufferfv(GL_COLOR, 0, c);
    }
    bind_fbo(R.cur_fbo);
    R.frag_dirty = true; /* masks / scissor changed */
    R.st.fills++;
}

static bool dumping(void);
int render_fill(const void *start, uint32_t size, uint32_t value, int bits) {
    if (!start || !size || !render_ready()) return 0;
    lock();
    invalidate_fbo();
    invalidate_frag_gl();
    if (dumping()) rlog("dump: FILL %#lx +%#x value %#x bits %d", (unsigned long)(uintptr_t)start, size, value, bits);
    uintptr_t a = (uintptr_t)start;
    int done = 0;
    for (size_t i = 0; i < R.nsurf; i++) {
        Surface *s = R.surf[i];
        if (s->addr >= a && s->addr < a + size) { clear_surface(s, value, bits); done = 1; }
    }
    if (!done) {
        Surface *s = surface_at(a, -1);
        if (s) { clear_surface(s, value, bits); done = 1; }
    }
    if (!done) {
        PendingFill *f = &R.pend[R.pend_next++ % 16];
        f->start = a; f->end = a + size; f->value = value; f->bits = bits;
    }
    unlock();
    return done;
}

/* ================================================================== display images / transfers */

static Display *display_at(uintptr_t a) {
    for (size_t i = 0; i < R.ndisp; i++)
        if (a >= R.disp[i].mem && a < R.disp[i].mem + R.disp[i].bytes) return &R.disp[i];
    return NULL;
}

void render_display_register(const void *mem, size_t bytes, int w, int h, int fmt) {
    lock();
    Display *d = display_at((uintptr_t)mem);
    if (!d) {
        VEC_PUSH(R.disp, R.ndisp, R.capdisp);
        d = &R.disp[R.ndisp++];
        memset(d, 0, sizeof *d);
    }
    d->mem = (uintptr_t)mem; d->bytes = bytes; d->w = w; d->h = h; d->fmt = fmt; d->valid = false;
    unlock();
}

void render_display_unregister(const void *mem) {
    lock();
    for (size_t i = 0; i < R.ndisp; i++)
        if (R.disp[i].mem == (uintptr_t)mem) {
            if (R.disp[i].img && render_ready()) { surface_free(R.disp[i].img); free(R.disp[i].img); }
            R.disp[i] = R.disp[--R.ndisp];
            break;
        }
    unlock();
}

static Surface *display_image(Display *d, int w, int h, int fmt) {
    if (d->img && (d->img->w != w || d->img->h != h)) { surface_free(d->img); free(d->img); d->img = NULL; }
    if (!d->img) {
        d->img = calloc(1, sizeof *d->img);
        if (!d->img) abort();
        d->img->addr = d->mem; d->img->w = w; d->img->h = h; d->img->fmt = fmt;
        d->img->bytes = d->bytes;
        surface_alloc(d->img);
    }
    return d->img;
}

unsigned long g_render_draws;   /* draws executed (both paths; ALBW_PASS_TRACE) */
int render_transfer(const void *src, int sw, int sh, int sfmt, void *dst, int dw, int dh, int dfmt, int flip, int aa) {
    if (!src || !dst || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0 || !render_ready()) return 0;
    lock();
    invalidate_fbo();
    invalidate_frag_gl();
    /* the source may start inside a larger colour surface: the game shares one render buffer
     * between the screens (sead FrameBufferCTR top 240x400 and bottom 240x320 both use the
     * 0x1F000080 buffer) and transfers the bottom screen from 80 rows into it */
    uintptr_t a = (uintptr_t)src;
    Surface *s = surface_at(a, 0);
    int off_rows = 0;
    if (s && s->addr != a) {
        size_t row_bytes = (size_t)s->w * (size_t)fmt_bytes(s->fmt);
        size_t off = a - s->addr;
        if (row_bytes && off % row_bytes == 0 && (int)(off / row_bytes) < s->h) off_rows = (int)(off / row_bytes);
        else s = NULL;
    }
    if (!s) s = surface_get(a, sw, sh, sfmt, false);
    Display *d = display_at((uintptr_t)dst);
    Surface *t = d ? display_image(d, dw, dh, dfmt) : surface_get((uintptr_t)dst, dw, dh, dfmt, false);
    {   /* debug ALBW_PASS_TRACE=1: each copy to a display with the draws since that display's last copy */
        static int tr = -1;
        static uintptr_t last_dst[4]; static unsigned long last_n[4];
        if (tr < 0) tr = getenv("ALBW_PASS_TRACE") != NULL;
        if (tr && d) {
            int k = 0;
            while (k < 4 && last_dst[k] && last_dst[k] != (uintptr_t)dst) k++;
            if (k < 4) {
                extern long g_plat_frames __attribute__((weak));
                if (!last_dst[k]) { last_dst[k] = (uintptr_t)dst; last_n[k] = g_render_draws; }
                static unsigned long last_any;
                fprintf(stderr, "pass: f=%ld copy %p+%d rows -> display %p %dx%d draws %lu since-any %lu\n", &g_plat_frames ? g_plat_frames : 0L,
                        (void *)a, off_rows, dst, dw, dh, g_render_draws - last_n[k], g_render_draws - last_any);
                last_n[k] = g_render_draws;
                last_any = g_render_draws;
            }
        }
    }
    int ok = 0;
    if (s && t && s != t) {
        int S = R.scale;
        /* AA downscale: 0 none, 1 2x horizontal, 2 2x2; the transfer reads only what the output
         * needs (input rows beyond dh * ay are not read) */
        int ax = aa >= 1 ? 2 : 1, ay = aa >= 2 ? 2 : 1;
        int bw = dw * ax, bh = dh * ay;
        if (bw > sw) bw = sw;
        if (bh > sh) bh = sh;
        if (bw > s->w) bw = s->w;
        if (bh > s->h - off_rows) bh = s->h - off_rows;
        int ow = bw / ax, oh = bh / ay;
        /* memory row m of the source = GL row s->h-1-m (top window row first in memory); the
         * destination keeps memory row order: source memory row off_rows -> destination row 0 */
        int sy1 = s->h - off_rows, sy0 = sy1 - bh;
        int dy1 = dh, dy0 = dh - oh;
        /* widescreen: a copy of the whole top buffer takes all its physical rows (into all of the
         * destination's); a part (bottom screen) stays 1:1. In logical units times S below. */
        float sy0f = (float)sy0, sy1f = (float)sy1, dy0f = (float)dy0, dy1f = (float)dy1;
        /* wide buffers: rows from the start of the top buffer (the top screen's pass, drawn
         * stretched) map in proportion; a part further in (the bottom screen's 240x320 at +80
         * rows of the shared buffer, drawn 1:1) does not */
        if (off_rows == 0 && sph(s) != s->h) { float k = (float)sph(s) / s->h; sy0f *= k; sy1f *= k; }
        if (sph(t) != t->h) { float k = (float)sph(t) / t->h; dy0f *= k; dy1f *= k; }
        if (flip) { float tmp = dy0f; dy0f = dy1f; dy1f = tmp; }
        glDisable(GL_SCISSOR_TEST);
        rglColorMask(1, 1, 1, 1);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, s->fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, t->fbo);
        invalidate_fbo();
        rglBlitFramebuffer(0, (int)(sy0f * S), bw * S, (int)(sy1f * S), 0, (int)(dy0f * S), ow * S, (int)(dy1f * S), GL_COLOR_BUFFER_BIT,
                           (ax > 1 || ay > 1) ? GL_LINEAR : GL_NEAREST);
        /* The colour buffer at 0x1F000080 is shared by the screens: each frame the top screen is
         * drawn into it and copied to its display (twice, one per eye), and every other frame the
         * bottom screen is drawn into rows 80-400 and copied to the bottom display. Once a region
         * has been copied to a DISPLAY its contents are not needed any more: clear exactly that
         * region (colour 0, depth far, stencil 0), so the next pass starts clean even if its own
         * clear draw fails. Before, a pass that drew nothing (user slot 3, Eastern Palace 1F) left
         * the bottom screen's map in the buffer and it was copied to the top screen ("the items
         * menu keeps coming up"). Copies to other surfaces (captures used later in the frame) keep
         * it. ALBW_KEEP_AFTER_SCANOUT=1 turns this off. */
        static int keep_scanout = -1;
        if (keep_scanout < 0) keep_scanout = getenv("ALBW_KEEP_AFTER_SCANOUT") != NULL;
        if (d && s->fbo && !keep_scanout) {
            static const float black[4] = {0, 0, 0, 0};
            bind_fbo(s->fbo);
            glEnable(GL_SCISSOR_TEST);
            glScissor(0, (int)(sy0f * S), bw * S, (int)((sy1f - sy0f) * S));
            glDepthMask(GL_TRUE);
            rglClearBufferfv(GL_COLOR, 0, black);
            rglClearBufferfi(GL_DEPTH_STENCIL, 0, 1.0f, 0);
            glDisable(GL_SCISSOR_TEST);
        }
        bind_fbo(R.cur_fbo);
        invalidate_frag_gl();
        R.frag_dirty = true;
        if (d) d->valid = true;
        ok = 1;
        R.st.transfers++;
        if (g_trace || dumping()) rlog("transfer %#lx (+%d rows of %#lx) %dx%d -> %s %#lx %dx%d flip %d aa %d", (unsigned long)a,
                          off_rows, (unsigned long)s->addr, sw, sh, d ? "display" : "surface",
                          (unsigned long)(uintptr_t)dst, dw, dh, flip, aa);
    }
    unlock();
    return ok;
}

void render_block_copy(const void *src, void *dst, uint32_t size) {
    render_mem_written(dst, size);
    if (!render_ready()) return;
    lock();
    invalidate_fbo();
    invalidate_frag_gl();
    Surface *s = surface_at((uintptr_t)src, 0);
    if (s && s->addr == (uintptr_t)src && size >= s->bytes / 2) {
        Display *d = display_at((uintptr_t)dst);
        Surface *t = d ? display_image(d, s->w, s->h, s->fmt) : surface_get((uintptr_t)dst, s->w, s->h, s->fmt, false);
        if (t && t != s) {
            glDisable(GL_SCISSOR_TEST);
            rglColorMask(1, 1, 1, 1);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, s->fbo);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, t->fbo);
            invalidate_fbo();
            rglBlitFramebuffer(0, 0, s->w * R.scale, sph(s) * R.scale, 0, 0, t->w * R.scale, sph(t) * R.scale,
                               GL_COLOR_BUFFER_BIT, GL_NEAREST);
            bind_fbo(R.cur_fbo);
            invalidate_frag_gl();
            R.frag_dirty = true;
            if (d) d->valid = true;
        }
    }
    unlock();
}

int render_scanout(int screen, const void *mem) {
    if (!mem || !render_ready()) return 0;
    lock();
    Display *d = display_at((uintptr_t)mem);
    int ok = 0;
    if (d && d->valid && d->img) {
        int sw, sh;
        plat_screen_size(screen, &sw, &sh);
        glViewport(0, 0, sw, sh);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);
        glDisable(GL_COLOR_LOGIC_OP);
        glDisable(GL_STENCIL_TEST);
        rglColorMask(1, 1, 1, 1);
        glUseProgram(R.scan_prog);
        int rot = R.scanout_mode == 1 ? 0 : R.scanout_mode == 2 ? 1 : R.scanout_mode == 3 ? 2
                : d->img->w < d->img->h ? 1 : 0; /* portrait buffer = rotated LCD */
        glUniform1i(R.scan_rot, rot);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, d->img->tex);
        glBindVertexArray(R.vao);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glBindVertexArray(0);
        R.frag_dirty = true;
        R.tev_dirty = true;
        ok = 1;
    }
    gl_shadow_invalidate_all();
    unlock();
    return ok;
}

/* render_scanout's test alone (no GL): until a loaded state's game transfers its next frame,
 * render_display_register leaves every display invalid and present_now clears the screens instead */
int render_display_shown(const void *mem) {
    if (!mem || !render_ready()) return 0;
    lock();
    Display *d = display_at((uintptr_t)mem);
    int ok = d && d->valid && d->img;
    unlock();
    return ok;
}

int render_read_surface(uintptr_t color_addr, uint8_t *rgba, int *w, int *h) {
    if (!render_ready()) return 0;
    lock();
    Surface *s = surface_at(color_addr, 0);
    Display *d = s ? NULL : display_at(color_addr);
    if (!s && d && d->img) s = d->img;
    int ok = 0;
    if (s) {
        *w = s->w * R.scale;
        *h = sph(s) * R.scale;
        if (rgba) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, s->fbo);
            invalidate_fbo();
            rglReadPixels(0, 0, *w, *h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
            bind_fbo(R.cur_fbo);
        }
        ok = 1;
    }
    unlock();
    return ok;
}

/* ================================================================== textures */

static uint64_t hash_bytes(const void *p, size_t n) {
    const uint64_t *q = p;
    uint64_t h = 0xcbf29ce484222325ull ^ n;
    size_t i = 0;
    for (; i + 8 <= n; i += 8) h = (h ^ q[i / 8]) * 0x100000001b3ull;
    for (; i < n; i++) h = (h ^ ((const uint8_t *)p)[i]) * 0x100000001b3ull;
    return h;
}

/* ---------------------------------------------------------------- T2-1: texture dirty checks
 * Kept outside R / TexEnt (their layouts stay): a faster content hash, a re-hash backoff for small static
 * textures and a page index so render_mem_written finds the textures a write overlaps without walking all
 * of R.tex. ALBW_NO_TEXHASH_OPT=1 restores the plain FNV hash, the per-frame re-hash and the linear scan. */
static int g_texhash_opt = -1;
static int texhash_opt(void) {
    if (g_texhash_opt < 0) g_texhash_opt = getenv("ALBW_NO_TEXHASH_OPT") == NULL;
    return g_texhash_opt;
}
/* T2-2 kill switch: ALBW_NO_VTX_OPT=1 = one upload per vertex attribute and an index scan per draw */
static int g_vtx_opt = -1;
static int vtx_opt(void) {
    if (g_vtx_opt < 0) g_vtx_opt = getenv("ALBW_NO_VTX_OPT") == NULL;
    return g_vtx_opt;
}

/* counters (tests, ALBW_PASS_TRACE-style probes in gdb) */
unsigned long render_texhash_checked, render_texhash_skipped, render_texidx_queries, render_texidx_scans;
unsigned long render_vtx_uploads, render_vtx_uploads_saved;
unsigned long render_texpack_queued, render_texpack_applied, render_texpack_dropped, render_texpack_kept;

/* 64-bit content hash for the dirty checks: independent 32-bit lanes (4 on i386: registers; 8 on 64-bit), ONE
   multiply per 4 bytes and no 64-bit multiply (the FNV-64 above is a serial multiply chain per 8 bytes). Every
   step is a bijection of the lane for a given input word and of the input word for a given lane, so a change of
   any single 32-bit word always changes the result. Unaligned / short input is read through memcpy. Measured
   (clang 23 -O2, WSL, 1 KiB - 256 KiB): about 1.3-1.5x the FNV-64 on i386, 1.1-1.4x on x86-64 (the FNV prime
   2^40 + 0x1b3 is cheap on i386). Only compared within one run (t->hash is not saved), so the lane count may
   differ between builds. */
#if UINTPTR_MAX > 0xFFFFFFFFu
#define TH_LANES 8
#else
#define TH_LANES 4
#endif
#define TH_P1 2654435761u
#define TH_P2 2246822519u
#define TH_P3 3266489917u
#define TH_P4 668265263u
static inline uint32_t th_rotl(uint32_t x, int r) { return (x << r) | (x >> (32 - r)); }
static inline uint32_t th_rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline uint32_t th_aval(uint32_t h) {
    h ^= h >> 15; h *= TH_P2; h ^= h >> 13; h *= TH_P3; h ^= h >> 16;
    return h;
}
static uint64_t tex_hash_fast(const void *data, size_t n) {
    const uint8_t *p = (const uint8_t *)data, *end = p + n;
#define TH_STEP(v, o) v = th_rotl((v + th_rd32(p + (o))) * TH_P1, 15)
    uint32_t v0 = TH_P4, v1 = 2u * TH_P4, v2 = 3u * TH_P4, v3 = 4u * TH_P4;
#if TH_LANES == 8
    uint32_t v4 = 5u * TH_P4, v5 = 6u * TH_P4, v6 = 7u * TH_P4, v7 = 8u * TH_P4;
#endif
    for (const uint8_t *stop = p + n / (4 * TH_LANES) * (4 * TH_LANES); p < stop; p += 4 * TH_LANES) {
        TH_STEP(v0, 0); TH_STEP(v1, 4); TH_STEP(v2, 8); TH_STEP(v3, 12);
#if TH_LANES == 8
        TH_STEP(v4, 16); TH_STEP(v5, 20); TH_STEP(v6, 24); TH_STEP(v7, 28);
#endif
    }
#undef TH_STEP
#if TH_LANES == 8
    const uint32_t v[TH_LANES] = {v0, v1, v2, v3, v4, v5, v6, v7};
#else
    const uint32_t v[TH_LANES] = {v0, v1, v2, v3};
#endif
    uint64_t n64 = (uint64_t)n;
    uint32_t lo = (uint32_t)n64 ^ 0x5BD1E995u, hi = (uint32_t)(n64 >> 32) ^ 0x1B873593u;
    for (int k = 0; k < TH_LANES; k++) {
        lo = th_rotl((lo ^ v[k]) * TH_P2, 13);
        hi = th_rotl((hi + v[k]) * TH_P3, 17);
    }
    for (; end - p >= 4; p += 4) {
        uint32_t w = th_rd32(p);
        lo = th_rotl(lo + w * TH_P3, 17) * TH_P4;
        hi = th_rotl(hi ^ (w * TH_P1), 15) * TH_P2;
    }
    for (; p < end; p++) {
        lo = th_rotl(lo + *p * TH_P1, 11) * TH_P2;
        hi = th_rotl(hi ^ (*p * TH_P4), 13) * TH_P3;
    }
    lo = th_aval(lo);
    return (uint64_t)th_aval(hi ^ th_rotl(lo, 16)) << 32 | lo;
}
static uint64_t tex_bytes_hash(const void *p, size_t n) { return texhash_opt() ? tex_hash_fast(p, n) : hash_bytes(p, n); }

/* per-TexEnt state that is not in TexEnt (indexed like R.tex) */
typedef struct {
    uint64_t tp_req_hash;  /* async texpack: t->hash when tp_seq was requested */
    uint64_t tp_hash;      /* async texpack: t->hash of the bytes the shown replacement belongs to */
    uint32_t tp_seq;       /* async texpack: the outstanding request (0: none) */
    uint32_t bo_next;      /* backoff: frame of the next re-hash check */
    uint8_t bo_streak;     /* backoff: consecutive unchanged checks (saturates) */
    uint8_t bo_volatile;   /* backoff: the CPU changed it unannounced once: re-hash every frame for good */
    uint8_t tp_shown;      /* async texpack: t->tex holds the replacement for content tp_hash */
    uint8_t tp_levels;     /* async texpack: mip levels of the shown replacement */
} TexAux;
static TexAux *g_tex_aux;
static size_t g_tex_aux_cap;
static TexAux *tex_aux(size_t idx) {
    if (idx >= g_tex_aux_cap) {
        size_t nc = g_tex_aux_cap ? g_tex_aux_cap : 64;
        while (nc <= idx) nc *= 2;
        g_tex_aux = xrealloc(g_tex_aux, nc * sizeof *g_tex_aux);
        memset(g_tex_aux + g_tex_aux_cap, 0, (nc - g_tex_aux_cap) * sizeof *g_tex_aux);
        g_tex_aux_cap = nc;
    }
    return &g_tex_aux[idx];
}

/* re-hash backoff of small textures nobody announces writes to: after 30 unchanged checks every 2nd frame,
   after 90 every ALBW_TEXHASH_BACKOFF-th (default 1 = every frame; opt-in 2..60). A texture the CPU was once seen
   to change (font sheets, glyph caches) is marked volatile and keeps its per-frame check. */
static int texhash_backoff_max(void) {
    static int mx = -1;
    if (mx < 0) {
        const char *e = getenv("ALBW_TEXHASH_BACKOFF");
        mx = e ? atoi(e) : 1;
        if (mx < 1) mx = 1;
        if (mx > 60) mx = 60;
    }
    return mx;
}
static void texhash_backoff_unchanged(TexAux *x) {
    if (x->bo_streak < 255) x->bo_streak++;
    int mx = texhash_backoff_max();
    uint32_t iv = x->bo_streak >= 90 ? (uint32_t)mx : x->bo_streak >= 30 ? (uint32_t)(mx < 2 ? mx : 2) : 1u;
    x->bo_next = R.frame + iv;
}

/* page index of the texture ranges render_mem_written checks: page -> list of R.tex indices whose range
   (texfmt_size x2, or each cube face) touches it. Built incrementally (R.tex only grows); a range that wraps
   the address space or spans more than RNG_MAX_PAGES pages goes to a list that every query checks. */
#define RNG_SHIFT 16
#define RNG_MAX_PAGES 512u
#define RNG_QUERY_MAX_PAGES 1024u
typedef struct { uint32_t tex, next; } RngNode;   /* next: node index + 1 (0: end) */
static uintptr_t *g_rng_key;   /* page + 1 (0: empty slot) */
static uint32_t *g_rng_head;   /* first node index + 1 */
static size_t g_rng_cap, g_rng_used;
static RngNode *g_rng_node;
static size_t g_rng_nnode, g_rng_capnode;
static uint32_t *g_rng_big;
static size_t g_rng_nbig, g_rng_capbig;
static size_t g_rng_indexed;   /* R.tex[0 .. g_rng_indexed) are in the index */
static bool g_rng_stale = true;
static uint32_t *g_rng_seen;   /* per R.tex index: query stamp (one candidate check per query) */
static size_t g_rng_seen_cap;
static uint32_t g_rng_stamp;

static size_t rng_slot(uintptr_t page) {
    size_t mask = g_rng_cap - 1;
    size_t i = (size_t)(((uint64_t)page * 0x9E3779B97F4A7C15ull) >> 32) & mask;
    while (g_rng_key[i] && g_rng_key[i] != page + 1) i = (i + 1) & mask;
    return i;
}
static void rng_grow(void) {
    size_t oc = g_rng_cap, nc = oc ? oc * 2 : 1024;
    uintptr_t *ok = g_rng_key;
    uint32_t *oh = g_rng_head;
    g_rng_key = calloc(nc, sizeof *g_rng_key);
    g_rng_head = calloc(nc, sizeof *g_rng_head);
    if (!g_rng_key || !g_rng_head) { rlog("out of memory"); abort(); }
    g_rng_cap = nc;
    for (size_t i = 0; i < oc; i++)
        if (ok[i]) {
            size_t s = rng_slot(ok[i] - 1);
            g_rng_key[s] = ok[i];
            g_rng_head[s] = oh[i];
        }
    free(ok);
    free(oh);
}
static void rng_add_page(uintptr_t page, uint32_t tex) {
    if ((g_rng_used + 1) * 2 > g_rng_cap) rng_grow();
    size_t s = rng_slot(page);
    if (!g_rng_key[s]) { g_rng_key[s] = page + 1; g_rng_used++; }
    VEC_PUSH(g_rng_node, g_rng_nnode, g_rng_capnode);
    g_rng_node[g_rng_nnode] = (RngNode){tex, g_rng_head[s]};
    g_rng_head[s] = (uint32_t)(++g_rng_nnode);
}
static uint64_t span_end(uintptr_t a, size_t bytes) {
    return (uint64_t)a <= UINT64_MAX - (uint64_t)bytes ? (uint64_t)a + (uint64_t)bytes : UINT64_MAX;
}
static int span_overlaps(uintptr_t a, uint64_t ae, uintptr_t b, uint64_t be) {
    return (uint64_t)a < be && (uint64_t)b < ae;
}
static void rng_add_span(uintptr_t a, size_t bytes, uint32_t tex) {
    if (!bytes) return;   /* never overlaps anything (render_mem_written's test) */
    uint64_t last = (uint64_t)a + (uint64_t)(bytes - 1);
    if (last < (uint64_t)a || last > (uint64_t)UINTPTR_MAX || (last >> RNG_SHIFT) - ((uint64_t)a >> RNG_SHIFT) >= RNG_MAX_PAGES) {
        VEC_PUSH(g_rng_big, g_rng_nbig, g_rng_capbig);
        g_rng_big[g_rng_nbig++] = tex;
        return;
    }
    for (uintptr_t pg = a >> RNG_SHIFT; pg <= (uintptr_t)last >> RNG_SHIFT; pg++) rng_add_page(pg, tex);
}
static size_t tex_dirty_span(const TexEnt *t) { return texfmt_size(t->fmt, t->w, t->h) * (t->cube ? 1 : 2); }
static void rng_sync(void) {
    if (g_rng_stale || g_rng_indexed > R.ntex) {
        if (g_rng_key) memset(g_rng_key, 0, g_rng_cap * sizeof *g_rng_key);
        if (g_rng_head) memset(g_rng_head, 0, g_rng_cap * sizeof *g_rng_head);
        g_rng_used = g_rng_nnode = g_rng_nbig = g_rng_indexed = 0;
        g_rng_stale = false;
    }
    for (; g_rng_indexed < R.ntex; g_rng_indexed++) {
        const TexEnt *t = &R.tex[g_rng_indexed];
        size_t bytes = tex_dirty_span(t);
        if (t->cube) for (int f = 0; f < 6; f++) rng_add_span(t->faces[f], bytes, (uint32_t)g_rng_indexed);
        else rng_add_span(t->addr, bytes, (uint32_t)g_rng_indexed);
    }
}
/* render_mem_written's per-texture test, overflow-safe */
static bool tex_write_overlaps(const TexEnt *t, uintptr_t a, uint64_t e) {
    size_t bytes = tex_dirty_span(t); /* + mip chain bound */
    if (t->cube) {
        for (int f = 0; f < 6; f++)
            if (span_overlaps(t->faces[f], span_end(t->faces[f], bytes), a, e)) return true;
        return false;
    }
    return span_overlaps(t->addr, span_end(t->addr, bytes), a, e);
}
static void tex_mark_written_linear(uintptr_t a, uint64_t e) {
    for (size_t i = 0; i < R.ntex; i++)
        if (tex_write_overlaps(&R.tex[i], a, e)) R.tex[i].dirty = true;
}
static void rng_check(uint32_t ti, uintptr_t a, uint64_t e) {
    if (ti >= R.ntex || g_rng_seen[ti] == g_rng_stamp) return;
    g_rng_seen[ti] = g_rng_stamp;
    TexEnt *t = &R.tex[ti];
    if (!t->dirty && tex_write_overlaps(t, a, e)) t->dirty = true;
}
/* exactly the textures the linear scan marks: every overlapping range shares a page with [a, e) (or is in the
   big list) and each candidate goes through the same test */
static void tex_mark_written(uintptr_t a, uint64_t e) {
    if (!texhash_opt() || e <= (uint64_t)a || e - 1 > (uint64_t)UINTPTR_MAX ||
        (((uintptr_t)(e - 1)) >> RNG_SHIFT) - (a >> RNG_SHIFT) >= RNG_QUERY_MAX_PAGES) {
        render_texidx_scans++;
        tex_mark_written_linear(a, e);
        return;
    }
    render_texidx_queries++;
    rng_sync();
    if (g_rng_seen_cap < R.ntex) {
        size_t nc = g_rng_seen_cap ? g_rng_seen_cap : 64;
        while (nc < R.ntex) nc *= 2;
        g_rng_seen = xrealloc(g_rng_seen, nc * sizeof *g_rng_seen);
        memset(g_rng_seen + g_rng_seen_cap, 0, (nc - g_rng_seen_cap) * sizeof *g_rng_seen);
        g_rng_seen_cap = nc;
    }
    if (++g_rng_stamp == 0) {   /* wrapped: forget every stamp */
        memset(g_rng_seen, 0, g_rng_seen_cap * sizeof *g_rng_seen);
        g_rng_stamp = 1;
    }
    for (size_t i = 0; i < g_rng_nbig; i++) rng_check(g_rng_big[i], a, e);
    if (!g_rng_used) return;
    uintptr_t last = (uintptr_t)(e - 1);
    for (uintptr_t pg = a >> RNG_SHIFT; pg <= last >> RNG_SHIFT; pg++) {
        size_t s = rng_slot(pg);
        if (!g_rng_key[s]) continue;
        for (uint32_t nd = g_rng_head[s]; nd; nd = g_rng_node[nd - 1].next) rng_check(g_rng_node[nd - 1].tex, a, e);
    }
}

/* ---------------------------------------------------------------- T2-2: branchless index min/max */
static void idx_scan(const void *indices, int index_u16, uint32_t count, uint32_t *mn_out, uint32_t *mx_out) {
    uint32_t mn = 0xFFFFFFFFu, mx = 0;
    if (index_u16) {
        const uint16_t *q = (const uint16_t *)indices;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t v = q[i];
            mn = v < mn ? v : mn;
            mx = v > mx ? v : mx;
        }
    } else {
        const uint8_t *q = (const uint8_t *)indices;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t v = q[i];
            mn = v < mn ? v : mn;
            mx = v > mx ? v : mx;
        }
    }
    *mn_out = mn;
    *mx_out = mx;
}

void render_mem_written(const void *addr, size_t size) {
    if (!addr || !size) return;
    if (R.ext.mem) R.ext.mem((uintptr_t)addr, size);
    uintptr_t a = (uintptr_t)addr;
    uint64_t e = span_end(a, size);
    lock();
    static int dbg = -1;
    if (dbg < 0) dbg = getenv("ALBW_SURF_WRITE_TRACE") != NULL;
    if (dbg && a >= 0x1F000000u && a < 0x1F600000u)
        rlog("vram-write %#lx +%#zx frame %u", (unsigned long)a, size, (unsigned)R.frame);
    if (dbg)
        for (size_t i = 0; i < R.nsurf; i++) {
            Surface *s = R.surf[i];
            if (span_overlaps(s->addr, span_end(s->addr, s->bytes), a, e)) {
                const uint32_t *w = (const uint32_t *)addr;
                size_t n = size / 4, same = 1;
                for (size_t k = 1; k < n; k++) if (w[k] != w[0]) { same = 0; break; }
                rlog("surf-write %#lx +%#zx into %s surface %#lx (%dx%d) first %08x uniform %zu frame %u",
                     (unsigned long)a, size, s->depth ? "depth" : "colour", (unsigned long)s->addr, s->w, s->h, n ? w[0] : 0,
                     same, (unsigned)R.frame);
            }
        }
    tex_mark_written(a, e);
    unlock();
}

static size_t level_bytes(int fmt, int w, int h, int levels) {
    size_t n = 0;
    for (int l = 0; l < levels; l++) {
        int lw = w >> l, lh = h >> l;
        if (lw < 8 || lh < 8) break;
        n += texfmt_size(fmt, lw, lh);
    }
    return n;
}

static void (GLPCS *tex_genmip_fn(void))(GLenum) {
    static void (GLPCS *genmip)(GLenum);
    if (!genmip) genmip = (void (GLPCS *)(GLenum))SDL_GL_GetProcAddress("glGenerateMipmap");
    return genmip;
}
/* mip levels a replacement texture gets (generated: packs ship level 0 only) */
static int tex_pack_levels(const TexEnt *t) {
    int n = 0;
    while (n < t->levels && (t->w >> n) >= 8 && (t->h >> n) >= 8) n++;
    return n < 1 ? 1 : n;
}
/* upload replacement `cp` (cw x ch RGBA8, freed here) into the texture bound to `target`; 0 when it is over the
   GPU's size limit (the caller then uploads the game's texture). max_first: set the level range before
   generating the mips (the asynchronous paths, where the texture already holds the game's own levels and a
   per-draw GL_TEXTURE_MAX_LEVEL); 0 keeps the original order exactly (ALBW_NO_ASYNC_TEXPACK=1). */
static int tex_put_replacement(TexEnt *t, GLenum target, uint8_t *cp, int cw, int ch, int max_first) {
    static GLint maxtex;
    if (!maxtex) glGetIntegerv(0x0D33 /* GL_MAX_TEXTURE_SIZE */, &maxtex);
    if (cw > maxtex || ch > maxtex) {   /* a 4K pack's 8192-pixel textures on a GPU that stops at 4096: keep the original */
        static int warned;
        if (!warned++) fprintf(stderr, "texpack: %dx%d is larger than this GPU's texture limit (%d); using the game's own texture\n", cw, ch, (int)maxtex);
        free(cp);
        return 0;
    }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, cw, ch, 0, GL_RGBA, GL_UNSIGNED_BYTE, cp);
    free(cp);
    int n = tex_pack_levels(t);
    void (GLPCS *genmip)(GLenum) = tex_genmip_fn();
    if (max_first) {
        glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, n - 1);
        if (genmip && n > 1) genmip(GL_TEXTURE_2D);
    } else {
        if (genmip && n > 1) genmip(GL_TEXTURE_2D);
        glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, n - 1);
    }
    t->up_levels = n;
    t->dirty = false;
    R.st.tex_uploads++;
    return 1;
}

/* T2-4: the asynchronous texture pack is in use (texpack.c linked, a pack found, ALBW_NO_ASYNC_TEXPACK unset) */
static uint32_t g_tp_seq;
static int tp_async_on(void) {
    return texpack_async_enabled && texpack_request && texpack_poll && texpack_async_enabled();
}

static void tex_upload(TexEnt *t) {
    static uint8_t *buf;
    static size_t cap;
    size_t need = (size_t)t->w * t->h * 4;
    if (need > cap) { buf = xrealloc(buf, need); cap = need; }
    GLenum target = t->cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
    glBindTexture(target, t->tex);
    if (!g_gl_active_tex_valid) {
        invalidate_tex_bindings();
    } else if (!t->cube) {
        g_gl_tex2d[g_gl_active_tex] = t->tex;
        g_gl_tex2d_valid[g_gl_active_tex] = true;
    } else if (g_gl_active_tex == 3) {
        g_gl_texcube3 = t->tex;
        g_gl_texcube3_valid = true;
    }
    int nfaces = t->cube ? 6 : 1;
    int levels = 0;
    if (!t->cube && t->addr && texpack_active()) {
        /* a replacement texture (texture pack, issues 1 and 4): found by the hash of the game's own bytes; its
           mip levels are generated, as the packs ship level 0 only */
        int cw = 0, ch = 0;
        size_t rawn = texfmt_size(t->fmt, t->w, t->h);
        if (tp_async_on()) {
            /* T2-4: the lookup runs on the texpack worker; the game's own texture is drawn until the replacement
               is drained (tp_drain, at frame end). A texture re-uploaded with the bytes its shown replacement
               belongs to keeps the replacement (the synchronous path would decode the same PNG again). */
            size_t idx = (size_t)(t - R.tex);
            TexAux *x = tex_aux(idx);
            int n = tex_pack_levels(t);
            if (x->tp_shown && level_bytes(t->fmt, t->w, t->h, 1) && x->tp_hash == t->hash) {
                if (n != x->tp_levels) {
                    glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
                    glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, n - 1);
                    void (GLPCS *gm)(GLenum) = tex_genmip_fn();
                    if (gm && n > 1) gm(GL_TEXTURE_2D);
                    x->tp_levels = (uint8_t)n;
                }
                t->up_levels = n;
                t->dirty = false;
                render_texpack_kept++;
                return;
            }
            x->tp_shown = 0;
            uint32_t seq = ++g_tp_seq ? g_tp_seq : ++g_tp_seq;
            if (texpack_request(t->fmt, t->w, t->h, (const void *)t->addr, rawn, (uint64_t)idx, seq) == TEXPACK_QUEUED) {
                x->tp_seq = seq;
                x->tp_req_hash = t->hash;
                render_texpack_queued++;
            } else {   /* queue full: as before, on this thread */
                x->tp_seq = 0;
                uint8_t *cp = texpack_load(t->fmt, t->w, t->h, (const void *)t->addr, rawn, &cw, &ch);
                if (cp && tex_put_replacement(t, target, cp, cw, ch, 1)) {
                    x->tp_shown = 1;
                    x->tp_hash = t->hash;
                    x->tp_levels = (uint8_t)t->up_levels;
                    return;
                }
            }
        } else {
            uint8_t *cp = texpack_load(t->fmt, t->w, t->h, (const void *)t->addr, rawn, &cw, &ch);
            if (cp && tex_put_replacement(t, target, cp, cw, ch, 0)) return;
        }
    }
    for (int f = 0; f < nfaces; f++) {
        const uint8_t *src = (const uint8_t *)(t->cube ? t->faces[f] : t->addr);
        if (!src) continue;
        int l = 0;
        for (; l < t->levels; l++) {
            int lw = t->w >> l, lh = t->h >> l;
            if (lw < 8 || lh < 8) break;
            if (tex_decode(t->fmt, src, lw, lh, buf)) break;
            {   /* debug: ALBW_TEX_DEBUG=1: every texture becomes a flat colour unique to its address, with an
                   8-texel checker (UV scale), a red band on the top rows and a blue band on the left
                   columns (orientation); alpha kept so cut-outs / masks still apply */
                static int td = -1;
                if (td < 0) td = getenv("ALBW_TEX_DEBUG") != NULL;
                if (td) {
                    uint32_t hsh = (uint32_t)(t->addr * 2654435761u) ^ (uint32_t)(t->addr >> 13);
                    uint8_t cr = (uint8_t)(64 + (hsh & 0x7F)), cg = (uint8_t)(64 + (hsh >> 8 & 0x7F)), cb = (uint8_t)(64 + (hsh >> 16 & 0x7F));
                    int band = lh / 16 > 1 ? lh / 16 : 1, bandx = lw / 16 > 1 ? lw / 16 : 1;
                    for (int y = 0; y < lh; y++)          /* buf rows: row 0 = bottom (image top = row lh-1) */
                        for (int x = 0; x < lw; x++) {
                            uint8_t *px = buf + ((size_t)y * lw + x) * 4;
                            int top = (lh - 1 - y) < band, left = x < bandx;
                            int chk = (((x >> (3 - (l < 3 ? l : 3))) ^ (y >> (3 - (l < 3 ? l : 3)))) & 1);
                            uint8_t r = cr, g = cg, b = cb;
                            if (chk) { r = (uint8_t)(r * 3 / 4); g = (uint8_t)(g * 3 / 4); b = (uint8_t)(b * 3 / 4); }
                            if (top) { r = 255; g = 0; b = 0; } else if (left) { r = 0; g = 0; b = 255; }
                            px[0] = r; px[1] = g; px[2] = b;
                        }
                }
            }
            if (l == 0 && f == 0) { /* debug: ALBW_TEX_DUMP_DIR=<dir>: every decoded texture (level 0) as a PAM image */
                static const char *dd = (const char *)1;
                if (dd == (const char *)1) dd = getenv("ALBW_TEX_DUMP_DIR");
                if (dd) {
                    char path[512];
                    snprintf(path, sizeof path, "%s/tex_%08lx_%dx%d_f%d.pam", dd, (unsigned long)t->addr, lw, lh, t->fmt);
                    FILE *fp = fopen(path, "wb");
                    if (fp) {
                        fprintf(fp, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", lw, lh);
                        for (int y = lh - 1; y >= 0; y--) fwrite(buf + (size_t)y * lw * 4, 4, (size_t)lw, fp); /* rows top first */
                        fclose(fp);
                    }
                }
            }
            {   /* experiment: ALBW_TEX_FLIPV=1 flips every 2D texture vertically */
                static int fv = -1;
                if (fv < 0) fv = getenv("ALBW_TEX_FLIPV") != NULL;
                if (fv && !t->cube)
                    for (int y = 0; y < lh / 2; y++) {
                        uint8_t *r0 = buf + (size_t)y * lw * 4, *r1 = buf + (size_t)(lh - 1 - y) * lw * 4;
                        for (int x = 0; x < lw * 4; x++) { uint8_t tmp = r0[x]; r0[x] = r1[x]; r1[x] = tmp; }
                    }
            }
            glTexImage2D(t->cube ? (GLenum)(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f) : GL_TEXTURE_2D, l, GL_RGBA8, lw, lh, 0,
                         GL_RGBA, GL_UNSIGNED_BYTE, buf);
            src += texfmt_size(t->fmt, lw, lh);
        }
        levels = l;
    }
    glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, levels > 0 ? levels - 1 : 0);
    t->up_levels = levels > 0 ? levels : 1;
    {   /* experiment: ALBW_TEX_GENMIP=1 replaces the stored mip levels with GL-generated ones */
        static int gm = -1;
        if (gm < 0) gm = getenv("ALBW_TEX_GENMIP") != NULL;
        if (gm && levels > 1) {
            static void (GLPCS *genmip)(GLenum);
            if (!genmip) genmip = (void (GLPCS *)(GLenum))SDL_GL_GetProcAddress("glGenerateMipmap");
            if (genmip) genmip(target);
        }
    }
    t->dirty = false;
    R.st.tex_uploads++;
}

static uint64_t tex_key_hash(uintptr_t addr, int w, int h, int fmt, bool cube, const uintptr_t *faces) {
    uint64_t k = 1469598103934665603ull ^ (uint64_t)addr;
    k = (k ^ (uint32_t)w) * 1099511628211ull;
    k = (k ^ (uint32_t)h) * 1099511628211ull;
    k = (k ^ (uint32_t)fmt) * 1099511628211ull;
    k = (k ^ (uint32_t)cube) * 1099511628211ull;
    if (cube)
        for (int f = 0; f < 6; f++) k = (k ^ (uint64_t)faces[f]) * 1099511628211ull;
    return k;
}

static void tex_lodbias_ensure(size_t n) {
    if (n <= g_tex_lodbias_cap) return;
    size_t nc = g_tex_lodbias_cap ? g_tex_lodbias_cap : 64;
    while (nc < n) nc *= 2;
    g_tex_lodbias = xrealloc(g_tex_lodbias, nc * sizeof *g_tex_lodbias);
    for (size_t i = g_tex_lodbias_cap; i < nc; i++) g_tex_lodbias[i] = -1e9f;
    g_tex_lodbias_cap = nc;
}

static void tex_ht_rebuild(void) {
    size_t cap = g_tex_ht_cap ? g_tex_ht_cap : 64;
    while (cap < R.ntex * 2 + 16) cap *= 2;
    free(g_tex_ht);
    g_tex_ht = calloc(cap, sizeof *g_tex_ht);
    if (!g_tex_ht) abort();
    g_tex_ht_cap = cap;
    for (size_t i = 0; i < R.ntex; i++) {
        const TexEnt *t = &R.tex[i];
        uint64_t k = tex_key_hash(t->addr, t->w, t->h, t->fmt, t->cube, t->faces);
        size_t slot = (size_t)k & (cap - 1);
        while (g_tex_ht[slot]) slot = (slot + 1) & (cap - 1);
        g_tex_ht[slot] = (uint32_t)(i + 1);
    }
    g_tex_ht_ntex = R.ntex;
}

static TexEnt *tex_lookup(const RTexUnit *u) {
    bool cube = u->type == 1 || u->type == 4;
    int levels = (u->min == 0 || u->min == 3) ? 1 : u->max_level + 1;
    if (levels < 1) levels = 1;
    if (!g_tex_ht || g_tex_ht_ntex != R.ntex || (R.ntex + 1) * 2 > g_tex_ht_cap) tex_ht_rebuild();
    size_t mask = g_tex_ht_cap - 1;
    size_t slot = (size_t)tex_key_hash(u->addr, u->w, u->h, u->fmt, cube, u->cube) & mask;
    while (g_tex_ht[slot]) {
        TexEnt *t = &R.tex[g_tex_ht[slot] - 1];
        if (t->addr == u->addr && t->w == u->w && t->h == u->h && t->fmt == u->fmt && t->cube == cube &&
            (!cube || !memcmp(t->faces, u->cube, sizeof t->faces))) {
            if (t->levels < levels) { t->levels = levels; t->dirty = true; }
            return t;
        }
        slot = (slot + 1) & mask;
    }
    {   /* debug: ALBW_TEX_TRACE=1: every texture's first use with its sampler request */
        static int tt = -1;
        if (tt < 0) tt = getenv("ALBW_TEX_TRACE") != NULL;
        if (tt) rlog("tex %#lx %dx%d fmt %d%s min %d mag %d max_level %d -> levels %d lod_bias %.2f wrap %d/%d",
                     (unsigned long)u->addr, u->w, u->h, u->fmt, cube ? " cube" : "", u->min, u->mag, u->max_level,
                     levels, (double)u->lod_bias, u->wrap_s, u->wrap_t);
    }
    VEC_PUSH(R.tex, R.ntex, R.captex);
    size_t idx = R.ntex++;
    TexEnt *t = &R.tex[idx];
    memset(t, 0, sizeof *t);
    t->addr = u->addr; t->w = u->w; t->h = u->h; t->fmt = u->fmt; t->cube = cube; t->levels = levels;
    memcpy(t->faces, u->cube, sizeof t->faces);
    t->p_wrap_s = t->p_wrap_t = t->p_min = t->p_mag = -1;
    t->p_maxl = t->p_minl = -1;
    glGenTextures(1, &t->tex);
    t->dirty = true;
    tex_lodbias_ensure(R.ntex);
    g_tex_lodbias[idx] = -1e9f;
    g_tex_ht[slot] = (uint32_t)(idx + 1);
    g_tex_ht_ntex = R.ntex;
    return t;
}

static const GLenum WRAP[4] = {GL_CLAMP_TO_EDGE, GL_CLAMP_TO_BORDER, GL_REPEAT, GL_MIRRORED_REPEAT};
static const GLenum MINF[6] = {GL_NEAREST, GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST_MIPMAP_LINEAR, GL_LINEAR,
                               GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR_MIPMAP_LINEAR};

static __attribute__((noinline)) void sampler_params(int unit, GLenum target, const RTexUnit *u,
                                                     int *ws, int *wt, int *mi, int *ma, float *last_lb, int levels) {
    int s = u->wrap_s & 3, t = u->wrap_t & 3, m = u->min < 6 ? u->min : 3, g = u->mag & 1;
    { /* experiment: ALBW_TEX_FORCE_LINEAR=1 samples every texture bilinear (+ linear mips) */
        static int fl = -1;
        if (fl < 0) fl = getenv("ALBW_TEX_FORCE_LINEAR") != NULL;
        if (fl) { m = levels > 1 ? 5 : 3; g = 1; }
    }
    if (levels <= 1) m = (m >= 3) ? 3 : 0; /* no mip chain: drop the mip part */
    if (*ws != s) { set_active_tex(unit); glTexParameteri(target, GL_TEXTURE_WRAP_S, (GLint)WRAP[s]); *ws = s; }
    if (*wt != t) { set_active_tex(unit); glTexParameteri(target, GL_TEXTURE_WRAP_T, (GLint)WRAP[t]); *wt = t; }
    if (*mi != m) { set_active_tex(unit); glTexParameteri(target, GL_TEXTURE_MIN_FILTER, (GLint)MINF[m]); *mi = m; }
    if (*ma != g) { set_active_tex(unit); glTexParameteri(target, GL_TEXTURE_MAG_FILTER, g ? GL_LINEAR : GL_NEAREST); *ma = g; }
    if (s == 1 || t == 1) {
        float bc[4] = {u->border[0] / 255.f, u->border[1] / 255.f, u->border[2] / 255.f, u->border[3] / 255.f};
        set_active_tex(unit);
        rglTexParameterfv(target, GL_TEXTURE_BORDER_COLOR, bc);
    }
    {   /* experiment: ALBW_TEX_LODBIAS=<f> added to every texture's LOD bias */
        static float xb = -1e9f;
        if (xb == -1e9f) { const char *e = getenv("ALBW_TEX_LODBIAS"); xb = e ? (float)atof(e) : 0.0f; }
        if (!g_gl_es) {
            float lb = u->lod_bias + xb;
            if (!last_lb || *last_lb != lb) {
                set_active_tex(unit);
                rglTexParameterf(target, GL_TEXTURE_LOD_BIAS, lb);  /* ES: no LOD bias parameter */
                if (last_lb) *last_lb = lb;
            }
        }
    }
}

/* bind texture unit i for the next draw */
static void bind_unit(int i) {
    const RTexUnit *u = &R.unit[i];
    if (!(R.tex_enable >> i & 1) || !u->addr || u->type == 5 || !u->w || !u->h) {
        bind_tex2d(i, 0);
        return;
    }
    bool cube = u->type == 1 || u->type == 4;
    if (!cube) {
        Surface *s = surface_at(u->addr, 0); /* render-to-texture */
        if (!s) s = surface_at(u->addr, 1);
        if (s && s->addr == u->addr) {
            bind_tex2d(i, s->tex);
            if (glshadow_disabled()) {
                int a = -1, b = -1, c = -1, d = -1;
                sampler_params(i, GL_TEXTURE_2D, u, &a, &b, &c, &d, NULL, 1);
            } else {
                RtSamplerShadow *rs = rt_samp_get(s->tex);
                sampler_params(i, GL_TEXTURE_2D, u, &rs->ws, &rs->wt, &rs->mi, &rs->ma, &rs->lod_bias, 1);
            }
            return;
        }
    }
    TexEnt *t = tex_lookup(u);
    size_t tidx = (size_t)(t - R.tex);
    tex_lodbias_ensure(tidx + 1);
    t->used_frame = R.frame;
    if (t->pre) {   /* uploaded ahead at load: the bytes may have changed since (any size, once) */
        t->pre = 0;
        if (!t->dirty && !cube && t->hash != tex_bytes_hash((const void *)t->addr, level_bytes(t->fmt, t->w, t->h, 1))) t->dirty = true;
    }
    bool fresh = false;   /* t->hash was just computed from the current bytes (T2-1: no second hash for the upload) */
    if (!t->dirty && t->checked_frame != R.frame) {
        /* CPU-written textures (font sheets...) are not announced: re-hash small ones once a frame */
        size_t n = level_bytes(t->fmt, t->w, t->h, 1);
        static int all = -1;   /* ALBW_TEX_REHASH_ALL=1: re-hash every texture once a frame (test) */
        if (all < 0) all = getenv("ALBW_TEX_REHASH_ALL") != NULL;
        if (!cube && (all || n <= 256 * 1024)) {
            TexAux *x = texhash_opt() && !all ? tex_aux(tidx) : NULL;   /* T2-1 backoff */
            if (x && !x->bo_volatile && (int32_t)(R.frame - x->bo_next) < 0) {
                render_texhash_skipped++;
            } else {
                uint64_t h = tex_bytes_hash((const void *)t->addr, n);
                render_texhash_checked++;
                if (h != t->hash) {
                    t->hash = h;
                    t->dirty = true;
                    fresh = texhash_opt() != 0;
                    if (x) { x->bo_volatile = 1; x->bo_streak = 0; }
                } else if (x) {
                    texhash_backoff_unchanged(x);
                }
            }
        }
        t->checked_frame = R.frame;
    }
    int unit = cube ? 3 : i;
    GLenum target = cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
    if (t->dirty) {
        if (!cube && !fresh) t->hash = tex_bytes_hash((const void *)t->addr, level_bytes(t->fmt, t->w, t->h, 1));
        if (texhash_opt()) { TexAux *x = tex_aux(tidx); x->bo_streak = 0; x->bo_next = R.frame + 1; }
        set_active_tex(unit);
        tex_upload(t);
        t->checked_frame = R.frame;
        t->p_wrap_s = t->p_wrap_t = t->p_min = t->p_mag = -1;
        t->p_maxl = t->p_minl = -1;
        g_tex_lodbias[tidx] = -1e9f;
    }
    if (cube) bind_texcube3(t->tex);
    else bind_tex2d(i, t->tex);
    /* This draw's own mip range. A texture is cached once per (address, size, format) and its
       levels are uploaded up to the largest max level any sampler asked for; on the PICA every
       draw clamps sampling to its own LOD range (TEXUNIT LOD register: max level, min level), so
       apply it per binding. Without this a model appearing with a longer mip chain changed the
       sampled levels of every other draw using the texture: the title flyover's sudden texture /
       tint jumps (BOOT_LOG 98). */
    int want = (u->min == 0 || u->min == 3) ? 1 : u->max_level + 1;
    int have = t->up_levels > 0 && t->up_levels < t->levels ? t->up_levels : t->levels;   /* never past the uploaded levels: */
    int eff = want < have ? want : have;                                                    /* mipmap-incomplete samples black */
    if (eff < 1) eff = 1;
    int minl = u->min_level < eff ? u->min_level : eff - 1;
    if (t->p_maxl != eff - 1) { set_active_tex(unit); glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, eff - 1); t->p_maxl = eff - 1; }
    if (t->p_minl != minl) { set_active_tex(unit); rglTexParameterf(target, GL_TEXTURE_MIN_LOD, (float)minl); t->p_minl = minl; }
    sampler_params(unit, target, u, &t->p_wrap_s, &t->p_wrap_t, &t->p_min, &t->p_mag, &g_tex_lodbias[tidx], eff);
}

/* ================================================================== pipeline state */

static void reset_state(void) {
    memset(&R.frag, 0, sizeof R.frag);
    R.frag.color_mask = 15;
    R.frag.depth_func = 1;
    R.frag.alpha_func = 1;
    R.frag.stencil_func = 1;
    R.frag.src_rgb = R.frag.src_a = 1;
    R.frag.depth_near = 0.f;
    R.frag.depth_far = 1.f;
    R.frag_dirty = true;
    memset(&R.tev, 0, sizeof R.tev);
    for (int i = 0; i < 6; i++) {
        RTevStage *s = &R.tev.stage[i];
        /* default combiner: stage 0 = primary colour, others pass the previous result */
        s->src_rgb[0] = s->src_a[0] = i == 0 ? 0 : 15;
    }
    R.tev_dirty = true;
    R.tex_enable = 0;
    R.prog_id = RPROG_CLIP;
    R.prog_variant = 0;
    fraglight_reset();
    g_spec_state_gen++;
    for (int i = 0; i < RENDER_MAX_ATTRIBS; i++) {
        memset(&R.attr[i], 0, sizeof R.attr[i]);
        R.attr[i].k[3] = 1;
    }
    R.vsf_dirty = true;
}

static const GLenum TESTF[8] = {GL_NEVER, GL_ALWAYS, GL_EQUAL, GL_NOTEQUAL, GL_LESS, GL_LEQUAL, GL_GREATER, GL_GEQUAL};
static const GLenum BEQ[5] = {GL_FUNC_ADD, GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT, GL_MIN, GL_MAX};
static const GLenum BF[15] = {GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_DST_COLOR,
                              GL_ONE_MINUS_DST_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA,
                              GL_ONE_MINUS_DST_ALPHA, GL_CONSTANT_COLOR, GL_ONE_MINUS_CONSTANT_COLOR,
                              GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA, GL_SRC_ALPHA_SATURATE};
static const GLenum SOP[8] = {GL_KEEP, GL_ZERO, GL_REPLACE, GL_INCR, GL_DECR, GL_INVERT, GL_INCR_WRAP, GL_DECR_WRAP};
/* PICA logic op order -> GL (GL_CLEAR + n) */
static const uint8_t LOGIC[16] = {0x0, 0x1, 0x2, 0x3, 0xF, 0xC, 0x5, 0xA, 0xE, 0x7, 0x8, 0x6, 0x9, 0x4, 0xB, 0xD};

static void apply_frag_ex(int eft_off) {
    if (glshadow_disabled()) invalidate_frag_gl();
    const RFragState *f = &R.frag;
    FragGLShadow *sh = &g_frag_gl;
    bool want_blend = false, want_blend_color = false, want_logic = false;
    GLenum want_eq_rgb = GL_FUNC_ADD, want_eq_a = GL_FUNC_ADD;
    GLenum want_srgb = GL_ONE, want_drgb = GL_ZERO, want_sa = GL_ONE, want_da = GL_ZERO;
    GLenum want_logic_op = GL_CLEAR;

    if (f->logic_enable && g_gl_es) {
        /* ES has no logic ops: those a blend can give (clear, no-op, copy); the rest draw as copy */
        unsigned op = LOGIC[f->logic_op & 15];
        if (op == 0x0 || op == 0x5) {   /* GL_CLEAR: 0; GL_NOOP: destination kept */
            want_blend = true;
            want_eq_rgb = want_eq_a = GL_FUNC_ADD;
            want_srgb = want_sa = GL_ZERO;
            want_drgb = want_da = op ? GL_ONE : GL_ZERO;
        } else {
            static unsigned warned;
            if (op != 0x3 && !(warned & 1u << op)) { warned |= 1u << op; rlog("GL ES: logic op %#x drawn as copy", op); }
        }
    } else if (f->logic_enable) {
        want_logic = true;
        want_logic_op = GL_CLEAR + LOGIC[f->logic_op & 15];
    } else if (f->blend_enable) {
        want_blend = true;
        want_eq_rgb = BEQ[f->eq_rgb < 5 ? f->eq_rgb : 0];
        want_eq_a = BEQ[f->eq_a < 5 ? f->eq_a : 0];
        want_srgb = BF[f->src_rgb % 15];
        want_drgb = BF[f->dst_rgb % 15];
        want_sa = BF[f->src_a % 15];
        want_da = BF[f->dst_a % 15];
        want_blend_color = true;
    }
    if (eft_off & EFT_FRAG_BLEND) want_blend = false;

    if (!g_gl_es) {
        if (!sh->valid || sh->logic_en != want_logic) {
            if (want_logic) glEnable(GL_COLOR_LOGIC_OP); else glDisable(GL_COLOR_LOGIC_OP);
            sh->logic_en = want_logic;
        }
        if (want_logic && (!sh->logic_op_valid || sh->logic_op != want_logic_op)) {
            rglLogicOp(want_logic_op);
            sh->logic_op = want_logic_op;
            sh->logic_op_valid = true;
        }
    }
    if (!sh->valid || sh->blend_en != want_blend) {
        if (want_blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
        sh->blend_en = want_blend;
    }
    if (want_blend) {
        if (!sh->blend_params_valid || sh->eq_rgb != want_eq_rgb || sh->eq_a != want_eq_a) {
            rglBlendEquationSeparate(want_eq_rgb, want_eq_a);
            sh->eq_rgb = want_eq_rgb;
            sh->eq_a = want_eq_a;
        }
        if (!sh->blend_params_valid || sh->src_rgb != want_srgb || sh->dst_rgb != want_drgb ||
            sh->src_a != want_sa || sh->dst_a != want_da) {
            rglBlendFuncSeparate(want_srgb, want_drgb, want_sa, want_da);
            sh->src_rgb = want_srgb;
            sh->dst_rgb = want_drgb;
            sh->src_a = want_sa;
            sh->dst_a = want_da;
        }
        sh->blend_params_valid = true;
        if (want_blend_color && (!sh->blend_color_valid || memcmp(sh->blend_color, f->blend_color, 4) != 0)) {
            rglBlendColor(f->blend_color[0] / 255.f, f->blend_color[1] / 255.f, f->blend_color[2] / 255.f,
                          f->blend_color[3] / 255.f);
            memcpy(sh->blend_color, f->blend_color, 4);
            sh->blend_color_valid = true;
        }
    }

    /* PICA writes depth whenever depth writes are on, even with the test off */
    bool want_dt = (f->depth_test || f->depth_write) && !(eft_off & EFT_FRAG_DEPTH);
    if (!sh->valid || sh->depth_test_en != want_dt) {
        if (want_dt) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        sh->depth_test_en = want_dt;
    }
    if (want_dt) {
        GLenum want_df = f->depth_test ? TESTF[f->depth_func & 7] : GL_ALWAYS;
        if (!sh->depth_func_valid || sh->depth_func != want_df) {
            glDepthFunc(want_df);
            sh->depth_func = want_df;
            sh->depth_func_valid = true;
        }
    }
    bool want_dw = f->depth_write != 0;
    if (!sh->valid || sh->depth_write != want_dw) {
        glDepthMask(want_dw ? GL_TRUE : GL_FALSE);
        sh->depth_write = want_dw;
    }

    uint8_t want_cm = (uint8_t)(f->color_mask & 15);
    if (!sh->valid || sh->color_mask != want_cm) {
        rglColorMask(want_cm & 1, want_cm >> 1 & 1, want_cm >> 2 & 1, want_cm >> 3 & 1);
        sh->color_mask = want_cm;
    }

    bool want_st = f->stencil_test != 0 && !(eft_off & EFT_FRAG_STENCIL);
    if (!sh->valid || sh->stencil_en != want_st) {
        if (want_st) glEnable(GL_STENCIL_TEST); else glDisable(GL_STENCIL_TEST);
        sh->stencil_en = want_st;
    }
    if (want_st) {
        GLenum sf = TESTF[f->stencil_func & 7];
        GLenum sfail = SOP[f->stencil_fail & 7], szf = SOP[f->stencil_zfail & 7], szp = SOP[f->stencil_zpass & 7];
        if (!sh->stencil_params_valid || sh->stencil_func != sf || sh->stencil_ref != f->stencil_ref ||
            sh->stencil_mask != f->stencil_mask) {
            rglStencilFunc(sf, f->stencil_ref, f->stencil_mask);
            sh->stencil_func = sf;
            sh->stencil_ref = f->stencil_ref;
            sh->stencil_mask = f->stencil_mask;
        }
        if (!sh->stencil_params_valid || sh->stencil_fail != sfail || sh->stencil_zfail != szf ||
            sh->stencil_zpass != szp) {
            rglStencilOp(sfail, szf, szp);
            sh->stencil_fail = sfail;
            sh->stencil_zfail = szf;
            sh->stencil_zpass = szp;
        }
        if (!sh->stencil_params_valid || sh->stencil_write != f->stencil_write) {
            rglStencilMask(f->stencil_write);
            sh->stencil_write = f->stencil_write;
        }
        sh->stencil_params_valid = true;
    }

    bool want_cull = f->cull != 0 && !(eft_off & EFT_FRAG_CULL);
    if (!sh->valid || sh->cull_en != want_cull) {
        if (want_cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
        sh->cull_en = want_cull;
    }
    if (want_cull) {
        static int cf = -1;   /* experiment: ALBW_CULL_FLIP=1 swaps the culled side */
        if (cf < 0) cf = getenv("ALBW_CULL_FLIP") != NULL;
        GLenum want_cf = (f->cull == 1) != (cf == 1) ? GL_FRONT : GL_BACK;
        if (!sh->cull_params_valid) {
            rglFrontFace(GL_CCW);
            rglCullFace(want_cf);
            sh->cull_face = want_cf;
            sh->cull_params_valid = true;
        } else if (sh->cull_face != want_cf) {
            rglCullFace(want_cf);
            sh->cull_face = want_cf;
        }
    }

    float n = f->depth_near, fa = f->depth_far;
    if (n == fa) { n = 0; fa = 1; }
    double dn = n < 0 ? 0 : n > 1 ? 1 : n;
    double df = fa < 0 ? 0 : fa > 1 ? 1 : fa;
    if (!sh->valid || sh->depth_near != dn || sh->depth_far != df) {
        rglDepthRange(dn, df);
        sh->depth_near = dn;
        sh->depth_far = df;
    }

    bool want_po = f->poly_offset_enable != 0;
    if (!sh->valid || sh->poly_offset_en != want_po) {
        if (want_po) glEnable(GL_POLYGON_OFFSET_FILL); else glDisable(GL_POLYGON_OFFSET_FILL);
        sh->poly_offset_en = want_po;
    }
    if (want_po) {
        float pu = f->poly_offset_units * g_polyofs_unit_scale * polyofs_user_scale();
        if (!sh->poly_offset_valid || sh->poly_offset_units != pu) {
            rglPolygonOffset(0.f, pu);
            sh->poly_offset_units = pu;
            sh->poly_offset_valid = true;
        }
    }

    /* widescreen: a viewport over all 400 rows of a top buffer covers its physical rows; the
     * scissor follows the same stretch */
    const Surface *vs = R.cur_c ? R.cur_c : R.cur_d;
    /* every pass over the whole buffer is stretched; the 3D projections are widened to match
     * (0057F6C0), and the layout shader (font.c, u_ws) draws HUD panes and text 1:1 and centred
     * inside the stretch, while panes that cover the whole width (fades, backgrounds) fill it */
    float fy = 1.0f, oy = 0.0f;
    if (vs && sph(vs) != vs->h && R.vp[1] == 0 && R.vp[3] == vs->h) fy = (float)sph(vs) / (float)vs->h;
    g_cur_fy = fy;

    bool want_sc = R.scissor;
    if (!sh->valid || sh->scissor_en != want_sc) {
        if (want_sc) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
        sh->scissor_en = want_sc;
    }
    if (want_sc) {
        int sx = R.sc[0] * R.scale;
        int sy = (int)((R.sc[1] * fy + oy) * R.scale);
        int sw = R.sc[2] * R.scale;
        int sh_h = (int)(R.sc[3] * R.scale * fy + 0.5f);
        if (!sh->scissor_rect_valid || sh->sc[0] != sx || sh->sc[1] != sy || sh->sc[2] != sw || sh->sc[3] != sh_h) {
            glScissor(sx, sy, sw, sh_h);
            sh->sc[0] = sx; sh->sc[1] = sy; sh->sc[2] = sw; sh->sc[3] = sh_h;
            sh->scissor_rect_valid = true;
        }
    }
    int vx = R.vp[0] * R.scale;
    int vy = (int)((R.vp[1] * fy + oy) * R.scale);
    int vw = R.vp[2] * R.scale;
    int vh = (int)(R.vp[3] * R.scale * fy + 0.5f);
    if (!sh->valid || sh->vp[0] != vx || sh->vp[1] != vy || sh->vp[2] != vw || sh->vp[3] != vh) {
        glViewport(vx, vy, vw, vh);
        sh->vp[0] = vx; sh->vp[1] = vy; sh->vp[2] = vw; sh->vp[3] = vh;
    }
    sh->valid = true;
    R.frag_dirty = false;
}
static __attribute__((noinline)) void apply_frag(void) { apply_frag_ex(0); }

/* ================================================================== internal resolution */

/* Re-create one surface at the current scale, its old contents stretched into the new texture
 * (render targets the game reuses across frames, such as the screen capture behind the pause
 * menus, keep their picture). `old` = the scale the surface was made with. */
static void surface_rescale(Surface *s, int old) {
    if (!s->tex) return;
    int oph = sph(s);
    GLuint otex = s->tex, ofbo = s->fbo;
    s->tex = s->fbo = 0;
    surface_alloc(s);
    R.st.surfaces--;
    glDisable(GL_SCISSOR_TEST);
    rglColorMask(1, 1, 1, 1);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, ofbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s->fbo);
    invalidate_fbo();
    if (s->depth) {
        glDepthMask(GL_TRUE);
        rglStencilMask(0xFF);
        rglBlitFramebuffer(0, 0, s->w * old, oph * old, 0, 0, s->w * R.scale, sph(s) * R.scale,
                           GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT, GL_NEAREST);
    } else {
        rglBlitFramebuffer(0, 0, s->w * old, oph * old, 0, 0, s->w * R.scale, sph(s) * R.scale,
                           GL_COLOR_BUFFER_BIT, GL_LINEAR);
    }
    rglDeleteFramebuffers(1, &ofbo);
    rt_samp_forget(otex);
    invalidate_tex_id(otex);
    glDeleteTextures(1, &otex);
    invalidate_frag_gl();
}

int render_get_scale(void) { return R.scale; }

/* Change the internal resolution (1..8 x the 3DS screens) between frames: every surface and
 * display image is re-created at the new size, the combined colour+depth FBOs rebuilt on use. */
void render_set_scale(int scale) {
    if (scale < 1 || scale > 8 || !render_ready()) return;
    lock();
    int old = R.scale;
    if (scale != old) {
        R.scale = scale;
        for (size_t i = 0; i < R.nfbo; i++) rglDeleteFramebuffers(1, &R.fbos[i].fbo);
        R.nfbo = 0;
        R.cur_fbo = 0;   /* may have been one of those: surface_alloc rebinds R.cur_fbo */
        invalidate_fbo();
        for (size_t i = 0; i < R.nsurf; i++) surface_rescale(R.surf[i], old);
        for (size_t i = 0; i < R.ndisp; i++)
            if (R.disp[i].img) surface_rescale(R.disp[i].img, old);
        R.cur_fbo = fbo_for(R.cur_c, R.cur_d);
        bind_fbo(R.cur_fbo);
        invalidate_frag_gl();
        R.frag_dirty = R.tev_dirty = R.vsf_dirty = true;
        rlog("internal scale %d -> %d", old, scale);
    }
    unlock();
}

/* Widescreen: rows = the top screen's long side in 3DS pixels (400 = off; 427 = 16:9). The
 * top-shaped surfaces and display images are re-created (contents stretched across). */
void render_set_widescreen(int rows) {
    if (rows < 400) rows = 400;
    if (rows > 800) rows = 800;
    if (!render_ready()) { g_ws_rows = rows; return; }
    lock();
    if (rows != g_ws_rows) {
        g_ws_rows = rows;
        for (size_t i = 0; i < R.nfbo; i++) rglDeleteFramebuffers(1, &R.fbos[i].fbo);
        R.nfbo = 0;
        R.cur_fbo = 0;
        invalidate_fbo();
        for (size_t i = 0; i < R.nsurf; i++)
            if (surf_wide_shape(R.surf[i])) surface_rescale(R.surf[i], R.scale);
        for (size_t i = 0; i < R.ndisp; i++)
            if (R.disp[i].img && surf_wide_shape(R.disp[i].img)) surface_rescale(R.disp[i].img, R.scale);
        R.cur_fbo = fbo_for(R.cur_c, R.cur_d);
        bind_fbo(R.cur_fbo);
        invalidate_frag_gl();
        R.frag_dirty = R.tev_dirty = R.vsf_dirty = true;
        rlog("widescreen: top screen %d x 240", rows);
    }
    unlock();
}

/* ================================================================== immediate API */

void render_set_target(uintptr_t color, int cfmt, uintptr_t depth, int dfmt, int w, int h) {
    if (!render_ready()) return;
    lock();
    Surface *c = color ? surface_get(color, w, h, cfmt, false) : R.cur_c;
    Surface *d = depth ? surface_get(depth, w, h, dfmt, true) : R.cur_d;
    if (color) R.cur_c = c;
    if (depth) R.cur_d = d;
    R.cur_fbo = fbo_for(R.cur_c, R.cur_d);
    bind_fbo(R.cur_fbo);
    R.frag_dirty = true;
    unlock();
}

void render_set_viewport(int x, int y, int w, int h) {
    R.vp[0] = x; R.vp[1] = y; R.vp[2] = w; R.vp[3] = h;
    R.frag_dirty = true;
}

void render_set_scissor(int enable, int x, int y, int w, int h) {
    R.scissor = enable != 0;
    R.sc[0] = x; R.sc[1] = y; R.sc[2] = w > 0 ? w : 0; R.sc[3] = h > 0 ? h : 0;
    R.frag_dirty = true;
}

RFragState *render_frag_state(void) { return &R.frag; }
void render_frag_dirty(void) {
    R.frag_dirty = true;
    if (g_in_ext_draw) invalidate_frag_gl();
}

void render_set_texunit(int unit, const RTexUnit *t) {
    if (unit < 0 || unit > 2) return;
    R.unit[unit] = *t;
}
void render_set_texconfig(int enable_mask, int tex2_from_tc1) {
    int en = enable_mask & 7, t2 = tex2_from_tc1 != 0;
    if (R.tex_enable != en || R.tex2_tc1 != t2) {
        R.tex_enable = en;
        R.tex2_tc1 = t2;
        g_spec_state_gen++;
    }
}
void render_set_tev(const RTev *t) {
    if (!memcmp(&R.tev, t, sizeof R.tev)) return;
    bool spec_changed = (R.tev.buf_update_rgb != t->buf_update_rgb ||
                         R.tev.buf_update_a != t->buf_update_a);
    if (!spec_changed) {
        for (int i = 0; i < 6; i++) {
            if (memcmp(&R.tev.stage[i], &t->stage[i], offsetof(RTevStage, konst)) != 0) {
                spec_changed = true;
                break;
            }
        }
    }
    R.tev = *t;
    R.tev_dirty = true;
    if (spec_changed) g_spec_state_gen++;
}
void render_set_tev_const(int mask, const uint8_t rgba[4]) {
    for (int i = 0; i < 6; i++)
        if (mask >> i & 1) memcpy(R.tev.stage[i].konst, rgba, 4);
    R.tev_dirty = true;
}
void render_set_tev_stages(int mask, const RTev *t, int flags) {
    bool changed = false, spec_changed = false;
    for (int i = 0; i < 6; i++) {
        if (mask >> i & 1) {
            if (memcmp(&R.tev.stage[i], &t->stage[i], sizeof R.tev.stage[i]) != 0) {
                if (!spec_changed &&
                    memcmp(&R.tev.stage[i], &t->stage[i], offsetof(RTevStage, konst)) != 0)
                    spec_changed = true;
                R.tev.stage[i] = t->stage[i];
                changed = true;
            }
        }
    }
    if (flags & 1) {
        if (R.tev.buf_update_rgb != t->buf_update_rgb || R.tev.buf_update_a != t->buf_update_a) {
            R.tev.buf_update_rgb = t->buf_update_rgb;
            R.tev.buf_update_a = t->buf_update_a;
            changed = true;
            spec_changed = true;
        }
    }
    if (flags & 2) {
        if (memcmp(R.tev.buf_color, t->buf_color, 4) != 0) {
            memcpy(R.tev.buf_color, t->buf_color, 4);
            changed = true;
        }
    }
    if (changed) R.tev_dirty = true;
    if (spec_changed) g_spec_state_gen++;
}
static void upload_uniforms(Program *p);

void render_set_program(int prog) { render_set_program_variant(prog, 0); }
void render_set_program_variant(int prog, int variant) {
    if (prog < 0 || prog >= RPROG_COUNT) prog = RPROG_CLIP;
    if (prog != R.prog_id || variant != R.prog_variant) {
        R.prog_id = prog;
        R.prog_variant = variant;
        R.tev_dirty = R.vsf_dirty = true;
    }
}

int render_current_program(int *variant) {
    if (variant) *variant = R.prog_variant;
    return R.prog_id;
}

void render_program_alias(uintptr_t key, int prog, int variant) {
    lock();
    size_t i = 0;
    for (; i < R.nalias; i++)
        if (R.alias[i].key == key) break;
    if (i == R.nalias) {
        VEC_PUSH(R.alias, R.nalias, R.capalias);
        R.nalias++;
    }
    R.alias[i] = (ProgAlias){key, prog, variant};
    unlock();
}

static bool alias_get(uintptr_t key, int *prog, int *variant) {
    if (!key) return false;
    for (size_t i = 0; i < R.nalias; i++)
        if (R.alias[i].key == key) { *prog = R.alias[i].prog; *variant = R.alias[i].variant; return true; }
    return false;
}

void render_set_ext(const RenderExt *ext) {
    lock();
    R.ext = *ext;
    unlock();
}

RTexUnit *render_texunit(int unit) { return &R.unit[unit < 0 || unit > 2 ? 0 : unit]; }

static bool dumping(void);
static void dump_read(uint8_t **buf);
static void dump_draw_after(const uint8_t *before, const char *kind, uint32_t count);
static uint8_t *g_ext_before;

int render_draw_bind(void) {
    /* External callers (h3d.c ibuf_upload/vtx_upload) may have already changed the bound VAO
     * (leaving VAO 0 bound) before calling render_draw_bind; invalidate BEFORE early returns too. */
    g_gl_vao_valid = false;
    g_gl_attr_val_valid = 0;
    g_gl_rvao_enabled_valid = false;
    if (!render_ready()) return 0;
    lock();
    g_gl_vao_valid = false;
    g_gl_attr_val_valid = 0;
    g_gl_rvao_enabled_valid = false;
    if (!R.cur_fbo) { WARN_ONCE("draw without a render target (dropped)"); unlock(); return 0; }
    if (glshadow_disabled()) { gl_shadow_invalidate_all(); g_gl_rvao_enabled_valid = false; }
    bind_fbo(R.cur_fbo);
    /* particle draws (nw::eft) run without the stencil test (BOOT_LOG 160y), plus optional
     * ALBW_EFT_FRAG=<letters> debug overrides (cached once via eft_frag_mask()) */
    if (R.prog_id == RPROG_EFT) {
        int ef = eft_frag_mask();
        if (glshadow_disabled()) {
            if (R.frag_dirty) apply_frag();
            glDisable(GL_STENCIL_TEST);
            if (ef & EFT_FRAG_DEPTH) glDisable(GL_DEPTH_TEST);
            if (ef & EFT_FRAG_BLEND) glDisable(GL_BLEND);
            if (ef & EFT_FRAG_CULL) glDisable(GL_CULL_FACE);
            invalidate_frag_gl();
            R.frag_dirty = true;
        } else {
            int eft_off = EFT_FRAG_STENCIL | ef;
            if (R.frag_dirty) {
                apply_frag_ex(eft_off);
            } else {
                if (!g_frag_gl.valid || g_frag_gl.stencil_en) {
                    glDisable(GL_STENCIL_TEST);
                    g_frag_gl.stencil_en = false;
                }
                if ((ef & EFT_FRAG_DEPTH) && (!g_frag_gl.valid || g_frag_gl.depth_test_en)) {
                    glDisable(GL_DEPTH_TEST);
                    g_frag_gl.depth_test_en = false;
                }
                if ((ef & EFT_FRAG_BLEND) && (!g_frag_gl.valid || g_frag_gl.blend_en)) {
                    glDisable(GL_BLEND);
                    g_frag_gl.blend_en = false;
                }
                if ((ef & EFT_FRAG_CULL) && (!g_frag_gl.valid || g_frag_gl.cull_en)) {
                    glDisable(GL_CULL_FACE);
                    g_frag_gl.cull_en = false;
                }
            }
            if (R.frag.stencil_test || ef) R.frag_dirty = true;   /* the next non-particle draw restores the recorded state */
        }
    } else if (R.frag_dirty) {
        apply_frag();
    }
    Program *p = spec_program(cur_program());
    use_program(p->prog);
    upload_uniforms(p);
    for (int i = 0; i < 3; i++) bind_unit(i);
    if (dumping()) { g_ext_before = NULL; dump_read(&g_ext_before); }
    g_in_ext_draw = true;
    /* External drawer (h3d.c) binds its own VAO and writes global generic vertex attributes 0..11. */
    g_gl_vao_valid = false;
    g_gl_attr_val_valid = 0;
    return 1; /* keeps the lock until render_draw_done */
}

/* Between render_draw_bind and render_draw_done: push this draw's depth back by `units` (polygon
 * offset, on top of the game's own). Used for the zoom-out neighbour terrain (render/h3d.c,
 * runtime/neighbour_terrain.c): wherever the game's own area draws, it wins over a neighbour.
 * The next draw re-applies the game's fragment state. */
void render_draw_behind(float units) {
    if (glshadow_disabled()) invalidate_frag_gl();
    if (!g_frag_gl.valid || !g_frag_gl.poly_offset_en) {
        glEnable(GL_POLYGON_OFFSET_FILL);
        g_frag_gl.poly_offset_en = true;
    }
    float mat = R.frag.poly_offset_enable ? R.frag.poly_offset_units * polyofs_user_scale() : 0.f;
    float pu = (mat + units) * g_polyofs_unit_scale;
    if (!g_frag_gl.poly_offset_valid || g_frag_gl.poly_offset_units != pu) {
        rglPolygonOffset(0.f, pu);
        g_frag_gl.poly_offset_units = pu;
        g_frag_gl.poly_offset_valid = true;
    }
    R.frag_dirty = true;
}

void render_draw_done(void) {
    if (dumping()) {
        dump_draw_after(g_ext_before, "extdraw", 0);
        if (R.prog_id == RPROG_EFT) {   /* particle uniforms: colour c82, texture repeat c83, block 0 scale / tex params */
            const float *c = R.vsf;
            rlog("dump:     eft c82 %g %g %g %g c83 %g %g %g %g | P2 %g %g %g %g P3 %g %g %g %g P4 %g %g %g %g",
                 c[82*4], c[82*4+1], c[82*4+2], c[82*4+3], c[83*4], c[83*4+1], c[83*4+2], c[83*4+3],
                 c[2*4], c[2*4+1], c[2*4+2], c[2*4+3], c[3*4], c[3*4+1], c[3*4+2], c[3*4+3], c[4*4], c[4*4+1], c[4*4+2], c[4*4+3]);
        }
    }
    if (glshadow_disabled()) glBindVertexArray(0);
    g_in_ext_draw = false;
    g_gl_vao_valid = false;
    g_gl_attr_val_valid = 0;
    R.st.draws++;
    unlock();
}
void render_set_vs_float(int reg, const float *v, int count) {
    if (reg < 0 || reg >= RENDER_VS_FLOATS) return;
    if (reg + count > RENDER_VS_FLOATS) count = RENDER_VS_FLOATS - reg;
    memcpy(&R.vsf[reg * 4], v, (size_t)count * 4 * sizeof(float));
    R.vsf_dirty = true;
}
void render_set_vs_bool(uint16_t mask) { R.vsb = mask; R.vsf_dirty = true; }
/* debug readback of the vertex-shader float / bool registers (render/h3d.c ALBW_H3D_DUMP) */
const RTev *render_tev_state(void) { return &R.tev; }
const float *render_vs_floats(uint16_t *bools) {
    if (bools) *bools = R.vsb;
    return R.vsf;
}
void render_set_attrib(int reg, const void *ptr, int type, int count, int stride) {
    if (reg < 0 || reg >= RENDER_MAX_ATTRIBS) return;
    R.attr[reg].ptr = (uintptr_t)ptr;
    R.attr[reg].type = type & 3;
    R.attr[reg].count = count < 1 ? 1 : count > 4 ? 4 : count;
    R.attr[reg].stride = stride;
    R.attr[reg].array = ptr != NULL;
}
void render_set_attrib_const(int reg, const float v[4]) {
    if (reg < 0 || reg >= RENDER_MAX_ATTRIBS) return;
    R.attr[reg].array = false;
    memcpy(R.attr[reg].k, v, sizeof R.attr[reg].k);
}
void render_disable_attribs(void) {
    for (int i = 0; i < RENDER_MAX_ATTRIBS; i++) R.attr[i].array = false;
}

/* fog LUTs registered by the producers (sdk/h3d.c decoder), by content key */
typedef struct { uint32_t key; float lut[128][2]; } FogLut;
static FogLut *g_fog_luts; static size_t g_nfog, g_capfog;
static pthread_mutex_t g_fog_mx = PTHREAD_MUTEX_INITIALIZER;
static int g_fog_reseed;

void render_fog_lut_set(uint32_t key, const float lut[128][2]) {
    if (!key) return;
    pthread_mutex_lock(&g_fog_mx);
    size_t i = 0;
    while (i < g_nfog && g_fog_luts[i].key != key) i++;
    if (i == g_nfog) {
        VEC_PUSH(g_fog_luts, g_nfog, g_capfog);
        g_fog_luts[g_nfog].key = key;
        memcpy(g_fog_luts[g_nfog].lut, lut, sizeof g_fog_luts[0].lut);
        g_nfog++;
    }
    g_fog_reseed = 0;
    pthread_mutex_unlock(&g_fog_mx);
}

int render_fog_take_reseed(void) {
    pthread_mutex_lock(&g_fog_mx);
    int r = g_fog_reseed;
    g_fog_reseed = 0;
    pthread_mutex_unlock(&g_fog_mx);
    return r;
}

/* the current fog LUT on FOG_LUT_UNIT; 0 when there is none */
static int fog_bind(void) {
    if (!R.fog.key) return 0;
    if (!R.fog.tex) {
        glGenTextures(1, &R.fog.tex);
        bind_tex2d(FOG_LUT_UNIT, R.fog.tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    bind_tex2d(FOG_LUT_UNIT, R.fog.tex);
    if (R.fog.tex_key != R.fog.key) {
        int found = 0;
        pthread_mutex_lock(&g_fog_mx);
        for (size_t i = 0; i < g_nfog; i++)
            if (g_fog_luts[i].key == R.fog.key) {
                set_active_tex(FOG_LUT_UNIT);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RG32F, 128, 1, 0, GL_RG, GL_FLOAT, g_fog_luts[i].lut);
                found = 1;
                break;
            }
        pthread_mutex_unlock(&g_fog_mx);
        if (!found) return 0;
        R.fog.tex_key = R.fog.key;
    }
    return 1;
}

#define SH_CHANGED(field, src) (!S->sh_valid || memcmp(S->field, (src), sizeof S->field))
static void upload_uniforms(Program *p) {
    UniShadow *S = ush_of(p);
    static int no_shadow = -1;   /* debug ALBW_NO_USHADOW=1: send every uniform every draw (read once) */
    if (no_shadow < 0) no_shadow = getenv("ALBW_NO_USHADOW") != NULL;
    if (no_shadow) S->sh_valid = 0;
    if (p->ws >= 0 && (!S->sh_valid || S->sh_ws != g_cur_fy)) { glUniform1f(p->ws, g_cur_fy); S->sh_ws = g_cur_fy; }
    if (p->c >= 0 && SH_CHANGED(sh_c, R.vsf)) { glUniform4fv(p->c, RENDER_VS_FLOATS, R.vsf); memcpy(S->sh_c, R.vsf, sizeof S->sh_c); }
    if (p->b >= 0 && (!S->sh_valid || S->sh_b != (GLint)R.vsb)) { glUniform1i(p->b, R.vsb); S->sh_b = R.vsb; }
    if (p->tev_src >= 0 || p->tev_cmb >= 0 || p->tev_const >= 0) {
        GLint src[24], cmb[24];
        float k[24];
        bool need_sc = (p->tev_src >= 0 || p->tev_cmb >= 0);
        bool need_k = (p->tev_const >= 0);
        for (int i = 0; i < 6; i++) {
            const RTevStage *s = &R.tev.stage[i];
            if (need_sc) {
                src[i * 4 + 0] = s->src_rgb[0] | s->src_rgb[1] << 4 | s->src_rgb[2] << 8;
                src[i * 4 + 1] = s->src_a[0] | s->src_a[1] << 4 | s->src_a[2] << 8;
                src[i * 4 + 2] = s->op_rgb[0] | s->op_rgb[1] << 4 | s->op_rgb[2] << 8;
                src[i * 4 + 3] = s->op_a[0] | s->op_a[1] << 4 | s->op_a[2] << 8;
                cmb[i * 4 + 0] = s->combine_rgb;
                cmb[i * 4 + 1] = s->combine_a;
                cmb[i * 4 + 2] = s->scale_rgb;
                cmb[i * 4 + 3] = s->scale_a;
            }
            if (need_k) {
                for (int c = 0; c < 4; c++) k[i * 4 + c] = s->konst[c] / 255.f;
            }
        }
        if (p->tev_src >= 0 && SH_CHANGED(sh_src, src)) { rglUniform4iv(p->tev_src, 6, src); memcpy(S->sh_src, src, sizeof src); }
        if (p->tev_cmb >= 0 && SH_CHANGED(sh_cmb, cmb)) { rglUniform4iv(p->tev_cmb, 6, cmb); memcpy(S->sh_cmb, cmb, sizeof cmb); }
        if (p->tev_const >= 0 && SH_CHANGED(sh_k, k)) { glUniform4fv(p->tev_const, 6, k); memcpy(S->sh_k, k, sizeof k); }
    }
    if (p->tev_buf >= 0) {
        GLint bu[2] = {R.tev.buf_update_rgb, R.tev.buf_update_a};
        if (SH_CHANGED(sh_buf, bu)) { rglUniform2i(p->tev_buf, bu[0], bu[1]); memcpy(S->sh_buf, bu, sizeof bu); }
    }
    if (p->tev_bufcol >= 0) {
        float bc[4] = {R.tev.buf_color[0] / 255.f, R.tev.buf_color[1] / 255.f, R.tev.buf_color[2] / 255.f, R.tev.buf_color[3] / 255.f};
        if (SH_CHANGED(sh_bufcol, bc)) { rglUniform4f(p->tev_bufcol, bc[0], bc[1], bc[2], bc[3]); memcpy(S->sh_bufcol, bc, sizeof bc); }
    }
    if (p->alpha >= 0) {
        GLint at[4] = {R.frag.alpha_test, R.frag.alpha_func, R.frag.alpha_ref, 0};
        if (R.prog_id == RPROG_EFT && (eft_frag_mask() & EFT_FRAG_ALPHA)) at[0] = 0;
        {   /* experiment: ALBW_ATEST_TEX=<hex addr>: enable the configured alpha test for draws sampling that texture */
            static long want = -2;
            if (want == -2) { const char *e = getenv("ALBW_ATEST_TEX"); want = e ? (long)strtoul(e, NULL, 16) : -1; }
            if (want >= 0 && (R.tex_enable & 1) && R.unit[0].addr == (uintptr_t)want) {
                at[0] = 1;
                const char *fe = getenv("ALBW_ATEST_FUNC");   /* optional PICA function override (4 = less) */
                if (fe) at[1] = atoi(fe);
            }
        }
        if (SH_CHANGED(sh_at, at)) { rglUniform4iv(p->alpha, 1, at); memcpy(S->sh_at, at, sizeof at); }
    }
    if (p->fog >= 0) {
        /* layout panes (HUD hearts, pause menu: RectDrawer) and blits are never fogged: their draws sit at the near depth, where the
           fog factor is 0, and the fog state of the last 3D draw (Swamp Palace: mint green) washed the whole HUD / pause screen */
        int ui = R.prog_id == RPROG_FONT_RECT || R.prog_id == RPROG_CLIP;
        int on = R.fog.mode == 5 && !ui && !(&g_dbg_fog_off && g_dbg_fog_off) && fog_bind();   /* Esc menu Debug > Fog */
        GLint fg[2] = {on ? 5 : 0, R.fog.flip};
        if (SH_CHANGED(sh_fog, fg)) { rglUniform2i(p->fog, fg[0], fg[1]); memcpy(S->sh_fog, fg, sizeof fg); }
        if (on && p->fog_color >= 0 && SH_CHANGED(sh_fogc, R.fog.rgb)) { rglUniform3f(p->fog_color, R.fog.rgb[0], R.fog.rgb[1], R.fog.rgb[2]); memcpy(S->sh_fogc, R.fog.rgb, sizeof S->sh_fogc); }
    }
    if (p->texcfg >= 0) {
        GLint tc[4] = {R.tex_enable, R.tex2_tc1, (R.unit[0].type == 1 || R.unit[0].type == 4) ? 1 : R.unit[0].type == 3 ? 2 : 0, 0};
        if (SH_CHANGED(sh_tc, tc)) { rglUniform4iv(p->texcfg, 1, tc); memcpy(S->sh_tc, tc, sizeof tc); }
    }
    if (p->fl) {
        fraglight_upload(&p->fll, FL_LUT_UNIT);
        if (p->fll.light >= 0) {
            g_gl_active_tex_valid = false;
            g_gl_tex2d_valid[FL_LUT_UNIT] = false;
        }
    }
    if (g_light_trace) { /* debug: per-frame digest of the lighting / combiner constants all draws saw */
        uint64_t h = p->fl ? fraglight_state_hash() : 0;
        for (int i = 0; i < 6; i++) h = (h ^ R.tev.stage[i].konst[0] ^ (uint64_t)R.tev.stage[i].konst[1] << 8 ^
                                         (uint64_t)R.tev.stage[i].konst[2] << 16 ^ (uint64_t)R.tev.stage[i].konst[3] << 24) * 1099511628211ull;
        g_light_digest = (g_light_digest ^ h) * 1099511628211ull;
        g_light_draws++;
    }
    S->sh_valid = 1;
    R.vsf_dirty = R.tev_dirty = false;
}

/* OpenGL ES (Mali, Adreno): glBufferSubData into a buffer the GPU still reads makes the driver copy the
 * whole buffer; appending through an unsynchronised mapping writes only the new bytes (the ring is
 * never rewritten before the buffer is orphaned on wrap) */

/* append to a streaming buffer, orphaning it when full; returns the offset */
static size_t stream(GLenum target, GLuint buf, size_t *off, size_t cap, const void *data, size_t n) {
    glBindBuffer(target, buf);
    size_t o = (*off + 15) & ~(size_t)15;
    if (g_gl_es && rgl_map_range && n) {
        GLbitfield fl = 0x0002 /* MAP_WRITE */ | 0x0020 /* MAP_UNSYNCHRONIZED */ | 0x0004 /* MAP_INVALIDATE_RANGE */;
        if (o + n > cap) { o = 0; fl = 0x0002 | 0x0008 /* MAP_INVALIDATE_BUFFER */; }
        void *p = rgl_map_range(target, (GLintptr)o, (GLsizeiptr)n, fl);
        if (p) {
            memcpy(p, data, n);
            rgl_unmap(target);
            *off = o + n;
            return o;
        }
    }
    if (o + n > cap) {
        glBufferData(target, (GLsizeiptr)cap, NULL, GL_STREAM_DRAW);
        o = 0;
    }
    glBufferSubData(target, (GLintptr)o, (GLsizeiptr)n, data);
    *off = o + n;
    return o;
}

static const int ATTR_SIZE[4] = {1, 1, 2, 4};
static const GLenum ATTR_GL[4] = {GL_BYTE, GL_UNSIGNED_BYTE, GL_SHORT, GL_FLOAT};
static const GLenum PRIM_GL[3] = {GL_TRIANGLES, GL_TRIANGLE_STRIP, GL_TRIANGLE_FAN};

/* T2-2: interleaved vertex arrays (several attributes inside one vertex record, same stride) go up as ONE
 * stream() of the union of their ranges instead of one nearly identical copy each; each attribute's offset is
 * the group's plus its byte distance from the group's first attribute, so the GPU reads exactly the bytes the
 * per-attribute uploads gave it. An attribute joins the group only when that distance is below the stride and a
 * multiple of its component size (the per-attribute offsets were 16-aligned). Returns false - nothing uploaded,
 * the caller does it per attribute - when an attribute is over the size limit (draw_setup then drops the draw at
 * the same attribute as before). */
static bool vtx_upload_coalesced(uint32_t vmin, uint32_t nv, size_t *off) {
    int ord[RENDER_MAX_ATTRIBS], na = 0;
    for (int i = 0; i < RENDER_MAX_ATTRIBS; i++) {
        if (!R.attr[i].array) continue;
        int esz = ATTR_SIZE[R.attr[i].type] * R.attr[i].count;
        int stride = R.attr[i].stride ? R.attr[i].stride : esz;
        if ((size_t)(nv - 1) * (size_t)stride + (size_t)esz > STREAM_BYTES / 2) return false;
        int k = na++;   /* insertion sort by address (RENDER_MAX_ATTRIBS entries at most) */
        while (k > 0 && R.attr[ord[k - 1]].ptr > R.attr[i].ptr) { ord[k] = ord[k - 1]; k--; }
        ord[k] = i;
    }
    for (int g = 0; g < na;) {
        int i0 = ord[g];
        int esz0 = ATTR_SIZE[R.attr[i0].type] * R.attr[i0].count;
        size_t stride = (size_t)(R.attr[i0].stride ? R.attr[i0].stride : esz0);
        uintptr_t base = R.attr[i0].ptr;
        size_t end = (size_t)(nv - 1) * stride + (size_t)esz0;   /* bytes from the group's start */
        int m = g + 1;
        for (; m < na; m++) {
            int j = ord[m];
            int esz = ATTR_SIZE[R.attr[j].type] * R.attr[j].count;
            size_t sj = (size_t)(R.attr[j].stride ? R.attr[j].stride : esz);
            size_t d = (size_t)(R.attr[j].ptr - base);
            if (sj != stride || d >= stride || d > end || d % (size_t)ATTR_SIZE[R.attr[j].type]) break;
            size_t ej = d + (size_t)(nv - 1) * stride + (size_t)esz;
            if (ej > STREAM_BYTES / 2) break;
            if (ej > end) end = ej;
        }
        size_t o = stream(GL_ARRAY_BUFFER, R.vbo, &R.vbo_off, STREAM_BYTES,
                          (const uint8_t *)base + (size_t)vmin * stride, end);
        render_vtx_uploads++;
        render_vtx_uploads_saved += (unsigned long)(m - g - 1);
        for (int k = g; k < m; k++) off[ord[k]] = o + (size_t)(R.attr[ord[k]].ptr - base);
        g = m;
    }
    return true;
}

static bool draw_setup(uint32_t vmin, uint32_t vmax) {
    g_render_draws++;
    if (!R.cur_fbo) { WARN_ONCE("draw without a render target (dropped)"); return false; }
    if (glshadow_disabled()) { gl_shadow_invalidate_all(); g_gl_rvao_enabled_valid = false; }
    /* the platform layer / scan-out rebind other framebuffers and state between frames */
    bind_fbo(R.cur_fbo);
    if (R.frag_dirty) apply_frag();
    Program *p = spec_program(cur_program());
    use_program(p->prog);
    upload_uniforms(p);   /* per program: only what changed since its last draw */
    for (int i = 0; i < 3; i++) bind_unit(i);
    bind_vao(R.vao);
    uint32_t nv = vmax - vmin + 1;
    size_t coff[RENDER_MAX_ATTRIBS];
    bool coalesced = vtx_opt() && vtx_upload_coalesced(vmin, nv, coff);
    for (int i = 0; i < RENDER_MAX_ATTRIBS; i++) {
        uint16_t bit = (uint16_t)(1u << i);
        if (!R.attr[i].array) {
            if (!g_gl_rvao_enabled_valid || (g_gl_rvao_enabled & bit)) {
                rglDisableVertexAttribArray((GLuint)i);
                g_gl_rvao_enabled &= (uint16_t)~bit;
            }
            if (!(g_gl_attr_val_valid & bit) ||
                memcmp(g_gl_attr_val[i], R.attr[i].k, sizeof R.attr[i].k) != 0) {
                rglVertexAttrib4f((GLuint)i, R.attr[i].k[0], R.attr[i].k[1], R.attr[i].k[2], R.attr[i].k[3]);
                memcpy(g_gl_attr_val[i], R.attr[i].k, sizeof R.attr[i].k);
                g_gl_attr_val_valid |= bit;
            }
            continue;
        }
        int esz = ATTR_SIZE[R.attr[i].type] * R.attr[i].count;
        int stride = R.attr[i].stride ? R.attr[i].stride : esz;
        size_t n = (size_t)(nv - 1) * (size_t)stride + (size_t)esz;
        if (n > STREAM_BYTES / 2) { WARN_ONCE("vertex range too large (%zu bytes)", n); return false; }
        size_t o = coalesced ? coff[i]
                             : stream(GL_ARRAY_BUFFER, R.vbo, &R.vbo_off, STREAM_BYTES,
                                      (const uint8_t *)R.attr[i].ptr + (size_t)vmin * (size_t)stride, n);
        if (!coalesced) render_vtx_uploads++;
        glVertexAttribPointer((GLuint)i, R.attr[i].count, ATTR_GL[R.attr[i].type], GL_FALSE, stride,
                              (const void *)(uintptr_t)o);
        if (!g_gl_rvao_enabled_valid || !(g_gl_rvao_enabled & bit)) {
            glEnableVertexAttribArray((GLuint)i);
            g_gl_rvao_enabled |= bit;
        }
        g_gl_attr_val_valid &= (uint16_t)~bit;
    }
    g_gl_rvao_enabled_valid = true;
    return true;
}

/* ALBW_RENDER_DUMP=<frame>: log every executed op of that host frame, and for each draw the
 * pipeline state and how many pixels of the target changed (glReadPixels before/after). Debug only. */
static bool dumping(void) { return g_dump_frame >= 0 && (long)R.frame >= g_dump_frame && (long)R.frame <= g_dump_last; }
static uint8_t *g_dump_px; static size_t g_dump_cap;
static void dump_read(uint8_t **buf) {
    if (!R.cur_c) { *buf = NULL; return; }
    size_t n = (size_t)R.cur_c->w * R.scale * sph(R.cur_c) * R.scale * 4;
    if (g_dump_cap < 2 * n) { g_dump_px = xrealloc(g_dump_px, 2 * n); g_dump_cap = 2 * n; }
    if (!*buf) *buf = g_dump_px; else *buf = g_dump_px + n;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, R.cur_c->fbo);
    invalidate_fbo();
    rglReadPixels(0, 0, R.cur_c->w * R.scale, sph(R.cur_c) * R.scale, GL_RGBA, GL_UNSIGNED_BYTE, *buf);
    bind_fbo(R.cur_fbo);
}
static void dump_probe(const uint8_t *before) {
    if (!before) return;
    size_t n = (size_t)R.cur_c->w * R.scale * sph(R.cur_c) * R.scale * 4;
    uint8_t *after = g_dump_px + n;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, R.cur_c->fbo);
    invalidate_fbo();
    rglReadPixels(0, 0, R.cur_c->w * R.scale, sph(R.cur_c) * R.scale, GL_RGBA, GL_UNSIGNED_BYTE, after);
    bind_fbo(R.cur_fbo);
    size_t changed = 0, first = (size_t)-1;
    int minx = 1 << 30, miny = 1 << 30, maxx = -1, maxy = -1, W = R.cur_c->w * R.scale;
    for (size_t i = 0; i < n; i += 4)
        if (memcmp(before + i, after + i, 4)) {
            changed++;
            if (first == (size_t)-1) first = i;
            int x = (int)(i / 4 % (size_t)W), y = (int)(i / 4 / (size_t)W);
            if (x < minx) minx = x; if (x > maxx) maxx = x; if (y < miny) miny = y; if (y > maxy) maxy = y;
        }
    const RTevStage *t = &R.tev.stage[0];
    if (changed)
        rlog("dump:   probe (no blend/depth): changed %zu box %d,%d-%d,%d first rgba %u %u %u %u; tex0 %#lx %ux%u fmt %u; "
             "tev0 src %u/%u/%u cmb %u a-src %u/%u/%u cmb %u k %u %u %u %u", changed, minx, miny, maxx, maxy,
             after[first], after[first + 1], after[first + 2], after[first + 3], (unsigned long)R.unit[0].addr,
             R.unit[0].w, R.unit[0].h, R.unit[0].fmt, t->src_rgb[0], t->src_rgb[1], t->src_rgb[2], t->combine_rgb,
             t->src_a[0], t->src_a[1], t->src_a[2], t->combine_a, t->konst[0], t->konst[1], t->konst[2], t->konst[3]);
    else {
        rlog("dump:   probe (no blend/depth): nothing rasterised");
        for (int r = 0; r < 44; r++)
            if (r < 12 || r >= 32) rlog("dump:     c%-2d %g %g %g %g", r, R.vsf[r * 4], R.vsf[r * 4 + 1], R.vsf[r * 4 + 2], R.vsf[r * 4 + 3]);
        for (int i = 0; i < 4; i++)
            if (R.attr[i].array) {
                const uint8_t *v = (const uint8_t *)R.attr[i].ptr;
                if (R.attr[i].type == RATTR_FLOAT)
                    rlog("dump:     v%d ptr %#lx f32x%d stride %d: %g %g %g", i, (unsigned long)R.attr[i].ptr, R.attr[i].count,
                         R.attr[i].stride, ((const float *)v)[0], ((const float *)v)[1], R.attr[i].count > 2 ? ((const float *)v)[2] : 0.f);
                else
                    rlog("dump:     v%d ptr %#lx type %d x%d stride %d: %02x %02x %02x %02x", i, (unsigned long)R.attr[i].ptr,
                         R.attr[i].type, R.attr[i].count, R.attr[i].stride, v[0], v[1], v[2], v[3]);
            } else
                rlog("dump:     v%d const %g %g %g %g", i, R.attr[i].k[0], R.attr[i].k[1], R.attr[i].k[2], R.attr[i].k[3]);
    }
}

static void dump_draw_after(const uint8_t *before, const char *kind, uint32_t count) {
    if (!before) { rlog("dump: %s %u: no colour target", kind, count); return; }
    size_t n = (size_t)R.cur_c->w * R.scale * sph(R.cur_c) * R.scale * 4;
    uint8_t *after = g_dump_px + n;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, R.cur_c->fbo);
    invalidate_fbo();
    rglReadPixels(0, 0, R.cur_c->w * R.scale, sph(R.cur_c) * R.scale, GL_RGBA, GL_UNSIGNED_BYTE, after);
    bind_fbo(R.cur_fbo);
    size_t changed = 0, lit = 0;
    int W = R.cur_c->w * R.scale, bx0 = 1 << 30, by0 = 1 << 30, bx1 = -1, by1 = -1;
    for (size_t i = 0; i < n; i += 4) {
        if (memcmp(before + i, after + i, 4)) {
            changed++;
            int x = (int)(i / 4 % (size_t)W), y = (int)(i / 4 / (size_t)W);
            if (x < bx0) bx0 = x; if (x > bx1) bx1 = x; if (y < by0) by0 = y; if (y > by1) by1 = y;
        }
        if (after[i] | after[i + 1] | after[i + 2]) lit++;
    }
    /* surface coordinates (GL rows of the 240-wide target) -> LCD pixels: lcd_x = H-1-y, lcd_y = W-1-x */
    if (changed)
        rlog("dump:     lcd box x %d-%d y %d-%d", sph(R.cur_c) * R.scale - 1 - by1, sph(R.cur_c) * R.scale - 1 - by0,
             W - 1 - bx1, W - 1 - bx0);
    for (int u = 0; u < 3; u++)
        if (R.tex_enable >> u & 1)
            rlog("dump:     unit%d tex %#lx %ux%u fmt %u min %u mag %u lvl %u-%u", u, (unsigned long)R.unit[u].addr, R.unit[u].w,
                 R.unit[u].h, R.unit[u].fmt, R.unit[u].min, R.unit[u].mag, R.unit[u].min_level, R.unit[u].max_level);
    const RFragState *f = &R.frag;
    rlog("dump: %s %u prog %d/%d target %#lx vp %d,%d %dx%d sc %d(%d,%d %dx%d) cmask %x blend %d(%d,%d) depth %d/%d/%d "
         "stencil %d alpha %d/%d/%d cull %d tex %x eq %d/%d logic %d/%d -> changed %zu lit %zu",
         kind, count, R.prog_id, R.prog_variant, (unsigned long)R.cur_c->addr, R.vp[0], R.vp[1], R.vp[2], R.vp[3],
         R.scissor, R.sc[0], R.sc[1], R.sc[2], R.sc[3], f->color_mask, f->blend_enable, f->src_rgb, f->dst_rgb, f->depth_test, f->depth_func,
         f->depth_write, f->stencil_test, f->alpha_test, f->alpha_func, f->alpha_ref, f->cull, R.tex_enable,
         f->eq_rgb, f->eq_a, f->logic_enable, f->logic_op,
         changed, lit);
    rlog("dump:     fog mode %d flip %d rgb %.2f %.2f %.2f key %#x", R.fog.mode, R.fog.flip, R.fog.rgb[0], R.fog.rgb[1], R.fog.rgb[2], R.fog.key);
    for (int i = 0; i < 6; i++) {
        const RTevStage *t = &R.tev.stage[i];
        rlog("dump:     tev%d rgb src %u/%u/%u op %u/%u/%u cmb %u x%u | a src %u/%u/%u op %u/%u/%u cmb %u x%u | k %u %u %u %u",
             i, t->src_rgb[0], t->src_rgb[1], t->src_rgb[2], t->op_rgb[0], t->op_rgb[1], t->op_rgb[2], t->combine_rgb,
             t->scale_rgb, t->src_a[0], t->src_a[1], t->src_a[2], t->op_a[0], t->op_a[1], t->op_a[2], t->combine_a,
             t->scale_a, t->konst[0], t->konst[1], t->konst[2], t->konst[3]);
    }
    for (int r = 0; r < 72; r++)  /* projection, stereo c4, record c9, pools c32.. / c64.. */
        if (r < 32 || (r >= 32 && r < 44) || r >= 64)
            rlog("dump:     c%d %g %g %g %g", r, R.vsf[r * 4], R.vsf[r * 4 + 1], R.vsf[r * 4 + 2], R.vsf[r * 4 + 3]);
    rlog("dump:     bools %#06x tevbuf rgb %#x a %#x col %u %u %u %u", R.vsb, R.tev.buf_update_rgb, R.tev.buf_update_a,
         R.tev.buf_color[0], R.tev.buf_color[1], R.tev.buf_color[2], R.tev.buf_color[3]);
    rlog("dump:     depthofs %u units %g range %g..%g wbuf %u depthfmt %d", f->poly_offset_enable, (double)f->poly_offset_units,
         (double)f->depth_near, (double)f->depth_far, f->wbuffer, R.cur_d ? R.cur_d->fmt : -1);
    rlog("dump:     stencil test %u func %u ref %#x mask %#x write %#x ops fail %u zfail %u zpass %u | depth surface %#lx",
         f->stencil_test, f->stencil_func, f->stencil_ref, f->stencil_mask, f->stencil_write, f->stencil_fail, f->stencil_zfail,
         f->stencil_zpass, R.cur_d ? (unsigned long)R.cur_d->addr : 0ul);
    fraglight_debug_print(stderr); /* lights, ambient, bound LUTs of this draw */
}

void render_draw(int prim, uint32_t first, uint32_t count) {
    if (!count || !render_ready()) return;
    lock();
    if (draw_setup(first, first + count - 1)) {
        uint8_t *before = NULL;
        bool dmp = dumping();
        if (dmp) { dump_read(&before); bind_vao(R.vao); }
        glDrawArrays(PRIM_GL[prim % 3], 0, (GLsizei)count);
        R.st.draws++;
        if (dmp) {
            dump_draw_after(before, "draw", count);
            /* probe: the same draw without blending / depth / alpha test, what does it output? */
            glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_CULL_FACE);
            { static const float mag[4] = {1, 0, 1, 0.5f}; rglColorMask(1, 1, 1, 1); rglClearBufferfv(GL_COLOR, 0, mag); }
            invalidate_frag_gl();
            bind_vao(R.vao);
            before = NULL;
            dump_read(&before);
            glDrawArrays(PRIM_GL[prim % 3], 0, (GLsizei)count);
            dump_probe(before);
            R.frag_dirty = true;
        }
    }
    if (glshadow_disabled()) { glBindVertexArray(0); g_gl_vao_valid = false; }
    unlock();
}

void render_draw_indexed(int prim, const void *indices, int index_u16, uint32_t count) {
    if (!count || !indices || !render_ready()) return;
    lock();
    uint32_t mn = 0xFFFFFFFFu, mx = 0;
    if (vtx_opt()) idx_scan(indices, index_u16, count, &mn, &mx);   /* T2-2: branchless scan */
    else
        for (uint32_t i = 0; i < count; i++) {
            uint32_t v = index_u16 ? ((const uint16_t *)indices)[i] : ((const uint8_t *)indices)[i];
            if (v < mn) mn = v;
            if (v > mx) mx = v;
        }
    /* eft non-instanced programs (JackAll 1, 3, 7, 12, 13, 16, 18, 21, 22, disassembled, BOOT_LOG 202) read the vertex
     * as a mesh vertex: v0.xyz position, v1 texture coordinate, v2 colour - whatever the draw's size (the old
     * "more than one quad" test was a guess); b bit 32 tells effects.c. ALBW_EFT_PRIM_SKIP=1 skips them as before. */
    uint16_t prim_vsb = R.vsb;
    if (R.prog_id == RPROG_EFT && !(R.vsb & 16)) {
        static int ok = -1;
        if (ok < 0) ok = getenv("ALBW_EFT_PRIM_SKIP") == NULL;
        if (!ok) { unlock(); return; }
        R.vsb |= 32;
    }
    if (draw_setup(mn, mx)) {
        size_t isz = (size_t)count * (index_u16 ? 2 : 1);
        size_t o = stream(GL_ELEMENT_ARRAY_BUFFER, R.ibo, &R.ibo_off, STREAM_BYTES / 4, indices, isz);
        uint8_t *before = NULL;
        bool dmp = dumping();
        if (dmp) { dump_read(&before); bind_vao(R.vao); }
        rglDrawElementsBaseVertex(PRIM_GL[prim % 3], (GLsizei)count, index_u16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_BYTE,
                                  (const void *)(uintptr_t)o, -(GLint)mn);
        R.vsb = prim_vsb;
        R.st.draws++;
        if (dmp) {
            dump_draw_after(before, "drawidx", count);
            if (R.prog_id == RPROG_EFT) {   /* the particle blocks this draw used (c1.., + 10 n) */
                const float *c = R.vsf;
                rlog("dump:     eft bools %#x idx %u..%u c84 %g %g %g %g", R.vsb, mn, mx, c[84*4], c[84*4+1], c[84*4+2], c[84*4+3]);
                for (int blk = 0; blk < 16 && 1 + 10 * blk + 9 < 82; blk += (blk == 1 ? 14 : 1)) {
                    int b0 = 1 + 10 * blk;
                    rlog("dump:     eft blk %d col %g %g %g %g | scl %g %g %g %g | pos %g %g %g | vel %g %g %g | rot %g %g %g",
                         blk, c[b0*4], c[b0*4+1], c[b0*4+2], c[b0*4+3], c[(b0+1)*4], c[(b0+1)*4+1], c[(b0+1)*4+2], c[(b0+1)*4+3],
                         c[(b0+4)*4], c[(b0+4)*4+1], c[(b0+4)*4+2], c[(b0+5)*4], c[(b0+5)*4+1], c[(b0+5)*4+2],
                         c[(b0+6)*4], c[(b0+6)*4+1], c[(b0+6)*4+2]);
                }
            }
            glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_CULL_FACE);
            { static const float mag[4] = {1, 0, 1, 0.5f}; rglColorMask(1, 1, 1, 1); rglClearBufferfv(GL_COLOR, 0, mag); }
            invalidate_frag_gl();
            bind_vao(R.vao);
            before = NULL;
            dump_read(&before);
            rglDrawElementsBaseVertex(PRIM_GL[prim % 3], (GLsizei)count, index_u16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_BYTE,
                                      (const void *)(uintptr_t)o, -(GLint)mn);
            dump_probe(before);
            R.frag_dirty = true;
        }
    }
    if (glshadow_disabled()) { glBindVertexArray(0); g_gl_vao_valid = false; }
    R.vsb = prim_vsb;
    unlock();
}

/* ================================================================== op pool + markers */

#define POOL_MAX ((1u << 20) - 2)
#define POOL_GC_HIGH 200000u
#define POOL_GC_AGE 600u
#define POOL_GC_EVERY 60u   /* frames between two collections above POOL_GC_HIGH */

typedef struct {
    ROp op;
    uint64_t hash;
    uint32_t last_frame;
    uint8_t gen, live, pinned;
} PoolEnt;

static PoolEnt *g_pool;
static uint32_t g_npool, g_cappool, g_live;
static uint32_t *g_free; static uint32_t g_nfree, g_capfree;
static uint32_t *g_htab; static uint32_t g_hcap; /* open addressing: slot+1, 0 empty */

/* Bytes of an op that matter: the header and the union member its type uses (every recorder
 * zeroes the whole op first, so the rest is always zero). Hashing / comparing only these, instead
 * of all 264 bytes, is the same equality for half the cost of the op pool (profile: rec +
 * hash_bytes were the top two native functions of the title sequence). */
#define OP_LEN(m) (offsetof(ROp, u) + sizeof(((ROp *)0)->u.m))
static size_t op_len(const ROp *op) {
    switch (op->type) {
    case ROP_TARGET: return OP_LEN(target);
    case ROP_VIEWPORT: case ROP_SCISSOR: return OP_LEN(rect);
    case ROP_FRAG: case ROP_BLEND: case ROP_LOGICOP: case ROP_ALPHATEST: case ROP_STENCIL:
    case ROP_DEPTH: case ROP_COLORMASK: case ROP_CULL: case ROP_DEPTHMAP: return OP_LEN(frag);
    case ROP_TEXUNIT: return OP_LEN(tex);
    case ROP_TEXCONFIG: return OP_LEN(texcfg);
    case ROP_TEV: case ROP_TEV_STAGES: return OP_LEN(tev);
    case ROP_TEV_CONST: return OP_LEN(tev_const);
    case ROP_PROGRAM: return OP_LEN(program);
    case ROP_VS_FLOAT: {   /* registers past the count (op->unit, at most 16) are zero */
        unsigned n = op->unit > 16 ? 16 : op->unit;
        return offsetof(ROp, u.vsf.v) + n * 4 * sizeof(float);
    }
    case ROP_VS_BOOL: return OP_LEN(vsb);
    case ROP_ATTRIB: return OP_LEN(attrib);
    case ROP_DRAW: return OP_LEN(draw);
    case ROP_CALL: return OP_LEN(call);
    case ROP_EXT: return OP_LEN(ext);
    case ROP_FOG: return OP_LEN(fog);
    default: return sizeof *op;   /* ROP_FL and anything new: the whole op */
    }
}
/* hash_bytes multiplies (FNV style), so its low bits depend only on the inputs' low bits, and the
 * pool table is indexed by the low bits: ops differing in their upper bits (addresses, floats)
 * piled into a few buckets. fmix64 (MurmurHash3) spreads every bit into the table index. */
static uint64_t fmix64(uint64_t k) {
    k ^= k >> 33; k *= 0xff51afd7ed558ccdull;
    k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53ull;
    k ^= k >> 33;
    return k;
}
static uint64_t op_hash(const ROp *op) { return fmix64(hash_bytes(op, op_len(op))) | 1; }

/* marker token: slot + 1 (never 0) | generation << 20 | 4-bit check << 28 */
static uint32_t token_of(uint32_t slot, uint8_t gen) {
    uint32_t chk = (slot * 2654435761u >> 28 ^ gen) & 15;
    return (slot + 1) | (uint32_t)gen << 20 | chk << 28;
}

static void htab_rebuild(uint32_t cap) {
    free(g_htab);
    g_hcap = cap;
    g_htab = calloc(cap, sizeof *g_htab);
    if (!g_htab) abort();
    for (uint32_t s = 0; s < g_npool; s++) {
        if (!g_pool[s].live) continue;
        uint32_t h = (uint32_t)g_pool[s].hash & (cap - 1);
        while (g_htab[h]) h = (h + 1) & (cap - 1);
        g_htab[h] = s + 1;
    }
}

/* ---------------------------------------------------------------- textures ahead of their first draw
 * A model's texture binds are recorded when its resource is loaded (an area's enemies, objects and
 * effects, during the area change), but a texture was decoded and uploaded only at the first draw
 * that used it: a new enemy coming on screen cost its textures' decode + upload (and a texture
 * pack's PNG decode) inside that frame. render_frame_end queues the binds recorded since it last looked
 * (new op-pool slots) and uploads them for up to ~3 ms of each frame. The first real use re-hashes the texture once (TexEnt.pre), so
 * one whose bytes were not final yet is uploaded again. Off unless ALBW_TEX_PREWARM=1 (BOOT_LOG 198). */
static RTexUnit *g_texq;
static size_t g_ntexq, g_captexq, g_texq_next;
unsigned long render_tex_prewarmed;

static void tex_prewarm_queue(const RTexUnit *u) {
    if (!u->addr || !u->w || !u->h || u->type == 5 || u->type == 1 || u->type == 4) return;   /* none / shadow / cube */
    if (g_ntexq - g_texq_next > 4096) return;
    VEC_PUSH(g_texq, g_ntexq, g_captexq);
    g_texq[g_ntexq++] = *u;
}

static __attribute__((noinline)) void tex_prewarm(void) {
    static int off = -1;
    if (off < 0) off = getenv("ALBW_TEX_PREWARM") == NULL;   /* opt-in: measured no gain with a texture pack (each PNG decode can outlast the budget) */
    if (off) return;
    {   /* texture binds recorded since the last look: the pool's new slots (taken from the pool here, not
           in pool_put / rec: a thread can be inside rec when a state is saved, and its code must stay) */
        static uint32_t scanned;
        if (scanned > g_npool) scanned = 0;   /* pool reset (state load) */
        for (; scanned < g_npool; scanned++) {
            const PoolEnt *pe = &g_pool[scanned];
            if (pe->live && pe->op.type == ROP_TEXUNIT) tex_prewarm_queue(&pe->op.u.tex);
        }
    }
    if (g_texq_next >= g_ntexq) { g_ntexq = g_texq_next = 0; return; }
    uint64_t t0 = SDL_GetTicksNS();
    bool bound = false;
    while (g_texq_next < g_ntexq) {
        const RTexUnit *u = &g_texq[g_texq_next++];
        if (surface_at(u->addr, 0) || surface_at(u->addr, 1)) continue;   /* render-to-texture */
        TexEnt *t = tex_lookup(u);
        if (!t->dirty) continue;
        if (!bound) { set_active_tex(7); bound = true; }   /* a unit draws do not use */
        t->hash = tex_bytes_hash((const void *)t->addr, level_bytes(t->fmt, t->w, t->h, 1));
        tex_upload(t);
        t->pre = 1;
        t->checked_frame = R.frame;
        t->p_wrap_s = t->p_wrap_t = t->p_min = t->p_mag = -1;
        t->p_maxl = t->p_minl = -1;
        {
            size_t tidx = (size_t)(t - R.tex);
            tex_lodbias_ensure(tidx + 1);
            g_tex_lodbias[tidx] = -1e9f;
        }
        render_tex_prewarmed++;
        if (SDL_GetTicksNS() - t0 > 3000000) break;
    }
    if (bound) { bind_tex2d(7, 0); set_active_tex(0); }
    if (g_texq_next >= g_ntexq) g_ntexq = g_texq_next = 0;
}

/* T2-4: upload the replacement textures the texpack worker finished (render_frame_end, GL thread, under
 * lock), for up to ~2 ms a frame (at least one). A result whose texture was re-uploaded since its request
 * (newer seq), is dirty, or whose bytes hash differently (a state load, an unannounced write) is dropped: its
 * next upload asks again. */
static __attribute__((noinline)) void tp_drain(void) {
    if (!texpack_poll || !R.ready) return;
    uint64_t t0 = SDL_GetTicksNS();
    bool bound = false;
    TexpackResult res;
    while (texpack_poll(&res)) {
        size_t idx = (size_t)res.tag;
        TexEnt *t = res.tag < (uint64_t)R.ntex ? &R.tex[idx] : NULL;
        TexAux *x = t ? tex_aux(idx) : NULL;
        size_t lv0 = (t && !t->cube && t->addr) ? level_bytes(t->fmt, t->w, t->h, 1) : 0;
        if (!t || t->cube || t->dirty || !res.rgba || x->tp_seq != res.seq ||
            t->hash != x->tp_req_hash || !lv0 || tex_bytes_hash((const void *)t->addr, lv0) != x->tp_req_hash) {
            if (t && !t->cube && t->addr && lv0 && x && x->tp_seq == res.seq && t->hash == x->tp_req_hash) {
                t->dirty = true;
                x->tp_seq = 0;
            }
            free(res.rgba);
            render_texpack_dropped++;
        } else {
            x->tp_seq = 0;
            if (!bound) { set_active_tex(7); bound = true; }   /* a unit draws do not use (as tex_prewarm) */
            bind_tex2d(7, t->tex);
            if (tex_put_replacement(t, GL_TEXTURE_2D, res.rgba, res.w, res.h, 1)) {
                x->tp_shown = 1;
                x->tp_hash = t->hash;
                x->tp_levels = (uint8_t)t->up_levels;
                t->p_wrap_s = t->p_wrap_t = t->p_min = t->p_mag = -1;
                t->p_maxl = t->p_minl = -1;
                tex_lodbias_ensure(idx + 1);
                g_tex_lodbias[idx] = -1e9f;
                render_texpack_applied++;
            }
        }
        if (SDL_GetTicksNS() - t0 > 2000000) break;
    }
    if (bound) { bind_tex2d(7, 0); set_active_tex(0); }
}

static uint32_t pool_put(const ROp *op, int pinned) {
    uint64_t h = op_hash(op);
    if (g_hcap && g_htab) {
        for (uint32_t i = (uint32_t)h & (g_hcap - 1);; i = (i + 1) & (g_hcap - 1)) {
            uint32_t e = g_htab[i];
            if (!e) break;
            PoolEnt *p = &g_pool[e - 1];
            if (p->live && p->hash == h && !memcmp(&p->op, op, op_len(op))) {
                p->last_frame = R.frame;
                if (pinned) p->pinned = 1;
                return token_of(e - 1, p->gen);
            }
        }
    }
    uint32_t slot;
    if (g_nfree) {
        slot = g_free[--g_nfree];
    } else {
        if (g_npool >= POOL_MAX) {
            WARN_ONCE("op pool full (%u ops): op dropped", POOL_MAX);
            return 0;
        }
        if (g_npool == g_cappool) {
            g_cappool = g_cappool ? g_cappool * 2 : 4096;
            g_pool = xrealloc(g_pool, g_cappool * sizeof *g_pool);
        }
        slot = g_npool++;
        g_pool[slot].gen = 0;
    }
    PoolEnt *p = &g_pool[slot];
    p->op = *op;
    p->hash = h;
    p->last_frame = R.frame;
    p->live = 1;
    p->pinned = (uint8_t)(pinned != 0);
    g_live++;
    if (!g_htab || g_live * 2 > g_hcap) {
        htab_rebuild(g_hcap ? g_hcap * 2 : 8192);
    } else {
        uint32_t i = (uint32_t)h & (g_hcap - 1);
        while (g_htab[i]) i = (i + 1) & (g_hcap - 1);
        g_htab[i] = slot + 1;
    }
    R.st.ops_pooled = g_live;
    return token_of(slot, p->gen);
}

static const ROp *pool_get(uint32_t token) {
    uint32_t slot = (token & 0xFFFFF) - 1;
    uint8_t gen = (uint8_t)(token >> 20);
    if ((token & 0xFFFFF) == 0 || slot >= g_npool || token_of(slot, gen) != token) return NULL;
    PoolEnt *p = &g_pool[slot];
    if (!p->live || p->gen != gen) return NULL;
    p->last_frame = R.frame;
    return &p->op;
}

static uint32_t *rec(uint32_t *p, const ROp *op, int pinned) {
    lock();
    uint32_t tok = pool_put(op, pinned);
    R.st.ops_recorded++;
    unlock();
    if (!p) return NULL;
    p[0] = tok;
    p[1] = tok ? RENDER_MARK : 0;
    return p + RENDER_MARK_WORDS;
}

uint32_t *render_rec(uint32_t *p, const ROp *op) { return rec(p, op, 0); }
uint32_t *render_rec_pinned(uint32_t *p, const ROp *op) { return rec(p, op, 1); }

static void raw_flush(void);
void albw_view_refresh(void) __attribute__((weak));      /* gameplay/view_projection.c */
void plat_frame_end_hook(void) __attribute__((weak));    /* platform.c: deferred widescreen toggle */
void render_frame_end(void) {
    g_glprog_bound = 0;   /* scan-out and the platform's composite bound their own programs */
    /* between frames (the frame was presented, the next one not begun): settings that change the
     * top screen's shape, then projections built for the other shape are marked for a rebuild */
    if (plat_frame_end_hook) plat_frame_end_hook();
    if (albw_view_refresh) albw_view_refresh();
    lock();
    gl_shadow_invalidate_all();
    g_gl_rvao_enabled_valid = false;
    raw_flush();
    if (g_light_trace) {
        rlog("light-trace frame %lu digest %016llx draws %u", (unsigned long)R.frame, (unsigned long long)g_light_digest, g_light_draws);
        g_light_digest = 0;
        g_light_draws = 0;
    }
    if (dumping()) rlog("dump: ==== end of render frame %lu", (unsigned long)R.frame);
    R.frame++;
    R.frag_dirty = R.tev_dirty = R.vsf_dirty = true; /* plat_end_frame changed GL state */
    if (R.ready) {
        spec_poll_pending();      /* finalize any ready async runtime specs */
        variant_prewarm_step();   /* pre-build remaining h3d program variants */
        spec_prewarm();           /* fallback incremental prewarm when ALBW_NO_STARTUP_PREWARM=1 */
    }
    tp_drain();       /* finished texture-pack replacements (T2-4) */
    tex_prewarm();    /* textures of models just loaded */
    gl_shadow_invalidate_all();
    g_gl_rvao_enabled_valid = false;
    /* at most once every POOL_GC_EVERY frames: above the high-water mark the scan of the whole pool and the
       table rebuild (>200,000 entries) ran at EVERY frame end while a scene kept making new ops faster than
       they aged out (Lost Woods ghosts' dialogue: ~6 fps for 40 s, BOOT_LOG 208) */
    static uint32_t gc_last;   /* frame of the last collection (a save state may bring back a later one: reset) */
    if (gc_last > R.frame) gc_last = 0;
    if (g_live > POOL_GC_HIGH && (gc_last == 0 || R.frame - gc_last >= POOL_GC_EVERY)) {
        gc_last = R.frame ? R.frame : 1;
        uint32_t freed = 0;
        for (uint32_t s = 0; s < g_npool; s++) {
            PoolEnt *p = &g_pool[s];
            /* render-target / viewport / scissor binds are kept: the game records them once into
             * lists it copies later (renderer +0x16C: "bind the main buffer", copied by 0054D264
             * after every render-to-texture pass, possibly minutes after boot). Freed, the marker
             * went stale and the frame stayed on the 128x128 texture: black screen after the
             * Sanctuary cutscene (BOOT_LOG 160o). Few distinct ops (deduplicated). */
            if (p->live && !p->pinned && R.frame - p->last_frame > POOL_GC_AGE &&
                p->op.type != ROP_TARGET && p->op.type != ROP_VIEWPORT && p->op.type != ROP_SCISSOR) {
                p->live = 0;
                p->gen++;
                g_live--;
                VEC_PUSH(g_free, g_nfree, g_capfree);
                g_free[g_nfree++] = s;
                freed++;
            }
        }
        if (freed) htab_rebuild(g_hcap);   /* only removals need the rebuild (open addressing) */
        if (g_trace) rlog("op pool: freed %u, %u live", freed, g_live);
    }
    R.st.ops_pooled = g_live;
    unlock();
}

/* save states (native/runtime/savestate.c): the op pool by value. The markers in game memory (model
 * blobs translated at load, pinned) name pool slots, so a loaded state needs the pool exactly as it
 * was: same slots, generations and ops. Entry: gen, live, pinned, op length, op bytes. */
size_t render_pool_export(void **out) {
    lock();
    size_t n = 8;
    for (uint32_t s = 0; s < g_npool; s++) n += 4 + (g_pool[s].live ? op_len(&g_pool[s].op) : 0);
    uint8_t *b = malloc(n), *q = b;
    if (b) {
        memcpy(q, "POOL", 4); memcpy(q + 4, &g_npool, 4); q += 8;
        for (uint32_t s = 0; s < g_npool; s++) {
            const PoolEnt *p = &g_pool[s];
            uint16_t len = p->live ? (uint16_t)op_len(&p->op) : 0;
            q[0] = p->gen; q[1] = p->live; memcpy(q + 2, &len, 2);
            q[1] |= (uint8_t)(p->pinned << 1);
            q += 4;
            memcpy(q, &p->op, len);
            q += len;
        }
    }
    unlock();
    *out = b;
    return b ? n : 0;
}

int render_pool_import(const void *in, size_t n) {
    const uint8_t *q = in, *end = q + n;
    uint32_t np;
    if (n < 8 || memcmp(q, "POOL", 4)) return -1;
    memcpy(&np, q + 4, 4);
    q += 8;
    if (np > POOL_MAX) return -1;
    lock();
    if (np > g_cappool) { g_cappool = np; g_pool = xrealloc(g_pool, g_cappool * sizeof *g_pool); }
    g_npool = np;
    g_nfree = 0;
    g_live = 0;
    int bad = 0;
    for (uint32_t s = 0; s < np && !bad; s++) {
        uint16_t len;
        if (q + 4 > end) { bad = 1; break; }
        PoolEnt *p = &g_pool[s];
        memset(p, 0, sizeof *p);
        p->gen = q[0];
        p->live = q[1] & 1;
        p->pinned = (q[1] >> 1) & 1;
        memcpy(&len, q + 2, 2);
        q += 4;
        if (len > sizeof p->op || q + len > end) { bad = 1; break; }
        memcpy(&p->op, q, len);
        q += len;
        if (p->live) {
            p->hash = op_hash(&p->op);
            p->last_frame = R.frame;
            g_live++;
        } else {
            VEC_PUSH(g_free, g_nfree, g_capfree);
            g_free[g_nfree++] = s;
        }
    }
    if (bad) { g_npool = 0; g_nfree = 0; g_live = 0; }
    uint32_t cap = g_hcap ? g_hcap : 8192;
    while (g_live * 2 >= cap) cap *= 2;   /* size first: a full open-addressing table never finds a slot */
    htab_rebuild(cap);
    R.st.ops_pooled = g_live;
    unlock();
    return bad ? -1 : 0;
}

/* Save states (savestate.c): repair cached font ROP_TEXUNIT entries whose base address in game
 * memory was shifted by an earlier ss_convert pass before re-hashing the op pool once. */
int render_pool_repair_texaddrs(const RTexAddrRepair *repairs, int nrepairs) {
    if (!repairs || nrepairs <= 0) return 0;
    int fixed = 0;
    lock();
    for (uint32_t s = 0; s < g_npool; s++) {
        PoolEnt *p = &g_pool[s];
        if (!p->live || p->op.type != ROP_TEXUNIT) continue;
        RTexUnit *t = &p->op.u.tex;
        int matched = 0;
        for (int i = 0; i < nrepairs && !matched; i++) {
            const RTexAddrRepair *r = &repairs[i];
            if (t->w != r->w || t->h != r->h || t->fmt != r->fmt) continue;
            for (uint32_t k = 0; k < r->sheets; k++) {
                uint64_t off = (uint64_t)k * r->sheet_size;
                if (off > (uint64_t)(UINTPTR_MAX - r->old_base) || off > (uint64_t)(UINTPTR_MAX - r->new_base))
                    break;
                if (t->addr == r->old_base + (uintptr_t)off) {
                    t->addr = r->new_base + (uintptr_t)off;
                    p->hash = op_hash(&p->op);
                    fixed++;
                    matched = 1;
                    break;
                }
            }
        }
    }
    if (fixed > 0) {
        uint32_t cap = g_hcap ? g_hcap : 8192;
        while (g_live * 2 >= cap) cap *= 2;
        htab_rebuild(cap);
    }
    unlock();
    return fixed;
}

static int exec_depth;

void render_exec_op(const ROp *op) {
    if (dumping() && op->type != ROP_DRAW) {
        if (op->type == ROP_TARGET)
            rlog("dump: op TARGET c %#lx(%d) d %#lx(%d) %ux%u", (unsigned long)op->u.target.color, op->u.target.has_color,
                 (unsigned long)op->u.target.depth, op->u.target.has_depth, op->u.target.w, op->u.target.h);
        else if (op->type == ROP_PROGRAM)
            rlog("dump: op PROGRAM %u key %#lx", op->u.program.id, (unsigned long)op->u.program.key);
        else if (op->type == ROP_CALL)
            rlog("dump: op CALL %#lx +%u", (unsigned long)op->u.call.addr, op->u.call.size);
        else if (op->type == ROP_EXT)
            rlog("dump: op EXT kind %u", op->u.ext.kind);
        else
            rlog("dump: op %u", op->type);
    }
    switch (op->type) {
    case ROP_TARGET:
        render_set_target(op->u.target.has_color ? op->u.target.color : 0, op->u.target.cfmt,
                          op->u.target.has_depth ? op->u.target.depth : 0, op->u.target.dfmt, op->u.target.w,
                          op->u.target.h);
        break;
    case ROP_VIEWPORT: render_set_viewport(op->u.rect.x, op->u.rect.y, op->u.rect.w, op->u.rect.h); break;
    case ROP_SCISSOR: render_set_scissor(op->u.rect.enable, op->u.rect.x, op->u.rect.y, op->u.rect.w, op->u.rect.h); break;
    case ROP_FRAG: {
        R.frag = op->u.frag;
        R.frag_dirty = true;
        break;
    }
    case ROP_BLEND: {
        const RFragState *f = &op->u.frag;
        R.frag.blend_enable = f->blend_enable;
        R.frag.eq_rgb = f->eq_rgb; R.frag.eq_a = f->eq_a;
        R.frag.src_rgb = f->src_rgb; R.frag.dst_rgb = f->dst_rgb;
        R.frag.src_a = f->src_a; R.frag.dst_a = f->dst_a;
        memcpy(R.frag.blend_color, f->blend_color, 4);
        R.frag.logic_enable = 0; /* Blend::MakeCommand selects blend mode (0x100 byte 1) */
        R.frag_dirty = true;
        break;
    }
    case ROP_LOGICOP:
        R.frag.logic_enable = op->u.frag.logic_enable;
        R.frag.logic_op = op->u.frag.logic_op;
        R.frag_dirty = true;
        break;
    case ROP_ALPHATEST:
        R.frag.alpha_test = op->u.frag.alpha_test;
        R.frag.alpha_func = op->u.frag.alpha_func;
        R.frag.alpha_ref = op->u.frag.alpha_ref;
        break;
    case ROP_STENCIL: {
        const RFragState *f = &op->u.frag;
        R.frag.stencil_test = f->stencil_test; R.frag.stencil_func = f->stencil_func;
        R.frag.stencil_ref = f->stencil_ref; R.frag.stencil_mask = f->stencil_mask;
        R.frag.stencil_write = f->stencil_write; R.frag.stencil_fail = f->stencil_fail;
        R.frag.stencil_zfail = f->stencil_zfail; R.frag.stencil_zpass = f->stencil_zpass;
        R.frag_dirty = true;
        break;
    }
    case ROP_DEPTH:
        R.frag.depth_test = op->u.frag.depth_test;
        R.frag.depth_func = op->u.frag.depth_func;
        R.frag.depth_write = op->u.frag.depth_write;
        R.frag.color_mask = op->u.frag.color_mask;
        R.frag_dirty = true;
        break;
    case ROP_COLORMASK:
        R.frag.color_mask = op->u.frag.color_mask;
        R.frag_dirty = true;
        break;
    case ROP_CULL:
        R.frag.cull = op->u.frag.cull;
        R.frag_dirty = true;
        break;
    case ROP_DEPTHMAP:
        R.frag.depth_near = op->u.frag.depth_near;
        R.frag.depth_far = op->u.frag.depth_far;
        R.frag.poly_offset_enable = op->u.frag.poly_offset_enable;
        R.frag.poly_offset_units = op->u.frag.poly_offset_units;
        R.frag.wbuffer = op->u.frag.wbuffer;
        R.frag_dirty = true;
        break;
    case ROP_TEXUNIT: render_set_texunit(op->unit, &op->u.tex); break;
    case ROP_TEXCONFIG: render_set_texconfig(op->u.texcfg.enable_mask, op->u.texcfg.tex2_from_tc1); break;
    case ROP_TEV: render_set_tev(&op->u.tev); break;
    case ROP_TEV_CONST: render_set_tev_const(op->u.tev_const.stage_mask, op->u.tev_const.rgba); break;
    case ROP_TEV_STAGES: render_set_tev_stages(op->flags & 0x3F, &op->u.tev, op->unit); break;
    case ROP_PROGRAM: {
        int prog = (int)op->u.program.id, variant = 0;
        alias_get(op->u.program.key, &prog, &variant);
        render_set_program_variant(prog, variant);
        break;
    }
    case ROP_EXT:
        if (R.ext.op) R.ext.op(op);
        break;
    case ROP_FL:
        fraglight_exec(op);
        if (op->u.fl.kind == FL_ENV || op->u.fl.kind == FL_LUTCFG) g_spec_state_gen++;
        break;
    case ROP_FOG:
        {   /* debug: ALBW_FOG_TRACE=1: every fog state change (frame, mode, colour, LUT key) */
            static int ft = -1;
            if (ft < 0) ft = getenv("ALBW_FOG_TRACE") != NULL;
            if (ft) fprintf(stderr, "fog-op: frame %ld flags %#x mode %d flip %d rgb %d %d %d key %#x (was mode %d key %#x)\n", (long)R.frame, op->flags, op->u.fog.mode,
                            op->u.fog.flip, op->u.fog.rgb[0], op->u.fog.rgb[1], op->u.fog.rgb[2], (unsigned)op->u.fog.key, R.fog.mode, (unsigned)R.fog.key);
        }
        {
            uint8_t fm = op->flags ? op->flags : (RFOG_MODE | RFOG_FLIP | RFOG_R | RFOG_G | RFOG_B | RFOG_LUT);
            if (fm & RFOG_MODE) R.fog.mode = op->u.fog.mode;
            if (fm & RFOG_FLIP) R.fog.flip = op->u.fog.flip;
            if (fm & RFOG_R) R.fog.rgb[0] = op->u.fog.rgb[0] / 255.f;
            if (fm & RFOG_G) R.fog.rgb[1] = op->u.fog.rgb[1] / 255.f;
            if (fm & RFOG_B) R.fog.rgb[2] = op->u.fog.rgb[2] / 255.f;
        }
        if (op->u.fog.key) R.fog.key = op->u.fog.key;
        R.frag_dirty = R.tev_dirty = true;
        break;
    case ROP_VS_FLOAT: render_set_vs_float(op->u.vsf.reg, op->u.vsf.v, op->unit); break;
    case ROP_VS_BOOL: render_set_vs_bool(op->u.vsb.mask); break;
    case ROP_ATTRIB:
        if (op->u.attrib.ptr)
            render_set_attrib(op->unit, (const void *)op->u.attrib.ptr, op->u.attrib.type, op->u.attrib.count,
                              op->u.attrib.stride);
        else
            render_set_attrib_const(op->unit, op->u.attrib.konst);
        break;
    case ROP_DRAW:
        {   /* debug: ALBW_SKIP_DRAW=1 drops every plain draw op (native producers, live blocks
               without an attribute base); 2 only those (flag 0x80) - find a draw on screen */
            static int sk = -1;
            if (sk < 0) { const char *e = getenv("ALBW_SKIP_DRAW"); sk = e ? atoi(e) : 0; }
            if (sk == 1 || (sk == 2 && (op->flags & 0x80))) break;
        }
        if (op->u.draw.indexed && (op->flags & 0x80)) {
            /* index address from a PICA index register (28-bit offset, base 0: sdk/h3d.c live
               translation): the top bits are those of the bound vertex arrays (same allocation) */
            uintptr_t low = op->u.draw.indices & 0x0FFFFFFFu, ia = low;
            for (int a = 0; a < RENDER_MAX_ATTRIBS; a++)
                if (R.attr[a].array && R.attr[a].ptr) {
                    uintptr_t top = R.attr[a].ptr & ~(uintptr_t)0x0FFFFFFFu, best = top | low;
                    for (int k = -1; k <= 1; k += 2) {
                        uintptr_t c = (uintptr_t)((intptr_t)top + k * (intptr_t)0x10000000) | low;
                        uintptr_t dc = c > R.attr[a].ptr ? c - R.attr[a].ptr : R.attr[a].ptr - c;
                        uintptr_t db = best > R.attr[a].ptr ? best - R.attr[a].ptr : R.attr[a].ptr - best;
                        if (dc < db) best = c;
                    }
                    ia = best;
                    break;
                }
            if (ia != low) render_draw_indexed(op->u.draw.prim, (const void *)ia, op->u.draw.index_u16, op->u.draw.count);
        } else if (op->u.draw.indexed)
            render_draw_indexed(op->u.draw.prim, (const void *)op->u.draw.indices, op->u.draw.index_u16, op->u.draw.count);
        else
            render_draw(op->u.draw.prim, op->u.draw.first, op->u.draw.count);
        break;
    case ROP_CALL:
        if (exec_depth < 8) {
            exec_depth++;
            /* command blobs of loaded model files run their natively decoded ops (render/h3d.c);
               any other range is scanned for our markers */
            if (!R.ext.call || !R.ext.call(op->u.call.addr, op->u.call.size))
                render_exec_cmds((const void *)op->u.call.addr, op->u.call.size);
            exec_depth--;
        }
        break;
    default: break;
    }
}

/* debug: ALBW_RAW_TRACE=<first>-<last> (render frames): raw PICA register writes found in executed
 * command ranges (the words between our markers, which the renderer never interprets): a per-frame
 * summary "reg: writes (last value)", to find GPU state the game writes itself and the port drops */
static int g_raw_on = -1;
static long g_raw_lo, g_raw_hi;
static uint32_t g_raw_cnt[0x300], g_raw_last[0x300];
static void raw_note(const uint32_t *w, uintptr_t avail) {
    if ((long)R.frame < g_raw_lo || (long)R.frame > g_raw_hi) return;
    uint32_t h = w[1], reg = h & 0xFFFF, mask = (h >> 16) & 0xF, n = (h >> 20) & 0xFF, cons = h >> 31;
    if ((h >> 28) & 7 || !mask || reg >= 0x300 || (uintptr_t)(8 + 4 * n) > avail) return;
    g_raw_cnt[reg]++; g_raw_last[reg] = w[0];
    for (uint32_t k = 0; k < n && cons; k++) if (reg + k + 1 < 0x300) { g_raw_cnt[reg + k + 1]++; g_raw_last[reg + k + 1] = w[2 + k]; }
}
static void raw_flush(void) {
    if (g_raw_on <= 0 || (long)R.frame < g_raw_lo || (long)R.frame > g_raw_hi) return;
    char line[4096]; int o = 0;
    for (int r = 0; r < 0x300 && o < (int)sizeof line - 40; r++)
        if (g_raw_cnt[r]) o += snprintf(line + o, sizeof line - (size_t)o, " %03x:%u(%08x)", r, g_raw_cnt[r], g_raw_last[r]);
    rlog("raw frame %lu:%s", (unsigned long)R.frame, o ? line : " none");
    memset(g_raw_cnt, 0, sizeof g_raw_cnt);
}

/* debug: ALBW_RAW_DUMP=<frame>: list, in stream order, the raw (non-marker) PICA writes of the
 * ranges executed in that frame - "reg=value" per write, markers as "[op type]" - to find the
 * producers that still write raw commands (they are never executed: see the header). */
static long g_rawdump = -2;
static void raw_dump_range(const void *addr, uint32_t size) {
    if (g_rawdump == -2) { const char *e = getenv("ALBW_RAW_DUMP"); g_rawdump = e ? atol(e) : -1; }
    if (g_rawdump < 0 || (long)R.frame != g_rawdump) return;
    const uint32_t *w = (const uint32_t *)(((uintptr_t)addr + 3) & ~(uintptr_t)3);
    uint32_t n = size / 4, i = 0;
    fprintf(stderr, "rawdump: range %p %u words\n", addr, n);
    char line[1024]; int o = 0;
    while (i + 1 < n) {
        uint32_t p0 = w[i], h = w[i + 1];
        if (h == RENDER_MARK) {
            const ROp *op = pool_get(p0);
            o += snprintf(line + o, sizeof line - (size_t)o, " [op%u]", op ? op->type : 99u);
            i += 2;
        } else {
            uint32_t reg = h & 0xFFFF, mask = (h >> 16) & 0xF, cnt = (h >> 20) & 0xFF, cons = h >> 31;
            if (reg >= 0x300 || !mask || i + 2 + cnt > n) { o += snprintf(line + o, sizeof line - (size_t)o, " ?%08x", h); i += 1; }
            else {
                o += snprintf(line + o, sizeof line - (size_t)o, " %03x=%x", reg, p0);
                if (cnt) o += snprintf(line + o, sizeof line - (size_t)o, "+%u%s", cnt, cons ? "c" : "");
                i += 2 + cnt; if (i & 1) i++;
            }
        }
        if (o > 900) { fprintf(stderr, "rawdump:%s\n", line); o = 0; }
    }
    if (o) fprintf(stderr, "rawdump:%s\n", line);
}

int render_exec_cmds(const void *addr, uint32_t size) {
    raw_dump_range(addr, size);
    if (g_raw_on < 0) {
        const char *e = getenv("ALBW_RAW_TRACE");
        g_raw_on = e != NULL;
        if (e) { char *x; g_raw_lo = strtol(e, &x, 10); g_raw_hi = *x == '-' ? atol(x + 1) : g_raw_lo; }
    }
    if (!addr || size < 8 || !render_ready()) return 0;
    /* a range reaching 4 GiB is a bad size (seen in the 64-bit build: size = 0 - addr from a caller's
     * zero end pointer); the 32-bit build skipped it only because addr + size wrapped to 0 */
    if ((uint64_t)(uintptr_t)addr + size >= 0x100000000ull) {
        static int warned;
        if (!warned++) fprintf(stderr, "render: command range %p + %#x reaches 4 GiB: skipped\n", addr, size);
        return 0;
    }
    uintptr_t a = ((uintptr_t)addr + 3) & ~(uintptr_t)3, e = (uintptr_t)addr + size;
    int n = 0;
    lock();
    if (exec_depth == 0) {
        gl_shadow_invalidate_all();
        g_gl_rvao_enabled_valid = false;
        R.frag_dirty = true;
    }
    /* only our own 2-word markers are looked for; nothing else in the range is interpreted */
    for (int seg = 0;; seg++) {
        uintptr_t call_slot = 0; /* return-segment size slot of the last CALL run in this segment */
        for (; a + 8 <= e; a += 4) {
            const uint32_t *w = (const uint32_t *)a;
            if (w[1] != RENDER_MARK) {
                if (g_raw_on && !((a - (uintptr_t)addr) & 7)) raw_note(w, e - a);
                continue;
            }
            const ROp *op = pool_get(w[0]);
            if (!op) {
                static int told;
                int st = getenv("ALBW_STALE_TRACE") != NULL;
                if (st && told < 40) {
                    told++;
                    uint32_t slot = (w[0] & 0xFFFFF) - 1;
                    rlog("stale marker %#x at %p: slot %u %s type %d gen now %u", w[0], (void *)a, slot,
                         slot < g_npool ? (g_pool[slot].live ? "live" : "freed") : "out of range",
                         slot < g_npool ? (int)g_pool[slot].op.type : -1, slot < g_npool ? g_pool[slot].gen : 0);
                }
                continue;
            }
            ROp copy = *op; /* the pool may grow (realloc) while the op runs */
            render_exec_op(&copy);
            n++;
            a += 4;
            call_slot = copy.type == ROP_CALL ? a + 4 : 0;
        }
        /* Chained segments (003CC090 / 003CC230 / 003CC054): a range that ENDS with a CALL (its
           slot words included) continues, like the hardware returning through CMDBUF ADDR1, with
           the return segment right after the call: *slot x 8 bytes (patched by the next CALL or by
           003CC054). Requests sized with the cursor's first-CALL offset (ctx[4]: 005FFF7C callers,
           002FE918 scene lists) cover only the first segment. A full-range request ends with the
           tail after its last CALL (slot = 0 or the call not last), so nothing runs twice. */
        if (!call_slot || call_slot + 8 < e || seg > 65536) break;
        uint32_t next = *(const uint32_t *)call_slot;
        if (!next || next > (1u << 21)) break;
        a = call_slot + 8;
        e = a + (uintptr_t)next * 8;
    }
    R.st.ops_run += (uint64_t)n;
    unlock();
    return n;
}

RStats render_stats(void) { return R.st; }

/* save states (native/runtime/savestate.c): game memory was replaced - re-read every texture
 * (large ones are otherwise re-uploaded only when announced by render_mem_written). The op pool
 * needs nothing: markers of pinned ops (model data) stay valid, per-frame ops are re-recorded. */
void render_ss_loaded(void) {
    for (size_t i = 0; i < R.ntex; i++) { R.tex[i].dirty = true; R.tex[i].hash = 0; }
    for (size_t i = 0; i < g_tex_lodbias_cap; i++) g_tex_lodbias[i] = -1e9f;
    /* T2-1 / T2-2: forget backoff streaks and cached index ranges, rebuild the write index. The async texpack
       state stays: a shown replacement is matched by the bytes' hash, a pending one is dropped by tp_drain. */
    for (size_t i = 0; i < g_tex_aux_cap; i++) { g_tex_aux[i].bo_streak = 0; g_tex_aux[i].bo_next = 0; }
    g_rng_stale = true;
    g_tex_ht_ntex = (size_t)-1;
    g_nrt_samp = 0;
    R.fog.mode = 0;
    R.fog.flip = 0;
    R.fog.rgb[0] = R.fog.rgb[1] = R.fog.rgb[2] = 0.0f;
    R.fog.key = 0;
    R.fog.tex_key = 0;
    pthread_mutex_lock(&g_fog_mx);
    g_fog_reseed = 1;
    pthread_mutex_unlock(&g_fog_mx);
    gl_shadow_invalidate_all();
    g_gl_rvao_enabled_valid = false;
    g_spec_state_gen++;
    g_spec_cache_gen++;
}

/* debug (gdb): pool slot state = live | type << 8 | pinned << 16 | gen << 24 */
uint32_t render_debug_pool_slot(uint32_t slot) {
    if (slot >= g_npool) return 0xFFFFFFFFu;
    const PoolEnt *p = &g_pool[slot];
    return (uint32_t)p->live | (uint32_t)p->op.type << 8 | (uint32_t)p->pinned << 16 | (uint32_t)p->gen << 24;
}

/* debug / tests (render_shadow_test): the texture cache as render_mem_written and the uploads see it */
size_t render_debug_tex_count(void) { return R.ntex; }
int render_debug_tex_info(size_t i, uintptr_t *addr, int *w, int *h, int *fmt, int *cube, int *dirty) {
    lock();
    int ok = i < R.ntex;
    if (ok) {
        const TexEnt *t = &R.tex[i];
        if (addr) *addr = t->cube ? t->faces[0] : t->addr;
        if (w) *w = t->w;
        if (h) *h = t->h;
        if (fmt) *fmt = t->fmt;
        if (cube) *cube = t->cube;
        if (dirty) *dirty = t->dirty;
    }
    unlock();
    return ok;
}
void render_debug_tex_set_dirty(int dirty) {
    lock();
    for (size_t i = 0; i < R.ntex; i++) R.tex[i].dirty = dirty != 0;
    unlock();
}
