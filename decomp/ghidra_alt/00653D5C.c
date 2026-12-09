#include "ghidra_types.h"

extern int func_0051C8D0(int param_1);
extern int func_0058D6D0(int param_1);
extern int * ALBW_GP DAT_00653d78;

// USA 00653D5C <- EU 00653D34 (Ghidra, non-matching)
// GLOBAL DAT_00653d78 int *

undefined4 func_00653D5C(int param_1)

{
  int *piVar1;
  int iVar2;
  undefined4 uVar3;
  
  piVar1 = DAT_00653d78;
  iVar2 = func_0058D6D0(*DAT_00653d78);
  if (iVar2 == 0) {
    if (*(char *)(param_1 + 0x9d4) == '\0') {
      *(undefined1 *)(param_1 + 0x9d4) = 1;
      func_0051C8D0(*piVar1);
    }
    uVar3 = 0;
  }
  else {
    uVar3 = 1;
  }
  return uVar3;
}

