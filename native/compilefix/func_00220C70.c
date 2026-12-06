#include "ghidra_types.h"
/* compilefix (BOOT_LOG 221, GitHub #53): crash when the Desert Palace boss (EnemySandBoss) is hit.
 * The ARM code builds a sead::SafeString on the stack before the final call:
 *   EU 220D4C  ldr r2, =0x006F5988          (SafeString vtable; every path to 220E00 passes here)
 *   EU 220E00  ldr r3, =0x006990EC          ("SE_EN_DAMAGE_VOICE_EnemySandBoss")
 *   EU 220E04  mov r1, sp
 *   EU 220E08  strd r2, r3, [sp]
 *   EU 220E10  bl 0x150A84                  (play the named sound on the actor)
 * Ghidra kept only &stack0xffffffd8 (sp + 0 = albw_frame + 0x8) and lost both stores, so 00150A84 read
 * an uninitialised stack word as the string object (Windows: null -> SIGSEGV at func_00150A84+0x54).
 * Otherwise the Ghidra fallback unchanged. */
extern unsigned int data_006F5988;   /* sead::SafeString vtable */

extern int func_00150A84(int *param_1,int *param_2,int param_3);
extern int func_0036C42C(int param_1);
extern int func_004FC244(int *param_1,int *param_2,int param_3,undefined4 param_4,int param_5);
extern int func_004FC78C(int param_1,undefined2 param_2);
extern undefined4 DAT_00220efc;
extern int DAT_00220f00;
extern undefined4 DAT_00220f04;

// USA 00220C70 <- EU 00220C70 (Ghidra, non-matching)
// GLOBAL DAT_00220efc undefined4
// GLOBAL DAT_00220f00 int
// GLOBAL DAT_00220f04 undefined4

uint func_00220C70(int *boss,uint reaction_id,int hit_info)

{
  _Alignas(8) unsigned char albw_frame[0x30]; /* entry_sp - 0x30 .. entry_sp + 0x0 */
#define sfx_name_buf (*(undefined4 *)(albw_frame + 0x8))
  char hit_or_state;
  int timer_init;
  uint reaction_or_flag;
  uint reaction_delta;
  bool cond_a;
  bool cond_b;
  
  /* Boss HP at +0x508 (boss[0x142]): clamp to 1 during vulnerable states 0x0F / 0x10 */
  if (((char)boss[0x231] == '\x0f' || (char)boss[0x231] == '\x10') &&
     ((short)boss[0x142] < 1)) {
    func_004FC78C((int)boss,1);
    *(undefined1 *)((int)boss + 0xafe) = 1;
  }
  timer_init = DAT_00220f00;
  reaction_or_flag = reaction_id & 0xff;
  reaction_delta = (reaction_id & 0xff) - 0xe;
  cond_b = 0x1d < reaction_or_flag;
  cond_a = reaction_or_flag == 0x1e;
  if (!cond_a) {
    cond_b = 2 < reaction_delta;
  }
  hit_or_state = *(char *)(hit_info + 0x24);
  if (!cond_b || (cond_a || reaction_delta == 3)) {
    reaction_or_flag = 1;
  }
  if (cond_b && (!cond_a && reaction_delta != 3)) {
    reaction_or_flag = 0;
  }
  if (((short)boss[0x142] < 1) && (reaction_or_flag != 0)) {
    boss[0x167] = boss[0x167] | 0x4000;
    func_0036C42C((int)(boss + 0x23a));
    return 0;
  }
  if (*(byte *)(boss + 0x239) < 2) {
    if ((char)boss[0x2bf] == '\0') {
      reaction_or_flag = (uint)(char)boss[0x231];
      if (reaction_or_flag != 0xf && reaction_or_flag != 0x10) {
        cond_b = reaction_or_flag != 0x13;
        cond_a = reaction_or_flag != 0x14;
        if (cond_b && cond_a) {
          reaction_or_flag = (uint)*(byte *)(hit_info + 0x27);
        }
        if ((cond_b && cond_a) && reaction_or_flag != 0) {
          *(undefined1 *)(boss + 0x2bf) = 1;
          boss[0x29e] = 100;
          boss[0x29f] = timer_init;
          boss[0x29d] = 0;
        }
      }
    }
    else {
      if ((uint)boss[0x29e] <= (uint)boss[0x29d]) {
        return 0x21;
      }
      boss[0x29d] = boss[0x29d] + 1;
    }
  }
  reaction_or_flag = reaction_id & 0xff;
  cond_b = 0x1d < reaction_or_flag;
  if (reaction_or_flag != 0x1e) {
    cond_b = 2 < reaction_delta;
  }
  if ((cond_b && (reaction_or_flag != 0x1e && reaction_delta != 3)) || ((short)boss[0x142] < 1)) {
    if (hit_or_state == '\n' || hit_or_state == '\t') {
      func_004FC244(boss,(int *)boss[0x10f],0xc,1,1);
      return 0x21;
    }
    if (hit_or_state == '\x10') {
      if ((char)boss[0x231] == '\x0f' || (char)boss[0x231] == '\x10') {
        return 0xe;
      }
    }
    else if (hit_or_state == '\x02') {
      if ((char)boss[0x231] == '\x0f' || (char)boss[0x231] == '\x10') {
        return 0xe;
      }
    }
    else if (reaction_id == 10) {
      hit_or_state = (char)boss[0x231];
      if (hit_or_state == '\x0f' || hit_or_state == '\x10') {
        return 0;
      }
      if (hit_or_state == '\x13') {
        return 0;
      }
    }
    else {
      if (reaction_id != 0xb) {
        if (reaction_id == 3) {
          return 0;
        }
        return reaction_id;
      }
      if ((char)boss[0x231] == '\x0f' || (char)boss[0x231] == '\x10') {
        return 0xe;
      }
    }
  }
  else {
    hit_or_state = (char)boss[0x231];
    if ((hit_or_state == '\x17') && (0x77 < boss[0x2ac] - (int)(short)boss[0x142])) {
      func_004FC78C((int)boss,(short)boss[0x2ac] + -0x78);
      return 0x21;
    }
    if (hit_or_state == '\x0f' || hit_or_state == '\x10') {
      return 0xe;
    }
  }
  *(unsigned int *)(albw_frame + 0x8) = (unsigned int)(uintptr_t)&data_006F5988;                      /* EU 220D4C / 220E08 */
  *(unsigned int *)(albw_frame + 0xc) = (unsigned int)(uintptr_t)"SE_EN_DAMAGE_VOICE_EnemySandBoss";  /* EU 220E00 / 220E08 */
  func_00150A84(boss,(int *)&sfx_name_buf,0);
  return 0xe;
}

