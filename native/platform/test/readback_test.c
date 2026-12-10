/* Host unit test for the async PBO readback ring extracted from native/platform/platform.c
 * (ALBW_RB_BLOCK_BEGIN .. ALBW_RB_BLOCK_END).
 *
 * tools/run_host_tests.sh extracts rb_block.inc into a temporary include directory; compiles standalone on
 * 32-bit and 64-bit without linking SDL3 or a GL driver. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef ptrdiff_t GLintptr;
typedef ptrdiff_t GLsizeiptr;
typedef unsigned int GLenum;
typedef unsigned int GLbitfield;
typedef unsigned char GLboolean;

#define GL_RGBA 0x1908
#define GL_UNSIGNED_BYTE 0x1401
#define GL_WAIT_FAILED 0x911D
#define GLPCS

static int g_failures;
#define CHECK(c) do { \
    if (!(c)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
        g_failures++; \
    } \
} while (0)

#define MAX_PBOS 64
#define MAX_SYNCS 64
#define PBO_CAP 4096

typedef struct {
    int alive;
    size_t size;
    uint8_t data[PBO_CAP];
} MockPbo;

typedef struct {
    int alive;
    GLenum state;
} MockSync;

static struct {
    int have_procs;
    int map_fail;
    int unmap_fail;
    int force_wait_res;   /* 0 = inspect fence->state */
    GLuint next_pbo;
    GLuint bound_pbo;
    int gen_buf_calls;
    int del_buf_calls;
    int sync_calls;
    int wait_calls;
    int del_sync_calls;
    int map_calls;
    int read_pbo_calls;
    int read_sync_calls;
    uint8_t next_fill;
    MockPbo pbos[MAX_PBOS];
    MockSync syncs[MAX_SYNCS];
    int next_sync;
} g_gl;

static void mock_reset(void) {
    memset(&g_gl, 0, sizeof g_gl);
    g_gl.have_procs = 1;
    g_gl.next_pbo = 1;
}

static int gl_err_drain(void) { return 0; }   /* gl.h's error helper (no errors in this mock) */

static void glGenBuffers(GLsizei n, GLuint *buffers) {
    g_gl.gen_buf_calls++;
    for (GLsizei i = 0; i < n; i++) {
        GLuint id = g_gl.next_pbo++;
        CHECK(id < MAX_PBOS);
        g_gl.pbos[id].alive = 1;
        g_gl.pbos[id].size = 0;
        buffers[i] = id;
    }
}

static void glDeleteBuffers(GLsizei n, const GLuint *buffers) {
    for (GLsizei i = 0; i < n; i++) {
        if (!buffers[i]) continue;
        g_gl.del_buf_calls++;
        CHECK(buffers[i] < MAX_PBOS && g_gl.pbos[buffers[i]].alive);
        g_gl.pbos[buffers[i]].alive = 0;
        g_gl.pbos[buffers[i]].size = 0;
        if (g_gl.bound_pbo == buffers[i]) g_gl.bound_pbo = 0;
    }
}

static void glBindBuffer(GLenum target, GLuint buffer) {
    (void)target;
    if (buffer) CHECK(buffer < MAX_PBOS && g_gl.pbos[buffer].alive);
    g_gl.bound_pbo = buffer;
}

static void glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage) {
    (void)target; (void)usage;
    CHECK(g_gl.bound_pbo > 0 && g_gl.bound_pbo < MAX_PBOS && g_gl.pbos[g_gl.bound_pbo].alive);
    CHECK(size >= 0 && (size_t)size <= PBO_CAP);
    g_gl.pbos[g_gl.bound_pbo].size = (size_t)size;
    if (data) memcpy(g_gl.pbos[g_gl.bound_pbo].data, data, (size_t)size);
    else memset(g_gl.pbos[g_gl.bound_pbo].data, 0, (size_t)size);
}

static void glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum fmt, GLenum type, void *pixels) {
    (void)x; (void)y; (void)fmt; (void)type;
    size_t n = (size_t)w * (size_t)h * 4;
    if (g_gl.bound_pbo) {
        g_gl.read_pbo_calls++;
        MockPbo *p = &g_gl.pbos[g_gl.bound_pbo];
        size_t off = (size_t)(uintptr_t)pixels;
        CHECK(p->alive && off + n <= p->size);
        memset(p->data + off, g_gl.next_fill, n);
    } else {
        g_gl.read_sync_calls++;
        memset(pixels, g_gl.next_fill, n);
    }
}

