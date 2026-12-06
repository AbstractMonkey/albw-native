/* compilefix: USA 004A2934 (EU 004A290C), stage-2 Ghidra text (build/ghidra_analyzed5) + one fix:
 *  - the effect-key listener call `(*listener->vt[4])(listener, args)` (EU 004A2C94..004A2CE4) passes
 *    a six-word argument block {base + key * stride * 4, stride, key, param_1->0x18, param_1 + 0x20,
 *    param_1}; the converted text kept only word 0 (the other five are written by
 *    `stm r2, {r1, r5}` at sp+4 and `stm r2, {r1, r3, r4}` at sp+12), so the listener (001FFE2C)
 *    read a NULL emitter-set handle at args+0x10 and crashed as soon as effects existed
 *    (BOOT_LOG 120). The sibling call in 00111188 has all six words. CLASS lost stm stores.
 * Confidence: high (instruction-level for the block; the rest is the stage-2 text). */
#include "ghidra_types.h"

extern int func_001113A0(int param_1,int param_2,int param_3,uint param_4,int param_5);
extern int func_00111AA0(int param_1,int *param_2);
extern int func_003E6DD4(int param_1,float *param_2);
extern int func_003E6F60(int *param_1,int param_2);
extern int func_003F7FA0(int *param_1);
extern int func_004A2828(int param_1);
extern int func_004A323C(float *param_1,int *param_2,int *param_3,int param_4);

// USA 004A2934 <- EU 004A290C (Ghidra, non-matching)

/* WARNING: Variable defined which should be unmapped: work_buf (Ghidra objStack_48) */

uint func_004A2934(int effect_key)

