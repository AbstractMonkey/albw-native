/* USA 003AB344 (EU 003AB320): replaces the matched source work8/lead/matched_1020/003AB344.c, which
 * stores the fifth argument of 0018EDF8 into its own lv[0] (the ARM `str r2, [sp]` of the outgoing
 * stack word) and declares the callee as (u, u, u, u, float, float), so on x86 that slot carries the
 * float x3 (the bits of +0x3D4 + bss_00747824[1]) and a stray x2 follows. The ARM passes five words:
 * EU 3AB3D8..3AB3FC r0 = [this+4]+0x2CC, r1 = sp+4 (the Vec3 below), r2 = [this+4]+0x3E8,
 * r3 = (s8 +0xC) >= 2, [sp] = (s8 +0xC) == 0 (moveq/movne r2 #1/#0; str r2, [sp]). 0018EDF8 (EU
 * 0018EDF8, Ghidra text with PARAM param_5 Stack[0x0]:4) reads that word at sp+0x328 into r5 and adds
 * DAT_0018EF28 when it is nonzero, so the float bits made that addition depend on x3 instead of
 * the flag. The Vec3 is entry +0xC, +0x1C, +0x2C of the selected table row, its y then overwritten
 * by the float sum (vstr s0, [sp, #8]). albw-decomp-ai dropped this match in its 2026-11-28
 * relocation/arity audit. Confidence: high (instruction-level). */
#pragma diag_suppress 513,144,167,147,120,191,1293,174,177,550,940,1,186,111,68,1296,230,1295,2523
#pragma diag_warning 188

extern char bss_00747824[];
/* as defined in native/core/math_mtx.c (Matrix34 copy; the ARM's third register r2 is a leftover
 * the callee never reads) and native/gameplay/func_004CEAF0.c */
extern unsigned func_001151EC(void *dst, const void *src);
extern int func_004CEAF0(int obj);
/* the compiled definition (ghidra_fallback/.../func_0018EDF8.c): (undefined4, float *, uint, int, int) */
extern int func_0018EDF8(unsigned, float *, unsigned, int, int);
void func_003AB344(unsigned a0)
{
  float vec[3];
  unsigned obj, row, tbl, idx;
  int mode;

  unsigned model = *(unsigned *)((char *)a0 + 0x34);  /* r0, read once (EU 3AB328) */
  *(unsigned *)((char *)model + 0x164) |= 0x40000000;
  obj = *(unsigned *)((char *)a0 + 4);
  idx = *(unsigned *)((char *)obj + 0x8F4);
  tbl = *(unsigned *)((char *)*(unsigned *)((char *)*(unsigned *)((char *)obj + 0x8D4) + 0x24) + 0x14);
  func_001151EC((char *)model + 0x80, (char *)tbl + ((idx + (idx << 1)) << 4));
  func_004CEAF0((int)*(unsigned *)((char *)a0 + 0x34));
  if (*(unsigned char *)((char *)a0 + 0x38) == 0)
    return;
  *(unsigned char *)((char *)a0 + 0x38) = 0;
  obj = *(unsigned *)((char *)a0 + 4);
  idx = *(unsigned *)((char *)obj + 0x8F4);
  tbl = *(unsigned *)((char *)*(unsigned *)((char *)*(unsigned *)((char *)obj + 0x8D4) + 0x24) + 0x14);
  row = tbl + ((idx + (idx << 1)) << 4);
  ((unsigned *)vec)[0] = *(unsigned *)((char *)row + 0xC);
  ((unsigned *)vec)[1] = *(unsigned *)((char *)row + 0x1C);
  ((unsigned *)vec)[2] = *(unsigned *)((char *)row + 0x2C);
  obj = *(unsigned *)((char *)a0 + 4);
  vec[1] = *(float *)((char *)obj + 0x3D4) + *(float *)((char *)(unsigned)bss_00747824 + 4);
  mode = *(signed char *)((char *)a0 + 0xC);
  obj = *(unsigned *)((char *)a0 + 4);
  *(unsigned *)((char *)a0 + 0x3C) =
      (unsigned)func_0018EDF8(*(unsigned *)((char *)obj + 0x2CC), vec, *(unsigned *)((char *)obj + 0x3E8),
                              mode >= 2, mode == 0);
}
