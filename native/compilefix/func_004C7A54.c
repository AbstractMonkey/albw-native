/* compilefix: USA 004C7A54 (EU 004C7A2C), cast attachment model update (attached model follows a
 * cast bone; the demo sword "SwordA" of LinkDemo, Yuga's staff "Medium_stick"). The Ghidra text
 * dropped the float alpha passed in s0 to the model's setAlpha (vt+0x18 = 002C3EB4), so attached
 * models were drawn at alpha 0 (BOOT_LOG 160q). Rest unchanged. */
#include "ghidra_types.h"

extern int func_001151EC(undefined4 *param_1,undefined4 *param_2);
extern int func_0011593C(undefined4 *param_1);
extern int func_00168E9C(int *param_1,int param_2,int *param_3);
extern int func_00169A80(int *param_1,undefined4 param_2,undefined4 param_3,int *param_4);
extern int func_001FF08C(int param_1,undefined4 param_2,int param_3,int *param_4);
extern int func_001FF174(int *param_1,undefined4 param_2,int param_3,undefined *param_4);
extern int func_004CEAF0(int param_1);
extern float func_00582C90(int param_1,uint param_2);   /* returns the cast slot alpha (1.0 when empty) */
extern int func_00582DA4(int param_1,uint param_2,int param_3);
extern int *DAT_004c7b50;

// USA 004C7A54 <- EU 004C7A2C (Ghidra, non-matching)
// GLOBAL DAT_004c7b50 int *

undefined4 func_004C7A54(int *attachment,undefined4 unused_r1,undefined *vfn_or_arg,int *arg3)

{
  int model;
  undefined4 *bone_mtx;
  int *cast_mgr_or_anim;
  uint extraout_r1;
  uint model_flags;
  undefined4 extraout_r1_00;
  undefined4 extraout_r1_01;
  undefined4 anim_arg;
  int *model_obj;
  bool has_anim_flag;
  float offset_z;
  float offset_y;
  
  cast_mgr_or_anim = DAT_004c7b50;
  model = attachment[2];
  if (model == 0) {
    return 0;
  }
  if ((char)attachment[0x12] == '\0') {
    model_flags = 0;
    if (*(char *)((int)attachment + 0x49) != '\0') {
      *(uint *)(model + 0x164) = *(uint *)(model + 0x164) | 0x40000000;
      func_0011593C((undefined4 *)(model + 0x80));
      model = attachment[2];
      model_flags = *(uint *)(model + 0x164) | 0x40000000;
      *(uint *)(model + 0x164) = model_flags;
      offset_y = ALBW_AS_F32(attachment[0xe]);
      offset_z = ALBW_AS_F32(attachment[0xf]);
      *(float *)(model + 0x8c) = *(float *)(model + 0x8c) + ALBW_AS_F32(attachment[0xd]);
      *(float *)(model + 0x9c) = *(float *)(model + 0x9c) + offset_y;
      *(float *)(model + 0xac) = *(float *)(model + 0xac) + offset_z;
    }
  }
  else {
    *(uint *)(model + 0x164) = *(uint *)(model + 0x164) | 0x40000000;
    bone_mtx = (undefined4 *)func_00582DA4(*cast_mgr_or_anim,attachment[0x10],attachment[0x11]);
    func_001151EC((undefined4 *)(model + 0x80),bone_mtx);
    model_obj = (int *)attachment[2];
    {
      /* ARM (EU 4C7A88..4C7A9C): s0 still holds the float 00582C90 returned when the model's
       * vt+0x18 setAlpha(model, layer 0, alpha) runs; the Ghidra call had no alpha (garbage ->
       * 0: the demo sword / Yuga's staff stayed invisible) */
      float alpha = func_00582C90(*cast_mgr_or_anim,attachment[0x10]);
      vfn_or_arg = *(undefined **)(*model_obj + 0x18);
      ((void (*)(int *, int, float))vfn_or_arg)(model_obj,0,alpha);
    }
    model_flags = 0;   /* was extraout_r1 (uninitialised: clang dropped the rest of the function) */
  }
  func_001FF174(attachment,model_flags,(int)vfn_or_arg,(undefined *)arg3);
  has_anim_flag = *(char *)((int)attachment + 0x31) != '\0';
  cast_mgr_or_anim = (int *)0x0;
  if (has_anim_flag) {
    cast_mgr_or_anim = (int *)attachment[4];
  }
  anim_arg = extraout_r1_00;
  if (has_anim_flag && cast_mgr_or_anim != (int *)0x0) {
    func_00169A80(cast_mgr_or_anim,extraout_r1_00,vfn_or_arg,arg3);
    vfn_or_arg = (code *)0x0;
    func_00168E9C((int *)attachment[4],attachment[2],(int *)0x0);
    anim_arg = extraout_r1_01;
  }
  func_001FF08C((int)attachment,anim_arg,(int)vfn_or_arg,arg3);
  return func_004CEAF0(attachment[2]);
}

