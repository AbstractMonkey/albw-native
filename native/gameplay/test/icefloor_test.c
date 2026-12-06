/* Standalone checks for func_001920E4 (ObjIceFloor spawn / refresh).
 * Runs under both -m32 and -m64 via native/gameplay/test/run_tests.sh. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "gameplay.h"
#include "lowmem.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

uint32_t data_00706E20;
uint32_t data_006930CC = 0x1Bu;
int32_t  data_00725E2C = 0;
uint32_t data_00725E30 = 0;
uint8_t  data_006F5D5C[32] = { 0x12, 0x34, 0x56, 0x78 };
uint32_t data_0070C8E0 = 0x55550001u;

uint32_t func_001920E4(const float *pos, int32_t is_nice, float size);

static int g_guard_calls;
static int g_spawn_calls;
static uint32_t g_last_mgr;
static uint32_t g_end_w;
static uint8_t g_last_params[0x2C4];
static uint32_t g_rtti_seen;

int32_t func_00100174(int32_t *guard) {
    g_guard_calls++;
    *guard |= 1;
    return 1;
}

int32_t func_0019B04C(uint32_t tag) {
    return (int32_t)(0x77000000u | tag);
}

/* Mock ActorCreateParams ctor: explicitly writes {1.0f, 1.0f, 1.0f} to +0x10..+0x18
 * so any Ghidra-style pre-ctor store bug is caught immediately. */
void *func_002DFF7C(void *params) {
    memset(params, 0, 0x2C4);
    FLD(params, 0x50, uint16_t) = 0xFFFFu;
    FLD(params, 0x52, uint16_t) = 0xFFFFu;
    FLD(params, 0x54, uint16_t) = 0xFFFFu;
    FLD(params, 0x56, uint16_t) = 0xFFFFu;
    FLD(params, 0x10, float) = 1.0f;
    FLD(params, 0x14, float) = 1.0f;
    FLD(params, 0x18, float) = 1.0f;
    return AT(params, 0x10);
}

uint32_t func_00581D60(uint32_t mgr_w) {
    return (mgr_w == 0x55550001u) ? 7u : 0xFFu;
}

uint32_t func_005841A8(uint32_t mgr_w, uint32_t tag, uint32_t it_w) {
    (void)mgr_w;
    (void)tag;
    while (it_w < g_end_w && FLD(gp_ptr(it_w), 0, uint32_t) == 0u)
        it_w += 4u;
    return it_w;
}

uint32_t func_004C43E0(uint32_t mgr_w, void *params) {
    g_spawn_calls++;
    g_last_mgr = mgr_w;
    memcpy(g_last_params, params, sizeof g_last_params);
    return 0xCAFE0000u + (uint32_t)g_spawn_calls;
}

static int mock_isderived_icefloor(uint32_t self, void *type) {
    (void)self;
    g_rtti_seen = FLD(type, 0, uint32_t);
    return g_rtti_seen == gp_u32(data_006F5D5C);
}

static int mock_isderived_other(uint32_t self, void *type) {
    (void)self;
    (void)type;
    return 0;
}

static char *make_actor(uint32_t vtable_w, float x, float y, float z,
                        uint8_t b424, uint8_t b425, uint8_t b429, int32_t timer) {
    char *a = lowalloc(0x440);
    FLD(a, 0x000, uint32_t) = vtable_w;
    FLD(a, 0x3D0, float) = x;
    FLD(a, 0x3D4, float) = y;
    FLD(a, 0x3D8, float) = z;
    FLD(a, 0x418, int32_t) = timer;
    FLD(a, 0x424, uint8_t) = b424;
    FLD(a, 0x425, uint8_t) = b425;
    FLD(a, 0x429, uint8_t) = b429;
    return a;
}

