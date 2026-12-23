// The menu's fragment shader (ui_draw.c UI_FS) run as C++, for menu_atlas_test.c: ui_fs.inc is its text without the
// #version line (tools/run_host_tests.sh). Only what that text uses of GLSL is here; double for float.
typedef double vec2 __attribute__((ext_vector_type(2)));
typedef double vec3 __attribute__((ext_vector_type(3)));
typedef double vec4 __attribute__((ext_vector_type(4)));

extern "C" void test_texture(int unit, double u, double v, double rgba[4]);   // the texel, from the test's mock GL

namespace {
typedef int sampler2D;   // the unit
vec2 g_fwidth;

vec2 make2(double a) { return vec2{a, a}; }
vec2 make2(double a, double b) { return vec2{a, b}; }
vec3 make3(double a, double b, double c) { return vec3{a, b, c}; }
vec4 make4(vec3 v, double a) { return vec4{v.x, v.y, v.z, a}; }
double min(double a, double b) { return a < b ? a : b; }
double max(double a, double b) { return a > b ? a : b; }
vec2 max(vec2 a, vec2 b) { return make2(max(a.x, b.x), max(a.y, b.y)); }
vec2 max(vec2 a, double b) { return max(a, make2(b)); }
vec2 abs(vec2 a) { return max(a, -a); }
double abs(double a) { return a < 0 ? -a : a; }
double dot(vec2 a, vec2 b) { return a.x * b.x + a.y * b.y; }
double length(vec2 a) { return __builtin_sqrt(dot(a, a)); }
double floor(double a) { return __builtin_floor(a); }
double step(double edge, double a) { return a < edge ? 0 : 1; }
double clamp(double a, double lo, double hi) { return min(max(a, lo), hi); }
double smoothstep(double e0, double e1, double a) { double t = clamp((a - e0) / (e1 - e0), 0, 1); return t * t * (3 - 2 * t); }
double mix(double a, double b, double t) { return a * (1 - t) + b * t; }
vec3 mix(vec3 a, vec3 b, double t) { return a * (1 - t) + b * t; }
vec2 fwidth(vec2) { return g_fwidth; }
vec4 texture(sampler2D unit, vec2 uv) {
    double t[4];
    test_texture(unit, uv.x, uv.y, t);
    return vec4{t[0], t[1], t[2], t[3]};
}

#define in
#define out
#define uniform
#define float double
#define vec2(...) make2(__VA_ARGS__)
#define vec3(...) make3(__VA_ARGS__)
#define vec4(...) make4(__VA_ARGS__)
#define main shader_main
#include "ui_fs.inc"
#undef in
#undef out
#undef uniform
#undef float
#undef vec2
#undef vec3
#undef vec4
#undef main
}  // namespace

// vtx: a vertex of ui_draw.c (UiVtx: x y u v rgba hx hy rad mode); fw: how far u and v go in a pixel; unit, range: the
// uniforms of Inter, the Chinese and the Arabic atlas
extern "C" void test_shade(const float vtx[12], const double fw[2], const int unit[3], const double range[3][2], double rgba[4]) {
    v_uv = vec2{vtx[2], vtx[3]};
    v_col = vec4{vtx[4], vtx[5], vtx[6], vtx[7]};
    v_prm = vec4{vtx[8], vtx[9], vtx[10], vtx[11]};
    g_fwidth = vec2{fw[0], fw[1]};
    u_font = unit[0], u_font_zh = unit[1], u_font_ar = unit[2];
    u_unit_range = vec2{range[0][0], range[0][1]};
    u_unit_range_zh = vec2{range[1][0], range[1][1]};
    u_unit_range_ar = vec2{range[2][0], range[2][1]};
    shader_main();
    rgba[0] = o.x, rgba[1] = o.y, rgba[2] = o.z, rgba[3] = o.w;
}
