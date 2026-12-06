/* compilefix: USA 00325DE0 (EU 00325DBC), the converted stage-2 text with the height tests restored
 * (BOOT_LOG 160k). Pushable objects (gravestones MojTomb*): "is the spot the object moves to free?".
 * The two height tests vt+0x60 / vt+0x64 (EU 325F68 / 326144) take three floats in s0..s2:
 * s0 = the ground height at the target (0054E4C4's float result), s1 = the object's height
 * (vt+0x78 position .y, EU 325F40 / 326120), s2 = this[0x4C4] (tolerance, EU vldr s2, [r5, #196]
 * with r5 = this + 0x400). Ghidra called them with `this` only: the test read garbage floats and
 * reported "blocked", so no gravestone could be pushed or pulled. Confidence: high. */
#include "ghidra_types.h"
typedef int (*albw_range_fn)(int *self, float value, float centre, float radius);

extern int func_00115C54(float *param_1,float *param_2,float *param_3);
extern int func_00115C70(float *param_1,float *param_2,float *param_3);
extern int func_00520FC0(void);
extern int func_0054E06C(int *param_1);
extern int func_0054E0F8(int *param_1);
extern float func_0054E4C4(undefined4 param_1,undefined4 *param_2,undefined4 param_3);
extern int func_0054EA88(int param_1,uint param_2,undefined4 param_3,undefined4 param_4);
extern int func_005841A8(int param_1,undefined4 param_2,int *param_3);
extern int func_0068C690(float *param_1);
extern int *DAT_003261a4;
extern undefined4 *DAT_003261a8;
extern int DAT_003261ac;
extern float *DAT_003261b0;
extern float DAT_003261b4;

// USA 00325DE0 <- EU 00325DBC (Ghidra, non-matching)
// GLOBAL DAT_003261a4 int *
// GLOBAL DAT_003261a8 undefined4 *
// GLOBAL DAT_003261ac int
// GLOBAL DAT_003261b0 float *
// GLOBAL DAT_003261b4 float

undefined4 func_00325DE0(int *pushable,float *target_pos)

