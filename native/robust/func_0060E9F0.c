/* USA 0060E9F0 <- EU 0060E9C8: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 60E9F4 mvnge r2, #0 and
 * EU 60EA04 mvn r2, #0 both reach the blx at EU 60EA0C.
 * Verified against EU 0060E9C8-0060EA8C: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_0060E9F0(char *self) {
    return albw_npc_walk_enter(self);
}
