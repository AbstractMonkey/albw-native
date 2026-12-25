/* OpenGL 3.3 Core / GLES 3.2 UI renderer: 10-mode SDF/MTSDF uber-shader,
 * Obsidian + Triforce widget kit, Sol live preview, OSD toast queue, FPS pill, and prewarm card.
 * Included directly by platform.c after ui_layout.c and before menu.c.
 */

#ifndef UI_DRAW_NOINLINE
#if defined(__GNUC__) || defined(__clang__)
#define UI_DRAW_NOINLINE __attribute__((noinline))
#else
#define UI_DRAW_NOINLINE
#endif
#endif

/* ALBW_UI_BATCH_BLOCK_BEGIN: to ALBW_UI_BATCH_BLOCK_END (platform/test/menu_atlas_test.c) */
typedef struct { float r, g, b, a; } UiCol;

static const UiCol UI_COL_BACKDROP     = { 0.031f, 0.043f, 0.067f, 0.72f };
static const UiCol UI_COL_PANEL        = { 0.067f, 0.086f, 0.122f, 0.96f };
static const UiCol UI_COL_SURFACE      = { 0.090f, 0.118f, 0.169f, 0.98f };
static const UiCol UI_COL_SURFACE_ALT  = { 0.122f, 0.157f, 0.224f, 0.98f };
static const UiCol UI_COL_BEZEL        = { 0.043f, 0.059f, 0.086f, 1.00f };
static const UiCol UI_COL_BORDER       = { 0.220f, 0.278f, 0.380f, 0.80f };
static const UiCol UI_COL_BORDER_HI    = { 0.350f, 0.435f, 0.580f, 0.95f };
static const UiCol UI_COL_INK          = { 0.949f, 0.937f, 0.902f, 1.00f };
static const UiCol UI_COL_INK_MUTED    = { 0.604f, 0.651f, 0.729f, 1.00f };
static const UiCol UI_COL_INK_DIM      = { 0.420f, 0.470f, 0.560f, 1.00f };
static const UiCol UI_COL_GOLD         = { 0.898f, 0.722f, 0.294f, 1.00f };
static const UiCol UI_COL_GOLD_SOFT    = { 0.898f, 0.722f, 0.294f, 0.16f };
static const UiCol UI_COL_EMERALD      = { 0.290f, 0.788f, 0.518f, 1.00f };
static const UiCol UI_COL_EMERALD_SOFT = { 0.290f, 0.788f, 0.518f, 0.18f };
static const UiCol UI_COL_VIOLET       = { 0.557f, 0.420f, 0.851f, 1.00f };
static const UiCol UI_COL_VIOLET_SOFT  = { 0.557f, 0.420f, 0.851f, 0.20f };
static const UiCol UI_COL_CRIMSON      = { 0.878f, 0.353f, 0.353f, 1.00f };
static const UiCol UI_COL_CRIMSON_SOFT = { 0.878f, 0.353f, 0.353f, 0.20f };

typedef struct {
    float x, y;
    float u, v;
    float r, g, b, a;
    float hx, hy, rad, mode;
} UiVtx;

#define UI_MAX_VTX (6 * 3072)
#define UI_SCISSOR_STACK_MAX 8

static UiVtx  g_ui_vtx[UI_MAX_VTX];
static int    g_ui_nv;
static GLuint g_ui_prog, g_ui_vao, g_ui_vbo, g_ui_font_tex;
static GLint  g_ui_res_loc = -1, g_ui_font_loc[UI_ATLASES] = { -1, -1, -1 }, g_ui_unit_loc[UI_ATLASES] = { -1, -1, -1 };
static int    g_ui_gl_ready, g_ui_in_pass;
static GLint  g_ui_saved_eq_rgb = 0x8006, g_ui_saved_eq_a = 0x8006;
static int    g_ui_fb_w = 1280, g_ui_fb_h = 720;
static int    g_ui_touch_seen;
static UiRect g_ui_scissor[UI_SCISSOR_STACK_MAX];
static int    g_ui_scissor_sp;

static inline float uid_minf(float a, float b) { return a < b ? a : b; }
static inline float uid_maxf(float a, float b) { return a > b ? a : b; }
static inline float uid_clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline int   uid_roundi(float v) { return (int)(v >= 0.0f ? v + 0.5f : v - 0.5f); }
static inline UiCol ui_col_alpha(UiCol c, float a_mul) { c.a *= a_mul; return c; }

static const char *UI_VS =
    "#version 330 core\n"
    "layout(location=0) in vec2 a_pos;\n"
    "layout(location=1) in vec2 a_uv;\n"
    "layout(location=2) in vec4 a_col;\n"
    "layout(location=3) in vec4 a_prm;\n"
    "uniform vec2 u_res;\n"
    "out vec2 v_uv;\n"
    "out vec4 v_col;\n"
    "out vec4 v_prm;\n"
    "void main(){\n"
    "  v_uv = a_uv; v_col = a_col; v_prm = a_prm;\n"
    "  gl_Position = vec4(a_pos.x / u_res.x * 2.0 - 1.0, 1.0 - a_pos.y / u_res.y * 2.0, 0.0, 1.0);\n"
    "}\n";

/* mode: 0 rectangle, 1 rounded, 2 outline, 5 circle; text (ui_text_mode): 3 Inter, 4 with a halo, 6 / 7 the same from the
 * Chinese atlas, 8 / 9 from the Arabic one */
/* (platform/test/ui_fs_cpu.cpp runs this text as C++) */
static const char *UI_FS =
    "#version 330 core\n"
    "in vec2 v_uv;\n"
    "in vec4 v_col;\n"
    "in vec4 v_prm;\n"
    "out vec4 o;\n"
    "uniform sampler2D u_font;\n"
    "uniform sampler2D u_font_zh;\n"
    "uniform sampler2D u_font_ar;\n"
    "uniform vec2 u_unit_range;\n"
    "uniform vec2 u_unit_range_zh;\n"
    "uniform vec2 u_unit_range_ar;\n"
    "float median3(vec3 v){ return max(min(v.r, v.g), min(max(v.r, v.g), v.b)); }\n"
    "void main(){\n"
    "  vec2 uv_fw = max(fwidth(v_uv), vec2(1e-5));\n"
    "  float m = v_prm.w;\n"
    "  if (m < 0.5) {\n"
    "    o = v_col;\n"
    "  } else if (m < 1.5) {\n"
    "    vec2 q = abs(v_uv) - (v_prm.xy - vec2(v_prm.z));\n"
    "    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - v_prm.z;\n"
    "    float cov = clamp(0.5 - d, 0.0, 1.0);\n"
    "    o = vec4(v_col.rgb, v_col.a * cov);\n"
    "  } else if (m < 2.5) {\n"
    "    float pk = floor(v_prm.z / 1024.0);\n"
    "    float bw = max(pk * 0.1, 0.5);\n"
    "    float r = v_prm.z - pk * 1024.0;\n"
    "    vec2 q = abs(v_uv) - (v_prm.xy - vec2(r));\n"
    "    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;\n"
    "    float sd = abs(d + bw * 0.5) - bw * 0.5;\n"
    "    float cov = clamp(0.5 - sd, 0.0, 1.0);\n"
    "    o = vec4(v_col.rgb, v_col.a * cov);\n"
    "  } else if (m < 4.5 || m > 5.5) {\n"
    "    vec4 s;\n"
    "    vec2 unitRange;\n"
    "    if (m < 4.5) { s = texture(u_font, v_uv); unitRange = u_unit_range; }\n"
    "    else if (m < 7.5) { s = texture(u_font_zh, v_uv); unitRange = u_unit_range_zh; m -= 3.0; }\n"
    "    else { s = texture(u_font_ar, v_uv); unitRange = u_unit_range_ar; m -= 5.0; }\n"
    "    float sd = median3(s.rgb);\n"
    "    float pxRange = max(0.5 * dot(unitRange, 1.0 / uv_fw), 1.0);\n"
    "    float bias = clamp(0.05 - pxRange * 0.008, 0.0, 0.035);\n"
    "    float cf = clamp((sd - 0.5 + bias) * pxRange + 0.5, 0.0, 1.0);\n"
    "    if (m < 3.5) {\n"
    "      o = vec4(v_col.rgb, v_col.a * cf);\n"
    "    } else {\n"
    "      float has_stroke = step(0.001, v_prm.x + v_prm.y + v_prm.z);\n"
    "      float soft_h = smoothstep(0.08, 0.44, s.a) * 0.88;\n"
    "      float sharp_h = clamp((s.a - 0.18) * min(pxRange, 5.0) + 0.5, 0.0, 1.0);\n"
    "      float ch = mix(soft_h, sharp_h, has_stroke);\n"
    "      vec3 hcol = mix(vec3(0.03, 0.04, 0.06), v_prm.xyz, has_stroke);\n"
    "      float out_c = max(cf, ch);\n"
    "      vec3 out_rgb = mix(hcol, v_col.rgb, cf / max(out_c, 1e-4));\n"
    "      o = vec4(out_rgb, v_col.a * out_c);\n"
    "    }\n"
    "  } else {\n"
    "    float dist = length(v_uv);\n"
    "    float outer_cov = clamp(0.5 - (dist - v_prm.x), 0.0, 1.0);\n"
    "    float inner_cov = v_prm.y > 0.0 ? clamp(0.5 - (v_prm.y - dist), 0.0, 1.0) : 1.0;\n"
    "    o = vec4(v_col.rgb, v_col.a * outer_cov * inner_cov);\n"
    "  }\n"
    "}\n";

