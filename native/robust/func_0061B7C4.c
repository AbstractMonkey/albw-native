/* USA 0061B7C4 <- EU 0061B79C: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 61B7C8 mvnge r2, #0 and
 * EU 61B7D8 mvn r2, #0 both reach the blx at EU 61B7E0.
 * Verified against EU 0061B79C-0061B860: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_0061B7C4(char *self) {
    return albw_npc_walk_enter(self);
}
