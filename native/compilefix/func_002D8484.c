/* USA 002D8484: converted stage-2 text (build/decomp/ghidra_fallback/ghidra_analyzed5_v4/002/func_002D8484.c,
 * the player's flow-action update, actions 0x7E..0x8F) with the 0x8F case (State_DemoWalkToTarget,
 * EU 002DA1FC..002DA35C) restored from the ARM (BOOT_LOG 133):
 *  - lost stores (class lostframe, PLAN "lostframe stores in 002D8484"): the direction target - pos
 *    is copied from sp+0x18 to sp+0 before 00115DC8 normalises sp, and from sp+0xC to sp+0 before
 *    0068C690 turns it into an angle; the text used an unwritten sp+0: Link walked off along a
 *    garbage direction for ever (user report) or did not move, and Gulley's "spin the vane" guard
 *    never handed control back;
 *  - the step is s16 = min(step, distance) (the text scaled by the full step: overshoot);
 *  - "close" is `step > distance` (vcmpe + movgt; NaN = not close), the text tested <=.
 * Confidence: high (instruction-level, this case only; the other cases are the text as converted).
 * BOOT_LOG 209 (Master Sword: Link slid off the pedestal to the left): cases 2 and 3 lost the copies of
 * the target point / direction to the stack (x and y in case 2, x in case 3); restored from the ARM.
 * Additional lostframe restores from EU ARM: case 6 (EU 002D9480..002D949C: SafeString vtable DAT_002d9294
 * + "SE_S_WARP_HOLE_SAGE_OUT" s_cf_002d9770 before func_002DF0B0, fixing Sage's Room exit crash),
 * case 1 (EU 002D85DC..002D8628, 002D87C8..002D87D8, 002D88B0..002D88C0, 002D8980..002D8990),
 * case 2 (EU 002D8A84..002D8A94), and cases 3/4 (EU 002D8C78..002D8C88). */
// MAPFIX-INTEGRATED v1
#include "ghidra_types.h"

extern int func_00100174(int *param_1);
extern int func_0010A464(undefined4 *param_1);
extern int func_00115C54(float *param_1,float *param_2,float *param_3);
extern int func_00115C70(float *param_1,float *param_2,float *param_3);
extern int func_00115D70(float *param_1,float *param_2,float fparam_0);
extern float func_00115DC8(float *param_1);
extern int func_0014D7F4(float *param_1,float *param_2,float fparam_0,float fparam_1);
extern int func_001D4948(int param_1);
extern int func_001DE2B0(int param_1,int param_2);
extern int func_001DE2E8(int param_1,int param_2,undefined4 *param_3);
extern int func_001DE330(int param_1,int param_2);
extern int func_0025B7B0(int param_1,uint param_2);
extern int func_0025B874(undefined4 *param_1);
extern undefined4 func_0028D580(uint *param_1,int param_2,undefined1 param_3,undefined1 param_4,uint param_5);
extern int func_0028D7A4(int param_1,float fparam_0);
extern int func_002919DC(int param_1);
extern int func_002D5350(int param_1,int param_2,int param_3,float fparam_0);
extern int func_002D55D0(int param_1,uint param_2);
extern int func_002D8408(int param_1,float *param_2,float *param_3);
extern int func_002DED58(int param_1,int *param_2,int param_3,int param_4);
extern int func_002DF0B0(int param_1,int *param_2,int param_3);
extern int func_002FCC34(int param_1);
extern int func_002FD11C(int *param_1,int param_2);
extern int func_0036720C(int param_1,int param_2,undefined2 param_3,int param_4,int param_5, undefined1 param_6,int param_7);
extern int func_003E6760(undefined4 *param_1);
extern int func_004A1B9C(int *param_1,int param_2,uint *param_3);
extern int func_004BDF3C(undefined4 param_1);
extern int func_004EA104(int param_1,int *param_2,int param_3);
extern int func_004EB5E8(int param_1);
extern int func_0051D2CC(int *param_1,int param_2,float fparam_0);
extern int func_0051D2F4(int *param_1,int param_2,int param_3,int param_4,float fparam_0);
extern int func_0051D3EC(undefined1 *param_1,byte *param_2,byte *param_3,float fparam_0);
extern int func_0052FBA0(int param_1,uint param_2);
extern int func_0053EDD8(int param_1);
extern float func_0053EE30(int param_1);
extern int func_00587F74(int param_1,int *param_2,int param_3);
extern int func_00588090(int param_1,int param_2);
extern int func_00588398(int param_1,int param_2);
extern int func_0068C690(float *param_1);
extern undefined DAT_0000002b;
extern undefined DAT_0000003c;
extern undefined DAT_00000089;
extern float DAT_002d888c;
extern float DAT_002d8890;
extern float DAT_002d8894;
extern float DAT_002d8898;
extern int DAT_002d889c;
extern float DAT_002d88a0;
extern float DAT_002d88a4;
extern int *DAT_002d8dcc;
extern uint *DAT_002d8dd0;
extern undefined4 *DAT_002d8dd4;
extern undefined4 DAT_002d8dd8;
extern float DAT_002d8ddc;
extern float DAT_002d8de0;
extern float DAT_002d8de4;
extern int *DAT_002d9244;
extern float DAT_002d9248;
extern float DAT_002d924c;
extern int DAT_002d9250;
extern float DAT_002d9254;
extern float DAT_002d9258;
extern float DAT_002d925c;
extern float DAT_002d9260;
extern byte *DAT_002d9264;
extern float DAT_002d9268;
extern byte *DAT_002d926c;
extern byte *DAT_002d9270;
extern char *DAT_002d9294;
extern int *DAT_002d9298;
extern uint *DAT_002d9760;
extern undefined4 *DAT_002d9764;
extern float DAT_002d9768;
extern undefined DAT_002d976c;
extern float DAT_002d97c8;
extern byte *DAT_002d97cc;
extern uint *DAT_002d97d0;
extern undefined4 *DAT_002d97d4;
extern float DAT_002d9b40;
extern float DAT_002d9b44;
extern float DAT_002d9ec4;
extern undefined DAT_002d9ec8;
extern uint *DAT_002d9f00;
extern undefined4 *DAT_002d9f04;
extern undefined4 DAT_002d9f08;
extern float DAT_002d9f0c;
extern float DAT_002d9f10;
extern int *DAT_002d9f14;
extern float DAT_002da360;
extern int DAT_002da364;
extern float DAT_002da368;
extern float DAT_002da374;
extern float DAT_002da378;
extern float DAT_002da37c;
extern char s_Kime2_002da36c[];
extern char s_SE_PL_EVENT_SWORD_UP_SAGE_PLACE_002d9274[];
extern char s_SE_S_WARP_FLOOR_002d9b30[];
extern char s_SE_S_WARP_FLOOR_END_002d9b1c[];
extern char s_SE_S_WARP_HOLE_002d97b8[];
extern char s_SE_S_WARP_HOLE_END_002d97a4[];
extern char s_SE_S_WARP_HOLE_END_SAGE_OUT_002d9788[];
extern char s_SE_S_WARP_HOLE_SAGE_IN_002d9ee8[];
extern char s_cf_002d9770[];
extern char s_cf_002d9ecc[];
extern undefined4 _DAT_002d976c;
extern undefined4 _DAT_002d9ec8;