static struct {
    GLuint tex;
    int failed;   /* no second try before ui_gl_reset */
} g_ui_script[UI_ATLASES];   /* the Chinese and the Arabic atlas; a loaded one stays */

/* Can the texts have this atlas' glyphs (ui_layout.h ui_atlas_ready)? Loads it, once: up to 1 MB. The GL state is left as
 * it was: a text can be measured anywhere. */
static UI_DRAW_NOINLINE int ui_script_atlas_ready(int which) {
    if (which == UI_ATLAS_INTER || g_ui_script[which].tex) return 1;
    if (g_ui_script[which].failed || !ctx || SDL_GL_GetCurrentContext() != ctx) return 0;   /* no context: asked again */
    const char *name = which == UI_ATLAS_ZH ? "Chinese" : "Arabic";
    UiAtlasInfo a;
    ui_atlas_info(which, &a);
    int bytes = a.w * a.h;
    uint8_t *plane = (uint8_t *)malloc((size_t)bytes);
    if (!plane || !ui_atlas_unpack(which, plane, bytes)) {
        free(plane);
        g_ui_script[which].failed = 1;
        fprintf(stderr, "ui: no %s letters: the atlas did not unpack\n", name);
        return 0;
    }
    static const GLenum unpack[] = { 0x0CF5 /* ALIGNMENT */, 0x0CF2 /* ROW_LENGTH */, 0x0CF3 /* SKIP_ROWS */, 0x0CF4 /* SKIP_PIXELS */ };
    GLint bound = 0, buffer = 0, was[4] = { 4, 0, 0, 0 };
    gl_err_drain();   /* older errors are not the atlas' */
    glGetIntegerv(0x8069 /* TEXTURE_BINDING_2D, of the active unit */, &bound);
    glGetIntegerv(0x88EF /* PIXEL_UNPACK_BUFFER_BINDING */, &buffer);
    for (int i = 0; i < 4; i++) {
        glGetIntegerv(unpack[i], &was[i]);
        glPixelStorei(unpack[i], i ? 0 : 1);
    }
    glBindBuffer(0x88EC /* PIXEL_UNPACK_BUFFER */, 0);
    GLuint tex = 0;
    glGenTextures(1, &tex);
    GLint now = 0;
    if (tex) {
        glBindTexture(GL_TEXTURE_2D, tex);
        glGetIntegerv(0x8069, &now);
    }
    int ok = tex && (GLuint)now == tex;   /* a bind that GL refuses leaves the texture before: not one write into that */
    if (ok) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        for (GLenum c = 0x8E42 /* TEXTURE_SWIZZLE_R */; c <= 0x8E45 /* _A */; c++)
            glTexParameteri(GL_TEXTURE_2D, c, 0x1903 /* RED: the shader reads four channels, as Inter's */);
        glTexImage2D(GL_TEXTURE_2D, 0, 0x8229 /* R8 */, a.w, a.h, 0, 0x1903 /* RED */, GL_UNSIGNED_BYTE, plane);
    }
    GLenum err = gl_err_drain();
    glBindTexture(GL_TEXTURE_2D, (GLuint)bound);
    glBindBuffer(0x88EC, (GLuint)buffer);
    for (int i = 0; i < 4; i++) glPixelStorei(unpack[i], was[i]);
    free(plane);
    if (!ok || err) {
        if (tex) glDeleteTextures(1, &tex);
        g_ui_script[which].failed = 1;
        fprintf(stderr, "ui: no %s letters: the upload failed (GL error 0x%X)\n", name, (unsigned)err);
        return 0;
    }
    g_ui_script[which].tex = tex;
    return 1;
}

/* the texts are in this language from now on, its own atlas loaded here rather than at the first toast in the middle of
 * play; in English if that fails (a menu of question marks helps nobody). Returns the language. */
static UI_DRAW_NOINLINE int ui_lang_use(int lang) {
    ui_atlas_ready = ui_script_atlas_ready;
    int which = lang == ML_ZH ? UI_ATLAS_ZH : lang == ML_AR ? UI_ATLAS_AR : UI_ATLAS_INTER;
    menu_lang_set(ui_script_atlas_ready(which) ? lang : ML_EN);
    lang = menu_lang_get();
    ui_text_set_rtl(lang == ML_AR);
    return lang;
}

static void ui_script_atlas_reset(void) {
    for (int i = 0; i < UI_ATLASES; i++) {
        if (g_ui_script[i].tex) glDeleteTextures(1, &g_ui_script[i].tex);
        g_ui_script[i].tex = 0;
        g_ui_script[i].failed = 0;
    }
}

/* the texture unit an atlas is sampled from: 0, and 8 and 9, which the renderer neither uses nor restores (render.c
 * RGL_UNITS). A script's atlas that is not loaded: Inter's; no vertex samples it. */
static int ui_atlas_unit(int which) { return which && g_ui_script[which].tex ? 7 + which : 0; }
static void ui_script_atlas_bind(void) {
    for (int i = 1; i < UI_ATLASES; i++) {
        if (!g_ui_script[i].tex) continue;
        glActiveTexture((GLenum)(GL_TEXTURE0 + ui_atlas_unit(i)));
        glBindTexture(GL_TEXTURE_2D, g_ui_script[i].tex);
    }
    glActiveTexture(GL_TEXTURE0);
}

