/* USA 006106C0 <- EU 00610698: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 6106C4 mvnge r2, #0 and
 * EU 6106D4 mvn r2, #0 both reach the blx at EU 6106DC.
 * Verified against EU 00610698-0061075C: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_006106C0(char *self) {
    return albw_npc_walk_enter(self);
}
