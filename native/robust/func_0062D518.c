/* USA 0062D518 <- EU 0062D4F0: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 62D51C mvnge r2, #0 and
 * EU 62D52C mvn r2, #0 both reach the blx at EU 62D534.
 * Verified against EU 0062D4F0-0062D5B4: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_0062D518(char *self) {
    return albw_npc_walk_enter(self);
}
