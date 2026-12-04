/* compilefix: USA 002BD4C0 (EU 002BD49C), EnemyWirtShield (Arrghus puff) hit handler.
 * Ghidra dropped the sp[0..1] sead::SafeString {data_006F5988, const char *} stores at three
 * call sites (EU 002BD628..002BD63C before func_0010BEB4 / xlink_EmitByName on hookshot hit;
 * EU 002BD734..002BD750 and 002BD760..002BD77C before func_0014DBF4 for sword/net reflection).
 * Without them, hookshotting a puff passed stale stack data from func_004A1B9C to
 * xlink_EmitByName and crashed. Restore all three SafeString initializations explicitly. */
#include "ghidra_types.h"

extern int func_0010BEB4(int param_1,int *param_2);
extern int func_0014DBF4(int *param_1,int *param_2,undefined4 param_3,int param_4);
extern int func_002917A4(int param_1,float *param_2,undefined4 param_3,float fparam_0);
extern int func_00291A38(int param_1,float *param_2,float fparam_0);
extern int func_004A1B9C(int *param_1,int param_2,uint *param_3);
extern int func_004F9FC4(int param_1,int param_2);
extern int func_004FABDC(int param_1,undefined4 param_2,uint param_3,int param_4);
extern int func_004FBA3C(int param_1,undefined4 param_2,int param_3);
extern int func_004FC244(int *param_1,int *param_2,int param_3,undefined4 param_4,int param_5);
extern int iRam002bd838;
extern undefined4 DAT_002bd7dc;
extern int DAT_002bd7e0;
extern float DAT_002bd7f8;
extern int *DAT_002bd7fc;
extern char s_BreakRed_002bd7ec[];
extern char s_Break_002bd7e4[];

// USA 002BD4C0 <- EU 002BD49C (Ghidra, non-matching)
// GLOBAL DAT_002bd7dc undefined4
// GLOBAL DAT_002bd7e0 int
// GLOBAL DAT_002bd7f8 float
// GLOBAL DAT_002bd7fc int *
// GLOBAL UNK_002bd838 int
// GLOBAL s_BreakRed_002bd7ec string
// GLOBAL s_Break_002bd7e4 string

/* EnemyWirtShield hit handler: self[0xD1] (+0x344) emitter, +0xF4 (+0x3D0) pos, [0xF7]/[0xF9] velXZ,
 * [0x168] (+0x5A0) flags, [0x22F..0x237] (+0x8BC..+0x8DC) StateMgr{frame,cur/prev,count,names,model,this,enter,exit} */
uint func_002BD4C0(int *self,uint reaction_id,int hit_rec)

