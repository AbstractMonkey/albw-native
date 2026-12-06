/* compilefix: func_00605888, the converted stage-2 text (build/decomp/ghidra_fallback/ghidra_analyzed5_v4/006/func_00605888.c): an actor profile creator printed as
 * `void`; the ARM returns the new object (tools/void_creator_fix.py, BOOT_LOG 158). */
#include "ghidra_types.h"

extern int func_0010BAB4(undefined4 param_1);
extern int func_001AD594(undefined4 *param_1,uint *param_2);
extern undefined4 DAT_00605894;
extern int DAT_00605898;

// USA 00605888 <- EU 00605860 (Ghidra, non-matching)
// GLOBAL DAT_00605894 undefined4
// GLOBAL DAT_00605898 int

/* create_EnemyForestPoe: allocate, run Poe_ConstructShared (001AD594), install primary/secondary vtables. */
void *func_00605888(uint *create_arg)
{
  void *albw_ret = 0;
  undefined4 *raw_mem;
  int *poe;
  int secondary_vtable;
  
  raw_mem = (undefined4 *)func_0010BAB4(DAT_00605894);
  albw_ret = (void *)raw_mem;   /* the ARM returns the new object in r0 */
  if (raw_mem != (undefined4 *)0x0) {
    poe = (int *)func_001AD594(raw_mem,create_arg);
    secondary_vtable = DAT_00605898 + 0x84;
    *poe = DAT_00605898;
    poe[200] = secondary_vtable; /* +0x320 secondary vtable */
  }
  return albw_ret;
  return albw_ret;
}
