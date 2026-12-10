/* USA 003103B4 <- EU 00310390 (stage-2 Ghidra text): NpcShopManKinSta (Mother Maiamai) absorb /
 * spit-out state enter, with the dropped third argument of the animation virtual (vtable +0xAC)
 * restored (CLASS dropped arguments of an indirect call, BOOT_LOG 129 / 228,
 * tools/indirect_args_scan.py). The ARM passes r2 = 0 on all three animation calls: EU 3103C0
 * (anim 5, absorb), EU 3104C4 `mov r2, #0` before the `cmp r0, #2` that selects anim 6 (EU 31051C)
 * or anim 4 (EU 3104D8) - one register write shared by both branches, which Ghidra kept for 6 and
 * dropped for 4, so the anim-4 call (the upgrade path: [this+0xAD8] != 2) handed the receiver a
 * stale stack word as its third argument and Mother Maiamai vanished from the moment the player
 * answered Yes until the item came back.
 * Rest of the function checked against EU 00310390-003105AC: [this+0xAE8] (u8) selects the absorb
 * branch; str 0 -> [this+0xAC4]; 00290208(*data_0070FB60) (pool 3105C0); the actor list
 * [*pool 3105B0 + 0x3DBC0, + 0x3DBC8) with the guarded static (pool 3105B4 / 3105BC / 3105C4,
 * __cxa_guard_acquire 00100174) and the per-actor vtable[0](actor, pool 3105C4) type test;
 * 0051434C (absorb, r9 = 1 keeps only that callee) / 005137BC; tail 00150A84(this, &{SafeString
 * vtable pool 3105B8, "SE_ShopManKinSta_VACUUM_PLAYER" / "SE_ShopManKinSta_VACUUM"}, 0) whose
 * result is returned. Callee prototypes as the linked definitions (native/runtime/cxxabi.c
 * 00100174 __cxa_guard_acquire(uint32_t *); Ghidra `undefined4 f(int)` 00290208 / 005137BC /
 * 0051434C; native/framework 00150A84). The animation virtual is called through a typed
 * three-argument pointer (albw_anim_fn), so a call that drops the third argument does not compile.
 * Confidence: high. */
#include "ghidra_types.h"

extern int func_00100174(uint32_t *param_1);
extern int func_00150A84(int *param_1,int *param_2,int param_3);
extern undefined4 func_00290208(int param_1);
extern undefined4 func_005137BC(int param_1);
extern undefined4 func_0051434C(int param_1);
/* vtable +0xAC: the animation virtual, (this, anim, arg) - r0..r2 on every ARM call site */
typedef void (*albw_anim_fn)(int *self, int anim, int arg);
extern int *DAT_003105b0;
extern uint *DAT_003105b4;
extern int DAT_003105b8;
extern undefined4 DAT_003105bc;
extern int *DAT_003105c0;
extern undefined4 *DAT_003105c4;
extern char s_SE_ShopManKinSta_VACUUM_003105e8[];
extern char s_SE_ShopManKinSta_VACUUM_PLAYER_003105c8[];

// USA 003103B4 <- EU 00310390 (Ghidra, non-matching)
// GLOBAL DAT_003105b0 int *
// GLOBAL DAT_003105b4 uint *
// GLOBAL DAT_003105b8 int
// GLOBAL DAT_003105bc undefined4
// GLOBAL DAT_003105c0 int *
// GLOBAL DAT_003105c4 undefined4 *
// GLOBAL s_SE_ShopManKinSta_VACUUM_003105e8 string
// GLOBAL s_SE_ShopManKinSta_VACUUM_PLAYER_003105c8 string

/* WARNING: Removing unreachable block (ram,0x0031048c) */

undefined4 func_003103B4(int *param_1)

{
  int *piVar1;
  uint *puVar2;
  int iVar3;
  undefined4 uVar4;
  int *piVar5;
  int iVar6;
  undefined4 *puVar7;
  undefined4 *puVar8;
  undefined4 *puVar9;
  _Alignas(8) unsigned char albw_frame[0x30];
  #define local_30 (*(int *)(albw_frame + 0x0))
  #define local_2c (*(char * *)(albw_frame + 0x4))
  uVar4 = DAT_003105bc;
  iVar3 = DAT_003105b8;
  puVar2 = DAT_003105b4;
  piVar1 = DAT_003105b0;
  if ((char)param_1[0x2ba] != '\0') {
    ((albw_anim_fn)*(code **)(*param_1 + 0xac))(param_1,5,0);
    piVar5 = DAT_003105c0;
    param_1[0x2b1] = 0;
    func_00290208(*piVar5);
    iVar6 = *piVar1;
    puVar9 = *(undefined4 **)(iVar6 + 0x3dbc8);
    for (puVar7 = *(undefined4 **)(iVar6 + 0x3dbc0); puVar7 != puVar9; puVar7 = puVar7 + 1) {
      puVar8 = (undefined4 *)*puVar7;
      if (((*puVar2 & 1) == 0) && (iVar6 = func_00100174((uint32_t *)DAT_003105b4), iVar6 != 0)) {
        *DAT_003105c4 = uVar4;
      }
      if ((puVar8 == (undefined4 *)0x0) ||
         (iVar6 = (**(code **)*puVar8)(puVar8,DAT_003105c4), iVar6 == 0)) {
        puVar8 = (undefined4 *)0x0;
      }
      if (puVar8 != (undefined4 *)0x0) {
        func_0051434C((int)puVar8);
      }
    }
    local_2c = s_SE_ShopManKinSta_VACUUM_PLAYER_003105c8;
    local_30 = iVar3;
    return func_00150A84(param_1,&local_30,0);
  }
  if (param_1[0x2b6] == 2) {
    ((albw_anim_fn)*(code **)(*param_1 + 0xac))(param_1,6,0);
  }
  else {
    ((albw_anim_fn)*(code **)(*param_1 + 0xac))(param_1,4,0);
  }
  iVar6 = *piVar1;
  puVar9 = *(undefined4 **)(iVar6 + 0x3dbc8);
  for (puVar7 = *(undefined4 **)(iVar6 + 0x3dbc0); puVar7 != puVar9; puVar7 = puVar7 + 1) {
    puVar8 = (undefined4 *)*puVar7;
    if (((*puVar2 & 1) == 0) && (iVar6 = func_00100174((uint32_t *)DAT_003105b4), iVar6 != 0)) {
      *DAT_003105c4 = uVar4;
    }
    if ((puVar8 == (undefined4 *)0x0) ||
       (iVar6 = (**(code **)*puVar8)(puVar8,DAT_003105c4), iVar6 == 0)) {
      puVar8 = (undefined4 *)0x0;
    }
    if (puVar8 != (undefined4 *)0x0) {
      func_005137BC((int)puVar8);
    }
  }
  local_2c = s_SE_ShopManKinSta_VACUUM_003105e8;
  local_30 = iVar3;
  return func_00150A84(param_1,&local_30,0);
}