// USA 002D8484 <- EU 002D8460 (Ghidra, non-matching)
// GLOBAL DAT_0000002b undefined
// GLOBAL DAT_0000003c undefined
// GLOBAL DAT_00000089 undefined
// GLOBAL DAT_002d888c float
// GLOBAL DAT_002d8890 float
// GLOBAL DAT_002d8894 float
// GLOBAL DAT_002d8898 float
// GLOBAL DAT_002d889c int
// GLOBAL DAT_002d88a0 float
// GLOBAL DAT_002d88a4 float
// GLOBAL DAT_002d8dcc int *
// GLOBAL DAT_002d8dd0 uint *
// GLOBAL DAT_002d8dd4 undefined4 *
// GLOBAL DAT_002d8dd8 undefined4
// GLOBAL DAT_002d8ddc float
// GLOBAL DAT_002d8de0 float
// GLOBAL DAT_002d8de4 float
// GLOBAL DAT_002d9244 int *
// GLOBAL DAT_002d9248 float
// GLOBAL DAT_002d924c float
// GLOBAL DAT_002d9250 int
// GLOBAL DAT_002d9254 float
// GLOBAL DAT_002d9258 float
// GLOBAL DAT_002d925c float
// GLOBAL DAT_002d9260 float
// GLOBAL DAT_002d9264 byte *
// GLOBAL DAT_002d9268 float
// GLOBAL DAT_002d926c byte *
// GLOBAL DAT_002d9270 byte *
// GLOBAL DAT_002d9294 char *
// GLOBAL DAT_002d9298 int *
// GLOBAL DAT_002d9760 uint *
// GLOBAL DAT_002d9764 undefined4 *
// GLOBAL DAT_002d9768 float
// GLOBAL DAT_002d976c undefined
// GLOBAL DAT_002d97c8 float
// GLOBAL DAT_002d97cc byte *
// GLOBAL DAT_002d97d0 uint *
// GLOBAL DAT_002d97d4 undefined4 *
// GLOBAL DAT_002d9b40 float
// GLOBAL DAT_002d9b44 float
// GLOBAL DAT_002d9ec4 float
// GLOBAL DAT_002d9ec8 undefined
// GLOBAL DAT_002d9f00 uint *
// GLOBAL DAT_002d9f04 undefined4 *
// GLOBAL DAT_002d9f08 undefined4
// GLOBAL DAT_002d9f0c float
// GLOBAL DAT_002d9f10 float
// GLOBAL DAT_002d9f14 int *
// GLOBAL DAT_002da360 float
// GLOBAL DAT_002da364 int
// GLOBAL DAT_002da368 float
// GLOBAL DAT_002da374 float
// GLOBAL DAT_002da378 float
// GLOBAL DAT_002da37c float
// GLOBAL s_Kime2_002da36c string
// GLOBAL s_SE_PL_EVENT_SWORD_UP_SAGE_PLACE_002d9274 string
// GLOBAL s_SE_S_WARP_FLOOR_002d9b30 string
// GLOBAL s_SE_S_WARP_FLOOR_END_002d9b1c string
// GLOBAL s_SE_S_WARP_HOLE_002d97b8 string
// GLOBAL s_SE_S_WARP_HOLE_END_002d97a4 string
// GLOBAL s_SE_S_WARP_HOLE_END_SAGE_OUT_002d9788 string
// GLOBAL s_SE_S_WARP_HOLE_SAGE_IN_002d9ee8 string

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

uint * func_002D8484(int param_1,int param_2)