{
  _Alignas(8) unsigned char albw_frame[0x30]; /* entry_sp - 0x30 .. entry_sp + 0x0 */
#define stack0xffffffd8 (*(undefined4 *)(albw_frame + 0x8))
  char cVar1;
  uint uVar2;
  int *piVar3;
  int iVar4;
  char *effect_name;
  code *state_fn;
  int iVar7;
  bool bVar8;
  bool bVar9;
  
  cVar1 = *(char *)(hit_rec + 0x24);
  if (reaction_id == 3) {
    return 0;
  }
  if (reaction_id == 0xb) {
    return 0x10;
  }
  if (cVar1 != '\t') {
    if ((char)self[599] != '\0') {
      if (0 < *(short *)(DAT_002bd7e0 + (int)self)) {
        uVar2 = reaction_id & 0xff;
        bVar9 = 0x1d < uVar2;
        bVar8 = uVar2 == 0x1e;
        if (!bVar8) {
          uVar2 = uVar2 - 0xe;
          bVar9 = 2 < uVar2;
        }
        if ((!bVar9 || (bVar8 || uVar2 == 3)) || (reaction_id == 0x1d || cVar1 == '\x02')) {
          func_004FC244(self,(int *)self[0x10f],0xc,0,1);
          func_004FABDC((int)self,0xd,0xffffffff,0);
          iVar4 = iRam002bd838;
          self[0xf7] = iRam002bd838;
          self[0xf9] = iVar4;
          return 0xe;
        }
      }
      self[0x168] = self[0x168] | 0x80;
      return reaction_id;
    }
    func_004F9FC4((int)self,self[0x10f]);
    func_004FBA3C((int)self,(int)*(char *)(hit_rec + 0x24),(int)*(char *)(hit_rec + 0x25));
    if (cVar1 == '\x05') {
      iVar4 = func_002917A4(*DAT_002bd7fc,self + 0xf4,0,DAT_002bd7f8);
    }
    else {
      if (cVar1 != '\b') {
        if (cVar1 == '\x0e') {
          /* EU 002BD760..002BD77C: sp[0..1] = SafeString {data_006F5988, "SE_WirtShield_ReflectNet"}. */
          { extern char data_006F5988[];
            *(int *)(albw_frame + 0x8) = (int)(intptr_t)data_006F5988;
            *(int *)(albw_frame + 0xc) = (int)(intptr_t)"SE_WirtShield_ReflectNet"; }
          func_0014DBF4(self,(int *)&stack0xffffffd8,self + 0xf4,0);
        }
        goto LAB_002bd780;
      }
      iVar4 = func_00291A38(*DAT_002bd7fc,self + 0xf4,DAT_002bd7f8);
    }
    if (iVar4 != 0) {
      /* EU 002BD734..002BD750: sp[0..1] = SafeString {data_006F5988, "SE_WirtShield_ReflectSword"}. */
      { extern char data_006F5988[];
        *(int *)(albw_frame + 0x8) = (int)(intptr_t)data_006F5988;
        *(int *)(albw_frame + 0xc) = (int)(intptr_t)"SE_WirtShield_ReflectSword"; }
      func_0014DBF4(self,(int *)&stack0xffffffd8,self + 0xf4,0);
    }
LAB_002bd780:
    self[0x252] = 0x20;
    return 0;
  }
  if (self[0x1e7] == 0) {
    return 0;
  }
  cVar1 = (char)self[0x230];
  if (cVar1 == '\x02' || cVar1 == '\x05') {
    iVar4 = self[0xd1];
    effect_name = s_Break_002bd7e4;
  }
  else {
    if (cVar1 != '\x03' && cVar1 != '\x04') goto LAB_002bd584;
    iVar4 = self[0xd1];
    effect_name = s_BreakRed_002bd7ec;
  }
  if (iVar4 != 0) {
    func_004A1B9C((int *)&stack0xffffffd8,iVar4,(uint *)effect_name);
  }
LAB_002bd584:
  iVar4 = (int)(char)self[0x230];
  if (iVar4 != 6) {
    if (iVar4 != -1) {
      iVar7 = self[0x237];
      state_fn = *(code **)(iVar7 + iVar4 * 8);
      if ((state_fn != (code *)0x0) ||
         (uVar2 = *(uint *)(iVar7 + iVar4 * 8 + 4), (uVar2 & 1) != 0 && uVar2 != 0)) {
        uVar2 = *(uint *)(iVar7 + iVar4 * 8 + 4);
        piVar3 = (int *)(self[0x234] + ((int)uVar2 >> 1));
        if ((uVar2 & 1) != 0) {
          state_fn = *(code **)(state_fn + *piVar3);
        }
        (*state_fn)(piVar3,6);
      }
    }
    iVar4 = self[0x230];
    *(undefined1 *)(self + 0x230) = 6;
    self[0x22f] = 0;
    *(char *)((int)self + 0x8c1) = (char)iVar4;
    if (self[0x233] != 0) {
      if ((uint)self[0x231] < 7) {
        piVar3 = (int *)self[0x232];
      }
      else {
        piVar3 = (int *)(self[0x232] + 0xd8);
      }
      (**(code **)(*piVar3 + 8))(piVar3);
      /* EU 002BD628..002BD63C: sp[0..1] = SafeString {data_006F5988, piVar3[1]}; Ghidra dropped
       * both stores, leaving func_004A1B9C's stale stack output for xlink_EmitByName (crash). */
      { extern char data_006F5988[];
        *(int *)(albw_frame + 0x8) = (int)(intptr_t)data_006F5988;
        *(int *)(albw_frame + 0xc) = piVar3[1]; }
      func_0010BEB4(self[0x233],(int *)&stack0xffffffd8);
    }
    iVar7 = (int)(char)self[0x230];
    iVar4 = self[0x235];
    state_fn = *(code **)(iVar4 + iVar7 * 8);
    if ((state_fn != (code *)0x0) ||
       ((uVar2 = *(uint *)(iVar4 + iVar7 * 8 + 4), (uVar2 & 1) != 0 && (uVar2 != 0)))) {
      uVar2 = *(uint *)(iVar4 + iVar7 * 8 + 4);
      if ((uVar2 & 1) != 0) {
        state_fn = *(code **)(state_fn + *(int *)(self[0x234] + ((int)uVar2 >> 1)));
      }
      (*state_fn)((int)(self[0x234]) + ((int)uVar2 >> 1));
    }
  }
  return 0;
}

