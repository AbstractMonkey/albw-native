/* USA 001D9E98 <- EU 001D9E98: ObjShockWave constructor (the hammer's ground shockwave, spawned by
 * 001D9CA8 from the hammer state 00346E10 on impact). It picks the effect variant (0..5 by hammer
 * level and by what was hit) into this+0x4E4, builds an effect request on the stack (003529A0(sp,
 * .., this+0x320)), puts the variant into the request (sp+0x18), creates the effect
 * (002C41BC(this+0x320, sp, 0)) and then clears this+0x4E4 (-1: consumed).
 * BOOT_LOG 206 (user: "when using the hammer is there a shockwave" - the 3DS shows a yellow burst and
 * a spreading ring, the port nothing; the actor was created, its update ran for 26 frames, no effect).
 * Ghidra dropped the store of the variant into the request (warning "objStack_58 should be
 * unmapped"), so the effect was requested without it. This is the Ghidra text with that store
 * restored (objStack_58 = sp: Stack_58 = entry sp - 9 regs - d8 - 0x2C). Confidence: high. */
#include "ghidra_types.h"

extern int func_0014D9B4(undefined4 *param_1,float fparam_0);
extern int func_0014EB8C(int param_1,undefined4 param_2,undefined2 *param_3,uint *param_4,undefined2 param_5, undefined4 param_6,undefined2 param_7);
extern int func_00150E40(undefined4 *param_1,uint *param_2);
extern int func_002C41BC(int *param_1,undefined4 *param_2,int param_3);
extern int func_003529A0(undefined4 *param_1,undefined4 param_2,undefined4 param_3);
extern int func_004356B4(int *param_1);
extern int func_004EE484(undefined4 *param_1);
extern int func_00521028(int param_1);
extern int func_0052FBA0(int param_1,uint param_2);
extern int func_0054D884(int param_1,uint param_2);
extern int func_0054D964(int param_1,uint param_2);
extern float func_0054DE3C(int param_1,uint param_2,int param_3);
extern int func_00588BE4(int param_1);
extern int DAT_001da198;
extern uint DAT_001da19c;
extern int DAT_001da1a0;
extern float DAT_001da1a4;
extern float DAT_001da1a8;
extern int DAT_001da1ac;
extern int DAT_001da1b0;
extern int *DAT_001da1b4;
extern int *DAT_001da1b8;
extern int *DAT_001da1bc;
extern int *DAT_001da1c0;

// USA 001D9E98 <- EU 001D9E98 (Ghidra, non-matching)
// GLOBAL DAT_001da198 int
// GLOBAL DAT_001da19c uint
// GLOBAL DAT_001da1a0 int
// GLOBAL DAT_001da1a4 float
// GLOBAL DAT_001da1a8 float
// GLOBAL DAT_001da1ac int
// GLOBAL DAT_001da1b0 int
// GLOBAL DAT_001da1b4 int *
// GLOBAL DAT_001da1b8 int *
// GLOBAL DAT_001da1bc int *
// GLOBAL DAT_001da1c0 int *

/* WARNING: Variable defined which should be unmapped: objStack_58 */

/* ObjShockWave constructor: self_4dc = self + 0x4DC:
 * +0x054 (-0x122*4) s16 area_idx, +0x2CC (-0x84*4) actor_id, +0x2D0 (-0x83*4) profile, +0x2E0 (-0x7F*4) flags,
 * +0x320 (-0x6F*4) effect owner, +0x3D0 pos, +0x40C (-0x34*4) timer{cur,dur,inv}, +0x434 center, +0x440 half_extent_y,
 * +0x444 (-0x26*4) ColliderShape*, +0x448 Collider, +0x4AC..+0x4D8 Mtx34, +0x4E4 (+2*4) effect_variant, +0x4E8 (+3*4) is_upgraded */
int func_001D9E98(undefined4 *mem,uint *create_arg)