static UI_DRAW_NOINLINE int ui_gl_init(void) {
    if (g_ui_gl_ready) return 1;

    uint8_t *rgba = (uint8_t *)malloc((size_t)MENU_FONT_RAW_BYTES);
    if (!rgba || !ui_font_decompress_rgba(rgba, MENU_FONT_RAW_BYTES)) {
        free(rgba);
        return 0;
    }

    g_ui_prog = gl_program(UI_VS, UI_FS);
    if (!g_ui_prog) {
        free(rgba);
        return 0;
    }
    g_ui_res_loc = glGetUniformLocation(g_ui_prog, "u_res");
    static const char *const font[UI_ATLASES] = { "u_font", "u_font_zh", "u_font_ar" };
    static const char *const range[UI_ATLASES] = { "u_unit_range", "u_unit_range_zh", "u_unit_range_ar" };
    for (int i = 0; i < UI_ATLASES; i++) {
        g_ui_font_loc[i] = glGetUniformLocation(g_ui_prog, font[i]);
        g_ui_unit_loc[i] = glGetUniformLocation(g_ui_prog, range[i]);
    }

    glGenVertexArrays(1, &g_ui_vao);
    glBindVertexArray(g_ui_vao);
    glGenBuffers(1, &g_ui_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_ui_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof g_ui_vtx, NULL, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(UiVtx), (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(UiVtx), (void *)(2 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(UiVtx), (void *)(4 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(UiVtx), (void *)(8 * sizeof(float)));

    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &g_ui_font_tex);
    glBindTexture(GL_TEXTURE_2D, g_ui_font_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, MENU_FONT_ATLAS_W, MENU_FONT_ATLAS_H,
                 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    free(rgba);
    glBindVertexArray(blit_vao);
    ui_lang_use(menu_lang_get());   /* a new context: the language's atlas again */
    g_ui_gl_ready = 1;
    return 1;
}

static UI_DRAW_NOINLINE void ui_gl_reset(void) {
    if (g_ui_font_tex) { glDeleteTextures(1, &g_ui_font_tex); g_ui_font_tex = 0; }
    ui_script_atlas_reset();
    if (g_ui_vbo) { glDeleteBuffers(1, &g_ui_vbo); g_ui_vbo = 0; }
    g_ui_vao = 0; /* VAO owned by context destroyed in plat_shutdown */
    if (g_ui_prog) { gl_delete_program(g_ui_prog); g_ui_prog = 0; }
    g_ui_res_loc = -1;
    g_ui_gl_ready = 0;
    g_ui_in_pass = 0;
    g_ui_nv = 0;
    g_ui_scissor_sp = 0;
    g_zoom_preview_active = 0;
    plat_qol_gl_reset();   /* the save-state preview's textures (qol_plat.c) */
}

static UI_DRAW_NOINLINE void ui_flush(void) {
    if (g_ui_nv <= 0 || !g_ui_gl_ready || !g_ui_prog) { g_ui_nv = 0; return; }
    glUseProgram(g_ui_prog);
    glUniform2f(g_ui_res_loc, (float)g_ui_fb_w, (float)g_ui_fb_h);
    for (int i = 0; i < UI_ATLASES; i++) {
        UiAtlasInfo a;
        ui_atlas_info(i, &a);
        glUniform1i(g_ui_font_loc[i], ui_atlas_unit(i));
        glUniform2f(g_ui_unit_loc[i], a.px_range / (float)a.w, a.px_range / (float)a.h);
    }
    ui_script_atlas_bind();
    glBindTexture(GL_TEXTURE_2D, g_ui_font_tex);
    glBindVertexArray(g_ui_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_ui_vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)((size_t)g_ui_nv * sizeof(UiVtx)), g_ui_vtx);
    glDrawArrays(GL_TRIANGLES, 0, g_ui_nv);
    g_ui_nv = 0;
}

static void ui_push_quad(float x0, float y0, float x1, float y1,
                         float u0, float v0, float u1, float v1,
                         UiCol c, float hx, float hy, float rad, float mode) {
    if (c.a <= 0.002f) return;
    if (g_ui_nv + 6 > UI_MAX_VTX) ui_flush();
    UiVtx a = { x0, y0, u0, v0, c.r, c.g, c.b, c.a, hx, hy, rad, mode };
    UiVtx b = { x1, y0, u1, v0, c.r, c.g, c.b, c.a, hx, hy, rad, mode };
    UiVtx d = { x1, y1, u1, v1, c.r, c.g, c.b, c.a, hx, hy, rad, mode };
    UiVtx e = { x0, y1, u0, v1, c.r, c.g, c.b, c.a, hx, hy, rad, mode };
    UiVtx *v = &g_ui_vtx[g_ui_nv];
    v[0] = a; v[1] = b; v[2] = d;
    v[3] = a; v[4] = d; v[5] = e;
    g_ui_nv += 6;
}

static UI_DRAW_NOINLINE int ui_begin(int fb_w, int fb_h) {
    if (!ui_gl_init()) return 0;
    g_ui_in_pass = 1;
    g_ui_fb_w = fb_w > 0 ? fb_w : 1;
    g_ui_fb_h = fb_h > 0 ? fb_h : 1;
    g_ui_nv = 0;
    g_ui_scissor_sp = 0;
    g_ui_saved_eq_rgb = 0x8006;
    g_ui_saved_eq_a = 0x8006;
    glGetIntegerv(0x8009 /* GL_BLEND_EQUATION_RGB */, &g_ui_saved_eq_rgb);
    glGetIntegerv(0x883D /* GL_BLEND_EQUATION_ALPHA */, &g_ui_saved_eq_a);
    if (p_glBlendEquationSeparate)
        p_glBlendEquationSeparate(0x8006 /* GL_FUNC_ADD */, 0x8006);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    return 1;
}

static UI_DRAW_NOINLINE void ui_end(void) {
    if (!g_ui_in_pass) return;
    ui_flush();
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    if (p_glBlendEquationSeparate)
        p_glBlendEquationSeparate((GLenum)g_ui_saved_eq_rgb, (GLenum)g_ui_saved_eq_a);
    glBindVertexArray(blit_vao);
    glUseProgram(blit_prog);
    g_ui_in_pass = 0;
}

static UI_DRAW_NOINLINE void ui_apply_top_scissor(void) {
    if (g_ui_scissor_sp <= 0) {
        glDisable(GL_SCISSOR_TEST);
        return;
    }
    UiRect r = g_ui_scissor[g_ui_scissor_sp - 1];
    int x = uid_roundi(r.x);
    int w = uid_roundi(r.x + r.w) - x;
    int top_y = uid_roundi(r.y);
    int bot_y = uid_roundi(r.y + r.h);
    int h = bot_y - top_y;
    int gl_y = g_ui_fb_h - bot_y;
    if (w < 0) w = 0;
    if (h < 0) h = 0;
    glEnable(GL_SCISSOR_TEST);
    glScissor(x, gl_y, w, h);
}

static UI_DRAW_NOINLINE void ui_push_scissor(UiRect r) {
    ui_flush();
    if (g_ui_scissor_sp < UI_SCISSOR_STACK_MAX) {
        if (g_ui_scissor_sp > 0) {
            UiRect p = g_ui_scissor[g_ui_scissor_sp - 1];
            float x0 = uid_maxf(r.x, p.x);
            float y0 = uid_maxf(r.y, p.y);
            float x1 = uid_minf(r.x + r.w, p.x + p.w);
            float y1 = uid_minf(r.y + r.h, p.y + p.h);
            r = (UiRect){ x0, y0, uid_maxf(0.0f, x1 - x0), uid_maxf(0.0f, y1 - y0) };
        }
        g_ui_scissor[g_ui_scissor_sp++] = r;
    }
    ui_apply_top_scissor();
}

static UI_DRAW_NOINLINE void ui_pop_scissor(void) {
    ui_flush();
    if (g_ui_scissor_sp > 0) g_ui_scissor_sp--;
    ui_apply_top_scissor();
}

static void ui_rect(UiRect r, UiCol c) {
    if (r.w <= 0.0f || r.h <= 0.0f) return;
    ui_push_quad(r.x, r.y, r.x + r.w, r.y + r.h, 0.0f, 0.0f, 0.0f, 0.0f,
                 c, 0.0f, 0.0f, 0.0f, 0.0f);
}

static UI_DRAW_NOINLINE void ui_round_rect(UiRect r, float rad, UiCol c) {
    if (r.w <= 0.0f || r.h <= 0.0f) return;
    float hx = r.w * 0.5f, hy = r.h * 0.5f;
    rad = uid_clampf(rad, 0.0f, uid_minf(hx, hy));
    float cx = r.x + hx, cy = r.y + hy;
    float pad = 1.0f;
    ui_push_quad(cx - hx - pad, cy - hy - pad, cx + hx + pad, cy + hy + pad,
                 -hx - pad, -hy - pad, hx + pad, hy + pad,
                 c, hx, hy, rad, 1.0f);
}

static UI_DRAW_NOINLINE void ui_round_rect_outline(UiRect r, float rad, float bw, UiCol c) {
    if (r.w <= 0.0f || r.h <= 0.0f) return;
    float hx = r.w * 0.5f, hy = r.h * 0.5f;
    rad = uid_clampf(rad, 0.0f, uid_minf(hx, hy));
    if (rad > 999.0f) rad = 999.0f;
    bw = uid_clampf(bw, 0.5f, 16.0f);
    float pk = (float)uid_roundi(bw * 10.0f) * 1024.0f + rad;
    float cx = r.x + hx, cy = r.y + hy;
    float pad = 1.0f;
    ui_push_quad(cx - hx - pad, cy - hy - pad, cx + hx + pad, cy + hy + pad,
                 -hx - pad, -hy - pad, hx + pad, hy + pad,
                 c, hx, hy, pk, 2.0f);
}

static void ui_circle(float cx, float cy, float radius, UiCol c) {
    if (radius <= 0.0f) return;
    float pad = 1.0f;
    ui_push_quad(cx - radius - pad, cy - radius - pad, cx + radius + pad, cy + radius + pad,
                 -radius - pad, -radius - pad, radius + pad, radius + pad,
                 c, radius, 0.0f, 0.0f, 5.0f);
}

#if defined(__GNUC__) || defined(__clang__)
#define UI_DRAW_UNUSED __attribute__((unused))
#else
#define UI_DRAW_UNUSED
#endif

static UI_DRAW_UNUSED void ui_circle_ring(float cx, float cy, float radius, float stroke_w, UiCol c) {
    if (radius <= 0.0f) return;
    float inner = uid_maxf(0.5f, radius - stroke_w);
    float pad = 1.0f;
    ui_push_quad(cx - radius - pad, cy - radius - pad, cx + radius + pad, cy + radius + pad,
                 -radius - pad, -radius - pad, radius + pad, radius + pad,
                 c, radius, inner, 0.0f, 5.0f);
}

/* One glyph at pen_x; mode: 3 fill, 4 fill and halo. The atlas goes with the vertices, so mixed scripts are one batch. */
static void ui_push_glyph(const UiGlyph *g, int atlas, float pen_x, float baseline_y, float px, UiCol c, float mode,
                          float hr, float hg, float hb) {
    if (g->ar > g->al && g->ab > g->at) {
        ui_push_quad(pen_x + g->pl * px, baseline_y + g->pt * px,
                     pen_x + g->pr * px, baseline_y + g->pb * px,
                     g->al, g->at, g->ar, g->ab,
                     c, hr, hg, hb, atlas ? mode + 1.0f + 2.0f * (float)atlas : mode);
    }
}

/* Draws v[0..n), glyphs from left to right (ui_text_visual, rtl_visual_line), from x on. */
static UI_DRAW_NOINLINE void ui_text_u16_mode(float x, float baseline_y, float px, UiCol c, const uint16_t *v, int n,
                                              float mode, float hr, float hg, float hb) {
    if (!v || px <= 0.0f) return;
    float pen_x = x;
    uint32_t prev = 0u;
    for (int i = 0; i < n; i++) {
        int atlas;
        const UiGlyph *g = ui_glyph(v[i], &atlas);
        if (!atlas) pen_x += ui_font_kern(prev, v[i]) * px;
        ui_push_glyph(g, atlas, pen_x, baseline_y, px, c, mode, hr, hg, hb);
        pen_x += g->adv * px;
        prev = atlas ? 0u : v[i];
    }
}

static void ui_text_u16(float x, float baseline_y, float px, UiCol c, const uint16_t *v, int n) {
    ui_text_u16_mode(x, baseline_y, px, c, v, n, 3.0f, 0.0f, 0.0f, 0.0f);
}

static UI_DRAW_NOINLINE void ui_text_mode_n(float x, float baseline_y, float px, UiCol c,
                                            const char *s, int max_bytes, float mode,
                                            float hr, float hg, float hb) {
    if (!s || max_bytes == 0 || px <= 0.0f) return;
    uint16_t v[UI_LINE_UNITS];
    int n = ui_text_visual(s, max_bytes, v, UI_LINE_UNITS);
    if (n) {
        ui_text_u16_mode(x, baseline_y, px, c, v, n, mode, hr, hg, hb);
        return;
    }
    const char *end = max_bytes > 0 ? s + max_bytes : NULL;
    const char *p = s;
    float pen_x = x;
    uint32_t prev = 0u;
    while ((!end || p < end) && *p) {
        uint32_t cp = ui_utf8_next_n(&p, end);
        if (cp == '\n' || cp == '\r') break;
        int atlas;
        pen_x += ui_font_kern(prev, cp) * px;
        const UiGlyph *g = ui_glyph(cp, &atlas);
        ui_push_glyph(g, atlas, pen_x, baseline_y, px, c, mode, hr, hg, hb);
        pen_x += g->adv * px;
        prev = atlas ? 0u : cp;
    }
}

static void ui_text_n(float x, float baseline_y, float px, UiCol c, const char *s, int max_bytes) {
    ui_text_mode_n(x, baseline_y, px, c, s, max_bytes, 3.0f, 0.0f, 0.0f, 0.0f);
}

static void ui_text(float x, float baseline_y, float px, UiCol c, const char *s) {
    ui_text_mode_n(x, baseline_y, px, c, s, -1, 3.0f, 0.0f, 0.0f, 0.0f);
}

static UI_DRAW_UNUSED void ui_text_halo(float x, float baseline_y, float px, UiCol c, const char *s) {
    ui_text_mode_n(x, baseline_y, px, c, s, -1, 4.0f, 0.0f, 0.0f, 0.0f);
}

static UI_DRAW_UNUSED void ui_text_outlined(float x, float baseline_y, float px,
                                            UiCol c, UiCol stroke, const char *s) {
    ui_text_mode_n(x, baseline_y, px, c, s, -1, 4.0f, stroke.r, stroke.g, stroke.b);
}

static float ui_baseline_center_y(UiRect r, float px) {
    return r.y + r.h * 0.5f + ui_font_cap_height_em() * 0.5f * px;
}

/* s in the box r, cut to it (ui_text_place) */
static UI_DRAW_NOINLINE void ui_text_in(UiRect r, int align, float pad_x, float px, UiCol c, const char *s) {
    UiTextFit f;
    uint16_t v[UI_LINE_UNITS];
    float x = ui_text_place(r, align, pad_x, px, s, &f), by = ui_baseline_center_y(r, px);
    int n = ui_text_fit_visual(s, &f, v, UI_LINE_UNITS);
    if (n) {
        ui_text_u16(x, by, px, c, v, n);
        return;
    }
    const char *cut = "\xe2\x80\xa6";
    ui_text_n(x, by, px, c, s, f.bytes);
    if (f.cut) ui_text(x + f.width - ui_text_width(cut, px), by, px, c, cut);
}

/* align_x: -1 at the start of the box (left; in an Arabic menu right), 0 in the middle, 1 at its end */
static UI_DRAW_NOINLINE void ui_text_centered_y(UiRect r, int align_x, float pad_x,
                                                float px, UiCol c, const char *s) {
    if (s && *s) ui_text_in(r, align_x, pad_x, px, c, s);
}

/* a text that does not follow the menu's direction, in the middle of r: arrows and the FPS pill (the layout is not mirrored
 * in an Arabic menu, so neither are they), what the player types into the search */
static UI_DRAW_NOINLINE void ui_text_sign(UiRect r, float pad_x, float px, UiCol c, const char *s) {
    int rtl = ui_text_rtl();
    ui_text_set_rtl(0);
    ui_text_centered_y(r, 0, pad_x, px, c, s);
    ui_text_set_rtl(rtl);
}

/* a text at the right end of r in an Arabic menu too: something else stands at the left */
static UI_DRAW_NOINLINE void ui_text_at_right(UiRect r, float px, UiCol c, const char *s) {
    ui_text_centered_y(r, ui_text_rtl() ? -1 : 1, 0.0f, px, c, s);
}

static UI_DRAW_NOINLINE void ui_text_clipped_left(UiRect r, float pad_x, float px, UiCol c, const char *s) {
    if (!s || !*s || r.w <= pad_x * 2.0f) return;
    ui_text_in(r, -1, pad_x, px, c, s);
}

/* line i of a wrapped text, from the start of the box r (in an Arabic menu its right end) */
static UI_DRAW_NOINLINE void ui_text_line(UiRect r, float baseline_y, float px, UiCol c, const char *s, const UiWrapLines *wl, int i) {
    uint16_t v[UI_LINE_UNITS];
    int n = ui_wrap_visual(s, wl, i, v, UI_LINE_UNITS);
    float x = ui_text_rtl() ? r.x + r.w - wl->width[i] : r.x;
    if (n) ui_text_u16(x, baseline_y, px, c, v, n);
    else ui_text_n(x, baseline_y, px, c, s + wl->start[i], wl->len[i]);
}

static UI_DRAW_NOINLINE void ui_draw_wrapped_text(UiRect box, float px, UiCol c,
                                                  const char *s, float line_gap) {
    if (!s || !*s) return;
    const UiWrapLines *wl = ui_text_wrap_kept(s, px, box.w);
    int shown = ui_wrap_shown(wl, box, px, line_gap);
    float step = px * ui_font_line_height_em() + line_gap;
    float y = box.y + ui_font_cap_height_em() * px + 2.0f;
    for (int i = 0; i < shown; i++, y += step) {
        if (i == shown - 1 && i + 1 < wl->line_count && !(wl->in_name >> i & 1u))   /* more follows: the line ends in "…" */
            ui_text_in((UiRect){ box.x, y - ui_font_cap_height_em() * 0.5f * px, box.w, 0.0f }, -1, 0.0f, px, c, s + wl->start[i]);
        else ui_text_line(box, y, px, c, s, wl, i);
    }
}

/* the one or two lines of ui_text_lines, at the start of r */
static UI_DRAW_NOINLINE void ui_text_drawn(UiRect r, const UiTextLines *t, UiCol c, const char *s) {
    if (t->lines < 2) {
        ui_text_in(r, -1, 0.0f, t->px, c, s);
        return;
    }
    for (int i = 0; i < 2; i++)
        ui_text_line(r, ui_baseline_center_y((UiRect){ r.x, r.y + r.h * 0.5f + ((float)i - 1.0f) * t->px * ui_font_line_height_em(),
                                                       r.w, t->px * ui_font_line_height_em() }, t->px), t->px, c, s, &t->wrap, i);
}

/* a text at the start of r in one line, smaller or in two lines when it is too long (ui_text_lines) */
static UI_DRAW_NOINLINE void ui_text_fitted(UiRect r, float px, float min_px, UiCol c, const char *s) {
    UiTextLines t;
    if (!s || !*s || r.w <= 0.0f) return;
    ui_text_lines(&t, s, r, px, min_px);
    ui_text_drawn(r, &t, c, s);
}

/* ALBW_UI_BATCH_BLOCK_END */

static UI_DRAW_NOINLINE void ui_get_window_metrics(SDL_Window *w, int fb_w, int fb_h, UiMetrics *out) {
    float pd = w ? SDL_GetWindowPixelDensity(w) : 1.0f;
    float ds = 1.0f;
    int sl = 0, st = 0, sr = 0, sb = 0;
#if defined(SDL_MAJOR_VERSION) && SDL_VERSION_ATLEAST(3, 2, 0)
    if (w) {
        ds = SDL_GetWindowDisplayScale(w);
        SDL_Rect safe;
        if (SDL_GetWindowSafeArea(w, &safe)) {
            int ww = 0, wh = 0;
            SDL_GetWindowSize(w, &ww, &wh);
            if (ww > 0 && wh > 0) {
                sl = uid_roundi((float)safe.x * pd);
                st = uid_roundi((float)safe.y * pd);
                sr = uid_roundi((float)(ww - (safe.x + safe.w)) * pd);
                sb = uid_roundi((float)(wh - (safe.y + safe.h)) * pd);
            }
        }
    }
#endif
    int has_touch = g_ui_touch_seen;
#ifdef ALBW_ANDROID
    has_touch = 1;
#endif
    ui_compute_metrics(out, fb_w, fb_h, pd, ds,
                       g_layout_cfg.ui_scale ? g_layout_cfg.ui_scale : 100,
                       has_touch, g_gamescope, sl, st, sr, sb);
}

/* ... of the Esc menu and the name box: on Android their texts are as large as the system's. What is drawn over the game's
 * picture (toasts, pills, cards) keeps the sizes above. */
static UI_DRAW_NOINLINE void ui_get_menu_metrics(SDL_Window *w, int fb_w, int fb_h, UiMetrics *out) {
    ui_get_window_metrics(w, fb_w, fb_h, out);
#ifdef ALBW_ANDROID
    extern int albw_text_size(void);
    static uint64_t asked;
    static float sp_px;
    uint64_t now = plat_ticks_ns();
    if (!asked || now - asked >= 1000000000ull) {   /* not for every picture; the player may change it while the menu is open */
        int size = albw_text_size();
        sp_px = size > 0 ? (float)size / 100.0f : SDL_GetWindowDisplayScale(w);
        asked = now;
    }
    ui_metrics_phone(out, sp_px);
#endif
}

/* ------------------------------------------------------------------ the menu's language: button and picker */
/* a globe: a ring, an upright outline half as wide, two lines */
static UI_DRAW_NOINLINE void ui_draw_globe(UiRect r, UiCol c) {
    float rad = uid_minf(r.w, r.h) * 0.5f, cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f, w = uid_maxf(rad * 0.14f, 1.0f);
    ui_circle_ring(cx, cy, rad, w, c);
    ui_round_rect_outline((UiRect){ cx - rad * 0.5f, cy - rad, rad, rad * 2.0f }, rad * 0.5f, w, c);
    ui_rect((UiRect){ cx - rad + w, cy - w * 0.5f, (rad - w) * 2.0f, w }, c);
    ui_rect((UiRect){ cx - w * 0.5f, cy - rad + w, w, (rad - w) * 2.0f }, c);
}

/* a selected row's look: thicker outline and the bar at the left, so not a colour alone */
static UI_DRAW_NOINLINE void ui_draw_selected(UiRect r, float dp) {
    ui_round_rect(r, 8.0f * dp, UI_COL_SURFACE_ALT);
    ui_round_rect_outline(r, 8.0f * dp, 1.6f * dp, UI_COL_GOLD);
    ui_round_rect((UiRect){ r.x + 2.5f * dp, r.y + r.h * 0.16f, 3.0f * dp, r.h * 0.68f }, 1.5f * dp, UI_COL_GOLD);
}

/* a name at x in the box r, from the left in every language of the menu; cut where r ends */
static UI_DRAW_NOINLINE void ui_text_from_left(UiRect r, float x, float px, UiCol c, const char *s) {
    ui_text_clipped_left((UiRect){ x, r.y, uid_minf(ui_text_width(s, px) + 0.5f, r.x + r.w - x), r.h }, 0.0f, px, c, s);
}

static UI_DRAW_NOINLINE void ui_draw_lang_button(const UiHeaderLayout *h, float dp, const char *name, int focus, int hover) {
    if (focus) ui_draw_selected(h->lang, dp);
    else {
        ui_round_rect(h->lang, 8.0f * dp, UI_COL_SURFACE_ALT);
        ui_round_rect_outline(h->lang, 8.0f * dp, 1.0f * dp, hover ? UI_COL_BORDER_HI : UI_COL_BORDER);
    }
    UiCol c = focus || hover ? UI_COL_INK : UI_COL_INK_MUTED;
    if (h->arrow.w > 0.0f) ui_text_from_left(h->lang, h->arrow.x, h->lang_px, UI_COL_INK_DIM, "\xe2\x86\x91");
    ui_draw_globe(h->globe, c);
    if (h->name.w > 0.0f) ui_text_from_left(h->lang, h->name.x, h->lang_px, c, name);
}

/* the globe on the title screen, over the game's picture: quiet until the mouse is on it */
static UI_DRAW_NOINLINE void ui_draw_title_globe(const UiTitleGlobe *g, const char *name, const char *key, int hover) {
    UiCol c = hover ? UI_COL_INK : UI_COL_INK_MUTED;
    float line = uid_maxf(0.07f * g->px, 1.0f);
    ui_round_rect(g->box, g->box.h * 0.5f, ui_col_alpha(UI_COL_PANEL, hover ? 0.94f : 0.86f));
    ui_round_rect_outline(g->box, g->box.h * 0.5f, line, hover ? UI_COL_BORDER_HI : UI_COL_BORDER);
    ui_draw_globe(g->globe, c);
    if (g->name.w > 0.0f) ui_text_from_left((UiRect){ g->name.x, g->name.y, g->name.w + 1.0f, g->name.h }, g->name.x, g->px, c, name);
    if (g->key.w <= 0.0f) return;
    ui_round_rect_outline(g->key, 0.3f * g->px, line, UI_COL_INK_DIM);
    ui_text_sign(g->key, 0.4f * g->px, 0.82f * g->px, c, key);
}

/* the picker over the menu: tick: the saved setting; sel: the entry the keys are on */
static UI_DRAW_NOINLINE void ui_draw_lang_picker(const UiLangPicker *p, const UiMetrics *m, const char *const names[ML_COUNT],
                                                 int tick, int sel, const char *ok, const char *cancel) {
    float dp = m->scale;
    ui_rect((UiRect){ 0.0f, 0.0f, (float)m->fb_w, (float)m->fb_h }, UI_COL_BACKDROP);
    ui_round_rect(p->panel, 12.0f * dp, UI_COL_PANEL);
    ui_round_rect_outline(p->panel, 12.0f * dp, 1.2f * dp, UI_COL_BORDER_HI);
    ui_draw_globe(p->globe, UI_COL_INK);
    ui_round_rect(p->close, 8.0f * dp, UI_COL_SURFACE_ALT);
    ui_round_rect_outline(p->close, 8.0f * dp, 1.0f * dp, UI_COL_BORDER);
    ui_text_sign(p->close, 2.0f * dp, p->px, UI_COL_INK_MUTED, "X");
    ui_rect(p->line, UI_COL_BORDER);
    for (int i = 0; i < ML_COUNT; i++) {
        UiRect e = p->entry[i];
        if (i == sel) ui_draw_selected(e, dp);
        if (i == tick) ui_text_from_left(e, e.x + 0.5f * p->px, p->px, UI_COL_EMERALD, "\xe2\x9c\x93");
        ui_text_from_left(e, e.x + p->text_x, p->px, UI_COL_INK, names[i]);
    }
    if (p->ok.w <= 0.0f) return;
    ui_text_from_left(p->ok, p->ok.x, p->foot_px, UI_COL_INK_MUTED, ok);
    ui_text_from_left(p->ok, p->ok.x + p->ok.w - p->foot_px, p->foot_px, UI_COL_EMERALD, "\xe2\x9c\x93");
    ui_text_from_left(p->cancel, p->cancel.x, p->foot_px, UI_COL_INK_MUTED, cancel);
    /* the X of the title, not a button called X */
    UiRect x = { p->cancel.x + p->cancel.w - p->foot_px, p->cancel.y + (p->cancel.h - p->foot_px * 1.3f) * 0.5f, p->foot_px * 1.3f, p->foot_px * 1.3f };
    ui_round_rect(x, 3.0f * dp, UI_COL_SURFACE_ALT);
    ui_round_rect_outline(x, 3.0f * dp, 1.0f * dp, UI_COL_BORDER_HI);
    ui_text_sign(x, 0.0f, p->foot_px * 0.85f, UI_COL_INK_MUTED, "X");
}

/* ------------------------------------------------------------------ Sol double-framed Live Preview */
static UI_DRAW_NOINLINE void ui_blit_preview_target(int screen_idx, UiRect frame, int ww, int wh,
                                                    float dp, int zoom_pct) {
    if (frame.w <= 8.0f || frame.h <= 8.0f) return;
    float bezel = 4.0f * dp;
    UiRect inner = { frame.x + bezel, frame.y + bezel, frame.w - bezel * 2.0f, frame.h - bezel * 2.0f };
    if (inner.w <= 2.0f || inner.h <= 2.0f) return;

    ui_round_rect(frame, 8.0f * dp, UI_COL_BEZEL);
    ui_round_rect_outline(frame, 8.0f * dp, 1.5f * dp, UI_COL_BORDER_HI);
    ui_flush();

    Target *t = &screens[screen_idx];
    if (t->color && ww > 0 && wh > 0) {
        glDisable(GL_BLEND);
        glUseProgram(blit_prog);
        pic_uniform(blit_pic_loc);
        glBindVertexArray(blit_vao);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, t->color);
        target_filter(t, g_layout_cfg.linear_filter ? GL_LINEAR : GL_NEAREST);
        float rect[4] = {
            inner.x / (float)ww * 2.0f - 1.0f,
            1.0f - (inner.y + inner.h) / (float)wh * 2.0f,
            inner.w / (float)ww * 2.0f,
            inner.h / (float)wh * 2.0f
        };
        glUniform4fv(blit_rect_loc, 1, rect);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

        /* Restore UI batch GL state cleanly */
        glEnable(GL_BLEND);
        glUseProgram(g_ui_prog);
        glBindVertexArray(g_ui_vao);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, g_ui_font_tex);
    } else {
        ui_rect(inner, UI_COL_SURFACE);
        /* TR: the game has not drawn this screen yet */
        ui_text_centered_y(inner, 0, 4.0f * dp, ui_text_dp(12.0f) * dp, UI_COL_INK_DIM, TR(BADGE, "No frame"));
    }

    ui_round_rect_outline(inner, 3.0f * dp, 1.0f * dp, UI_COL_BORDER);
    if (screen_idx == SCREEN_TOP && zoom_pct > 100) {
        /* Draw subtle scaled crop/FOV inset guide showing native 100% frame inside zoom-out */
        float inv = 100.0f / (float)zoom_pct;
        float gw = inner.w * inv, gh = inner.h * inv;
        UiRect guide = {
            inner.x + (inner.w - gw) * 0.5f,
            inner.y + (inner.h - gh) * 0.5f,
            gw, gh
        };
        ui_round_rect_outline(guide, 2.0f * dp, 1.0f * dp, ui_col_alpha(UI_COL_GOLD, 0.72f));
    }
}