static void *GLPCS mock_glFenceSync(GLenum condition, GLbitfield flags) {
    (void)condition; (void)flags;
    g_gl.sync_calls++;
    CHECK(g_gl.next_sync < MAX_SYNCS);
    MockSync *s = &g_gl.syncs[g_gl.next_sync++];
    s->alive = 1;
    s->state = 0x911B; /* GL_TIMEOUT_EXPIRED by default until GPU signals it */
    return s;
}

static GLenum GLPCS mock_glClientWaitSync(void *sync, GLbitfield flags, uint64_t timeout) {
    (void)flags; (void)timeout;
    g_gl.wait_calls++;
    MockSync *s = (MockSync *)sync;
    CHECK(s && s->alive);
    if (g_gl.force_wait_res) return (GLenum)g_gl.force_wait_res;
    return s->state;
}

static void GLPCS mock_glDeleteSync(void *sync) {
    MockSync *s = (MockSync *)sync;
    if (!s) return;
    CHECK(s->alive);
    s->alive = 0;
    g_gl.del_sync_calls++;
}

static void *GLPCS mock_glMapBufferRange(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access) {
    (void)target; (void)access;
    g_gl.map_calls++;
    CHECK(g_gl.bound_pbo > 0 && g_gl.bound_pbo < MAX_PBOS && g_gl.pbos[g_gl.bound_pbo].alive);
    MockPbo *p = &g_gl.pbos[g_gl.bound_pbo];
    CHECK(offset >= 0 && length >= 0 && (size_t)offset + (size_t)length <= p->size);
    if (g_gl.map_fail) return NULL;
    return p->data + offset;
}

static GLboolean GLPCS mock_glUnmapBuffer(GLenum target) {
    (void)target;
    CHECK(g_gl.bound_pbo > 0);
    return g_gl.unmap_fail ? 0 : 1;
}

static void *gl_resolve_opt(const char *name) {
    if (!g_gl.have_procs) return NULL;
    if (!strcmp(name, "glFenceSync")) return (void *)(uintptr_t)mock_glFenceSync;
    if (!strcmp(name, "glClientWaitSync")) return (void *)(uintptr_t)mock_glClientWaitSync;
    if (!strcmp(name, "glDeleteSync")) return (void *)(uintptr_t)mock_glDeleteSync;
    if (!strcmp(name, "glMapBufferRange")) return (void *)(uintptr_t)mock_glMapBufferRange;
    if (!strcmp(name, "glUnmapBuffer")) return (void *)(uintptr_t)mock_glUnmapBuffer;
    return NULL;
}

#include "rb_block.inc"

static void issue_sample(Readback *rb, uint32_t tag, uint8_t fill) {
    g_gl.next_fill = fill;
    int ok = rb_begin(rb, 16, tag);
    CHECK(ok == 1);
    rb_px(rb, 0, 0, 0, 2, 2);
    rb_end(rb);
    CHECK(g_gl.bound_pbo == 0);
}

static void test_ring_advance_and_supersede(void) {
    mock_reset();
    Readback *rb = &g_rb[RB_SEL];
    issue_sample(rb, 10, 0x11);
    issue_sample(rb, 11, 0x22);
    issue_sample(rb, 12, 0x33);
    /* ring full (3 in flight): skips instead of blocking */
    g_gl.next_fill = 0x44;
    CHECK(rb_begin(rb, 16, 13) == 0);

    uint32_t tag = 0;
    CHECK(rb_poll(rb, &tag) == NULL);

    /* all 3 finish: newest (12) is returned, 10 and 11 are dropped */
    g_gl.syncs[0].state = RB_ALREADY_SIGNALED;
    g_gl.syncs[1].state = RB_CONDITION_SATISFIED;
    g_gl.syncs[2].state = RB_CONDITION_SATISFIED;
    const uint8_t *px = rb_poll(rb, &tag);
    CHECK(px != NULL && tag == 12 && px[0] == 0x33 && px[15] == 0x33);
    CHECK(g_gl.del_sync_calls == 3);
    CHECK(g_gl.bound_pbo == 0);
    CHECK(rb->fail_streak == 0);
    rb_shutdown_all(1);
}

static void test_invalidate_all_clears_async_and_sync(void) {
    mock_reset();
    issue_sample(&g_rb[RB_SEL], 20, 0x55);
    g_gl.syncs[0].state = RB_ALREADY_SIGNALED;

    /* Put RB_ITEMS into sync mode with a fresh unread result */
    g_rb[RB_ITEMS].sync = 1;
    issue_sample(&g_rb[RB_ITEMS], 21, 0x66);
    CHECK(g_rb[RB_ITEMS].fresh == 1);

    /* Put RB_TITLE mid-issue to confirm rb_invalidate_all unbinds PBO */
    CHECK(rb_begin(&g_rb[RB_TITLE], 16, 22) == 1);
    CHECK(g_gl.bound_pbo != 0);

    rb_invalidate_all();
    CHECK(g_gl.bound_pbo == 0);
    CHECK(rb_poll(&g_rb[RB_SEL], NULL) == NULL);
    CHECK(rb_poll(&g_rb[RB_ITEMS], NULL) == NULL);
    CHECK(g_rb[RB_TITLE].issuing == 0);
    rb_shutdown_all(1);
}

