/* compilefix: USA 00232F40 (EU 00232F40), Ghidra-derived (build/ghidra_analyzed4).
 * Failed to compile: operand of type 'float' cannot be cast to a pointer type
 * Fixed (each an exact C form of the ARM operation; the rest is the converted Ghidra text):
 *  - (T *)<float expr> -> (T *)CF_FBITS(expr): 32-bit copy of the float (vmov/vstr), never a conversion [1]
 * Confidence: high for the fixes (each class checked against the EU disassembly on sample sites);
 * the function body otherwise has the fidelity of the Ghidra output (bare `return;` exits of
 * functions retyped non-void return 0, as the converter does). */
#include "ghidra_types.h"
#include "compilefix.h"

extern int func_0010C0B8(int param_1);
extern int func_0010EEE0(int param_1);
extern int func_001B7E40(float *param_1,int param_2);
extern int func_004CF600(int param_1,float *param_2,int param_3);
extern int DAT_00233094;
extern undefined4 DAT_00233098;
extern int DAT_0023309c;
extern int DAT_002330a0;

// USA 00232F40 <- EU 00232F40 (Ghidra, non-matching)
// GLOBAL DAT_00233094 int
// GLOBAL DAT_00233098 undefined4
// GLOBAL DAT_0023309c int
// GLOBAL DAT_002330a0 int

/* mapRoomVis_Update: worker thread updates per-model room-visibility (+0x35 hidden) via model_InFrustum (004CF600). */
undefined4 func_00232F40(int vis_mgr)

{
  byte front_buf_idx;
  float model_bits;
  int in_frustum;
  int swap_cs;
  float entry_idx_bits;
  float *room_entry;
  int model_cs;
  float entry_count_bits;
  float *back_buf;
  
  swap_cs = vis_mgr + 0xb8e8;
  func_0010C0B8(swap_cs);
  front_buf_idx = *(byte *)(DAT_00233094 + vis_mgr);
  func_0010EEE0(swap_cs);
  back_buf = (float *)(vis_mgr + 0x10 + (int)(short)(1 - (ushort)front_buf_idx) * (int)(short)DAT_00233098 * 4
                    );
  if ((*(char *)((int)back_buf + 0x7d) != '\0') && (*(char *)(DAT_0023309c + (int)back_buf) != '\0')) {
    model_cs = vis_mgr + 0xb8cc;
    entry_count_bits = back_buf[0x583];
    entry_idx_bits = 0.0;
    if (0 < (int)ALBW_AS_U32(entry_count_bits)) {
      do {
        if ((uint)ALBW_AS_U32(entry_idx_bits) < (uint)ALBW_AS_U32(back_buf[0x583])) {
          room_entry = (float *)((int)ALBW_AS_U32(back_buf[0x585]) + (int)ALBW_AS_U32(entry_idx_bits) * 0x38);
        }
        else {
          room_entry = (float *)CF_FBITS(back_buf[0x585]);
        }
        model_bits = 0.0;
        if (*(char *)(room_entry + 0xd) != '\0') {
          model_bits = room_entry[0xc];
        }
        if ((*(char *)(room_entry + 0xd) != '\0' && model_bits != 0.0) &&
           (*(char *)((int)room_entry + 0x36) == '\0')) {
          if (model_cs != 0) {
            func_0010C0B8(model_cs);
          }
          in_frustum = func_004CF600((int)ALBW_AS_U32(room_entry[0xc]),room_entry,(int)(back_buf + 0x563));
          *(byte *)((int)room_entry + 0x35) = (byte)in_frustum ^ 1;
          if (model_cs != 0) {
            func_0010EEE0(model_cs);
          }
        }
        entry_idx_bits = ALBW_AS_F32(((int)ALBW_AS_U32(entry_idx_bits) + 1));
      } while ((int)ALBW_AS_U32(entry_idx_bits) < (int)ALBW_AS_U32(entry_count_bits));
    }
    *(undefined1 *)((int)back_buf + 0x1609) = 0;
    *(undefined1 *)(back_buf + 0x582) = 1;
    func_001B7E40(back_buf,model_cs);
    if (*(char *)(DAT_002330a0 + vis_mgr) != '\0') {
      func_0010C0B8(swap_cs);
      back_buf[0x1706] = *(float *)(vis_mgr + 0xb8c8);
      return func_0010EEE0(swap_cs);
    }
  }
  return 0;
}