/* a text at the start of its room r, at its box's size, a little smaller when it is too long */
static UI_DRAW_NOINLINE void ui_slot_line(UiBoxId id, const UiMetrics *m, UiRect in, UiRect r, UiCol c, const char *s) {
    ui_text_clipped_left(r, 0.0f, ui_slot_fit_px(id, m, in, ui_text_width(s, ui_slot_px(id, m, in)), r.w), c, s);
}

static UI_DRAW_NOINLINE void ui_draw_live_preview(const UiWorkspaceLayout *wl, int zoom_pct,
                                                  const char *note_text, int is_paused_msg) {
    if (wl->preview_card.w <= 0.0f || wl->preview_card.h <= 0.0f) return;
    float dp = wl->m.scale;
    ui_round_rect(wl->preview_card, 10.0f * dp, UI_COL_SURFACE);
    ui_round_rect_outline(wl->preview_card, 10.0f * dp, 1.0f * dp, UI_COL_BORDER);

    UiRect card = wl->preview_card;
    /* TR: over a small picture of the game as it looks now, in capitals */
    const char *live = TR(BADGE, "LIVE PREVIEW");
    UiSlotBox badge, tag;
    float live_w = ui_text_width(live, ui_slot_px(UI_BOX_BADGE, &wl->m, card));
    ui_slot_box(&badge, UI_BOX_BADGE, &wl->m, card, live_w);
    ui_round_rect(badge.box, 5.0f * dp, UI_COL_EMERALD_SOFT);
    ui_circle(badge.box.x + 10.0f * dp, badge.box.y + badge.box.h * 0.5f, 3.5f * dp, UI_COL_EMERALD);
    ui_text_clipped_left(badge.text, 0.0f, ui_slot_fit_px(UI_BOX_BADGE, &wl->m, card, live_w, badge.text.w), UI_COL_EMERALD, live);

    const char *word = g_separate ? /* TR: a window for each of the game's two screens */ TR(BADGE, "Dual Windows") :
                       is_paused_msg ? /* TR: the game waits while the menu is open */ TR(BADGE, "Paused") : NULL;
    if (word) {
        float x = badge.box.x + badge.box.w;
        ui_slot_box(&tag, UI_BOX_TAG, &wl->m, (UiRect){ x, card.y, card.x + card.w - x, card.h }, 0.0f);
        ui_text_at_right(tag.text, ui_slot_fit_px(UI_BOX_TAG, &wl->m, card, ui_text_width(word, tag.px), tag.text.w), UI_COL_INK_DIM, word);
    }

    if (wl->top_shown)
        ui_blit_preview_target(SCREEN_TOP, wl->preview_top_frame, wl->m.fb_w, wl->m.fb_h, dp, zoom_pct);
    if (wl->bot_shown)
        ui_blit_preview_target(SCREEN_BOTTOM, wl->preview_bot_frame, wl->m.fb_w, wl->m.fb_h, dp, zoom_pct);

    if (note_text && *note_text && wl->preview_note.w > 20.0f) {
        ui_slot_line(UI_BOX_PREVIEW_NOTE, &wl->m, wl->preview_note, wl->preview_note, UI_COL_INK_MUTED, note_text);
    }
}