static void test_stale_fence_retires_pbo_and_fallbacks(void) {
    mock_reset();
    Readback *rb = &g_rb[RB_TITLE];
    for (int attempt = 0; attempt < 3; attempt++) {
        int del0 = g_gl.del_buf_calls;
        issue_sample(rb, (uint32_t)(30 + attempt), (uint8_t)(0x70 + attempt));
        for (int p = 0; p < RB_STALE - 1; p++) {
            CHECK(rb_poll(rb, NULL) == NULL);
            CHECK(g_gl.del_buf_calls == del0);
        }
        /* RB_STALE-th poll retires the PBO slot; 3rd consecutive failure enables sync fallback */
        CHECK(rb_poll(rb, NULL) == NULL);
        if (attempt < 2) {
            CHECK(rb->sync == 0);
            CHECK(rb->fail_streak == attempt + 1);
            CHECK(g_gl.del_buf_calls == del0 + 1);
        } else {
            CHECK(rb->sync == 1);
            CHECK(rb->fail_streak == 0);
        }
    }
    /* Next sample uses synchronous fallback and returns immediately */
    int sync0 = g_gl.read_sync_calls;
    issue_sample(rb, 33, 0x79);
    uint32_t tag = 0;
    const uint8_t *px = rb_poll(rb, &tag);
    CHECK(px != NULL && tag == 33 && px[0] == 0x79);
    CHECK(g_gl.read_sync_calls == sync0 + 1);
    rb_shutdown_all(1);
}

static void test_wait_and_map_failures_fallback_and_reset(void) {
    mock_reset();
    Readback *rb = &g_rb[RB_SKIP];

    /* Two map failures retire PBOs and raise fail_streak to 2, then a good poll resets it to 0 */
    g_gl.map_fail = 1;
    for (int i = 0; i < 2; i++) {
        issue_sample(rb, (uint32_t)(40 + i), 0x80);
        g_gl.syncs[g_gl.next_sync - 1].state = RB_ALREADY_SIGNALED;
        CHECK(rb_poll(rb, NULL) == NULL);
        CHECK(rb->sync == 0 && rb->fail_streak == i + 1);
    }
    g_gl.map_fail = 0;
    issue_sample(rb, 42, 0x82);
    g_gl.syncs[g_gl.next_sync - 1].state = RB_ALREADY_SIGNALED;
    const uint8_t *px = rb_poll(rb, NULL);
    CHECK(px != NULL && px[0] == 0x82 && rb->fail_streak == 0);

    /* Three unmap failures transition the ring to sync */
    g_gl.unmap_fail = 1;
    for (int i = 0; i < 3; i++) {
        issue_sample(rb, (uint32_t)(50 + i), 0x85);
        g_gl.syncs[g_gl.next_sync - 1].state = RB_ALREADY_SIGNALED;
        CHECK(rb_poll(rb, NULL) == NULL);
    }
    CHECK(rb->sync == 1);

    /* GL_WAIT_FAILED 3 times on another ring retires PBOs and triggers sync fallback */
    Readback *sel = &g_rb[RB_SEL];
    g_gl.unmap_fail = 0;
    g_gl.force_wait_res = GL_WAIT_FAILED;
    for (int i = 0; i < 3; i++) {
        int del0 = g_gl.del_buf_calls;
        issue_sample(sel, (uint32_t)(60 + i), 0x90);
        CHECK(rb_poll(sel, NULL) == NULL);
        CHECK(g_gl.del_buf_calls >= del0 + 1);
    }
    CHECK(sel->sync == 1);
    rb_shutdown_all(1);
}

int main(void) {
    unsetenv("ALBW_NO_ASYNC_READBACK");
    test_ring_advance_and_supersede();
    test_invalidate_all_clears_async_and_sync();
    test_stale_fence_retires_pbo_and_fallbacks();
    test_wait_and_map_failures_fallback_and_reset();
    if (g_failures) {
        fprintf(stderr, "readback_test (%zu-bit): %d FAILED\n", sizeof(void *) * 8, g_failures);
        return 1;
    }
    printf("readback_test (%zu-bit): ALL PASSED\n", sizeof(void *) * 8);
    return 0;
}
