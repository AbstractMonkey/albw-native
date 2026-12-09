#include "ghidra_types.h"

extern int func_005841A8(int param_1,undefined4 param_2,int *param_3);
extern int func_006535CC(int *param_1,int *param_2,int *param_3,undefined1 param_4,uint param_5, undefined2 param_6);
extern int * ALBW_GP DAT_00526e7c;
extern undefined4 * ALBW_GP DAT_00526e80;
extern int DAT_00526e84;
extern int DAT_00526e88;

// USA 00526DA4 <- EU 00526D7C (Ghidra, non-matching)
// GLOBAL DAT_00526e7c int *
// GLOBAL DAT_00526e80 undefined4 *
// GLOBAL DAT_00526e84 int
// GLOBAL DAT_00526e88 int

undefined4 func_00526DA4(int param_1,int param_2)

{
  undefined4 *puVar1;
  int iVar2;
  undefined4 *puVar3;
  int *piVar4;
  int iVar5;
  float fVar6;
  float fVar7;
  float fVar8;
  _Alignas(8) unsigned char albw_frame[0x20];
  #define local_20 (*(int *)(albw_frame + 0x0))
  puVar1 = DAT_00526e80;
  iVar5 = *DAT_00526e7c;
  if (iVar5 != 0) {
    puVar3 = (undefined4 *)func_005841A8(iVar5,*DAT_00526e80,*(int * ALBW_GP *)(DAT_00526e84 + iVar5));
    iVar2 = DAT_00526e88;
    if (*(undefined4 * ALBW_GP *)(iVar5 + 0x3dbc8) != puVar3) {
      do {
        piVar4 = (int *)*puVar3;
        if ((piVar4 != (int *)0x0) &&
           (fVar6 = *(float *)(param_1 + 0x3d0) - ALBW_AS_F32(piVar4[0xf4]),
           fVar8 = *(float *)(param_1 + 0x3d4) - ALBW_AS_F32(piVar4[0xf5]),
           fVar7 = *(float *)(param_1 + 0x3d8) - ALBW_AS_F32(piVar4[0xf6]),
           (int)ALBW_AS_U32((fVar6 * fVar6 + fVar8 * fVar8 + fVar7 * fVar7)) < iVar2)) {
          if (param_2 != 0) {
            local_20 = *(int *)(param_1 + 0x2cc);
            func_006535CC(piVar4,&local_20,(int *)(param_1 + 0x3d0),*(undefined1 *)(param_1 + 0x4ca)
                          ,(int)*(short *)(param_1 + 0x30),0);
          }
          return 1;
        }
        puVar3 = (undefined4 *)func_005841A8(iVar5,*puVar1,puVar3 + 1);
      } while (*(undefined4 * ALBW_GP *)(iVar5 + 0x3dbc8) != puVar3);
    }
  }
  return 0;
}