/* ------------------------------------------------------------------ Unified OSD Toast Queue & FPS Pill */
/* ALBW_TOAST_BLOCK_BEGIN: to ALBW_TOAST_BLOCK_END (platform/test/menu_rows_test.c) */
#define UI_OSD_MAX 4
typedef struct {
    const char *name;   /* the label in English, a string literal: two names may be one word in the menu's language */
    char label[UI_TOAST_LABEL_BYTES];
    char value[UI_TOAST_VALUE_BYTES];
    uint64_t expire_ns;
    int kind; /* 0=info(gold), 1=ok(emerald), 2=warn(crimson) */
} UiOsdToast;

static UiOsdToast g_osd_toasts[UI_OSD_MAX];
static int g_osd_count;

/* name: a string literal in English (N_); it is translated here. value: as shown */
static UI_DRAW_NOINLINE void ui_osd_toast(const char *name, const char *value, int kind, int duration_ms) {
    if (!name) name = "";
    if (!value) value = "";
    uint64_t exp = plat_ticks_ns() + (uint64_t)(duration_ms > 0 ? duration_ms : 1800) * 1000000ull;

    /* Update an existing toast of this name in place to avoid clutter on repeated key presses */
    int i = 0;
    while (i < g_osd_count && strcmp(g_osd_toasts[i].name, name)) i++;
    if (i == UI_OSD_MAX) {
        memmove(&g_osd_toasts[0], &g_osd_toasts[1], (UI_OSD_MAX - 1) * sizeof(UiOsdToast));
        i--;
    } else if (i == g_osd_count) g_osd_count++;
    UiOsdToast *t = &g_osd_toasts[i];
    t->name = name;
    ui_fmt(t->label, sizeof t->label, "%s", TRV(name));
    ui_fmt(t->value, sizeof t->value, "%s", value);
    t->expire_ns = exp;
    t->kind = kind;
}

