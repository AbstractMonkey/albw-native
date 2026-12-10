/* USA 00636B3C <- EU 00636B14: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 636B40 mvnge r2, #0 and
 * EU 636B50 mvn r2, #0 both reach the blx at EU 636B58.
 * Verified against EU 00636B14-00636BD8: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_00636B3C(char *self) {
    return albw_npc_walk_enter(self);
}