{
  _Alignas(8) unsigned char albw_frame[0xc0]; /* entry_sp - 0xc0 .. entry_sp + 0x0 */
#define stack0xffffff40 (*(undefined4 *)(albw_frame + 0x0))
#define stack0xffffff44 (*(undefined4 *)(albw_frame + 0x4))
#define stack0xffffff48 (*(undefined4 *)(albw_frame + 0x8))
  short sVar1;
  byte bVar2;
  char *pcVar3;
  bool bVar4;
  uint *puVar5;
  int *piVar6;
  undefined4 *puVar7;
  int iVar8;
  uint uVar9;
  byte *pbVar10;
  byte bVar11;
  float fVar12;
  byte *pbVar13;
  bool bVar14;
  uint uVar15;
  int iVar16;
  float *pfVar17;
  uint in_fpscr;
  uint uVar18;
  float fVar19;
  float fVar20;
  float fVar21;
  float fparam_0;
  float fparam_0_00;
  #define in_stack_ffffff40 (*(float *)(albw_frame + 0x0)) /* V4: frame slot (callee-filled) */
  #define in_stack_ffffff44 (*(float *)(albw_frame + 0x4)) /* V4: frame slot (callee-filled) */
  #define in_stack_ffffff48 (*(float *)(albw_frame + 0x8)) /* V4: frame slot (callee-filled) */
  #define local_b4 (*(char * *)(albw_frame + 0xc))
  #define local_b0 (*(char * *)(albw_frame + 0x10))
  #define local_ac (*(char * *)(albw_frame + 0x14))
  #define local_a8 (*(char * *)(albw_frame + 0x18))
  #define local_a4 (*(char * *)(albw_frame + 0x1c))
  #define local_a0 (*(char * *)(albw_frame + 0x20))
  #define pcStack_9c (*(char * *)(albw_frame + 0x24))
  #define pcStack_98 (*(char * *)(albw_frame + 0x28))
  #define local_94 (*(char * *)(albw_frame + 0x2c))
  #define pcStack_90 (*(char * *)(albw_frame + 0x30))
  #define pcStack_8c (*(char * *)(albw_frame + 0x34))
  #define local_88 (*(char * *)(albw_frame + 0x38))
  #define local_84 (*(char * *)(albw_frame + 0x3c))
  #define pcStack_80 (*(char * *)(albw_frame + 0x40))
  #define pcStack_7c (*(char * *)(albw_frame + 0x44))
  #define local_78 (*(char * *)(albw_frame + 0x48))
  #define pcStack_74 (*(char * *)(albw_frame + 0x4c))
  #define pcStack_70 (*(char * *)(albw_frame + 0x50))
  #define local_6c (*(float *)(albw_frame + 0x54))
  #define fStack_68 (*(float *)(albw_frame + 0x58))
  #define fStack_64 (*(float *)(albw_frame + 0x5c))
  #define local_60 (*(char * *)(albw_frame + 0x60))
  #define local_5c (*(char * *)(albw_frame + 0x64))
  #define local_58 (*(char * *)(albw_frame + 0x68))
  #define local_54 (*(char * *)(albw_frame + 0x6c))
  #define local_4c (*(char * *)(albw_frame + 0x74))
  #define pcStack_48 (*(char * *)(albw_frame + 0x78))
  #define pcStack_44 (*(char * *)(albw_frame + 0x7c))
  #define local_40 (*(char * *)(albw_frame + 0x80))
  #define pcStack_3c (*(char * *)(albw_frame + 0x84))
  #define pcStack_38 (*(char * *)(albw_frame + 0x88))
  fVar20 = DAT_002d9ec4;
  fVar19 = DAT_002d8894;
  fVar12 = DAT_002d8890;
  puVar5 = (uint *)(param_2 + -0x7e);
  switch((int)(uintptr_t)(puVar5)) {
  case 0x0:
    func_0051D2CC(*(int **)(param_1 + 0x3c),*(int *)(param_1 + 0x58),DAT_002d888c);
    puVar5 = (uint *)(uint)*(byte *)(param_1 + 0xfd);
    if (puVar5 != (uint *)0x0) {
      if (puVar5 == (uint *)0x1 || puVar5 == (uint *)0x2) {
        return puVar5;
      }
      if (puVar5 != (uint *)0x3) {
        return puVar5;
      }
      iVar8 = func_0053EDD8(*(int *)(param_1 + 0x4c) + 0x5c);
      if (iVar8 == 0) {
        return (uint *)0x0;
      }
      iVar8 = *(int *)(param_1 + 0x4c);
      sVar1 = *(short *)(param_1 + 0xfe);
      func_0028D580((uint *)(iVar8 + 0x3c),(int)sVar1,1,0,6);
      func_0028D580((uint *)(iVar8 + 0x5c),(int)sVar1,1,0,6);
      *(undefined1 *)(param_1 + 0xfd) = 1;
      return (uint *)0x1;
    }
    iVar8 = func_0053EDD8(*(int *)(param_1 + 0x4c) + 0x5c);
    if (iVar8 == 0) {
      return (uint *)0x0;
    }
    if (*(float *)(*(int *)(param_1 + 0x48) + 0x24) <= DAT_002d8890) {
LAB_002d859c:
      uVar9 = 0;
      goto LAB_002d85a0;
    }
    goto LAB_002d8594;
  case 0x1:
    if (*(char *)(param_1 + 0x78) == '\0') {
      func_00115C70((float *)&local_b0,(float *)(param_1 + 0x80),*(float **)(param_1 + 0x30));
      stack0xffffff44 = (undefined4)(uintptr_t)local_b0;
      in_stack_ffffff48 = DAT_002d8890;
      local_b4 = local_a8;
      fVar19 = DAT_002d8890;
      func_00115DC8((float *)&stack0xffffff44);
      fVar12 = DAT_002d8894;
      func_00115D70((float *)&stack0xffffff44,(float *)&stack0xffffff44,DAT_002d8894);
      pfVar17 = *(float **)(param_1 + 0x34);
      *pfVar17 = in_stack_ffffff44;
      pfVar17[1] = in_stack_ffffff48;
      pfVar17[2] = ALBW_AS_F32(local_b4);
      iVar8 = func_0068C690((float *)&stack0xffffff44);
      func_0051D2CC(*(int **)(param_1 + 0x3c),iVar8,DAT_002d8898);
      func_002D5350(param_1,0,7,fVar12);
      fVar19 = **(float **)(param_1 + 0x30) - *(float *)(param_1 + 0x80);
      fVar12 = (*(float **)(param_1 + 0x30))[2] - *(float *)(param_1 + 0x88);
      if ((int)ALBW_AS_U32(SQRT(fVar19 * fVar19 + fVar12 * fVar12)) <= DAT_002d889c) {
        puVar5 = (uint *)0x0;
        *(undefined1 *)(param_1 + 0x78) = 1;
        goto LAB_002d89e0;
      }
    }
    else if (*(char *)(param_1 + 0x78) == '\x01') {
      uVar9 = in_fpscr & 0xfffffff | (uint)(*(float *)(param_1 + 0x8c) == DAT_002d8890) << 0x1e;
      if (SUB41(uVar9 >> 0x1e,0)) {
        puVar7 = *(undefined4 **)(param_1 + 0x30);
        iVar8 = *(int *)(*(int *)(param_1 + 0x70) + 0x28);
        if ((iVar8 == 0) ||
           (uVar15 = *(uint *)(*(int *)(param_1 + 0x70) + 0x20), uVar9 = uVar15 - 1, uVar15 <= uVar9
           )) {
          iVar8 = 0;
        }
        else {
          iVar8 = *(int *)(iVar8 + uVar9 * 4);
        }
        *puVar7 = *(undefined4 *)(iVar8 + 0x18);
        puVar7[1] = *(undefined4 *)(iVar8 + 0x1c);
        puVar7[2] = *(undefined4 *)(iVar8 + 0x20);
      }
      else {
        pfVar17 = *(float **)(param_1 + 0x34);
        *pfVar17 = DAT_002d8890;
        pfVar17[1] = fVar12;
        pfVar17[2] = fVar12;
        pfVar17 = *(float **)(param_1 + 0x30);
        local_6c = *pfVar17;
        fStack_68 = pfVar17[1];
        fStack_64 = pfVar17[2];
        fVar20 = (float)VectorSignedToFloat(*(int *)(param_1 + 0x7c) + 1,(byte)(uVar9 >> 0x15) & 3);
        iVar8 = *(int *)(param_1 + 0x70);
        pfVar17 = *(float **)(param_1 + 0x30);
        piVar6 = *(int **)(iVar8 + 0x28);
        fVar12 = fStack_68;
        if (piVar6 != (int *)0x0) {
          fVar12 = *(float *)(iVar8 + 0x20);
        }
        fVar20 = fVar20 * (fVar19 / *(float *)(param_1 + 0x8c));
        if (piVar6 != (int *)0x0 && fVar12 != 0.0) {
          iVar16 = *piVar6;
        }
        else {
          iVar16 = 0;
        }
        if ((piVar6 == (int *)0x0) ||
           (uVar9 = *(uint *)(iVar8 + 0x20) - 1, *(uint *)(iVar8 + 0x20) <= uVar9)) {
          iVar8 = 0;
        }
        else {
          iVar8 = piVar6[uVar9];
        }
        fVar21 = DAT_002d88a4 - fVar20;
        fparam_0_00 = fVar20 * fVar20 * fVar20;
        fparam_0 = fVar20 * DAT_002d88a0 * fVar20 * fVar21;
        fVar12 = fVar21 * fVar21 * fVar21;
        fVar21 = fVar20 * DAT_002d88a0 * fVar21 * fVar21;
        if (*(char *)(param_1 + 0x74) == '\0') {
          func_00115D70((float *)&local_40,(float *)(iVar16 + 0x18),fVar12);
          stack0xffffff44 = (undefined4)(uintptr_t)local_40;
          stack0xffffff48 = (undefined4)(uintptr_t)pcStack_3c;
          local_b4 = pcStack_38;
          func_00115D70((float *)&local_40,(float *)(iVar16 + 0x30),fVar21);
          local_a0 = local_40;
          pcStack_9c = pcStack_3c;
          pcStack_98 = pcStack_38;
          func_00115C54((float *)&local_40,(float *)&stack0xffffff44,(float *)&local_a0);
          local_4c = local_40;
          pcStack_48 = pcStack_3c;
          pcStack_44 = pcStack_38;
          func_00115D70((float *)&local_40,(float *)(iVar8 + 0x24),fparam_0);
          local_84 = local_40;
          pcStack_80 = pcStack_3c;
          pcStack_7c = pcStack_38;
          func_00115C54((float *)&local_40,(float *)&local_4c,(float *)&local_84);
          local_94 = local_40;
          pcStack_90 = pcStack_3c;
          pcStack_8c = pcStack_38;
          func_00115D70((float *)&local_78,(float *)(iVar8 + 0x18),fparam_0_00);
          local_ac = local_78;
          local_a8 = pcStack_74;
          local_a4 = pcStack_70;
          func_00115C54((float *)&local_78,(float *)&local_94,(float *)&local_ac);
          *pfVar17 = ALBW_AS_F32(local_78);
          pfVar17[1] = ALBW_AS_F32(pcStack_74);
          pfVar17[2] = ALBW_AS_F32(pcStack_70);
        }
        else {
          func_00115D70((float *)&local_88,(float *)(iVar16 + 0x18),fVar12);
          stack0xffffff44 = (undefined4)(uintptr_t)local_88;
          stack0xffffff48 = (undefined4)(uintptr_t)local_84;
          local_b4 = pcStack_80;
          func_00115D70((float *)&local_88,(float *)(iVar16 + 0x24),fVar21);
          local_4c = local_88;
          pcStack_48 = local_84;
          pcStack_44 = pcStack_80;
          func_00115C54((float *)&local_88,(float *)&stack0xffffff44,(float *)&local_4c);
          local_a0 = local_88;
          pcStack_9c = local_84;
          pcStack_98 = pcStack_80;
          func_00115D70((float *)&local_88,(float *)(iVar8 + 0x30),fparam_0);
          local_40 = local_88;
          pcStack_3c = local_84;
          pcStack_38 = pcStack_80;
          func_00115C54((float *)&local_88,(float *)&local_a0,(float *)&local_40);
          local_ac = local_88;
          local_a8 = local_84;
          local_a4 = pcStack_80;
          func_00115D70((float *)&local_88,(float *)(iVar8 + 0x18),fparam_0_00);
          local_94 = local_88;
          pcStack_90 = local_84;
          pcStack_8c = pcStack_80;
          func_00115C54((float *)&local_88,(float *)&local_ac,(float *)&local_94);
          *pfVar17 = ALBW_AS_F32(local_88);
          pfVar17[1] = ALBW_AS_F32(local_84);
          pfVar17[2] = ALBW_AS_F32(pcStack_80);
        }
        func_00115C70((float *)&stack0xffffff44,*(float **)(param_1 + 0x30),&local_6c);
        local_5c = (char *)(uintptr_t)stack0xffffff44;
        local_58 = (char *)(uintptr_t)stack0xffffff48;
        local_54 = local_b4;
        iVar8 = func_0068C690((float *)&local_5c);
        func_0051D2CC(*(int **)(param_1 + 0x3c),iVar8,DAT_002d8898);
        func_002D5350(param_1,0,7,fVar19);
        if ((int)ALBW_AS_U32(fVar20) < 0x3f800000) goto LAB_002d89d8;
      }
      func_002D55D0(param_1,0);
    }
LAB_002d89d8:
    puVar5 = (uint *)(*(int *)(param_1 + 0x7c) + 1);
LAB_002d89e0:
    *(uint **)(param_1 + 0x7c) = puVar5;
    return puVar5;
  case 0x2:
    if (*(int *)(*(int *)(param_1 + 0x2c) + 0x44) == 0xf) {
      piVar6 = (int *)func_0052FBA0(*DAT_002d8dcc + 0x3dbbc,*(uint *)(param_1 + 0x90));
      if (((*DAT_002d8dd0 & 1) == 0) && (iVar8 = func_00100174((int *)DAT_002d8dd0), iVar8 != 0)) {
        *DAT_002d8dd4 = DAT_002d8dd8;
      }
      if ((piVar6 == (int *)0x0) || (iVar8 = (**(code **)*piVar6)(piVar6,DAT_002d8dd4), iVar8 == 0))
      {
        piVar6 = (int *)0x0;
      }
      if (piVar6 != (int *)0x0) {
        stack0xffffff40 = 0;
        stack0xffffff44 = 0;
        local_ac = (char *)0xffffffff;
        (**(code **)(*piVar6 + 0x50))(piVar6,&stack0xffffff40);
      }
    }
    if (*(char *)(param_1 + 0x76) != '\0') {
      fVar12 = DAT_002d8ddc;
      func_0051D2CC(*(int **)(param_1 + 0x3c),*(int *)(param_1 + 0x58),DAT_002d8ddc);
      pfVar17 = *(float **)(param_1 + 0x30);
      /* lost stores restored (BOOT_LOG 209, EU 002D8AC8..002D8ADC: ldr r2,[r4,#0x94]; ldrd r0,r1,[r4,#0x98];
         str r2,[sp,#4]; strd r0,r1,[sp,#8]): the target point (this+0x94..+0x9C) copied to sp+4..+0xC */
      stack0xffffff44 = *(undefined4 *)(param_1 + 0x94);
      stack0xffffff48 = *(undefined4 *)(param_1 + 0x98);
      local_b4 = *(char **)(param_1 + 0x9c);
      func_00115C70((float *)&local_94,(float *)&stack0xffffff44,pfVar17);
      local_a0 = local_94;
      pcStack_9c = pcStack_90;
      pcStack_98 = pcStack_8c;
      func_00115D70((float *)&local_94,(float *)&local_a0,fVar12);
      local_ac = local_94;
      local_a8 = pcStack_90;
      local_a4 = pcStack_8c;
      func_00115C54(pfVar17,pfVar17,(float *)&local_ac);
    }
    puVar7 = (undefined4 *)func_0052FBA0(*DAT_002d8dcc + 0x3dbbc,*(uint *)(param_1 + 0x90));
    puVar5 = (uint *)*DAT_002d8dd0;
    if ((*DAT_002d8dd0 & 1) == 0) {
      iVar8 = func_00100174((int *)DAT_002d8dd0);
      puVar5 = (uint *)0x0;
      if (iVar8 != 0) {
        *DAT_002d8dd4 = DAT_002d8dd8;
        puVar5 = DAT_002d8dd0;
      }
    }
    if (puVar7 != (undefined4 *)0x0) {
                    /* WARNING: Could not recover jumptable at 0x002d8b9c. Too many branches */
                    /* WARNING: Treating indirect jump as call */
      puVar5 = (uint *)(**(code **)*puVar7)(puVar7,DAT_002d8dd4);
      return puVar5;
    }
    break;
  case 0x3:
    piVar6 = (int *)func_0052FBA0(*DAT_002d8dcc + 0x3dbbc,*(uint *)(param_1 + 0x90));
    if (((*DAT_002d8dd0 & 1) == 0) && (iVar8 = func_00100174((int *)DAT_002d8dd0), iVar8 != 0)) {
      *DAT_002d8dd4 = DAT_002d8dd8;
    }
    if ((piVar6 == (int *)0x0) || (iVar8 = (**(code **)*piVar6)(piVar6,DAT_002d8dd4), iVar8 == 0)) {
      piVar6 = (int *)0x0;
    }
    if (piVar6 != (int *)0x0) {
      func_00115C70((float *)&local_ac,(float *)(piVar6 + 0xf4),*(float **)(param_1 + 0x30));
      /* lost store restored (BOOT_LOG 209, EU 002D8C34..002D8C40: ldm sp+0x14 -> stm sp+8): x of the direction */
      stack0xffffff48 = (undefined4)(uintptr_t)local_ac;
      local_b4 = local_a8;
      local_b0 = local_a4;
      iVar8 = func_0068C690((float *)&stack0xffffff48);
      func_0051D2CC(*(int **)(param_1 + 0x3c),iVar8,DAT_002d8ddc);
    }
    if (*(int *)(*(int *)(param_1 + 0x2c) + 0x44) == 0xf) {
      if (piVar6 == (int *)0x0) {
        if (*(float *)(*(int *)(param_1 + 0x48) + 0x24) <= DAT_002d8de0) goto LAB_002d859c;
        goto LAB_002d8594;
      }
      stack0xffffff48 = 0;
      local_b4 = (char *)0x0;
      local_a4 = (char *)0xffffffff;
      (**(code **)(*piVar6 + 0x50))(piVar6,&stack0xffffff48);
    }
    iVar8 = func_0053EDD8(*(int *)(param_1 + 0x4c) + 0x5c);
    if (iVar8 == 0) {
      return (uint *)0x0;
    }
    if (*(float *)(*(int *)(param_1 + 0x48) + 0x24) <= DAT_002d8de0) goto LAB_002d859c;
    goto LAB_002d8594;
  case 0x4:
    piVar6 = (int *)func_0052FBA0(*DAT_002d8dcc + 0x3dbbc,*(uint *)(param_1 + 0x90));
    if (((*DAT_002d8dd0 & 1) == 0) && (iVar8 = func_00100174((int *)DAT_002d8dd0), iVar8 != 0)) {
      *DAT_002d8dd4 = DAT_002d8dd8;
    }
    if ((piVar6 == (int *)0x0) || (iVar8 = (**(code **)*piVar6)(piVar6,DAT_002d8dd4), iVar8 == 0)) {
      piVar6 = (int *)0x0;
    }
    if (*(uint *)(*(int *)(param_1 + 0x2c) + 0x44) < 0x1e) {
      func_0051D2CC(*(int **)(param_1 + 0x3c),*(int *)(param_1 + 0x58),DAT_002d8de4);
    }
    uVar9 = *(uint *)(*(int *)(param_1 + 0x2c) + 0x44);
    if ((0x14 < uVar9) && (DAT_002d8de0 < *(float *)(*(int *)(param_1 + 0x48) + 0x24))) {
      puVar5 = (uint *)func_002D55D0(param_1,1);
      return puVar5;
    }
    if (uVar9 == 0xf) {
      if (piVar6 == (int *)0x0) {
        if (*(float *)(*(int *)(param_1 + 0x48) + 0x24) <= DAT_002d8de0) goto LAB_002d859c;
        goto LAB_002d8594;
      }
      stack0xffffff48 = 0;
      local_b4 = (char *)0x0;
      local_a4 = (char *)0xffffffff;
      (**(code **)(*piVar6 + 0x50))(piVar6,&stack0xffffff48);
    }
    iVar8 = func_0053EDD8(*(int *)(param_1 + 0x4c) + 0x5c);
    if (iVar8 == 0) {
      return (uint *)0x0;
    }
    if (*(float *)(*(int *)(param_1 + 0x48) + 0x24) <= DAT_002d8de0) goto LAB_002d859c;
    goto LAB_002d8594;
  case 0x5:
    if (*(char *)(param_1 + 0xf9) != '\0') {
      *(ushort *)(*DAT_002d9244 + 0x33e) = *(ushort *)(*DAT_002d9244 + 0x33e) | 4;
    }
    fVar12 = DAT_002d9248;
    pfVar17 = *(float **)(param_1 + 0x30);
    fVar19 = *pfVar17;
    fVar20 = *(float *)(param_1 + 0x94) - fVar19;
    uVar9 = in_fpscr & 0xfffffff | (uint)(fVar20 < DAT_002d9248) << 0x1f |
            (uint)(fVar20 == DAT_002d9248) << 0x1e;
    bVar11 = (byte)(uVar9 >> 0x18);
    if ((bool)(bVar11 >> 6 & 1) || (bool)(bVar11 >> 7) != (NAN(fVar20) || NAN(DAT_002d9248))) {
      uVar9 = in_fpscr & 0xfffffff | (uint)(DAT_002d924c <= fVar20) << 0x1d;
      if (SUB41(uVar9 >> 0x1d,0)) {
        bVar11 = 1;
        *pfVar17 = *(float *)(param_1 + 0x94);
      }
      else {
        bVar11 = 0;
        *pfVar17 = fVar19 - DAT_002d9248;
      }
    }
    else {
      bVar11 = 0;
      *pfVar17 = fVar19 + DAT_002d9248;
    }
    fVar19 = *(float *)(param_1 + 0x98);
    pfVar17 = (float *)(*(int *)(param_1 + 0x30) + 4);
    fVar20 = *pfVar17;
    fVar21 = fVar19 - fVar20;
    uVar9 = uVar9 & 0xfffffff;
    uVar15 = uVar9 | (uint)(fVar21 < fVar12) << 0x1f | (uint)(fVar21 == fVar12) << 0x1e;
    bVar2 = (byte)(uVar15 >> 0x18);
    if ((bool)(bVar2 >> 6 & 1) || (bool)(bVar2 >> 7) != (NAN(fVar21) || NAN(fVar12))) {
      bVar4 = DAT_002d924c <= fVar21;
      if (!bVar4) {
        fVar19 = fVar20 - fVar12;
      }
      *pfVar17 = fVar19;
    }
    else {
      bVar4 = false;
      *pfVar17 = fVar20 + fVar12;
      uVar9 = uVar15;
    }
    pfVar17 = (float *)(*(int *)(param_1 + 0x30) + 8);
    fVar20 = *pfVar17;
    fVar19 = *(float *)(param_1 + 0x9c) - fVar20;
    uVar15 = uVar9 & 0xfffffff | (uint)(fVar19 < fVar12) << 0x1f | (uint)(fVar19 == fVar12) << 0x1e;
    uVar18 = uVar15 | (uint)(NAN(fVar19) || NAN(fVar12)) << 0x1c;
    bVar2 = (byte)(uVar15 >> 0x18);
    if ((bool)(bVar2 >> 6 & 1) || bVar2 >> 7 != ((byte)(uVar18 >> 0x1c) & 1)) {
      uVar18 = uVar9 & 0xfffffff | (uint)(DAT_002d924c <= fVar19) << 0x1d;
      bVar14 = !SUB41(uVar18 >> 0x1d,0);
      if (bVar14) {
        *pfVar17 = fVar20 - fVar12;
      }
      else {
        *pfVar17 = *(float *)(param_1 + 0x9c);
      }
      bVar14 = !bVar14;
    }
    else {
      bVar14 = false;
      *pfVar17 = fVar20 + fVar12;
    }
    func_00115C70((float *)&local_a4,(float *)(param_1 + 0x94),*(float **)(param_1 + 0x30));
    local_b0 = local_a4;
    local_ac = local_a0;
    local_a8 = pcStack_9c;
    iVar8 = func_0068C690((float *)&local_b0);
    func_0051D2CC(*(int **)(param_1 + 0x3c),iVar8,DAT_002d8ddc);
    if ((bool)(bVar11 & bVar4 & bVar14)) {
      iVar8 = func_0051D2F4(*(int **)(param_1 + 0x3c),0,DAT_002d9250,0x7fffffff,DAT_002d9254);
      if (iVar8 == 0) goto LAB_002d9034;
    }
    else {
      func_002D5350(param_1,0,7,DAT_002d9258);
      iVar8 = 0;
LAB_002d9034:
      if (*(char *)(param_1 + 0xf9) == '\0') {
        fVar19 = (float)VectorUnsignedToFloat
                                  (*(undefined4 *)(*(int *)(param_1 + 0x2c) + 0x44),
                                   (byte)(uVar18 >> 0x15) & 3);
        fVar19 = fVar19 * DAT_002d925c;
        uVar9 = uVar18 & 0xfffffff;
        uVar18 = uVar9 | (uint)(DAT_002d8de0 <= fVar19) << 0x1d;
        fVar12 = DAT_002d8de0;
        if ((SUB41(uVar18 >> 0x1d,0)) &&
           (uVar9 = uVar9 | (uint)(fVar19 < DAT_002d9260) << 0x1f |
                    (uint)(fVar19 == DAT_002d9260) << 0x1e,
           uVar18 = uVar9 | (uint)(NAN(fVar19) || NAN(DAT_002d9260)) << 0x1c,
           bVar11 = (byte)(uVar9 >> 0x18), fVar12 = fVar19,
           !(bool)(bVar11 >> 6 & 1) && bVar11 >> 7 == ((byte)(uVar18 >> 0x1c) & 1))) {
          fVar12 = DAT_002d9260;
        }
        func_003E6760((undefined4 *)&stack0xffffff44);
        func_0051D3EC(&stack0xffffff44,(byte *)(*(int *)(param_1 + 0x4c) + 0x10c),DAT_002d9264,
                      fVar12);
        func_001DE2E8(*(int *)(param_1 + 0x28),1,(undefined4 *)&stack0xffffff44);
      }
    }
    *(undefined1 *)(*(int *)(param_1 + 0x50) + 0x166) = 0;
    if (*(char *)(param_1 + 0xf9) == '\0') {
      iVar16 = 1;
    }
    else {
      iVar16 = 0xaa;
    }
    if (iVar8 != 0) {
      if ((*(char *)(param_1 + 0xf9) == '\0') || (*(int *)(param_1 + 0xa0) < 0x28)) {
        iVar8 = *(int *)(param_1 + 0x4c);
        func_0028D580((uint *)(iVar8 + 0x3c),0x8b,1,1,0x1e);
        func_0028D580((uint *)(iVar8 + 0x5c),0x8b,1,1,0x1e);
      }
      if (iVar16 <= *(int *)(param_1 + 0xa0)) {
        fVar19 = (float)VectorSignedToFloat(*(int *)(param_1 + 0xa0) - iVar16,
                                            (byte)(uVar18 >> 0x15) & 3);
        fVar19 = fVar19 * DAT_002d9268;
        fVar12 = DAT_002d8de0;
        if ((DAT_002d8de0 <= fVar19) && (fVar12 = fVar19, DAT_002d9260 < fVar19)) {
          fVar12 = DAT_002d9260;
        }
        func_003E6760((undefined4 *)&stack0xffffff40);
        pbVar13 = DAT_002d9270;
        pbVar10 = DAT_002d9264;
        if (*(char *)(param_1 + 0xf9) != '\0') {
          pbVar13 = DAT_002d926c;
          pbVar10 = (byte *)(*(int *)(param_1 + 0x4c) + 0x10c);
        }
        func_0051D3EC(&stack0xffffff40,pbVar10,pbVar13,fVar12);
        func_001DE2E8(*(int *)(param_1 + 0x28),1,(undefined4 *)&stack0xffffff40);
      }
      iVar8 = *(int *)(param_1 + 0xa0) + 1;
      *(int *)(param_1 + 0xa0) = iVar8;
      if (*(char *)(param_1 + 0xf9) != '\0') {
        if (iVar8 == 0x28) {
          iVar8 = *(int *)(param_1 + 0x4c);
          func_0028D580((uint *)(iVar8 + 0x3c),0x73,1,1,6);
          func_0028D580((uint *)(iVar8 + 0x5c),0x73,1,1,6);
          func_002919DC(*(int *)(param_1 + 0x2c));
          local_a4 = s_SE_PL_EVENT_SWORD_UP_SAGE_PLACE_002d9274;
          local_a8 = DAT_002d9294;
          func_004EA104(*DAT_002d9298,(int *)&local_a8,0);
          if (*(char *)(param_1 + 0xf9) == '\0') goto LAB_002d92ac;
        }
        if (*(int *)(param_1 + 0xa0) == 0x50) {
          func_004BDF3C(0);
        }
      }
LAB_002d92ac:
      if (*(int *)(param_1 + 0xa0) == iVar16) {
        piVar6 = (int *)func_0052FBA0(*DAT_002d8dcc + 0x3dbbc,*(uint *)(param_1 + 0x90));
        if (((*DAT_002d9760 & 1) == 0) && (iVar8 = func_00100174((int *)DAT_002d9760), iVar8 != 0))
        {
          *DAT_002d9764 = DAT_002d8dd8;
        }
        if ((piVar6 == (int *)0x0) ||
           (iVar8 = (**(code **)*piVar6)(piVar6,DAT_002d9764), iVar8 == 0)) {
          piVar6 = (int *)0x0;
        }
        if (piVar6 != (int *)0x0) {
          (**(code **)(*piVar6 + 0x50))(piVar6);
        }
      }
    }
    puVar5 = *(uint **)(param_1 + 0xa0);
    if (puVar5 == (uint *)(iVar16 + 0x3c)) {
LAB_002d9358:
      *(undefined1 *)(param_1 + 0x75) = 1;
      return (uint *)0x1;
    }
    break;
  case 0x6:
    puVar5 = *(uint **)(param_1 + 0x2c);
    if ((int *)puVar5[0x1c] == (int *)0x0) {
      return puVar5;
    }
    if ((puVar5[0x11] < 0x78) || (iVar8 = func_002FD11C((int *)puVar5[0x1c],0), iVar8 == 0)) {
      fVar19 = (float)VectorUnsignedToFloat
                                (*(undefined4 *)(*(int *)(param_1 + 0x2c) + 0x44),
                                 (byte)(in_fpscr >> 0x15) & 3);
      fVar19 = fVar19 * ALBW_AS_F32(_DAT_002d976c);
      fVar12 = DAT_002d9768;
      if ((DAT_002d9768 <= fVar19) && (fVar12 = fVar19, DAT_002d9260 < fVar19)) {
        fVar12 = DAT_002d9260;
      }
      func_003E6760((undefined4 *)&stack0xffffff44);
      pbVar10 = DAT_002d926c;
      if (*(char *)(param_1 + 0xf9) == '\0') {
        pbVar10 = DAT_002d9270;
      }
      func_0051D3EC(&stack0xffffff44,pbVar10,(byte *)(*(int *)(param_1 + 0x4c) + 0x10c),fVar12);
      func_001DE2B0(*(int *)(param_1 + 0x28),1);
      func_001DE2E8(*(int *)(param_1 + 0x28),1,(undefined4 *)&stack0xffffff44);
      piVar6 = DAT_002d9298;
      puVar5 = *(uint **)(*(int *)(param_1 + 0x2c) + 0x44);
      if (puVar5 != (uint *)0x1) {
        return puVar5;
      }
      bVar4 = func_00588090(*DAT_002d9298,0x11);
      if (bVar4) {
        stack0xffffff40 = (undefined4)(uintptr_t)DAT_002d9294;
        stack0xffffff44 = (undefined4)(uintptr_t)s_cf_002d9770;
        puVar5 = (uint *)func_002DF0B0(*piVar6,&stack0xffffff40,0x3c);
        return puVar5;
      }
      bVar4 = func_00588398(*piVar6,0x11);
      if (bVar4) {
        func_0010A464((undefined4 *)&stack0xffffff40);
        pcVar3 = DAT_002d9294;
        local_54 = s_SE_S_WARP_HOLE_END_SAGE_OUT_002d9788;
        local_58 = DAT_002d9294;
        func_00587F74(*piVar6,(int *)&local_58,(int)&stack0xffffff40);
        func_0025B7B0((int)&stack0xffffff40,0xf);
        local_54 = s_cf_002d9770;
        local_58 = pcVar3;
        func_002DED58(*piVar6,&local_58,0xf,0xf);
        puVar5 = (uint *)func_0025B874((undefined4 *)&stack0xffffff40);
        return puVar5;
      }
      func_0010A464((undefined4 *)&stack0xffffff40);
      pcVar3 = DAT_002d9294;
      local_54 = s_SE_S_WARP_HOLE_END_002d97a4;
      local_58 = DAT_002d9294;
      func_00587F74(*piVar6,(int *)&local_58,(int)&stack0xffffff40);
      func_0025B7B0((int)&stack0xffffff40,0xf);
      local_54 = s_SE_S_WARP_HOLE_002d97b8;
      local_58 = pcVar3;
      func_002DED58(*piVar6,&local_58,0xf,0xf);
      puVar5 = (uint *)func_0025B874((undefined4 *)&stack0xffffff40);
      return puVar5;
    }
    func_001DE330(*(int *)(param_1 + 0x28),1);
    func_001DE2B0(*(int *)(param_1 + 0x28),0);
    if (*(float *)(*(int *)(param_1 + 0x48) + 0x24) <= DAT_002d9768) goto LAB_002d859c;
    goto LAB_002d8594;
  case 0x7:
    fVar19 = (float)VectorSignedToFloat(*(undefined4 *)(param_1 + 0xa0),(byte)(in_fpscr >> 0x15) & 3
                                       );
    fVar19 = fVar19 * DAT_002d97c8;
    uVar9 = in_fpscr & 0xfffffff | (uint)(DAT_002d9768 <= fVar19) << 0x1d;
    fVar12 = DAT_002d9768;
    if ((SUB41(uVar9 >> 0x1d,0)) &&
       (uVar15 = in_fpscr & 0xfffffff | (uint)(fVar19 < DAT_002d9260) << 0x1f |
                 (uint)(fVar19 == DAT_002d9260) << 0x1e,
       uVar9 = uVar15 | (uint)(NAN(fVar19) || NAN(DAT_002d9260)) << 0x1c,
       bVar11 = (byte)(uVar15 >> 0x18), fVar12 = fVar19,
       !(bool)(bVar11 >> 6 & 1) && bVar11 >> 7 == ((byte)(uVar9 >> 0x1c) & 1))) {
      fVar12 = DAT_002d9260;
    }
    fVar20 = (DAT_002d9260 - fVar12) * *(float *)(param_1 + 0xa4);
    fVar12 = DAT_002d9260;
    fVar19 = DAT_002d9768;
    func_0028D7A4(*(int *)(param_1 + 0x4c) + 0x3c,fVar20);
    func_0028D7A4(*(int *)(param_1 + 0x4c) + 0x5c,fVar20);
    if (9 < *(int *)(param_1 + 0xa0)) {
      fVar20 = (float)VectorSignedToFloat(*(int *)(param_1 + 0xa0) + -10,(byte)(uVar9 >> 0x15) & 3);
      fVar20 = fVar20 * DAT_002d925c;
      if ((fVar19 <= fVar20) && (fVar19 = fVar20, fVar12 < fVar20)) {
        fVar19 = fVar12;
      }
      func_003E6760((undefined4 *)&stack0xffffff40);
      func_0051D3EC(&stack0xffffff40,(byte *)(*(int *)(param_1 + 0x4c) + 0x10c),DAT_002d97cc,fVar19)
      ;
      func_001DE2E8(*(int *)(param_1 + 0x28),1,(undefined4 *)&stack0xffffff40);
      if (0x27 < *(int *)(param_1 + 0xa0)) {
        *(undefined1 *)(*(int *)(param_1 + 0x28) + 0x6bc) = 0;
      }
    }
    puVar5 = (uint *)(*(int *)(param_1 + 0xa0) + 1);
    *(uint **)(param_1 + 0xa0) = puVar5;
    if (puVar5 == (uint *)&DAT_0000003c) {
      if (*(char *)(param_1 + 0xf8) == '\0') {
        *(undefined1 *)(param_1 + 0x75) = 1;
      }
      else {
        in_stack_ffffff44 = 1.4013e-45;
        in_stack_ffffff48 = 1.4013e-45;
        func_0036720C(param_1 + 0xb8,0xf,0x14,0x1e,1,1,1);
      }
      puVar7 = (undefined4 *)func_0052FBA0(*DAT_002d8dcc + 0x3dbbc,*(uint *)(param_1 + 0x90));
      puVar5 = (uint *)*DAT_002d97d0;
      if ((*DAT_002d97d0 & 1) == 0) {
        iVar8 = func_00100174((int *)DAT_002d97d0);
        puVar5 = (uint *)0x0;
        if (iVar8 != 0) {
          *DAT_002d97d4 = DAT_002d8dd8;
          puVar5 = DAT_002d97d0;
        }
      }
      if ((puVar7 == (undefined4 *)0x0) ||
         (puVar5 = (uint *)(**(code **)*puVar7)(puVar7,DAT_002d97d4), puVar5 == (uint *)0x0)) {
        puVar7 = (undefined4 *)0x0;
      }
      if (puVar7 != (undefined4 *)0x0) {
        func_00115C70((float *)&stack0xffffff44,(float *)(puVar7 + 0xf4),*(float **)(param_1 + 0x30)
                     );
        *(float *)(param_1 + 0xa8) = in_stack_ffffff44;
        *(float *)(param_1 + 0xac) = in_stack_ffffff48;
        *(char **)(param_1 + 0xb0) = local_b4;
        puVar5 = (uint *)**(undefined4 **)(param_1 + 0x3c);
        *(uint **)(param_1 + 0xb4) = puVar5;
        return puVar5;
      }
    }
    break;
  case 0x8:
    if (*(int *)(*(int *)(param_1 + 0x2c) + 0x44) == 1) {
      func_0010A464((undefined4 *)&stack0xffffff48);
      piVar6 = DAT_002d9298;
      pcVar3 = DAT_002d9294;
      local_54 = s_SE_S_WARP_FLOOR_END_002d9b1c;
      local_58 = DAT_002d9294;
      func_00587F74(*DAT_002d9298,(int *)&local_58,(int)&stack0xffffff48);
      func_0025B7B0((int)&stack0xffffff48,0xf);
      local_54 = s_SE_S_WARP_FLOOR_002d9b30;
      local_58 = pcVar3;
      func_002DED58(*piVar6,&local_58,0xf,0xf);
      func_0025B874((undefined4 *)&stack0xffffff48);
    }
    fVar12 = DAT_002d9768;
    *(float *)(*(int *)(param_1 + 0x34) + 4) = DAT_002d9768;
    puVar5 = *(uint **)(param_1 + 0x2c);
    if (puVar5[0x11] < 0x1f) {
      return puVar5;
    }
    piVar6 = (int *)puVar5[0x1c];
    if (*(char *)(param_1 + 0xf8) == '\0' && piVar6 == (int *)0x0) {
      return puVar5;
    }
    if (0x1d < *(int *)(param_1 + 0xa0)) {
      fVar20 = (float)VectorSignedToFloat(*(int *)(param_1 + 0xa0) + -0x1e,
                                          (byte)(in_fpscr >> 0x15) & 3);
      fVar20 = fVar20 * DAT_002d97c8;
      uVar9 = in_fpscr & 0xfffffff;
      in_fpscr = uVar9 | (uint)(fVar12 <= fVar20) << 0x1d;
      fVar19 = fVar12;
      if ((SUB41(in_fpscr >> 0x1d,0)) &&
         (uVar9 = uVar9 | (uint)(fVar20 < DAT_002d9b40) << 0x1f |
                  (uint)(fVar20 == DAT_002d9b40) << 0x1e,
         in_fpscr = uVar9 | (uint)(NAN(fVar20) || NAN(DAT_002d9b40)) << 0x1c,
         bVar11 = (byte)(uVar9 >> 0x18), fVar19 = fVar20,
         !(bool)(bVar11 >> 6 & 1) && bVar11 >> 7 == ((byte)(in_fpscr >> 0x1c) & 1))) {
        fVar19 = DAT_002d9b40;
      }
      fVar19 = fVar19 * *(float *)(param_1 + 0xa4);
      func_0028D7A4(*(int *)(param_1 + 0x4c) + 0x3c,fVar19);
      func_0028D7A4(*(int *)(param_1 + 0x4c) + 0x5c,fVar19);
    }
    if (*(char *)(param_1 + 0xf8) != '\0') {
      if (0x22 < *(int *)(param_1 + 0xa0)) {
        func_001DE330(*(int *)(param_1 + 0x28),1);
        func_001DE2B0(*(int *)(param_1 + 0x28),0);
        func_002D55D0(param_1,(uint)(fVar12 < *(float *)(*(int *)(param_1 + 0x48) + 0x24)));
        puVar5 = (uint *)func_002FCC34(*(int *)(*(int *)(param_1 + 0x2c) + 100));
        return puVar5;
      }
LAB_002d99d4:
      fVar19 = (float)VectorSignedToFloat(*(undefined4 *)(param_1 + 0xa0),
                                          (byte)(in_fpscr >> 0x15) & 3);
      fVar19 = fVar19 * DAT_002d9b44;
      if ((fVar12 <= fVar19) && (fVar12 = fVar19, DAT_002d9b40 < fVar19)) {
        fVar12 = DAT_002d9b40;
      }
      func_003E6760((undefined4 *)&stack0xffffff44);
      func_0051D3EC(&stack0xffffff44,DAT_002d97cc,(byte *)(*(int *)(param_1 + 0x4c) + 0x10c),fVar12)
      ;
      func_001DE2E8(*(int *)(param_1 + 0x28),1,(undefined4 *)&stack0xffffff44);
      puVar5 = (uint *)(*(int *)(param_1 + 0xa0) + 1);
      *(uint **)(param_1 + 0xa0) = puVar5;
      return puVar5;
    }
    if ((*(int *)(param_1 + 0xa0) < 0x23) || (iVar8 = func_002FD11C(piVar6,0), iVar8 == 0))
    goto LAB_002d99d4;
    func_001DE330(*(int *)(param_1 + 0x28),1);
    func_001DE2B0(*(int *)(param_1 + 0x28),0);
    func_002FCC34(*(int *)(*(int *)(param_1 + 0x2c) + 100));
    if (*(float *)(*(int *)(param_1 + 0x48) + 0x24) <= fVar12) goto LAB_002d859c;
    goto LAB_002d8594;
  case 0x9:
    *(undefined1 *)(*(int *)(param_1 + 0x50) + 0x166) = 0;
    iVar8 = *(int *)(param_1 + 0x4c);
    func_0028D580((uint *)(iVar8 + 0x3c),0x8b,1,1,0x1e);
    func_0028D580((uint *)(iVar8 + 0x5c),0x8b,1,1,0x1e);
    if (0x3c < *(int *)(param_1 + 0xa0)) {
      fVar19 = (float)VectorSignedToFloat(*(int *)(param_1 + 0xa0) + -0x3d,
                                          (byte)(in_fpscr >> 0x15) & 3);
      fVar19 = fVar19 * DAT_002d9b44;
      fVar12 = DAT_002d9768;
      if ((DAT_002d9768 <= fVar19) && (fVar12 = fVar19, DAT_002d9b40 < fVar19)) {
        fVar12 = DAT_002d9b40;
      }
      func_003E6760((undefined4 *)&stack0xffffff40);
      func_0051D3EC(&stack0xffffff40,DAT_002d9264,DAT_002d9264 + 4,fVar12);
      func_001DE2E8(*(int *)(param_1 + 0x28),1,(undefined4 *)&stack0xffffff40);
    }
    puVar5 = (uint *)(*(int *)(param_1 + 0xa0) + 1);
    *(uint **)(param_1 + 0xa0) = puVar5;
    if (puVar5 != (uint *)0x5b) {
      return puVar5;
    }
    goto LAB_002d9358;
  case 0xa:
    piVar6 = *(int **)(*(int *)(param_1 + 0x2c) + 0x70);
    if (piVar6 == (int *)0x0) {
      return (uint *)0x0;
    }
    if ((*(uint *)(*(int *)(param_1 + 0x2c) + 0x44) < 0x78) ||
       (iVar8 = func_002FD11C(piVar6,0), iVar8 == 0)) {
      fVar19 = (float)VectorUnsignedToFloat
                                (*(undefined4 *)(*(int *)(param_1 + 0x2c) + 0x44),
                                 (byte)(in_fpscr >> 0x15) & 3);
      fVar19 = fVar19 * ALBW_AS_F32(_DAT_002d9ec8);
      fVar12 = DAT_002d9ec4;
      if ((DAT_002d9ec4 <= fVar19) && (fVar12 = fVar19, DAT_002d9b40 < fVar19)) {
        fVar12 = DAT_002d9b40;
      }
      func_003E6760((undefined4 *)&stack0xffffff44);
      func_0051D3EC(&stack0xffffff44,DAT_002d9270,(byte *)(*(int *)(param_1 + 0x4c) + 0x10c),fVar12)
      ;
      func_001DE2B0(*(int *)(param_1 + 0x28),1);
      func_001DE2E8(*(int *)(param_1 + 0x28),1,(undefined4 *)&stack0xffffff44);
      puVar5 = *(uint **)(*(int *)(param_1 + 0x2c) + 0x44);
      if (puVar5 != (uint *)0x1) {
        return puVar5;
      }
      func_0010A464((undefined4 *)&stack0xffffff40);
      piVar6 = DAT_002d9298;
      pcVar3 = DAT_002d9294;
      local_5c = s_cf_002d9ecc;
      local_60 = DAT_002d9294;
      func_00587F74(*DAT_002d9298,(int *)&local_60,(int)&stack0xffffff40);
      func_0025B7B0((int)&stack0xffffff40,0xf);
      local_5c = s_SE_S_WARP_HOLE_SAGE_IN_002d9ee8;
      local_60 = pcVar3;
      func_002DED58(*piVar6,&local_60,0xf,0xf);
      puVar5 = (uint *)func_0025B874((undefined4 *)&stack0xffffff40);
      return puVar5;
    }
    func_001DE330(*(int *)(param_1 + 0x28),1);
    func_001DE2B0(*(int *)(param_1 + 0x28),0);
    if (*(float *)(*(int *)(param_1 + 0x48) + 0x24) <= DAT_002d9ec4) goto LAB_002d859c;
LAB_002d8594:
    uVar9 = 1;
LAB_002d85a0:
    puVar5 = (uint *)func_002D55D0(param_1,uVar9);
    return puVar5;
  case 0xb:
    pfVar17 = *(float **)(param_1 + 0x34);
    *pfVar17 = DAT_002d9ec4;
    pfVar17[1] = fVar20;
    pfVar17[2] = fVar20;
    puVar7 = (undefined4 *)func_0052FBA0(*DAT_002d8dcc + 0x3dbbc,*(uint *)(param_1 + 0x90));
    if (((*DAT_002d9f00 & 1) == 0) && (iVar8 = func_00100174((int *)DAT_002d9f00), iVar8 != 0)) {
      *DAT_002d9f04 = DAT_002d9f08;
    }
    if ((puVar7 == (undefined4 *)0x0) ||
       (iVar8 = (**(code **)*puVar7)(puVar7,DAT_002d9f04), iVar8 == 0)) {
      puVar7 = (undefined4 *)0x0;
    }
    if (puVar7 != (undefined4 *)0x0) {
      pfVar17 = (float *)func_001D4948((int)puVar7);
      func_002D8408(param_1,(float *)&stack0xffffff48,pfVar17);
      fVar12 = DAT_002d9f10;
      func_0014D7F4((float *)(param_1 + 0x10c),(float *)&stack0xffffff48,DAT_002d9f10,DAT_002d9f0c);
      func_0051D2CC(*(int **)(param_1 + 0x3c),puVar7[0xfa],fVar12);
    }
    puVar7 = *(undefined4 **)(param_1 + 0x30);
    *puVar7 = *(undefined4 *)(param_1 + 0x10c);
    puVar7[1] = *(undefined4 *)(param_1 + 0x110);
    puVar7[2] = *(undefined4 *)(param_1 + 0x114);
    iVar8 = func_0053EDD8(*(int *)(param_1 + 0x4c) + 0x5c);
    if (iVar8 == 0) {
      return (uint *)0x0;
    }
LAB_002d9eac:
    puVar5 = (uint *)func_002D55D0(param_1,0x8b);
    return puVar5;
  case 0xc:
    pfVar17 = *(float **)(param_1 + 0x34);
    *pfVar17 = DAT_002d9ec4;
    pfVar17[1] = fVar20;
    pfVar17[2] = fVar20;
    puVar7 = (undefined4 *)func_0052FBA0(*DAT_002d9f14 + 0x3dbbc,*(uint *)(param_1 + 0x90));
    if (((*DAT_002d9f00 & 1) == 0) && (iVar8 = func_00100174((int *)DAT_002d9f00), iVar8 != 0)) {
      *DAT_002d9f04 = DAT_002d9f08;
    }
    if ((puVar7 == (undefined4 *)0x0) ||
       (iVar8 = (**(code **)*puVar7)(puVar7,DAT_002d9f04), iVar8 == 0)) {
      puVar7 = (undefined4 *)0x0;
    }
    if (puVar7 != (undefined4 *)0x0) {
      pfVar17 = (float *)func_001D4948((int)puVar7);
      func_002D8408(param_1,(float *)&stack0xffffff40,pfVar17);
      func_0051D2CC(*(int **)(param_1 + 0x3c),puVar7[0xfa],DAT_002d9f10);
      pfVar17 = *(float **)(param_1 + 0x30);
      *pfVar17 = in_stack_ffffff40;
      pfVar17[1] = in_stack_ffffff44;
      pfVar17[2] = in_stack_ffffff48;
    }
    iVar8 = func_0053EDD8(*(int *)(param_1 + 0x4c) + 0x5c);
    puVar5 = (uint *)0x0;
    if (iVar8 != 0) goto LAB_002d9eac;
    break;
  case 0xd:
    puVar7 = (undefined4 *)func_0052FBA0(*DAT_002d9f14 + 0x3dbbc,*(uint *)(param_1 + 0x90));
    if (((*DAT_002d9f00 & 1) == 0) && (iVar8 = func_00100174((int *)DAT_002d9f00), iVar8 != 0)) {
      *DAT_002d9f04 = DAT_002d9f08;
    }
    if ((puVar7 == (undefined4 *)0x0) ||
       (iVar8 = (**(code **)*puVar7)(puVar7,DAT_002d9f04), iVar8 == 0)) {
      puVar7 = (undefined4 *)0x0;
    }
    goto joined_r0x002da070;
  case 0xe:
    puVar7 = (undefined4 *)func_0052FBA0(*DAT_002d9f14 + 0x3dbbc,*(uint *)(param_1 + 0x90));
    if (((*DAT_002d9f00 & 1) == 0) && (iVar8 = func_00100174((int *)DAT_002d9f00), iVar8 != 0)) {
      *DAT_002d9f04 = DAT_002d9f08;
    }
    if ((puVar7 == (undefined4 *)0x0) ||
       (iVar8 = (**(code **)*puVar7)(puVar7,DAT_002d9f04), iVar8 == 0)) {
      puVar7 = (undefined4 *)0x0;
    }
joined_r0x002da070:
    if (puVar7 != (undefined4 *)0x0) {
      pfVar17 = (float *)func_001D4948((int)puVar7);
      func_002D8408(param_1,(float *)&local_b4,pfVar17);
      func_0051D2CC(*(int **)(param_1 + 0x3c),puVar7[0xfa],DAT_002d9f10);
      pfVar17 = *(float **)(param_1 + 0x30);
      *pfVar17 = ALBW_AS_F32(local_b4);
      pfVar17[1] = ALBW_AS_F32(local_b0);
      pfVar17[2] = ALBW_AS_F32(local_ac);
      *(undefined1 *)(*(int *)(param_1 + 0x28) + 0x6bc) = 1;
    }
    puVar5 = (uint *)(*DAT_002d9244 + 0x33e);
    *(ushort *)puVar5 = *(ushort *)puVar5 | 4;
    return puVar5;
  case 0xf:
    fVar12 = DAT_002da360;
    func_0051D2CC(*(int **)(param_1 + 0x3c),*(int *)(param_1 + 0x58),DAT_002da360);
    fVar19 = **(float **)(param_1 + 0x30);
    **(float **)(param_1 + 0x30) = fVar19 + (*(float *)(param_1 + 0x100) - fVar19) * fVar12;
    pfVar17 = (float *)(*(int *)(param_1 + 0x30) + 8);
    fVar19 = *pfVar17;
    *pfVar17 = fVar19 + (*(float *)(param_1 + 0x108) - fVar19) * fVar12;
    bVar11 = *(byte *)(*(int *)(param_1 + 0x50) + 0x324);
    if (((bVar11 & 1) != 0 || (bVar11 & 8) != 0) ||
       (*(char *)(*(int *)(param_1 + 0x50) + 0x168) != '\0')) {
      if (*(char *)(param_1 + 0x77) == '\0') {
        func_004EB5E8(*DAT_002d9298);
      }
      puVar5 = (uint *)ALBW_PTR_BITS(func_0053EE30(*(int *)(param_1 + 0x4c) + 0x5c));
      if (DAT_002da364 <= (int)puVar5) {
        if (*(float *)(*(int *)(param_1 + 0x48) + 0x24) <= DAT_002d9ec4) {
          iVar8 = func_0053EDD8(*(int *)(param_1 + 0x4c) + 0x5c);
          puVar5 = (uint *)0x0;
          if (iVar8 != 0) {
            puVar5 = (uint *)func_002D55D0(param_1,0);
          }
        }
        else {
          puVar5 = (uint *)func_002D55D0(param_1,1);
        }
      }
      *(undefined1 *)(param_1 + 0x77) = 1;
      return puVar5;
    }
    puVar5 = *(uint **)(param_1 + 0x4c);
    *(undefined1 *)(puVar5 + 0x32) = 1;
    break;
  case 0x10:
    func_0051D2CC(*(int **)(param_1 + 0x3c),0,DAT_002da368);
    puVar5 = (uint *)(int)*(short *)(param_1 + 0x124);
    if ((puVar5 == (uint *)&DAT_00000089) &&
       (puVar5 = *(uint **)(*(int *)(param_1 + 0x2c) + 0x44), puVar5 == (uint *)&DAT_0000002b)) {
      puVar5 = *(uint **)(param_1 + 0x28);
      if (puVar5[0xd1] != 0) {
        puVar5 = (uint *)func_004A1B9C((int *)&stack0xffffff40,puVar5[0xd1],(uint *)s_Kime2_002da36c
                                      );
      }
      return puVar5;
    }
    break;
  case 0x11:
    func_00115C70((float *)&local_a8,(float *)(param_1 + 0x94),*(float **)(param_1 + 0x30));
    fVar19 = DAT_002da374;
    fVar20 = SQRT(ALBW_AS_F32(local_a8) * ALBW_AS_F32(local_a8) + ALBW_AS_F32(local_a4) * ALBW_AS_F32(local_a4) +
                  ALBW_AS_F32(local_a0) * ALBW_AS_F32(local_a0));
    fVar12 = DAT_002da374;
    if (fVar20 < DAT_002da374) {
      fVar12 = fVar20;
    }
    fVar21 = DAT_002da374;
    /* ARM 2DA214..2DA22C: d (sp+0x18) copied to sp+0 (vstmia sp, {s1, s2}; vstr s0, [sp, #8])
     * before normalising sp; the text normalised an unwritten sp+0 */
    stack0xffffff40 = (undefined4)(uintptr_t)local_a8;
    stack0xffffff44 = (undefined4)(uintptr_t)local_a4;
    stack0xffffff48 = (undefined4)(uintptr_t)local_a0;
    func_00115DC8((float *)&stack0xffffff40);
    pfVar17 = *(float **)(param_1 + 0x30);
    /* ARM 2DA254: scaled by s16 = min(step, distance), not the full step */
    func_00115D70((float *)&local_94,(float *)&stack0xffffff40,fVar12);
    local_b4 = local_94;
    local_b0 = pcStack_90;
    local_ac = pcStack_8c;
    func_00115C54((float *)&local_94,pfVar17,(float *)&local_b4);
    *pfVar17 = ALBW_AS_F32(local_94);
    pfVar17[1] = ALBW_AS_F32(pcStack_90);
    pfVar17[2] = ALBW_AS_F32(pcStack_8c);
    if (!(fVar19 > fVar20)) {   /* ARM 2DA240: vcmpe step, len; movgt -> close (NaN: not close) */
      func_002D5350(param_1,0,7,fVar12);
      if ((*(int *)(param_1 + 0x128) == -1) && (*(char *)(param_1 + 300) == '\0')) {
        func_00115C70((float *)&local_b4,(float *)(param_1 + 0x94),*(float **)(param_1 + 0x30));
        /* ARM 2DA32C..2DA334: ldm sp+0xC; stm sp - the direction is copied to sp+0 first */
        stack0xffffff40 = (undefined4)(uintptr_t)local_b4;
        stack0xffffff44 = (undefined4)(uintptr_t)local_b0;
        stack0xffffff48 = (undefined4)(uintptr_t)local_ac;
        iVar8 = func_0068C690((float *)&stack0xffffff40);
        puVar5 = (uint *)func_0051D2CC(*(int **)(param_1 + 0x3c),iVar8,DAT_002da37c);
        return puVar5;
      }
    }
    else {
      func_002D5350(param_1,0,7,DAT_002d9ec4);
      iVar8 = *(int *)(param_1 + 0x128);
      if (0 < iVar8) {
        iVar8 = iVar8 + -1;
        *(int *)(param_1 + 0x128) = iVar8;
        if (iVar8 == 0) {
          *(undefined1 *)(param_1 + 300) = 1;
          goto LAB_002da300;
        }
      }
      if (iVar8 == -1) {
        *(undefined4 *)(param_1 + 0x128) = 0xf;
      }
    }
LAB_002da300:
    puVar5 = (uint *)func_0051D2CC(*(int **)(param_1 + 0x3c),*(int *)(param_1 + 0x58),DAT_002da378);
    return puVar5;
  }
  return puVar5;
}

