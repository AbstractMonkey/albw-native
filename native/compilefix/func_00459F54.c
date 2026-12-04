/* USA 00459F54 (EU 00459F2C): replaces the matched source work8/lead/matched_1020/00459F54.c, which
 * calls func_0045A090(r0, t2) with `r0` never assigned. armcc leaves the incoming r0 (this) untouched up
 * to the call (EU 459F54 `bleq 45A068`, r0 = this, r1 = 2), so the bytes match; clang reads garbage, and
 * 0045A090 got a garbage this whenever the byte at +0x1A4 is 2. Pass a0. albw-decomp-ai dropped this
 * match in its 2026-11-28 relocation/arity audit. Confidence: high (instruction-level). */
typedef unsigned int u32;
#pragma diag_suppress 513,144,167,147,120,191,1293,174,177,550,940,1,186,111,68,1296,230,1295,2523
#pragma diag_warning 188

extern char data_007139C0[];
extern unsigned func_0045A090(unsigned, unsigned);
extern void func_0066D544(unsigned, unsigned);
extern unsigned func_0012C718(unsigned, unsigned);
extern unsigned func_002317C0(unsigned, float, unsigned, unsigned, unsigned);
extern unsigned func_0066E58C(unsigned, unsigned);
extern void func_004576CC(unsigned, unsigned, unsigned);
/* State & animation slot transition:
 * self+0x134 AnimSlotCtl (002317C0 play), +0x1A0 StateMgr (+0x1A4 cur_state, 0066D544 changeState),
 * +0x1C4 flag_obj, +0x1E4[3] slot ptrs (+0x214 slot_idx, +0x230 next_slot_idx), StateFlag{+0xD mode, +0xE state} */
void func_00459F54(unsigned self)
{
  unsigned h901, cur_state, slot_idx, slot_ptr, cur_slot, slot_mode, t10;
  unsigned t11, anim_set, anim_ctl, next_slot_idx, t16, next_slot_ptr, flag_obj, flag_mode;
  unsigned t23;
  *(unsigned *)((char *)self + 0x1FC) = *(unsigned *)((char *)(unsigned)data_007139C0 + 4);
  cur_state = *(signed char *)((char *)self + 0x1A4);
  if (cur_state == 0) goto L2;
  if (cur_state == 2) {
    func_0045A090(self, cur_state);
  }
  goto L3;
L2:;
  func_0066D544(self + 0x1A0, 1);
L3:;
  slot_idx = *(unsigned *)((char *)self + 0x214);
  slot_ptr = self + 0x1E4;
  if (slot_idx < 3) {
    h901 = self + 0x1E4;
    slot_ptr = h901 + (slot_idx << 2);
  }
  cur_slot = *(unsigned *)((char *)slot_ptr);
  slot_mode = *(signed char *)((char *)cur_slot + 0xD);
  if (slot_mode == 1) goto L6;
  if (slot_mode != 3) goto L7;
  if (*(unsigned char *)((char *)cur_slot + 0xE) != 3) goto L7;
L6:;
  t10 = self + 0x1E4;
  t11 = t10;
  if (slot_idx < 3) {
    t11 = t10 + (slot_idx << 2);
  }
  func_0012C718(*(unsigned *)((char *)t11), t11);
L7:;
  anim_set = *(unsigned *)((char *)self + 0x1C);
  anim_ctl = self + 0x134;
  *(unsigned *)((char *)self + 0x13C) = anim_set;
  *(unsigned short *)((char *)anim_ctl + 2) = 0x1E;
  *(unsigned short *)((char *)anim_ctl) = 0;
  ((unsigned (*)(unsigned, float, unsigned, unsigned, unsigned))func_002317C0)(anim_ctl, 1.0f, 0, 0x1E, anim_set);
  next_slot_idx = *(unsigned *)((char *)self + 0x230);
  t16 = self + 0x1E4;
  next_slot_ptr = t16;
  if (next_slot_idx < 3) {
    next_slot_ptr = t16 + (next_slot_idx << 2);
  }
  func_0066E58C(*(unsigned *)((char *)next_slot_ptr) + 0xC8, 0xF);
  flag_obj = *(unsigned *)((char *)self + 0x1C4);
  flag_mode = *(unsigned char *)((char *)flag_obj + 0xD);
  if ((flag_mode == 0) && (*(unsigned char *)((char *)flag_obj + 0xE) == 0)) {
    t23 = 1;
    *(unsigned char *)((char *)flag_obj + 0xE) = t23;
  }
  func_004576CC(self, 0, 0);
  return;
}
