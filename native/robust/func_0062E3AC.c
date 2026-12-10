/* USA 0062E3AC <- EU 0062E384: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 62E3B0 mvnge r2, #0 and
 * EU 62E3C0 mvn r2, #0 both reach the blx at EU 62E3C8.
 * Verified against EU 0062E384-0062E448: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_0062E3AC(char *self) {
    return albw_npc_walk_enter(self);
}
