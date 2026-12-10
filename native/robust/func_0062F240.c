/* USA 0062F240 <- EU 0062F218: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 62F244 mvnge r2, #0 and
 * EU 62F254 mvn r2, #0 both reach the blx at EU 62F25C.
 * Verified against EU 0062F218-0062F2DC: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_0062F240(char *self) {
    return albw_npc_walk_enter(self);
}