{
  bool is_upgraded;
  uint uVar2;
  undefined2 uVar3;
  int *piVar4;
  int iVar5;
  undefined4 *self_4dc;
  int iVar7;
  undefined4 uVar8;
  undefined4 uVar9;
  undefined4 *self;
  uint in_fpscr;
  uint uVar11;
  float half_extent_y;
  float fVar13;
  float one_f;
  _Alignas(8) unsigned char albw_frame[0x60];
  #define objStack_58 ((uint *)(albw_frame + 0x8))
  #define actor_id_buf ((uint *)(albw_frame + 0x2c))
  piVar4 = func_00150E40(mem,create_arg);
  iVar7 = DAT_001da1a0;
  uVar2 = DAT_001da19c;
  iVar5 = DAT_001da198;
  *piVar4 = DAT_001da198;
  piVar4[200] = iVar5 + 0x5c;
  piVar4[0x104] = uVar2;
  piVar4[0x105] = iVar7;
  piVar4[0x103] = 0;
  iVar5 = DAT_001da1ac;
  fVar13 = DAT_001da1a8;
  one_f = DAT_001da1a4;
  piVar4[0x106] = (int)ALBW_AS_U32(DAT_001da1a4);
  iVar7 = DAT_001da1b0;
  piVar4[0x107] = iVar5;
  piVar4[0x108] = (int)ALBW_AS_U32(fVar13);
  piVar4[0x109] = iVar7;
  piVar4[0x10d] = piVar4[0xf4];
  piVar4[0x10e] = piVar4[0xf5];
  piVar4[0x10f] = piVar4[0xf6];
  half_extent_y = func_0054DE3C(piVar4,0,1);
  piVar4[0x110] = (int)ALBW_AS_U32(half_extent_y);
  iVar5 = func_004EE484(piVar4 + 0x112);
  self_4dc = func_0014D9B4((undefined4 *)(iVar5 + 0x94),fVar13);
  self_4dc[2] = 0;
  *(undefined1 *)(self_4dc + 3) = 0;
  uVar11 = in_fpscr & 0xfffffff | (uint)(ALBW_AS_F32(create_arg[0x11]) == fVar13) << 0x1e;
  self = self_4dc + -0x137;
  is_upgraded = !SUB41(uVar11 >> 0x1e,0);
  *(bool *)(self_4dc + 3) = is_upgraded;
  iVar5 = func_0054D964((int)self,(uint)is_upgraded);
  self_4dc[-0x26] = iVar5;
  iVar5 = func_0054D884(self_4dc[-0x83] + 0x18,(uint)(*(char *)(self_4dc + 3) != '\0'));
  uVar8 = *(undefined4 *)(iVar5 + 4);
  uVar9 = *(undefined4 *)(iVar5 + 8);
  self_4dc[-0x2b] = *(undefined4 *)(iVar5 + 0xc);
  self_4dc[-0x2d] = uVar8;
  self_4dc[-0x2c] = uVar9;
  self_4dc[-0x29] = ALBW_AS_U32(ALBW_AS_F32(self_4dc[-0x29]) + ALBW_AS_F32(self_4dc[-0x27]));
  iVar5 = self_4dc[-0x26];
  *(undefined4 *)(iVar5 + 4) = self_4dc[-0x2a];
  *(undefined4 *)(iVar5 + 8) = self_4dc[-0x29];
  *(undefined4 *)(iVar5 + 0xc) = self_4dc[-0x28];
  func_004356B4((int *)self_4dc[-0x26]);
  self_4dc[-0xc] = ALBW_AS_U32(one_f);
  self_4dc[-0xb] = ALBW_AS_U32(fVar13);
  self_4dc[-10] = ALBW_AS_U32(fVar13);
  self_4dc[-8] = ALBW_AS_U32(fVar13);
  self_4dc[-7] = ALBW_AS_U32(one_f);
  self_4dc[-6] = ALBW_AS_U32(fVar13);
  self_4dc[-4] = ALBW_AS_U32(fVar13);
  self_4dc[-3] = ALBW_AS_U32(fVar13);
  self_4dc[-2] = ALBW_AS_U32(one_f);
  self_4dc[-9] = self_4dc[-0x2a];
  self_4dc[-5] = self_4dc[-0x29];
  self_4dc[-1] = self_4dc[-0x28];
  actor_id_buf[0] = self_4dc[-0x84];
  objStack_58[0] = (uint)*(short *)(self_4dc + -0x122);
  objStack_58[1] = 0;
  objStack_58[2] = uVar2;
  (*(undefined2 *)((char *)&objStack_58[2] + 0)) = (undefined2)uVar2;
  uVar3 = (undefined2)objStack_58[2];
  objStack_58[2] = uVar2;
  func_0014EB8C((int)(self_4dc + -0x25),self_4dc[-0x26],(undefined2 *)self_4dc[-0x4f],actor_id_buf,
                *(short *)(self_4dc + -0x122),0,uVar3);
  iVar5 = 0x1a;
  if (create_arg[0x13] == 0) {
    uVar8 = 0;
    if (*(char *)(self_4dc + 3) != '\0') {
      uVar8 = 4;
    }
  }
  else {
    iVar7 = func_0052FBA0(*DAT_001da1b4 + 0x3dbbc,create_arg[0x13]);
    if (iVar7 == 0) goto LAB_001da0f0;
    iVar7 = func_00588BE4(iVar7);
    if (iVar7 == *DAT_001da1b8) {
      if (*(char *)(self_4dc + 3) == '\0') {
        uVar8 = 1;
      }
      else {
        uVar8 = 5;
      }
    }
    else if (iVar7 == *DAT_001da1bc) {
      uVar8 = 2;
      iVar5 = 10;
    }
    else {
      if (iVar7 != *DAT_001da1c0) goto LAB_001da0f0;
      uVar8 = 3;
    }
  }
  self_4dc[2] = uVar8;
LAB_001da0f0:
  piVar4 = (int *)func_00521028((int)self);
  (**(code **)(*piVar4 + 8))(piVar4);
  func_003529A0(objStack_58,piVar4[1],self_4dc + -0x6f);
  objStack_58[6] = self_4dc[2];   /* lost store restored: EU 001DA11C `ldr r0, [r4, #0x4e4]; str r0, [sp, #0x18]` */
  func_002C41BC(self_4dc + -0x6f,objStack_58,0);
  self_4dc[2] = 0xffffffff;
  self_4dc[-0x33] = iVar5;
  if (iVar5 == 0) {
    self_4dc[-0x32] = ALBW_AS_U32(fVar13);
  }
  else {
    fVar13 = (float)VectorUnsignedToFloat(iVar5,(byte)(uVar11 >> 0x15) & 3);
    self_4dc[-0x32] = ALBW_AS_U32(one_f / fVar13);
  }
  self_4dc[-0x34] = 0;
  self_4dc[-0x7f] = self_4dc[-0x7f] | 2;
  return (int)self;
}

