/* USA 00622CF0 <- EU 00622CC8: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 622CF4 mvnge r2, #0 and
 * EU 622D04 mvn r2, #0 both reach the blx at EU 622D0C.
 * Verified against EU 00622CC8-00622D8C: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_00622CF0(char *self) {
    return albw_npc_walk_enter(self);
}
