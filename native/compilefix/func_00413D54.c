/* compilefix: USA 00413D54 (EU 00413D34), the converted stage-2 text (build/decomp/ghidra_fallback/ghidra_analyzed5_v4/004/func_00413D54.c) with a GUARD that
 * the ARM does not have (port deviation, BOOT_LOG 159e): the sound archive reader built by
 * 0041297C stays empty (+4 = 0) when the archive block is not a loaded archive; the original
 * relies on it always being loaded and 0056C5EC then reads address 0xC. In the port the block is
 * not loaded at Game Over -> Quit game -> title (sound 0x10000A0 from 001DFB30): crash. Until the
 * sound data loading is fixed, such a start is skipped (logged once).
 * Second case (GitHub #34, Windows 11, EU ROM: Hyrule Castle, Impa leaving after the intro): the
 * archive is loaded but the sound index is past its info table, so 0056A2BC returns 0 and
 * 0056C5EC -> 0056A2F0 reads 0 + 0x14. The ARM checks nothing there either (EU 0056C5C4: bl
 * 0056A294, bl 0056A2C8 on its result), so the index / archive pair is wrong upstream, as in the
 * first case. sound_entry_ok() checks the exact two lookups 0056C5EC makes; a failing start is
 * skipped (that one sound is silent) and logged (first 8). Also used by 00411E2C. */
#include <stdio.h>
#include "ghidra_types.h"

extern int func_0041297C(int *param_1,int *param_2);
extern int func_004134E4(int *param_1,int *param_2,int param_3);
extern int func_00569AB8(int param_1,uint param_2,undefined4 *param_3);
extern int func_0056C424(int *param_1,uint param_2);
extern int func_0056C5EC(int param_1,uint *param_2,uint param_3,uint param_4);
extern int func_0056C9A4(int *param_1,uint param_2);
extern int func_0056A2BC(int param_1,uint param_2);   /* info table entry `index` (tag 0x4900) or 0 */
extern int func_0056A2F0(int param_1,uint param_2);   /* its sub-entry, or 0 */

/* the two lookups 0056C5EC makes on `reader` (0041297C's result) for sound `index`, sub-entry
 * `sub`: 0 when either fails, where the ARM code would read through a null pointer */
int albw_sound_entry_ok(const int *reader, uint index, uint sub, const char *who) {
    int info = reader[1] ? func_0056A2BC(reader[1], index) : 0;
    if (info && func_0056A2F0(info, sub)) return 1;
    static int logged;
    if (logged < 8) {
        logged++;
        fprintf(stderr, "snd: %s: sound %#x skipped: %s (port guard, BOOT_LOG 159e / 212)\n", who, index,
                !reader[1] ? "archive not loaded" : !info ? "index not in the archive's info table" : "no entry");
    }
    return 0;
}

// USA 00413D54 <- EU 00413D34 (Ghidra, non-matching)

int func_00413D54(int *param_1,uint param_2,int param_3,int *param_4)

{
  int *piVar1;
  int iVar2;
  _Alignas(8) unsigned char albw_frame[0x50];
  #define local_50 (*(uint *)(albw_frame + 0x0))
  #define local_4c (*(uint *)(albw_frame + 0x4))
  #define local_48 (*(undefined1 *)(albw_frame + 0x8))
  #define local_47 (*(undefined1 *)(albw_frame + 0x9))
  #define local_46 (*(undefined1 *)(albw_frame + 0xa))
  #define local_45 (*(undefined1 *)(albw_frame + 0xb))
  #define local_44 (*(undefined1 *)(albw_frame + 0xc))
  #define local_38 ((undefined4 *)(albw_frame + 0x18))
  #define local_30 (*(char *)(albw_frame + 0x20))
  #define aiStack_28 ((int *)(albw_frame + 0x28))
  #define aiStack_18 ((int *)(albw_frame + 0x38))
  func_0041297C(aiStack_18,param_1);
  if (!albw_sound_entry_ok(aiStack_18, param_2, 0, "00413D54"))   /* port guard: see header */
    return 0;
  local_48 = 0;
  local_47 = 0;
  local_46 = 0;
  local_45 = 0;
  local_44 = 0;
  func_0056C5EC((int)aiStack_18,&local_50,param_2,0);
  piVar1 = (int *)func_0056C424(param_4,local_50);
  iVar2 = 0;
  if (piVar1 != (int *)0x0) {
    local_38[0] = 0xffffffff;
    local_30 = '\0';
    func_00569AB8(param_3,local_50,local_38);
    func_004134E4(aiStack_28,piVar1,(int)local_30);
    iVar2 = func_0056C9A4(aiStack_28,local_4c);
  }
  return iVar2;
}