/* a setting that was switched on or off */
static void ui_osd_on_off(const char *name, int on) {
    ui_osd_toast(name, on ? TR(TOAST, "On") : TR(TOAST, "Off"), on ? 1 : 0, 1600);
}

/* the outcome of a save-state request (savestate.c), once */
static UI_DRAW_NOINLINE void ui_osd_state_toast(void) {
    static uint32_t last_seq;
    uint32_t seq = albw_ss_note_seq();   /* 0 without save states */
    if (seq == last_seq) return;
    char note[UI_TOAST_VALUE_BYTES];
    const char *why;
    int slot, what = albw_ss_note_kind(&slot, &why);
    last_seq = seq;
    int kind = ui_state_note(note, sizeof note, what, slot, why);
    /* TR: the name of the message a save or load of a save state gives */
    if (kind) ui_osd_toast(N_(TOAST, "Save State"), note, kind, 2200);
}
/* ALBW_TOAST_BLOCK_END */

static PaceRate g_osd_rate;   /* the FPS pill: game frames and pictures presented a second (pacing.h) */
static UiRect g_osd_toasts_box;   /* around the toasts drawn last; empty: none */
static int ui_osd_window(const Layout *l) {   /* the window these are in */
    return !g_separate || l->visible[SCREEN_TOP] || !layout_separate_visible(&g_layout_cfg, SCREEN_TOP);
}
/* where the FPS pill is, at its widest; empty: not shown */
static UI_DRAW_NOINLINE UiRect ui_osd_fps_box(const Layout *l) {
    if (g_layout_cfg.fps_mode != LAYOUT_FPS_OVERLAY || !ui_osd_window(l)) return (UiRect){ 0 };
    char widest[40];
    pace_rate_label(widest, sizeof widest, &(PaceRate){ .tick_hz = 8888.8f, .pic_hz = 888.0f }, g_sub.active);
    UiMetrics m;
    ui_get_window_metrics(g_separate && !l->visible[SCREEN_TOP] ? win_bottom : win, l->ww, l->wh, &m);
    return ui_fps_box(&m, ui_text_width(widest, ui_slot_px(UI_BOX_TOAST, &m, (UiRect){ 0 })));
}
static UI_DRAW_NOINLINE void ui_osd_draw(const Layout *l) {
    if (!l || l->ww <= 0 || l->wh <= 0) return;

    /* Check rolling 500ms frame rate sample cleanly across every main-window present */
    if (!ui_osd_window(l)) return;
    g_osd_toasts_box = (UiRect){ 0 };

    /* every picture presented counts once (frame_rate 120: the in-between one and the canonical one); game frames only
       in the first composite of a tick (g_comp_repeat: the second one), so the pill reads "60.0 FPS | 120 Hz" */
    uint64_t now = plat_ticks_ns();
    pace_rate_note(&g_osd_rate, now, g_comp_repeat);
    /* once per tick: frame_rate 120's second composite (g_comp_repeat) draws what the first one read and kept */
    if (!g_comp_repeat) {
        ui_osd_state_toast();

        /* Prune expired toasts */
        int live = 0;
        for (int i = 0; i < g_osd_count; i++) {
            if (now < g_osd_toasts[i].expire_ns) {
                if (live != i) g_osd_toasts[live] = g_osd_toasts[i];
                live++;
            }
        }
        g_osd_count = live;
    }

    int show_fps = (g_layout_cfg.fps_mode == LAYOUT_FPS_OVERLAY);
    int show_zoom = (g_zoom_preview_active != 0);
    if (!show_fps && !show_zoom && g_osd_count == 0) return;

    SDL_Window *cur_win = g_separate && !l->visible[SCREEN_TOP] ? win_bottom : win;
    UiMetrics m;
    ui_get_window_metrics(cur_win, l->ww, l->wh, &m);
    float dp = m.scale;
    UiRect window = { 0.0f, 0.0f, (float)l->ww, (float)l->wh };
    float px = ui_slot_px(UI_BOX_TOAST, &m, window);

    if (!ui_begin(l->ww, l->wh)) return;

    /* Corner FPS pill (top-right, tabular digits, color-coded) */
    if (show_fps) {
        char fbuf[40];
        float fps = g_osd_rate.tick_hz;
        pace_rate_label(fbuf, sizeof fbuf, &g_osd_rate, g_sub.active);   /* frame_rate 120: "| 120 Hz" (60 while lost) */
        UiCol fcol = fps >= 57.0f ? UI_COL_EMERALD : (fps >= 45.0f ? UI_COL_GOLD : UI_COL_CRIMSON);
        UiRect pr = ui_fps_box(&m, ui_text_width(fbuf, px));
        ui_round_rect(pr, pr.h * 0.5f, ui_col_alpha(UI_COL_PANEL, 0.88f));
        ui_round_rect_outline(pr, pr.h * 0.5f, 1.0f * dp, ui_col_alpha(fcol, 0.55f));
        ui_text_sign(pr, 10.0f * dp, px, fcol, fbuf);
    }

    /* Interactive Zoom "Preview in game" live HUD pill */
    if (show_zoom) {
        char zbuf[UI_LEGEND_BYTES];
        InputMenuLabels L;   /* the button that really cancels on the active controller (plat_event) */
        input_menu_labels(input_active_pad(NULL, 0), &L);
        /* TR: the player tries how far away the camera is, with the left and right keys; Esc or %s goes back to the
         * menu, e.g. "B" */
        ui_fmt(zbuf, sizeof zbuf, TRF(LEGEND, "Camera zoom: %d %%   |   Left/Right Adjust   |   Esc / %s Return to Menu"),
               g_layout_cfg.zoom, L.cancel);
        UiSlotBox z;
        char legend[UI_LEGEND_BYTES];
        ui_slot_box(&z, UI_BOX_ZOOM, &m, window, (float)l->ww);   /* the widest */
        float zpx = ui_legend_fit(legend, sizeof legend, zbuf, z.px, ui_dp_px(&m, ui_least_dp(11.0f)), z.text.w);
        ui_slot_box(&z, UI_BOX_ZOOM, &m, window, ui_text_width(legend, zpx));
        ui_round_rect(z.box, z.box.h * 0.5f, ui_col_alpha(UI_COL_PANEL, 0.92f));
        ui_round_rect_outline(z.box, z.box.h * 0.5f, 1.2f * dp, UI_COL_GOLD);
        ui_text_clipped_left(z.text, 0.0f, zpx, UI_COL_INK, legend);
    }

    /* Unified OSD toasts: stacked cleanly at top-center */
    float down = 0.0f;
    for (int i = 0; i < g_osd_count; i++) {
        const UiOsdToast *t = &g_osd_toasts[i];
        UiCol acol = t->kind == 1 ? UI_COL_EMERALD : (t->kind == 2 ? UI_COL_CRIMSON : UI_COL_GOLD);
        float lw = ui_text_width(t->label, px);
        float vw = t->value[0] ? ui_text_width(t->value, px) + 12.0f * dp : 0.0f;
        UiSlotBox b;
        ui_slot_box(&b, UI_BOX_TOAST, &m, window, lw + vw);
        float tpx = ui_slot_fit_px(UI_BOX_TOAST, &m, window, lw + vw, b.text.w);   /* a long one a little smaller */
        lw *= tpx / px;
        UiRect tr = b.box;
        tr.y += down;
        float ph = tr.h;
        ui_round_rect(tr, ph * 0.5f, ui_col_alpha(UI_COL_PANEL, 0.92f));
        ui_round_rect_outline(tr, ph * 0.5f, 1.0f * dp, UI_COL_BORDER_HI);
        ui_circle(tr.x + 12.0f * dp, tr.y + ph * 0.5f, 4.0f * dp, acol);
        int rtl = ui_text_rtl();   /* the name at the right then, the value left of it; the dot stays */
        ui_text(rtl ? b.text.x + b.text.w - lw : b.text.x, ui_baseline_center_y(tr, tpx), tpx, UI_COL_INK, t->label);
        if (t->value[0]) {
            UiRect vr = { b.text.x + lw + 8.0f * dp, tr.y, tr.w - (28.0f * dp + lw), ph };
            if (rtl) vr = (UiRect){ b.text.x - 2.0f * dp, tr.y, b.text.w - lw - 6.0f * dp, ph };
            ui_text_clipped_left(vr, 2.0f * dp, tpx, acol, t->value);
        }
        down += ph + 6.0f * dp;
        UiRect *a = &g_osd_toasts_box;   /* (all in the middle of the window: the widest one's sides) */
        if (!i) *a = tr;
        if (tr.w > a->w) a->x = tr.x, a->w = tr.w;
        a->h = tr.y + ph - a->y;
    }

    ui_end();
}

