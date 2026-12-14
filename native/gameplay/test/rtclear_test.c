/* Checks for native/game/func_002FF4C0.c (render texture clear, virtual +0x10). The GPU pass
 * (cpu = 0) fills the buffers in VRAM; the CPU pass (cpu = 1) clears the buffers outside VRAM in
 * memory, and the port must apply that clear to the GL surface too (gfx_cpu_fill): the renderer
 * keeps render-target contents in GL, and without it Yuga Ganon's painting (256x256 texture, depth
 * in the main heap) kept a stale depth buffer and drew nothing. Expected behaviour from the EU
 * 002FF49C disassembly. */
#include <stdio.h>
#include <string.h>
#include "gameplay.h"
#include "lowmem.h"

uint32_t func_002FF4C0(uint32_t rt, int32_t cpu);
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* game helpers the function calls */
void *func_0010E3C4(void *dst, const void *src, uint32_t n) { memcpy(dst, src, n); return dst; }
void *func_001164C4(void *dst, uint32_t n, int32_t c) { memset(dst, c & 0xFF, n); return (char *)dst + n; }
void *func_001164F4(void *dst, uint32_t n) { memset(dst, 0, n); return (char *)dst + n; }
/* MemoryFill helper: it reads the clear values from the colour buffer object during the call
 * (+0x10 = rt +0x4C colour, +0x34 = rt +0x70 depth), so they are captured here, not afterwards */
static int nfill, fill_mode; static uint32_t *fill_obj;
static uint32_t fill_clear[4]; static float fill_depth;
void func_003CB5F0(uint32_t *obj, uint32_t mode, int32_t flush) {
    nfill++; fill_mode = (int)mode; fill_obj = obj;
    memcpy(fill_clear, (char *)obj + 0x10, sizeof fill_clear);
    memcpy(&fill_depth, (char *)obj + 0x34, sizeof fill_depth);
}
/* the renderer hook (sdk/gfx.c) */
static struct { uint32_t start, size, value; int bits; } gl[4];
static int ngl;
void gfx_cpu_fill(uint32_t start, uint32_t size, uint32_t value, int bits) {
    if (ngl < 4) { gl[ngl].start = start; gl[ngl].size = size; gl[ngl].value = value; gl[ngl].bits = bits; }
    ngl++;
}

#define W 256
#define H 256
static char *rt, *color, *depth;
static void reset(uint32_t flags) {
    memset(rt, 0, 0x18C);
    FLD(rt, 0x188, uint32_t) = flags;
    FLD(rt, 0x3C, uint32_t) = gp_u32(color);
    FLD(rt, 0x84, uint32_t) = W * H * 4;
    FLD(rt, 0x60, uint32_t) = gp_u32(depth);
    FLD(rt, 0x68, uint32_t) = W;
    FLD(rt, 0x6C, uint32_t) = H;
    for (int i = 0; i < 4; i++) FLD(rt, 0x88 + 4 * i, uint32_t) = 0x11111111u * (uint32_t)(i + 1);   /* clear colour */
    memset(color, 0x5A, W * H * 4);
    memset(depth, 0x33, W * H * 2);
    nfill = 0; ngl = 0; fill_mode = -1; fill_obj = NULL;
    memset(fill_clear, 0, sizeof fill_clear); fill_depth = 0.0f;
}
static int all(const char *p, size_t n, unsigned char v) {
    for (size_t i = 0; i < n; i++) if ((unsigned char)p[i] != v) return 0;
    return 1;
}

int main(void) {
    rt = lowalloc(0x200); color = lowalloc(W * H * 4); depth = lowalloc(W * H * 2);
    uint32_t a = gp_u32(rt);
    const uint32_t CV = 0x10000000u, DV = 0x08000000u, OFF = 0x20000000u;

    /* switched off: nothing at all, the clear colour is not copied */
    reset(OFF | CV);
    func_002FF4C0(a, 0); func_002FF4C0(a, 1);
    CHECK(nfill == 0 && ngl == 0 && FLD(rt, 0x4C, uint32_t) == 0);

    /* GPU pass: MemoryFill of what is in VRAM; the clear colour is copied first */
    reset(CV | DV); func_002FF4C0(a, 0);
    CHECK(nfill == 1 && fill_mode == 3 && fill_obj == (uint32_t *)(rt + 0x3C) && ngl == 0);
    CHECK(FLD(rt, 0x4C, uint32_t) == 0x11111111u && FLD(rt, 0x58, uint32_t) == 0x44444444u);
    CHECK(fill_clear[0] == 0x11111111u && fill_clear[3] == 0x44444444u);   /* copied BEFORE the fill */
    reset(CV); func_002FF4C0(a, 0);   /* Yuga Ganon's texture: colour only */
    CHECK(nfill == 1 && fill_mode == 1 && ngl == 0 && all(depth, W * H * 2, 0x33));
    CHECK(fill_clear[0] == 0x11111111u && fill_clear[3] == 0x44444444u);
    reset(DV); func_002FF4C0(a, 0);
    CHECK(nfill == 1 && fill_mode == 2 && FLD(rt, 0x70, float) == 1.0f && ngl == 0);
    CHECK(fill_depth == 1.0f && fill_clear[0] == 0x11111111u);   /* depth 1.0 set BEFORE the fill */
    reset(0); func_002FF4C0(a, 0);
    CHECK(nfill == 0 && ngl == 0);

    /* CPU pass, Yuga Ganon's texture (colour in VRAM, depth in the heap): the depth memory is set to
     * far (0xFF bytes) AND the GL depth surface at that address gets the same clear */
    reset(CV);
    CHECK(func_002FF4C0(a, 1) == gp_u32(depth) + W * H * 2);   /* the ARM tail-calls memset: its end pointer */
    CHECK(nfill == 0 && all(depth, W * H * 2, 0xFF) && all(color, W * H * 4, 0x5A));
    CHECK(ngl == 1);
    CHECK(gl[0].start == gp_u32(depth) && gl[0].size == W * H * 2 && gl[0].value == 0xFFFFFFFFu && gl[0].bits == 32);

    /* CPU pass, both outside VRAM: depth first, then colour (zero) */
    reset(0);
    CHECK(func_002FF4C0(a, 1) == gp_u32(color) + W * H * 4);   /* memclr's end pointer */
    CHECK(all(depth, W * H * 2, 0xFF) && all(color, W * H * 4, 0));
    CHECK(ngl == 2);
    CHECK(gl[0].start == gp_u32(depth) && gl[0].value == 0xFFFFFFFFu);
    CHECK(gl[1].start == gp_u32(color) && gl[1].size == W * H * 4 && gl[1].value == 0 && gl[1].bits == 32);

    /* CPU pass, colour outside VRAM only */
    reset(DV); func_002FF4C0(a, 1);
    CHECK(all(depth, W * H * 2, 0x33) && all(color, W * H * 4, 0) && ngl == 1 && gl[0].start == gp_u32(color));

    /* CPU pass, both in VRAM (Link's painting, the shared depth buffer): nothing */
    reset(CV | DV); func_002FF4C0(a, 1);
    CHECK(nfill == 0 && ngl == 0 && all(depth, W * H * 2, 0x33) && all(color, W * H * 4, 0x5A));

    printf("rtclear_test: %s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
