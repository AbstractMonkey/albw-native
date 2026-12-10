/* USA 00616EDC <- EU 00616EB4: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 616EE0 mvnge r2, #0 and
 * EU 616EF0 mvn r2, #0 both reach the blx at EU 616EF8.
 * Verified against EU 00616EB4-00616F78: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_00616EDC(char *self) {
    return albw_npc_walk_enter(self);
}
