/* USA 0061F2E4 <- EU 0061F2BC: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 61F2E8 mvnge r2, #0 and
 * EU 61F2F8 mvn r2, #0 both reach the blx at EU 61F300.
 * Verified against EU 0061F2BC-0061F380: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_0061F2E4(char *self) {
    return albw_npc_walk_enter(self);
}
