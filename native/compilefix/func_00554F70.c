/* compilefix: USA 00554F70 (EU 00554F48), cast animation command (event: play an animation on a
 * cast slot, or a blend / speed variant by flag 0x20000 / 0x40000). The vt+4 play-animation call
 * had lost its animation and blend arguments (BOOT_LOG 160r). Rest unchanged. */
#include "ghidra_types.h"

extern int func_001FE944(int param_1,undefined4 param_2,int param_3);
extern int func_001FEA20(int param_1,undefined4 param_2);

// USA 00554F70 <- EU 00554F48 (Ghidra, non-matching)

/* castCmd_PlayAnim: dispatch cast-slot animation command from event command `cmd` on `cast_mgr`. */
undefined4 func_00554F70(int cmd,int cast_mgr)

{
  undefined4 *slot_ptr;
  uint anim_word;
  int *cast_slot;
  undefined8 anim_params;
  
  anim_word = *(uint *)(cmd + 0x10);
  anim_params = *(undefined8 *)(cmd + 0x18);
  slot_ptr = (undefined4 *)(cast_mgr + 0x1418); /* 16 cast slots */
  if (*(uint *)(cmd + 0xc) < 0x10) {
    slot_ptr = slot_ptr + *(uint *)(cmd + 0xc);
  }
  cast_slot = (int *)*slot_ptr;
  if (cast_slot != (int *)0x0) {
    if ((anim_word & 0x20000) != 0) {
      return func_001FEA20((int)cast_slot,anim_word & 0xffff);
    }
    if ((anim_word & 0x40000) == 0) {
      /* ARM EU 554FC0..554FCC: r1 = command +0x10 (animation word), r2 = command +0x14 (blend
       * frames); vt+4 = castSlot_PlayAnim 004F0864(slot, anim, blend). The Ghidra call had only
       * the slot: animations started with index 0x3F800000 (a float 1.0 left in the register), so
       * locator-following animations were missed (Yuga stood at the room origin, culled) */
      ((void (*)(int *, uint, int))*(code **)(*cast_slot + 4))(cast_slot, anim_word, *(int *)(cmd + 0x14));
      cast_slot[6] = (int)anim_params;
      cast_slot[7] = (int)((ulonglong)anim_params >> 0x20);
      return 0;
    }
    func_001FE944((int)cast_slot,anim_word & 0xffff,*(int *)(cmd + 0x14));
    cast_slot[8] = (int)anim_params;
  }
  return 0;
}

