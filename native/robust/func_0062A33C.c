/* USA 0062A33C <- EU 0062A314: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 62A340 mvnge r2, #0 and
 * EU 62A350 mvn r2, #0 both reach the blx at EU 62A358.
 * Verified against EU 0062A314-0062A3D8: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_0062A33C(char *self) {
    return albw_npc_walk_enter(self);
}
