/* USA 00635CA8 <- EU 00635C80: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 635CAC mvnge r2, #0 and
 * EU 635CBC mvn r2, #0 both reach the blx at EU 635CC4.
 * Verified against EU 00635C80-00635D44: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_00635CA8(char *self) {
    return albw_npc_walk_enter(self);
}
