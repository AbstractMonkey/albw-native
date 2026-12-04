/* compilefix: USA 00326EC8 (EU 00326EA4), the converted stage-2 text
 * (build/decomp/ghidra_fallback/ghidra_analyzed5_v4/003/func_00326EC8.c) with the stack stores
 * Ghidra lost given back (BOOT_LOG 213). The function reveals an item when its condition is met;
 * the item kind (005238E4) picks the branch. Two branches pass a record on the stack (sp+0 ..)
 * that the converted text never filled:
 *  - kind 8 (heart piece): sp+0 = the profile (0019B04C(*0032716c): MojHeartPiece), sp+4..0xC
 *    = the position (+0x3D0 x, +0x3D4 y + c174, +0x3D8 z - c178), sp+0x50 (u16) = 00581D60's
 *    result, sp+0x1C/+0x20/+0x24/+0x48/+0x4C/+0x2C0 = 0, then the spawn queue 004C43E0. Without
 *    them the queue got profile 0 and read 0 + 8: SIGSEGV in 004C43E0+0x20 (user, Lorule);
 *  - kinds 0x3A / 0x3B / 0x3C: sp+0 = x, sp+4 = y + c168, sp+8 = z - c164 for 001CD204 (the
 *    item spawned at a stack leftover position).
 * From the ARM (EU 00327084..0032714C: ldm/stm of +0x3D0, vadd/vsub, vstr; str r6 = 0 to those
 * offsets; strh r0, [sp, #0x50]). Confidence: high. */
#include "ghidra_types.h"

extern undefined4 func_00151148(int param_1,int param_2);
extern int func_0019B04C(uint param_1);  /* actor profile by id */
extern int func_001CD204(undefined4 *param_1,uint param_2,undefined4 param_3,int param_4);
extern int func_001D6FD0(undefined4 *param_1,uint param_2,int param_3,int *param_4,int param_5);
extern int func_002DFF7C(undefined4 *param_1);
extern int func_00324964(int param_1);
extern int func_003249B4(int param_1);
extern int func_004C43E0(int param_1,int *param_2);
extern int func_004CEA18(int param_1,int param_2,uint param_3);
extern int func_004CF478(int param_1,int param_2);
extern int func_005238E4(int param_1,uint param_2);
extern int func_00581D60(int param_1);
extern int func_00588C14(int param_1,int param_2,uint param_3);
extern int func_0058DA04(int param_1);
extern undefined DAT_00000005;
extern undefined DAT_00000006;
extern undefined DAT_0000002d;
extern undefined DAT_0000003c;
extern int *DAT_00327154;
extern int *DAT_00327158;
extern float DAT_0032715c;
extern int *DAT_00327160;
extern undefined4 DAT_00327164;
extern undefined4 DAT_00327168;
extern uint *DAT_0032716c;
extern int *DAT_00327170;
extern undefined4 DAT_00327174;
extern undefined4 DAT_00327178;
extern int *DAT_0032717c;

// USA 00326EC8 <- EU 00326EA4 (Ghidra, non-matching)
// GLOBAL DAT_00000005 undefined
// GLOBAL DAT_00000006 undefined
// GLOBAL DAT_0000002d undefined
// GLOBAL DAT_0000003c undefined
// GLOBAL DAT_00327154 int *
// GLOBAL DAT_00327158 int *
// GLOBAL DAT_0032715c float
// GLOBAL DAT_00327160 int *
// GLOBAL DAT_00327164 undefined4
// GLOBAL DAT_00327168 undefined4
// GLOBAL DAT_0032716c uint *
// GLOBAL DAT_00327170 int *
// GLOBAL DAT_00327174 undefined4
// GLOBAL DAT_00327178 undefined4
// GLOBAL DAT_0032717c int *
// GLOBAL EXT_00000008 undefined

/* Conditional item reveal / spawn:
 * self: +0x02C item_param, +0x3D0 pos, +0x475 is_revealed, +0x490 ModelInst*, +0x494 anim, +0x49C collider, +0x538 Obj410* */
undefined4 func_00326EC8(int self)

