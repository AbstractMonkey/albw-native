/* USA 0018F62C <- EU 0018F62C: Link's hit-reaction filter for an incoming attack / contact
 * (param_2 = the hit record: +0x10 position, +0x20 kind, +0x28 attacker id).
 *
 * BOOT_LOG 201 (user, slot 1: crash using the hookshot, SIGSEGV at 0 in 0068B200 <- 00589A8C <-
 * 004A8030 <- here). Branch taken while Link is hanging on the hookshot (this+0x4A0 set): it checks
 * that nothing is in the way between Link and the hit point with a collision segment query,
 * 004A8030(*data_00709D28, &query, 3). The ARM (EU 0018F9D8..0018FA5C) fills a 0x30-byte query on
 * the stack:
 *   +0x00 0                      +0x04 this + 0x41C          +0x08 0
 *   +0x0C *(this + 0x2CC)        +0x10 0xFFFF | (type & 0xFFFF0000)   (literal 0018FAC4 = 0xFFFF
 *                                      orr'd with the upper half of r1, the attacker's type id)
 *   +0x14 0x7F                   +0x18 0
 *   +0x1C this + 0x4D8 (p1)      +0x20 hit + 0x10 (p0)       +0x24 0.0f (literal 0018FAC8)
 *   +0x28 byte 0                 +0x29 byte 1
 * Ghidra kept only the first word ("objStack_50[0] = 0"); the rest of the query was whatever the
 * native stack held (zeroed by -ftrivial-auto-var-init), so 00589A8C took a null p0 and the AABB
 * extend 0068B200 read address 0.
 * The rest is the Ghidra text unchanged; only this branch was compared with the ARM
 * (incl. its return values: 0 when 4A8030 reports a hit, 1 otherwise). Confidence: high. */
#include "ghidra_types.h"

extern int func_00100174(int *param_1);
extern int func_001634F8(int param_1);
extern int func_0018DFE4(int *param_1,undefined4 *param_2,undefined1 param_3);
extern int func_001E85D0(int param_1);
extern int func_0035227C(int param_1,undefined4 param_2);
extern int func_004A8030(int param_1,int *param_2,uint param_3);
extern int func_0052FBA0(int param_1,uint param_2);
extern int func_005568E8(int param_1);
extern int func_005569D4();
extern int func_00556EAC(int param_1,int param_2);
extern int func_00588BE4(int param_1);
extern int func_00659688(undefined4 *param_1,undefined1 param_2);
extern int *DAT_0018fa84;
extern int *DAT_0018fa88;
extern int *DAT_0018fa8c;
extern int *DAT_0018fa90;
extern int *DAT_0018fa94;
extern int *DAT_0018fa98;
extern int *DAT_0018fa9c;
extern uint *DAT_0018faa0;
extern undefined4 *DAT_0018faa4;
extern undefined4 DAT_0018faa8;
extern int *DAT_0018faac;
extern int *DAT_0018fab0;
extern uint *DAT_0018fab4;
extern undefined4 *DAT_0018fab8;
extern undefined4 DAT_0018fabc;
extern int *DAT_0018fac0;
extern undefined4 DAT_0018fac4;
extern undefined4 DAT_0018fac8;
extern int *DAT_0018facc;

// USA 0018F62C <- EU 0018F62C (Ghidra, non-matching)
// GLOBAL DAT_0018fa84 int *
// GLOBAL DAT_0018fa88 int *
// GLOBAL DAT_0018fa8c int *
// GLOBAL DAT_0018fa90 int *
// GLOBAL DAT_0018fa94 int *
// GLOBAL DAT_0018fa98 int *
// GLOBAL DAT_0018fa9c int *
// GLOBAL DAT_0018faa0 uint *
// GLOBAL DAT_0018faa4 undefined4 *
// GLOBAL DAT_0018faa8 undefined4
// GLOBAL DAT_0018faac int *
// GLOBAL DAT_0018fab0 int *
// GLOBAL DAT_0018fab4 uint *
// GLOBAL DAT_0018fab8 undefined4 *
// GLOBAL DAT_0018fabc undefined4
// GLOBAL DAT_0018fac0 int *
// GLOBAL DAT_0018fac4 undefined4
// GLOBAL DAT_0018fac8 undefined4
// GLOBAL DAT_0018facc int *

/* WARNING: Variable defined which should be unmapped: objStack_50 */

/* Link hit-reaction filter:
 * self: +0x2CC actor_id, +0x324 (+0xC9*4) EffectSlot, +0x49C (+0x127*4) StateMgr{frame,+0x4A0 cur,+0x4A1 prev}
 * hit_rec: +0x10 pos, +0x20 kind, +0x24 flags, +0x28 attacker_handle, +0x34 sub-record
 * Callees: 0052FBA0 ActorMgr::lookupByHandle, 00588BE4 getActorId, 004A8030 collision query, 00659688 changeState */
undefined2 func_0018F62C(int *self,int hit_rec)

