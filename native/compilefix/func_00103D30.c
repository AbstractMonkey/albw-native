/* compilefix: USA 00103D30, VRAM heap set-up (two blocks, VRAM-A and VRAM-B). The ARM code
 * stores the 3DS addresses 0x1F000000 and 0x1F300000 (literal pool DAT_00103e98) as the blocks'
 * starts, so every VRAM allocation returned a 3DS address. That only works when native VRAM is
 * mapped at 0x1F000000 (sdk/gfx.c); where the range is taken (Android, AYN Thor: GitHub #31) the
 * game wrote to whatever was there and crashed. Both starts now come from the real VRAM. */
#include "ghidra_types.h"

extern unsigned int albw_vram_base(void);   /* native/sdk/gfx.c: where VRAM really is */

extern int func_00109904(int param_1);
extern int func_0010BAB4(undefined4 param_1);
extern int func_0010BB14(int param_1);
extern undefined4 DAT_00103e94;
extern uint DAT_00103e98;

// USA 00103D30 <- EU 00103D30 (Ghidra, non-matching)
// GLOBAL DAT_00103e94 undefined4
// GLOBAL DAT_00103e98 uint

undefined4 * func_00103D30(undefined4 *param_1)

{
  uint uVar1;
  uint uVar2;
  uint *puVar3;
  uint uVar4;
  undefined1 uVar5;
  
  *(undefined1 *)(param_1 + 1) = 0;
  *param_1 = DAT_00103e94;
  param_1[6] = 0;
  param_1[7] = 0;
  param_1[8] = 0;
  param_1[9] = 0;
  uVar1 = func_00109904(0x20000);
  uVar2 = func_00109904(0x30000);
  puVar3 = (uint *)func_0010BAB4(0x14);
  uVar4 = albw_vram_base() + 0x300000;
  if (puVar3 == (uint *)0x0) {
    puVar3 = (uint *)0x0;
  }
  else {
    *puVar3 = albw_vram_base();
    puVar3[1] = uVar1;
    puVar3[3] = 0;
    puVar3[2] = albw_vram_base();
    uVar1 = func_0010BB14(0x20000);
    if (uVar1 < (puVar3[1] + *puVar3) - 1) {
      if ((*puVar3 < uVar4) || (uVar1 = func_0010BB14(0x30000), uVar1 < (puVar3[1] + *puVar3) - 1))
      {
        uVar5 = 2;
      }
      else {
        uVar5 = 1;
      }
    }
    else {
      uVar5 = 0;
    }
    *(undefined1 *)(puVar3 + 4) = uVar5;
  }
  param_1[6] = puVar3;
  puVar3 = (uint *)func_0010BAB4(0x14);
  if (puVar3 != (uint *)0x0) {
    puVar3[2] = 0;
    puVar3[3] = 0;
    *puVar3 = uVar4;
    puVar3[1] = uVar2;
    puVar3[2] = uVar4;
    uVar1 = func_0010BB14(0x20000);
    if (uVar1 < (puVar3[1] + *puVar3) - 1) {
      if ((*puVar3 < uVar4) || (uVar4 = func_0010BB14(0x30000), uVar4 < (puVar3[1] + *puVar3) - 1))
      {
        uVar5 = 2;
      }
      else {
        uVar5 = 1;
      }
    }
    else {
      uVar5 = 0;
    }
    *(undefined1 *)(puVar3 + 4) = uVar5;
  }
  param_1[7] = puVar3;
  param_1[8] = param_1[6];
  param_1[9] = puVar3;
  return param_1;
}

