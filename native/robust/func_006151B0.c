/* USA 006151B0 <- EU 00615188: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 6151B4 mvnge r2, #0 and
 * EU 6151C4 mvn r2, #0 both reach the blx at EU 6151CC.
 * Verified against EU 00615188-0061524C: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_006151B0(char *self) {
    return albw_npc_walk_enter(self);
}