{
  int *actor_mgr_ptr;
  int *piVar2;
  int *piVar3;
  int *piVar4;
  uint uVar5;
  undefined4 *attacker;
  uint uVar7;
  int iVar8;
  int iVar9;
  int *state_mgr;
  bool bVar11;
  _Alignas(8) unsigned char albw_frame[0x50];
  #define objStack_50 ((uint *)(albw_frame + 0x0))
  piVar4 = DAT_0018fa90;
  piVar3 = DAT_0018fa8c;
  piVar2 = DAT_0018fa88;
  actor_mgr_ptr = DAT_0018fa84;
  state_mgr = self + 0x127;
  if ((char)self[0x128] != '\0') {
    if (((*(char *)((int)self + 0x4a1) != '\0') || (1 < self[0x127])) ||
       (iVar8 = func_0052FBA0(*DAT_0018fa84 + 0x3dbbc,*(uint *)(hit_rec + 0x28)), iVar8 == 0)) {
      return 0;
    }
    iVar9 = func_00588BE4(iVar8);
    iVar8 = *piVar2;
    bVar11 = iVar9 != iVar8;
    if (bVar11) {
      iVar8 = *piVar3;
    }
    if (bVar11 && iVar9 != iVar8) {
      return 1;
    }
    {
      _Alignas(8) uint q[12] = {0};
      q[1] = (uint)((int)self + 0x41c);
      q[3] = *(uint *)((int)self + 0x2cc);
      q[4] = 0xffffU | ((uint)iVar9 & 0xffff0000U);
      q[5] = 0x7f;
      q[7] = (uint)((int)self + 0x4d8);
      q[8] = (uint)(hit_rec + 0x10);
      q[9] = 0;                                  /* 0.0f */
      ((unsigned char *)q)[0x28] = 0;
      ((unsigned char *)q)[0x29] = 1;
      iVar8 = func_004A8030(*DAT_0018facc,(int *)q,3);
    }
    if (iVar8 == 0) {
      return 1;
    }
    return 0;
  }
  if ((1 << (*(ushort *)(hit_rec + 0x20) & 0x1f) & 0xd80U) != 0) {
    return 1;
  }
  uVar5 = func_005568E8(*DAT_0018fa90);
  if (*(uint *)(hit_rec + 0x28) != uVar5) {
    attacker = (undefined4 *)func_0052FBA0(*actor_mgr_ptr + 0x3dbbc,*(uint *)(hit_rec + 0x28));
    if (attacker != (undefined4 *)0x0) {
      iVar8 = func_00588BE4((int)attacker);
      if (iVar8 == *DAT_0018fa94) {
        if ((*(int *)(hit_rec + 0x34) != 0) &&
           ((*(ushort *)(*(int *)(hit_rec + 0x34) + 0x20) & 0xff) == 1)) goto LAB_0018f6e4;
        goto LAB_0018f748;
      }
      if (iVar8 == *DAT_0018fa98) {
        return 0;
      }
      if (iVar8 == *DAT_0018fa9c) {
        if (((*DAT_0018faa0 & 1) == 0) && (iVar8 = func_00100174((int *)DAT_0018faa0), iVar8 != 0))
        {
          *DAT_0018faa4 = DAT_0018faa8;
        }
        iVar8 = (**(code **)*attacker)(attacker,DAT_0018faa4);
        if (iVar8 == 0) {
          attacker = (undefined4 *)0x0;
        }
        if ((attacker != (undefined4 *)0x0) && (iVar8 = func_001634F8((int)attacker), iVar8 != 0)) {
          self[0x148] = attacker[0xb3];
          func_00659688(state_mgr,7);
          return 1;
        }
      }
      else if ((iVar8 == *DAT_0018faac) || (iVar8 == *DAT_0018fab0)) {
        if (((*DAT_0018fab4 & 1) == 0) && (iVar8 = func_00100174((int *)DAT_0018fab4), iVar8 != 0))
        {
          *DAT_0018fab8 = DAT_0018fabc;
        }
        iVar8 = (**(code **)*attacker)(attacker,DAT_0018fab8);
        if (iVar8 == 0) {
          attacker = (undefined4 *)0x0;
        }
        if (attacker != (undefined4 *)0x0) {
          self[0x148] = attacker[0xb3];
        }
      }
      else {
        iVar9 = *piVar2;
        bVar11 = iVar8 != iVar9;
        if (bVar11) {
          iVar9 = *piVar3;
        }
        if ((!bVar11 || iVar8 == iVar9) && (*(short *)((int)self + 0x55a) == 0)) {
          return 0;
        }
      }
    }
    uVar5 = (*(ushort *)(hit_rec + 0x20) & 0x7e0) >> 5;
    func_0035227C((int)(self + 0xc9),uVar5);
    uVar7 = (*(uint *)(hit_rec + 0x24) & 0x1800) >> 0xb;
    if (uVar7 == 0) {
      if ((uVar5 == 3) || (uVar5 == 4)) {
        uVar7 = 1;
      }
      else {
        uVar7 = 2;
      }
    }
    if (uVar7 == 1) {
      bVar11 = func_00556EAC(*piVar4,0x4d);
      if ((bVar11) && (self[0x15f] == 0)) {
        func_001E85D0(*(int *)(*DAT_0018fac0 + 0x18));
      }
      func_00659688(state_mgr,3);
    }
    else if (uVar7 == 2) {
      if ((uVar5 != 0) && (-1 < (int)(*(uint *)(hit_rec + 0x24) << 0x19))) {
        func_0018DFE4(self,(undefined4 *)(hit_rec + 0x10),(char)uVar5);
      }
      func_00659688(state_mgr,1);
    }
    return 1;
  }
  if (*(int *)(hit_rec + 0x34) != 0) {
    if ((*(ushort *)(*(int *)(hit_rec + 0x34) + 0x20) & 0xff) != 1) {
      objStack_50[0] = *(uint *)(hit_rec + 0x2c);
      iVar8 = func_005569D4(*piVar4,(float *)(self + 0xf7),(float *)(hit_rec + 0x10),
                            *(uint *)(hit_rec + 0x24),objStack_50[0]);
      if (iVar8 == 0) goto LAB_0018f748;
    }
LAB_0018f6e4:
    func_00659688(state_mgr,1);
    return 1;
  }
LAB_0018f748:
  func_00659688(state_mgr,3);
  return 1;
}

