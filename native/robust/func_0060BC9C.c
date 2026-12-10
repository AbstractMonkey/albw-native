/* USA 0060BC9C <- EU 0060BC74: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 60BCA0 mvnge r2, #0 and
 * EU 60BCB0 mvn r2, #0 both reach the blx at EU 60BCB8.
 * Verified against EU 0060BC74-0060BD38: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_0060BC9C(char *self) {
    return albw_npc_walk_enter(self);
}
