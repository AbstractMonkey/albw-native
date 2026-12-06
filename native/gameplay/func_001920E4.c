/* USA 001920E4 <- EU 001920E4: spawn or refresh an Ice Rod floor platform (ObjIceFloor)
 *     uint32_t func_001920E4(const float *pos, int32_t is_nice, float size);
 *   If an active non-melting ObjIceFloor already sits at (pos[0], pos[2]) (this+0x3D0 / +0x3D8,
 *   b[0x429] != 0, and b[0x424] != 0 || b[0x425] == 0), reset its lifetime timer (+0x418) to
 *   360 (0x168) frames and return. Otherwise build ActorCreateParams (0x2C4 bytes via 002DFF7C)
 *   for actor tag data_006930CC ("ObjIceFloor") with pos, scale = {size, 1.0f, size}, room id,
 *   and is_nice flag (+0x44 = is_nice ? 1.0f : 0.0f), and spawn it via 004C43E0(actor_mgr, params).
 *
 * What was wrong in the Ghidra C: Ghidra spilled `fparam_0` (`size`, passed in s0) into the
 * stack slot `params+0x10` (`local_2f0`) BEFORE calling func_002DFF7C(&params), which sets the
 * default scale `params+0x10..+0x18` to {1.0f, 1.0f, 1.0f}. Ghidra then dropped the post-ctor
 * store of `s16` (`size`) to `sp+0x10` (`vstmia r0, {s16, s17}`) and copied the overwritten 1.0f
 * into `params+0x18`. Every spawned ObjIceFloor received size 1.0f instead of 2.0f (a 1.0 x 1.0
 * OBB inside a 2.0 x 2.0 visual model), leaving a 1.0-unit lava gap between adjacent tiles.
 *
 * Verified instruction-by-instruction against EU 001920E4-001922D4 (literal pool 001922B0..
 * 001922D0; post-ctor stores at 00192254..00192268: add r0, sp, #16; vstmia r0, {s16, s17};
 * vstr s16, [sp, #24]). */
#include "gameplay.h"
#pragma STDC FP_CONTRACT OFF

extern uint32_t data_00706E20;   /* actor manager */
extern uint32_t data_006930CC;   /* ObjIceFloor actor class tag */
extern int32_t  data_00725E2C;   /* lazy RTTI init guard */
extern uint32_t data_00725E30;   /* static RTTI type descriptor slot */
extern uint8_t  data_006F5D5C[]; /* ObjIceFloor RTTI descriptor */
extern uint32_t data_0070C8E0;   /* room/group manager */

int32_t  func_00100174(int32_t *guard);
int32_t  func_0019B04C(uint32_t tag);
void    *func_002DFF7C(void *params);
uint32_t func_004C43E0(uint32_t mgr_w, void *params);
uint32_t func_00581D60(uint32_t mgr_w);
uint32_t func_005841A8(uint32_t mgr_w, uint32_t tag, uint32_t it_w);

typedef int (*albw_isderived_fn)(uint32_t self, void *type);

uint32_t func_001920E4(const float *pos, int32_t is_nice, float size) {
    char *mgr = (char *)gp_ptr(data_00706E20);
    uint32_t tag = data_006930CC;
    uint32_t it_w = func_005841A8(data_00706E20, tag, FLD(mgr, 0x3DBC0, uint32_t));
    uint32_t end_w = FLD(mgr, 0x3DBC8, uint32_t);

    while (it_w != end_w) {
        uint32_t actor_w = FLD(gp_ptr(it_w), 0, uint32_t);
        if ((data_00725E2C & 1) == 0 && func_00100174(&data_00725E2C) != 0)
            data_00725E30 = gp_u32(data_006F5D5C);
        if (actor_w != 0) {
            uint32_t vt_w = FLD(gp_ptr(actor_w), 0, uint32_t);
            albw_isderived_fn is_derived = (albw_isderived_fn)gp_ptr(FLD(gp_ptr(vt_w), 0, uint32_t));
            if (is_derived(actor_w, &data_00725E30) == 0)
                actor_w = 0;
        }
        if (actor_w != 0) {
            char *a = (char *)gp_ptr(actor_w);
            if (VCMP_EQ(FLD(a, 0x3D0, float), pos[0]) &&
                VCMP_EQ(FLD(a, 0x3D8, float), pos[2]) &&
                FLD(a, 0x429, uint8_t) != 0 &&
                (FLD(a, 0x424, uint8_t) != 0 || FLD(a, 0x425, uint8_t) == 0)) {
                FLD(a, 0x418, int32_t) = 0x168;
                return 0x168u;
            }
        }
        it_w = func_005841A8(data_00706E20, data_006930CC, it_w + 4u);
    }

    _Alignas(8) uint8_t params[0x2C4];
    memset(params, 0, sizeof params);
    func_002DFF7C(params);
    FLD(params, 0x00, int32_t) = func_0019B04C(data_006930CC);
    FLD(params, 0x04, float) = pos[0];
    FLD(params, 0x08, float) = pos[1];
    FLD(params, 0x0C, float) = pos[2];
    FLD(params, 0x20, uint32_t) = 0;
    FLD(params, 0x10, float) = size;
    FLD(params, 0x14, float) = 1.0f;
    FLD(params, 0x18, float) = size;
    FLD(params, 0x50, uint16_t) = (uint16_t)func_00581D60(data_0070C8E0);
    FLD(params, 0x44, float) = is_nice != 0 ? 1.0f : 0.0f;
    return func_004C43E0(data_00706E20, params);
}