int main(void) {
    char *mgr = lowalloc(0x3DC00);
    data_00706E20 = gp_u32(mgr);

    uint32_t *list = (uint32_t *)(mgr + 0x3DBC0 - 0x100);
    /* Put the pointer list inside `mgr` safely below 0x3DBC0 */
    FLD(mgr, 0x3DBC0, uint32_t) = gp_u32(list);
    FLD(mgr, 0x3DBC8, uint32_t) = gp_u32(list);
    g_end_w = gp_u32(list);

    char *vt_ice = lowalloc(0x20);
    char *vt_other = lowalloc(0x20);
    FLD(vt_ice, 0, uint32_t) = gp_u32((const void *)(uintptr_t)mock_isderived_icefloor);
    FLD(vt_other, 0, uint32_t) = gp_u32((const void *)(uintptr_t)mock_isderived_other);

    /* 1. Empty list, Nice Ice Rod (size=2.0f, is_nice=1): scale must stay {2.0f, 1.0f, 2.0f}. */
    const float pos1[3] = { -1.0f, -0.5f, -6.0f };
    uint32_t ret = func_001920E4(pos1, 1, 2.0f);
    CHECK(ret == 0xCAFE0001u);
    CHECK(g_spawn_calls == 1);
    CHECK(g_last_mgr == gp_u32(mgr));
    CHECK(FLD(g_last_params, 0x00, uint32_t) == 0x7700001Bu);
    CHECK(FLD(g_last_params, 0x04, float) == -1.0f);
    CHECK(FLD(g_last_params, 0x08, float) == -0.5f);
    CHECK(FLD(g_last_params, 0x0C, float) == -6.0f);
    CHECK(FLD(g_last_params, 0x10, float) == 2.0f);
    CHECK(FLD(g_last_params, 0x14, float) == 1.0f);
    CHECK(FLD(g_last_params, 0x18, float) == 2.0f);
    CHECK(FLD(g_last_params, 0x20, uint32_t) == 0u);
    CHECK(FLD(g_last_params, 0x44, float) == 1.0f);
    CHECK(FLD(g_last_params, 0x50, uint16_t) == 7u);

    /* 2. Empty list, regular Ice Rod (size=2.0f, is_nice=0): +0x44 == 0.0f, XZ size still 2.0f. */
    const float pos2[3] = { 1.0f, -0.5f, -8.0f };
    ret = func_001920E4(pos2, 0, 2.0f);
    CHECK(ret == 0xCAFE0002u);
    CHECK(g_spawn_calls == 2);
    CHECK(FLD(g_last_params, 0x10, float) == 2.0f);
    CHECK(FLD(g_last_params, 0x14, float) == 1.0f);
    CHECK(FLD(g_last_params, 0x18, float) == 2.0f);
    CHECK(FLD(g_last_params, 0x44, float) == 0.0f);

    /* 3. Populate list with non-matching / melting / inactive / wrong-type actors plus one
     *    matching active ObjIceFloor (b429=1, b424=0, b425=0) at (-1.0, 0.0, -6.0). */
    char *wrong_type = make_actor(gp_u32(vt_other), -1.0f, 0.0f, -6.0f, 0, 0, 1, 10);
    char *other_pos  = make_actor(gp_u32(vt_ice),   -1.0f, 0.0f, -8.0f, 0, 0, 1, 20);
    char *inactive   = make_actor(gp_u32(vt_ice),   -1.0f, 0.0f, -6.0f, 0, 0, 0, 30);
    char *melting    = make_actor(gp_u32(vt_ice),   -1.0f, 0.0f, -6.0f, 0, 1, 1, 40);
    char *match_a    = make_actor(gp_u32(vt_ice),   -1.0f, 0.0f, -6.0f, 0, 0, 1, 42);
    list[0] = gp_u32(wrong_type);
    list[1] = 0u; /* NULL hole skipped by iterator */
    list[2] = gp_u32(other_pos);
    list[3] = gp_u32(inactive);
    list[4] = gp_u32(melting);
    list[5] = gp_u32(match_a);
    g_end_w = gp_u32(&list[6]);
    FLD(mgr, 0x3DBC8, uint32_t) = g_end_w;

    ret = func_001920E4(pos1, 1, 2.0f);
    CHECK(ret == 0x168u);
    CHECK(g_spawn_calls == 2);
    CHECK(g_guard_calls == 1);
    CHECK(data_00725E30 == gp_u32(data_006F5D5C));
    CHECK(g_rtti_seen == gp_u32(data_006F5D5C));
    CHECK(FLD(wrong_type, 0x418, int32_t) == 10);
    CHECK(FLD(other_pos, 0x418, int32_t) == 20);
    CHECK(FLD(inactive, 0x418, int32_t) == 30);
    CHECK(FLD(melting, 0x418, int32_t) == 40);
    CHECK(FLD(match_a, 0x418, int32_t) == 360);

    /* 4. Actor with b424=1 and b425=1 still refreshes; with only melting/inactive at pos2, spawns. */
    FLD(match_a, 0x424, uint8_t) = 1;
    FLD(match_a, 0x425, uint8_t) = 1;
    FLD(match_a, 0x418, int32_t) = 55;
    ret = func_001920E4(pos1, 0, 2.0f);
    CHECK(ret == 0x168u);
    CHECK(g_spawn_calls == 2);
    CHECK(g_guard_calls == 1); /* guard already initialized */
    CHECK(FLD(match_a, 0x418, int32_t) == 360);

    /* Remove match_a from matching (-1, -6), leave melting/inactive/wrong_type: spawns new one. */
    list[5] = 0u;
    ret = func_001920E4(pos1, 1, 2.0f);
    CHECK(ret == 0xCAFE0003u);
    CHECK(g_spawn_calls == 3);
    CHECK(FLD(g_last_params, 0x10, float) == 2.0f);
    CHECK(FLD(g_last_params, 0x14, float) == 1.0f);
    CHECK(FLD(g_last_params, 0x18, float) == 2.0f);
    CHECK(FLD(melting, 0x418, int32_t) == 40);

    printf("%s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
