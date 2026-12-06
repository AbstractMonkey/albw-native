#include "ghidra_types.h"
/* compilefix: USA 002F61E4 (EU 002F61C0), BOOT_LOG 221: boss death sounds. Before its two sound calls the ARM code builds a
 * sead::SafeString on the stack at sp (Ghidra's stack0xffffffd0 = albw_frame + 0x0):
 *   EU 2F6354  ldr r7, =0x006F5988                (SafeString vtable)
 *   EU 2F6358  add r0, pc, #372 ; str r0, [sp, #4] ("SE_EN_BOSS_DIE_FX")
 *   EU 2F636C  str r7, [sp]       ; bl 0x1509A4
 *   EU 2F6374  add r0, pc, #368 ; str r0, [sp, #4] ("SE_EN_BOSS_DIE_FX_LAST")
 *   EU 2F6388  str r7, [sp]       ; bl 0x150A84
 * Ghidra lost all four stores (the same lost stack object as 00220C70, GitHub #53): both calls got an
 * uninitialised stack word as the sound name. Otherwise the Ghidra fallback unchanged. */
extern unsigned int data_006F5988;   /* sead::SafeString vtable */

extern int func_001509A4(int param_1,int *param_2,int param_3);
extern int func_00150A84(int *param_1,int *param_2,int param_3);
extern int func_002F14EC(int param_1,uint param_2,float fparam_0,float fparam_1);
extern int func_0036720C(int param_1,int param_2,undefined2 param_3,int param_4,int param_5, undefined1 param_6,int param_7);
extern int func_0036B758(int param_1);
extern int func_0036BE78();
extern int func_0036C408(undefined4 param_1,undefined4 param_2);
extern int func_004FABDC(int param_1,undefined4 param_2,uint param_3,int param_4);
extern int func_0052FBA0(int param_1,uint param_2);
extern int func_00588C14(int param_1,int param_2,uint param_3);
extern int func_0058A8F0(int param_1);
extern float func_0058AA40(int param_1);
extern undefined8 func_0058AB74(int param_1);
extern float func_0058AC38(int param_1);
extern int func_00668934(undefined4 *param_1,undefined1 param_2);
extern int DAT_002f64c8;
extern float DAT_002f64cc;
extern int *DAT_002f64d0;
extern undefined4 DAT_002f64e8;
extern int DAT_002f6504;
extern undefined4 *DAT_002f6508;
extern float DAT_002f650c;
extern float DAT_002f6510;
extern int DAT_002f6514;

// USA 002F61E4 <- EU 002F61C0 (Ghidra, non-matching)
// GLOBAL DAT_002f64c8 int
// GLOBAL DAT_002f64cc float
// GLOBAL DAT_002f64d0 int *
// GLOBAL DAT_002f64e8 undefined4
// GLOBAL DAT_002f6504 int
// GLOBAL DAT_002f6508 undefined4 *
// GLOBAL DAT_002f650c float
// GLOBAL DAT_002f6510 float
// GLOBAL DAT_002f6514 int

undefined4 func_002F61E4(int *boss)

{
  _Alignas(8) unsigned char albw_frame[0x30]; /* entry_sp - 0x30 .. entry_sp + 0x0 */
#define sfx_name_buf (*(undefined4 *)(albw_frame + 0x0))
  int die_ctrl_done;
  int anim_finished;
  int aux_val;
  uint frame_timer;
  int *phase_ptr;
  int *timer_ptr;
  int *die_ctrl;
  float anim_frame;
  float anim_end_frame;
  undefined8 cur_anim_id;
  
  die_ctrl = boss + 0x259;
  if (*(char *)((int)boss + 0xd45) == '\0') {
    func_0036BE78((int)die_ctrl);
    anim_frame = func_0058AA40(boss);
    anim_end_frame = func_0058AC38(boss);
    if ((anim_end_frame - DAT_002f64cc < anim_frame) && (*(char *)((int)boss + 0xd46) == '\0')) {
      *(undefined1 *)((int)boss + 0xd46) = 1;
    }
  }
  else {
    die_ctrl_done = func_0036BE78((int)die_ctrl);
    aux_val = DAT_002f64c8;
    phase_ptr = boss + 0x2df;
    timer_ptr = boss + 0x2c3;
    switch(boss[0x2df]) {
    case 0:
      cur_anim_id = func_0058AB74((int)boss);
      if (((int)cur_anim_id == 0x29) && (anim_finished = func_0058A8F0((int)boss), anim_finished != 0)) {
        func_004FABDC((int)boss,0x2a,0,0);
        boss[0x2c4] = 0x3c;
        boss[0x2c5] = aux_val;
        *timer_ptr = 0;
        *phase_ptr = boss[0x2df] + 1;
      }
      break;
    case 1:
      if ((uint)boss[0x2c3] < (uint)boss[0x2c4]) {
        boss[0x2c3] = boss[0x2c3] + 1;
        goto LAB_002f6480;
      }
      boss[0x167] = boss[0x167] & 0xfffffffc;
      aux_val = func_0052FBA0(*DAT_002f64d0 + 0x3dbbc,boss[0x324]);
      if (aux_val != 0) {
        func_00668934((undefined4 *)(aux_val + 0x40c),2);
      }
      if ((short)boss[0xe] != 0) {
        func_00588C14((int)boss,1,1);
      }
      *(unsigned int *)(albw_frame + 0x0) = (unsigned int)(uintptr_t)&data_006F5988;            /* EU 2F636C */
      *(unsigned int *)(albw_frame + 0x4) = (unsigned int)(uintptr_t)"SE_EN_BOSS_DIE_FX";       /* EU 2F635C */
      func_001509A4((int)boss,(int *)&sfx_name_buf,0);
      *(unsigned int *)(albw_frame + 0x0) = (unsigned int)(uintptr_t)&data_006F5988;            /* EU 2F6388 */
      *(unsigned int *)(albw_frame + 0x4) = (unsigned int)(uintptr_t)"SE_EN_BOSS_DIE_FX_LAST";  /* EU 2F6378 */
      func_00150A84(boss,(int *)&sfx_name_buf,0);
      (**(code **)(boss[200] + 0x30))(boss + 200);
      aux_val = DAT_002f6504;
      *phase_ptr = boss[0x2df] + 1;
      boss[0x2c4] = 300;
      boss[0x2c5] = aux_val;
      *timer_ptr = 0;
      break;
    case 2:
      frame_timer = boss[0x2c3];
      if (frame_timer < (uint)boss[0x2c4]) {
LAB_002f63dc:
        boss[0x2c3] = frame_timer + 1;
        return 0;
      }
      *phase_ptr = 3;
      boss[0x2c4] = 0x3c;
      boss[0x2c5] = aux_val;
      *timer_ptr = 0;
      func_0036720C((int)(boss + 0x35d),0x3c,0x1e,0x3c,0,3,1);
      break;
    case 3:
      frame_timer = boss[0x2c3];
      if (frame_timer < (uint)boss[0x2c4]) goto LAB_002f63dc;
      func_0036B758((int)die_ctrl);
      func_0036C408(die_ctrl,*DAT_002f6508);
      *phase_ptr = boss[0x2df] + 1;
      break;
    case 4:
      if (*(short *)(DAT_002f6514 + (int)boss) != 0) {
        return 0;
      }
      if (die_ctrl_done != 0) {
        *phase_ptr = 5;
      }
      return 0;
    }
    if (boss[0x2df] < 2) {
LAB_002f6480:
      return func_002F14EC((int)boss,0x3c,DAT_002f6510,DAT_002f650c);
    }
  }
  return 0;
}

