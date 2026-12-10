/* USA 0061A930 <- EU 0061A908: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 61A934 mvnge r2, #0 and
 * EU 61A944 mvn r2, #0 both reach the blx at EU 61A94C.
 * Verified against EU 0061A908-0061A9CC: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_0061A930(char *self) {
    return albw_npc_walk_enter(self);
}