{
  char key_mode;
  uint flags_or_param;
  int *handle_or_listener;
  int tmp_ptr_or_val;
  int extraout_r1;
  int *res_table;
  int res_param_or_id;
  int *resource_key;   /* effect_key + 0x0C: the resolved key record (001113A0's result) */
  int *emitter_set;    /* effect_key + 0x20: emitter-set handle (+0xC is matched against the id at effect_key + 0x24) */
  uint resolved_flag;
  bool had_pending_flag;
  bool owner_active;
  uint extra_param;
  _Alignas(8) unsigned char albw_frame[0x50];
  #define work_buf ((uint *)(albw_frame + 0x8))
  flags_or_param = *(uint *)(effect_key + 0x3c);
  had_pending_flag = (flags_or_param & 0x80) != 0;
  *(uint *)(effect_key + 0x3c) = flags_or_param & 0xffffff7f;
  resource_key = *(int **)(effect_key + 0xc);
  if (((resource_key != (int *)0x0) && (*(char *)(*(int *)(effect_key + 0x18) + 0x42) != '\0')) &&
     (*(char *)((int)resource_key + 0x37) == '\0')) {
    *(uint *)(effect_key + 0x3c) = flags_or_param & 0xffffff3b | 8;
    emitter_set = *(int **)(effect_key + 0x20);
    if (emitter_set == (int *)0x0) {
      return 1;
    }
    if (*(int *)(effect_key + 0x24) != emitter_set[3]) {
      return 1;
    }
    tmp_ptr_or_val = emitter_set[1];
    goto joined_r0x004a2aec;
  }
  resolved_flag = 0;
  if ((*(char *)(*(int *)(effect_key + 8) + 0xc) == '\0') || ((flags_or_param & 8) != 0)) {
LAB_004a2a88:
    flags_or_param = *(uint *)(effect_key + 0x3c);
    if (resource_key == (int *)0x0) {
      if ((flags_or_param & 8) != 0) {
        return 1;
      }
      return 0;
    }
  }
  else {
    tmp_ptr_or_val = *(int *)(effect_key + 0x18);
    resolved_flag = 1;
    res_param_or_id = *(int *)(tmp_ptr_or_val + 0x24);
    flags_or_param = *(uint *)(tmp_ptr_or_val + 0x28);
    extra_param = *(uint *)(tmp_ptr_or_val + 0x2c);
    if ((resource_key != (int *)0x0) &&
       (resource_key[5] != 0xffffffff && resource_key[5] != flags_or_param || resource_key[3] != -1 && resource_key[3] != res_param_or_id)) {
      tmp_ptr_or_val = *(int *)(effect_key + 0x20);
      if (((tmp_ptr_or_val != 0) && (*(int *)(effect_key + 0x24) == *(int *)(tmp_ptr_or_val + 0xc))) &&
         (0 < *(int *)(tmp_ptr_or_val + 4))) {
        *(undefined1 *)(tmp_ptr_or_val + 0x280) = 1;
      }
      *(uint *)(effect_key + 0x3c) = *(uint *)(effect_key + 0x3c) | 0x40;
    }
    if ((*(uint *)(effect_key + 0x3c) & 0x40) == 0) goto LAB_004a2a88;
    work_buf[0] = extra_param;
    resource_key = (int *)func_001113A0(*(int *)(*(int *)(*(int *)(effect_key + 0x18) + 0xc) + 0xc),
                                  *(int *)(effect_key + 8),res_param_or_id,flags_or_param,extra_param);
    if (resource_key == (int *)0x0) {
      return 0;
    }
    *(int **)(effect_key + 0xc) = resource_key;
    func_00111AA0(effect_key,resource_key);
    flags_or_param = *(uint *)(effect_key + 0x3c) & 0xffffffbb;
    *(uint *)(effect_key + 0x3c) = flags_or_param;
  }
  if ((flags_or_param & 8) == 0) {
    if ((*(char *)((int)resource_key + 0x37) == '\x01') &&
       (*(char *)(*(int *)(effect_key + 0x18) + 0x42) != '\0')) {
      emitter_set = *(int **)(effect_key + 0x20);
      if ((emitter_set != (int *)0x0) && ((*(int *)(effect_key + 0x24) == emitter_set[3] && (0 < emitter_set[1])))) {
        func_003F7FA0(emitter_set);
      }
      *(uint *)(effect_key + 0x3c) = *(uint *)(effect_key + 0x3c) | 4;
      return 0;
    }
  }
  else {
    owner_active = *(char *)(*(int *)(effect_key + 0x18) + 0x42) != '\0';
    key_mode = '\0';
    if (owner_active) {
      key_mode = *(char *)((int)resource_key + 0x37);
    }
    if (owner_active && key_mode != '\x03') {
      emitter_set = *(int **)(effect_key + 0x20);
      if (emitter_set == (int *)0x0) {
        return 1;
      }
      if (*(int *)(effect_key + 0x24) != emitter_set[3]) {
        return 1;
      }
      tmp_ptr_or_val = emitter_set[1];
joined_r0x004a2aec:
      if (0 < tmp_ptr_or_val) {
        func_003F7FA0(emitter_set);
      }
      return 1;
    }
    *(uint *)(effect_key + 0x3c) = flags_or_param & 0xfffffffb;
  }
  if ((*(uint *)(effect_key + 0x3c) & 4) != 0) {
    if (*(short *)((int)resource_key + 0x26) != -1) {
      func_00111AA0(effect_key,resource_key);
    }
    *(uint *)(effect_key + 0x3c) = *(uint *)(effect_key + 0x3c) & 0xfffffffb;
  }
  tmp_ptr_or_val = *(int *)(effect_key + 0x20);
  if ((tmp_ptr_or_val != 0) && (*(int *)(effect_key + 0x24) == *(int *)(tmp_ptr_or_val + 0xc))) {
    if (*(char *)(*(int *)(effect_key + 0x18) + 0x42) == '\0') {
      *(undefined1 *)(tmp_ptr_or_val + 0x282) = 0;
      *(undefined1 *)(tmp_ptr_or_val + 0x283) = 0;
    }
    else if (*(char *)((int)resource_key + 0x37) == '\x02') {
      *(undefined1 *)(tmp_ptr_or_val + 0x282) = 1;
      *(undefined1 *)(tmp_ptr_or_val + 0x283) = 1;
    }
    if (0 < *(int *)(*(int *)(effect_key + 0x20) + 4)) {
      if ((*(uint *)(effect_key + 0x3c) & 1) != 0) {
        func_004A323C((float *)work_buf,resource_key,*(int **)(effect_key + 0x10),*(int *)(effect_key + 0x18)
                     );
        func_003E6DD4(*(int *)(effect_key + 0x20),(float *)work_buf);
        if (*(char *)((int)resource_key + 0x31) == '\x01') {
          *(uint *)(effect_key + 0x3c) = *(uint *)(effect_key + 0x3c) & 0xfffffffe;
        }
      }
      func_004A2828(effect_key);
      tmp_ptr_or_val = 0;
      res_param_or_id = extraout_r1;
      if (had_pending_flag) {
        tmp_ptr_or_val = (int)(short)resource_key[0xe];
        res_param_or_id = tmp_ptr_or_val;
      }
      if (((((had_pending_flag && res_param_or_id != 0) && -1 < tmp_ptr_or_val) &&
           (handle_or_listener = *(int **)(effect_key + 0x20), handle_or_listener != (int *)0x0)) &&
          (*(int *)(effect_key + 0x24) == handle_or_listener[3])) && (0 < handle_or_listener[1])) {
        func_003E6F60(handle_or_listener,res_param_or_id);
      }
      handle_or_listener = *(int **)(*(int *)(*(int *)(effect_key + 0x18) + 8) + 0x38);
      if (handle_or_listener != (int *)0x0) {
        res_table = *(int **)(*(int *)(*(int *)(effect_key + 0x18) + 0xc) + 0xc);
        work_buf[0] = res_table[3] + *resource_key * *(int *)(*res_table + 0x18) * 4;
        /* compilefix: the five argument words EU 004A2CC0..004A2CD4 store with two stm (lost) */
        work_buf[1] = *(uint *)(*res_table + 0x18);
        work_buf[2] = (uint)(uintptr_t)resource_key;
        work_buf[3] = *(uint *)(effect_key + 0x18);
        work_buf[4] = (uint)(effect_key + 0x20);
        work_buf[5] = (uint)effect_key;
        (**(code **)(*handle_or_listener + 0x10))(handle_or_listener,work_buf);
      }
      return 0;
    }
  }
  return resolved_flag ^ 1;
}