/* ------------------------------------------------------------------ Startup Shader Prewarm Card */
static UI_DRAW_NOINLINE void ui_draw_prewarm_card(SDL_Window *target, int ww, int wh, int done, int total) {
    UiMetrics m;
    ui_get_window_metrics(target, ww, wh, &m);
    float dp = m.scale;

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, ww, wh);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(UI_COL_BEZEL.r, UI_COL_BEZEL.g, UI_COL_BEZEL.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    if (!ui_begin(ww, wh)) return;
    UiRect window = { 0.0f, 0.0f, (float)ww, (float)wh };
    UiSlotBox title, line;
    ui_slot_box(&title, UI_BOX_CARD_TITLE, &m, window, 0.0f);
    ui_slot_box(&line, UI_BOX_CARD_LINE, &m, window, 0.0f);
    UiRect card = title.box;
    ui_round_rect(card, 12.0f * dp, UI_COL_PANEL);
    ui_round_rect_outline(card, 12.0f * dp, 1.2f * dp, UI_COL_BORDER_HI);

    int pct = total > 0 ? (done * 100) / total : 100;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    char cbuf[48], pbuf[16];
    ui_percent(pbuf, sizeof pbuf, pct);
    ui_fmt(cbuf, sizeof cbuf, "%d / %d  (%s)", done, total, pbuf);
    float cpx = ui_dp_px(&m, ui_text_dp(13.0f));
    ui_text_centered_y(title.text, 1, 0.0f, cpx, UI_COL_GOLD, cbuf);
    UiRect head = title.text;   /* what the count leaves: right of it in an Arabic menu */
    head.w -= ui_text_width(cbuf, cpx) + 10.0f * dp;
    if (ui_text_rtl()) head.x = title.text.x + title.text.w - head.w;
    /* TR: shaders (small programs for the graphics card) are prepared before the game starts */
    ui_slot_line(UI_BOX_CARD_TITLE, &m, window, head, UI_COL_INK, TR(CARD, "Warming Graphics Shaders"));

    UiRect track = { title.text.x, card.y + 52.0f * dp, title.text.w, 16.0f * dp };
    ui_round_rect(track, track.h * 0.5f, UI_COL_SURFACE_ALT);
    float frac = total > 0 ? uid_clampf((float)done / (float)total, 0.0f, 1.0f) : 1.0f;
    if (frac > 0.0f) {
        UiRect fill = { track.x, track.y, uid_maxf(track.h, track.w * frac), track.h };
        ui_round_rect(fill, track.h * 0.5f, UI_COL_GOLD);
    }

    ui_slot_line(UI_BOX_CARD_LINE, &m, window, line.text, UI_COL_INK_MUTED,
                 /* TR: this is done once, at the first start, so that play does not stutter */
                 TR(CARD, "First run compiles shaders once for stutter-free play"));

    ui_end();
}
