/* USA 00305F0C <- EU 00305EE8: MojJumpStand (Tower of Hera springs) "Pushing" state: the spring
 * rises after a hammer blow and throws what stands on it; the player is thrown along the spring's
 * own direction, *(this + 0x3E8) (a 32-bit angle: 0x80000000, 0xC0000000, ...):
 *   small spring: 0036166C(player, angle)   large spring: 00290774(player, angle)
 * BOOT_LOG 205 (user, slot 1: "the springs should throw Link in the direction they face"). The
 * Ghidra text declared 0036166C's second parameter as `undefined1`, so the C call passed only the
 * angle's low byte: 0 for every spring, i.e. every small spring threw Link the same way (+z, down
 * the screen) whatever it faced. The ARM passes the whole word (EU 003060A0 `ldrne r1, [r4,
 * #0x3e8]; blne 00361648`) and 0036166C forwards it (matched C++). This is the Ghidra text with the
 * full-width declaration; nothing else changed. Confidence: high. */
#include "ghidra_types.h"

extern int func_00115C54(float *param_1,float *param_2,float *param_3);
extern int func_00290774(int param_1,undefined4 param_2);
extern int func_0036166C(int param_1,undefined4 param_2);   /* was undefined1: see header */
extern int func_004356B4(int *param_1);
extern int func_0043625C(int *param_1,undefined4 *param_2);
extern int func_004ED9C8(int param_1);
extern int func_006649C8(undefined4 *param_1,undefined1 param_2);
extern float DAT_00306110;
extern float DAT_00306114;
extern float DAT_00306118;
extern float DAT_0030611c;
extern int *DAT_00306120;

// USA 00305F0C <- EU 00305EE8 (Ghidra, non-matching)
// GLOBAL DAT_00306110 float
// GLOBAL DAT_00306114 float
// GLOBAL DAT_00306118 float
// GLOBAL DAT_0030611c float
// GLOBAL DAT_00306120 int *

/* MojJumpStand "Pushing" state:
 * self: +0x3D0 pos, +0x3E8 (+1000) facing_yaw, +0x410 StateMgr, +0x438 anim_slot->+0x14 AnimFrameCtrl,
 * +0x444/+0x448/+0x44C/+0x450 colliders, +0x4A8 is_large_spring, +0x4AC/+0x4B0 height/max, +0x4BC/+0x4C0/+0x4C4 timer, +0x4C8 pushing */
void func_00305F0C(int self,float fparam_0)

{
  uint cur_frame;
  uint total_frames;
  int iVar3;
  uint in_fpscr;
  float fVar4;
  float zero_f;
  _Alignas(8) unsigned char albw_frame[0x40];
  #define offset_x (*(float *)(albw_frame + 0x8))
  #define offset_y (*(float *)(albw_frame + 0xc))
  #define offset_z (*(float *)(albw_frame + 0x10))
  #define world_x (*(float *)(albw_frame + 0x14))
  #define world_y (*(undefined4 *)(albw_frame + 0x18))
  #define world_z (*(undefined4 *)(albw_frame + 0x1c))
  zero_f = DAT_00306110;
  if (*(uint *)(self + 0x4bc) < *(uint *)(self + 0x4c0)) {
    *(uint *)(self + 0x4bc) = *(uint *)(self + 0x4bc) + 1;
  }
  if (*(uint *)(self + 0x4bc) < *(uint *)(self + 0x4c0)) {
    cur_frame = 1;
    *(undefined1 *)(self + 0x4c8) = 1;
    *(undefined1 *)(*(int *)(self + 0x444) + 0x44) = 1;
    total_frames = *(uint *)(self + 0x4c0);
    if (total_frames != 0) {
      cur_frame = *(uint *)(self + 0x4bc);
    }
    fVar4 = zero_f;
    if ((total_frames != 0 && cur_frame != 0) && (fVar4 = DAT_00306114, cur_frame < total_frames)) {
      fVar4 = (float)VectorUnsignedToFloat(cur_frame,(byte)(in_fpscr >> 0x15) & 3);
      fVar4 = fVar4 * *(float *)(self + 0x4c4);
    }
    fVar4 = fVar4 * *(float *)(self + 0x4b0);
    *(float *)(self + 0x4ac) = fVar4;
    if (*(int *)(self + 0x44c) != 0) {
      *(float *)(*(int *)(self + 0x44c) + 0x5c) = fVar4;
      offset_x = zero_f;
      offset_y = fVar4 * DAT_00306118;
      offset_z = zero_f;
      iVar3 = *(int *)(self + 0x44c);
      func_00115C54(&world_x,(float *)(self + 0x3d0),&offset_x);
      *(float *)(iVar3 + 4) = world_x;
      *(undefined4 *)(iVar3 + 8) = world_y;
      *(undefined4 *)(iVar3 + 0xc) = world_z;
      func_004356B4(*(int **)(self + 0x44c));
    }
    fVar4 = DAT_0030611c;
    if (*(int *)(self + 0x450) != 0) {
      offset_y = *(float *)(self + 0x4ac);
      *(float *)(*(int *)(self + 0x450) + 0x5c) = offset_y;
      offset_y = offset_y * fVar4;
      iVar3 = *(int *)(self + 0x450);
      offset_x = zero_f;
      offset_z = zero_f;
      func_00115C54(&world_x,(float *)(self + 0x3d0),&offset_x);
      *(float *)(iVar3 + 4) = world_x;
      *(undefined4 *)(iVar3 + 8) = world_y;
      *(undefined4 *)(iVar3 + 0xc) = world_z;
      func_004356B4(*(int **)(self + 0x450));
    }
    if (*(int *)(self + 0x448) != 0) {
      func_0043625C(*(int **)(*(int *)(self + 0x448) + 0x14),(undefined4 *)(self + 0x3d0));
      func_004ED9C8(*(int *)(self + 0x448));
    }
    if (**(int **)(self + 0x454) != 0) {
      iVar3 = *DAT_00306120;
      if (*(char *)(self + 0x4a8) == '\0') {
        if (iVar3 != 0) {
          func_0036166C(iVar3,*(undefined4 *)(self + 1000));
        }
      }
      else if (iVar3 != 0) {
        func_00290774(iVar3,*(undefined4 *)(self + 1000));
      }
    }
  }
  else {
    *(undefined1 *)(self + 0x4c8) = 0;
  }
  iVar3 = *(int *)(*(int *)(self + 0x438) + 0x14);
  if (*(char *)(iVar3 + 0x1c) == '\0') {
    if (*(float *)(iVar3 + 0x10) < zero_f) {
      if (zero_f < *(float *)(iVar3 + 8)) {
        return;
      }
    }
    else if (*(float *)(iVar3 + 8) != *(float *)(iVar3 + 0x14)) {
      return;
    }
    *(undefined1 *)(self + 0x4c8) = 0;
    func_006649C8((undefined4 *)(self + 0x410),0);
  }
  return;
}

