/* USA 00633F54 <- EU 00633F2C: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 633F58 mvnge r2, #0 and
 * EU 633F68 mvn r2, #0 both reach the blx at EU 633F70.
 * Verified against EU 00633F2C-00633FF0: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_00633F54(char *self) {
    return albw_npc_walk_enter(self);
}
