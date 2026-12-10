/* USA 0060F82C <- EU 0060F804: NPC walk-enter template (51 instances, robust_npc_walk.h, BOOT_LOG 228).
 * Ghidra dropped r2 = -1 of the animation virtual (vtable +0xAC): EU 60F830 mvnge r2, #0 and
 * EU 60F840 mvn r2, #0 both reach the blx at EU 60F848.
 * Verified against EU 0060F804-0060F8C8: the template's 49 instructions (branch / bl offsets
 * masked), pool word 007124F0, callees 00111A64 and 004BFF38 (= USA 004BFF60). Confidence: high. */
#include "robust_npc_walk.h"

uint32_t func_0060F82C(char *self) {
    return albw_npc_walk_enter(self);
}