{
  _Alignas(8) unsigned char albw_frame[0x2e0]; /* entry_sp - 0x2e0 .. entry_sp + 0x0 */
#define stack0xfffffd28 (*(undefined4 *)(albw_frame + 0x8))
  unsigned char *rec = albw_frame + 0x8;   /* = ARM sp */
#define REC_U32(o) (*(uint *)(rec + (o)))
#define REC_F(o) (*(float *)(rec + (o)))
  int *piVar1;
  bool bVar2;
  int iVar3;
  uint *item_kind;
  uint spawn_type;
  
  bVar2 = func_0058DA04(*DAT_00327154);
  piVar1 = DAT_00327158;
  if (bVar2) {
    if (*(char *)(self + 0x475) == '\x01') {
      *(undefined1 *)(self + 0x475) = 0;
      func_004CEA18(*(int *)(self + 0x490),1,0);
      func_004CEA18(*(int *)(self + 0x490),1,1);
      func_00588C14(self,1,0);
    }
    else {
      if (*(int *)(self + 0x538) != 0) {
        func_00151148(*(int *)(self + 0x538),1);
      }
      *(undefined1 *)(*(int *)(self + 0x49c) + 0x44) = 1;
      func_004CF478(*(int *)(self + 0x490),1);
    }
    return func_00324964(self);
  }
  if (((*(char *)(self + 0x475) == '\0') &&
      (iVar3 = *DAT_00327158, *(char *)(iVar3 + 0x70) == '\x05')) &&
     (*(char *)(iVar3 + 0x2e2) <= *(char *)(iVar3 + 0x2e3))) {
    *(undefined1 *)(self + 0x475) = 1;
    if (*(int *)(self + 0x494) != 0) {
      iVar3 = *(int *)(*(int *)(self + 0x494) + 0x14);
      if (*(float *)(iVar3 + 8) != DAT_0032715c) {
        *(float *)(iVar3 + 8) = DAT_0032715c;
        *(undefined1 *)(iVar3 + 0x26) = 1;
      }
    }
    func_004CEA18(*(int *)(self + 0x490),0,0);
    func_004CEA18(*(int *)(self + 0x490),0,1);
    func_00588C14(self,1,1);
    func_003249B4(self);
    item_kind = func_005238E4(*piVar1,(int)*(short *)(self + 0x2c));
    if (item_kind == (uint *)0x2e) {
      spawn_type = 4;
    }
    else {
      if (0x2e < (int)item_kind) {
        if (item_kind == (uint *)0x3a) {
          spawn_type = 1;
        }
        else if (item_kind == (uint *)0x3b) {
          spawn_type = 0;
        }
        else {
          if (item_kind != (uint *)&DAT_0000003c) {
            return 0;
          }
          spawn_type = 2;
        }
        REC_U32(0) = *(uint *)(self + 0x3d0);   /* port: the lost stores (header) */
        REC_F(4) = *(float *)(self + 0x3d4) + *(float *)&DAT_00327168;
        REC_F(8) = *(float *)(self + 0x3d8) - *(float *)&DAT_00327164;
        return func_001CD204((undefined4 *)&stack0xfffffd28,spawn_type,2,-1);
      }
      if (item_kind == (uint *)&DAT_00000005) {
        spawn_type = 2;
      }
      else if (item_kind == (uint *)&DAT_00000006) {
        spawn_type = 0;
      }
      else {
        if (item_kind == (uint *)&SupervisorCall) {
          /* port: the lost stores (header) */
          REC_U32(0x20) = 0; REC_U32(0x24) = 0; REC_U32(0x1c) = 0;
          REC_U32(0x48) = 0; REC_U32(0x4c) = 0; REC_U32(0x2c0) = 0;
          func_002DFF7C((undefined4 *)&stack0xfffffd28);
          REC_U32(0) = (uint)func_0019B04C(*DAT_0032716c);
          *(unsigned short *)(rec + 0x50) = (unsigned short)func_00581D60(*DAT_00327170);
          REC_U32(4) = *(uint *)(self + 0x3d0);
          REC_F(8) = *(float *)(self + 0x3d4) + *(float *)&DAT_00327174;
          REC_F(0xc) = *(float *)(self + 0x3d8) - *(float *)&DAT_00327178;
          REC_U32(0x20) = 0;
          if (!REC_U32(0)) return 0;   /* port guard: no profile (cannot happen with the stores) */
          return func_004C43E0(*DAT_0032717c,(int *)&stack0xfffffd28);
        }
        if (item_kind != (uint *)&DAT_0000002d) {
          return 0;
        }
        spawn_type = 5;
      }
    }
    func_001D6FD0((undefined4 *)(self + 0x3d0),spawn_type,3,DAT_00327160,-1);
  }
  return 0;
}