{
  int *actor_mgr_ptr;
  undefined4 *actor_kind_ptr;
  int tmp_val;
  int *actor_iter;
  undefined4 sweep_arg1;
  undefined4 cur_pos_ptr;
  uint check_val;
  float *vec_ptr;
  int *actor_end;
  bool flag_cond;
  float dz;
  float player_y_or_dx;
  _Alignas(8) unsigned char albw_frame[0x50];
  #define pull_pos_x (*(float *)(albw_frame + 0x0))
  #define pull_pos_y (*(float *)(albw_frame + 0x4))
  #define pull_pos_z (*(float *)(albw_frame + 0x8))
  #define delta_copy_x (*(float *)(albw_frame + 0xc))
  #define delta_copy_y (*(undefined4 *)(albw_frame + 0x10))
  #define delta_copy_z (*(undefined4 *)(albw_frame + 0x14))
  #define move_delta_x (*(float *)(albw_frame + 0x18))
  #define move_delta_y (*(undefined4 *)(albw_frame + 0x1c))
  #define move_delta_z (*(undefined4 *)(albw_frame + 0x20))
  if ((char)pushable[0x13a] == '\0') {
    check_val = func_0054E0F8(pushable);
    flag_cond = check_val != 0;
    if (!flag_cond) {
      check_val = (uint)*(byte *)((int)pushable + 0x4eb);
    }
    if (flag_cond || check_val != 0) {
      return 0;
    }
  }
  if (*(char *)((int)pushable + 0x4e9) == '\0') {
    check_val = func_0054E06C(pushable);
    flag_cond = check_val != 0;
    if (!flag_cond) {
      check_val = (uint)*(byte *)(pushable + 0x13b);
    }
    if (flag_cond || check_val != 0) {
      return 0;
    }
  }
  /* Verify player Y is within pushable height tolerance (+0x4C4 = pushable[0x131]) */
  tmp_val = func_00520FC0();
  player_y_or_dx = *(float *)(tmp_val + 4);
  tmp_val = (**(code **)(*pushable + 0x78))(pushable);
  actor_kind_ptr = DAT_003261a8;
  actor_mgr_ptr = DAT_003261a4;
  if ((player_y_or_dx <= *(float *)(tmp_val + 4) + ALBW_AS_F32(pushable[0x131])) &&
     (*(float *)(tmp_val + 4) - ALBW_AS_F32(pushable[0x131]) <= player_y_or_dx)) {
    /* Reject if an actor of kind 0x28 (*DAT_003261a8; Game::findNext 005841A8 filters by kind) is within
     * squared XZ distance <= 0.25 (0x3e800000) of target_pos */
    actor_iter = (int *)func_005841A8(*DAT_003261a4,*DAT_003261a8,
                                  *(int **)(DAT_003261ac + *DAT_003261a4));
    actor_end = *(int **)(*actor_mgr_ptr + 0x3dbc8);
    for (; actor_iter != actor_end; actor_iter = (int *)func_005841A8(*actor_mgr_ptr,*actor_kind_ptr,actor_iter + 1)) {
      tmp_val = *actor_iter;
      if ((tmp_val != 0) &&
         (player_y_or_dx = *target_pos - *(float *)(tmp_val + 0x3d0),
         dz = target_pos[2] - *(float *)(tmp_val + 0x3d8),
         (int)ALBW_AS_U32((player_y_or_dx * player_y_or_dx + dz * dz)) < 0x3e800001)) {
        return 0;
      }
    }
    if ((((char)pushable[0x13b] == '\0') && (tmp_val = func_0054E0F8(pushable), tmp_val != 0)) ||
       (*(char *)((int)pushable + 0x4eb) != '\0')) {
      *(undefined1 *)((int)pushable + 0x4eb) = 0;
      float h1 = *(float *)((**(code **)(*pushable + 0x78))(pushable) + 4);
      float g1 = func_0054E4C4(pushable,target_pos,pushable[0x139]);
      tmp_val = ((albw_range_fn)*(code **)(*pushable + 0x60))(pushable, g1, h1, ALBW_AS_F32(pushable[0x131]));
      if (tmp_val != 0) {
        return 0;
      }
      sweep_arg1 = (**(code **)(*pushable + 0x80))(pushable);
      cur_pos_ptr = (**(code **)(*pushable + 0x78))(pushable);
      tmp_val = func_0054EA88((int)pushable,(uint)target_pos,cur_pos_ptr,sweep_arg1);
    }
    else {
      check_val = func_0054E06C(pushable);
      vec_ptr = DAT_003261b0;
      flag_cond = check_val == 0;
      if (flag_cond) {
        check_val = (uint)*(byte *)(pushable + 0x13b);
      }
      if (flag_cond && check_val == 0) {
        return 1;
      }
      *(undefined1 *)(pushable + 0x13b) = 0;
      pull_pos_x = *vec_ptr;
      pull_pos_y = vec_ptr[1];
      pull_pos_z = vec_ptr[2];
      vec_ptr = (float *)(**(code **)(*pushable + 0x78))(pushable);
      func_00115C70(&move_delta_x,target_pos,vec_ptr);
      delta_copy_x = move_delta_x;
      delta_copy_y = move_delta_y;
      delta_copy_z = move_delta_z;
      tmp_val = func_0068C690(&delta_copy_x);
      check_val = tmp_val + 0x20000000U >> 0x1e;
      if (check_val == 0) {
        pull_pos_z = pull_pos_z + DAT_003261b4;
      }
      else if (check_val == 1) {
        pull_pos_x = pull_pos_x + DAT_003261b4;
      }
      else if (check_val == 2) {
        pull_pos_z = pull_pos_z - DAT_003261b4;
      }
      else if (check_val == 3) {
        pull_pos_x = pull_pos_x - DAT_003261b4;
      }
      func_00115C54(&pull_pos_x,&pull_pos_x,target_pos);
      actor_iter = (int *)func_005841A8(*actor_mgr_ptr,*actor_kind_ptr,*(int **)(DAT_003261ac + *actor_mgr_ptr));
      actor_end = *(int **)(*actor_mgr_ptr + 0x3dbc8);
      for (; actor_iter != actor_end; actor_iter = (int *)func_005841A8(*actor_mgr_ptr,*actor_kind_ptr,actor_iter + 1)) {
        tmp_val = *actor_iter;
        if ((tmp_val != 0) &&
           (player_y_or_dx = pull_pos_x - *(float *)(tmp_val + 0x3d0),
           dz = pull_pos_z - *(float *)(tmp_val + 0x3d8),
           (int)ALBW_AS_U32((player_y_or_dx * player_y_or_dx + dz * dz)) < 0x3e800001)) {
          return 0;
        }
      }
      float h2 = *(float *)((**(code **)(*pushable + 0x78))(pushable) + 4);
      float g2 = func_0054E4C4(pushable,&pull_pos_x,pushable[0x139]);
      tmp_val = ((albw_range_fn)*(code **)(*pushable + 100))(pushable, g2, h2, ALBW_AS_F32(pushable[0x131]));
      if (tmp_val != 0) {
        return 0;
      }
      sweep_arg1 = (**(code **)(*pushable + 0x84))(pushable);
      tmp_val = func_0054EA88((int)pushable,(uint)&pull_pos_x,target_pos,sweep_arg1);
    }
    if (tmp_val == 0) {
      return 1;
    }
  }
  return 0;
}

