/* USA 00273B3C (EU 00273B64): update a moving map actor's model opacity.
 * The two ARM tail calls (00273C48 and 00273CC8) pass alpha in s0. The
 * converted calls omit it, so Model::setAlpha can store zero and hide the
 * model while the actor's collision remains active.
 */
#include "../route/route.h"

extern uint32_t data_0070C8E0[], data_0070FB60[];
int func_00581C5C(int manager);

uint32_t func_00273B3C(uint32_t actor_addr, uint32_t unused)
{
    (void)unused;
    const char *actor = GPTR_TO(const char, actor_addr);
    uint8_t skip = RF(actor, 0x476, uint8_t);
    if (skip)
        return skip;

    char *model = RP(actor, 0x40C);
    RF(model, 0x158, float) = 1.0f;

    const char *rail = RP(actor, 0x414);
    const float *room = NULL;
    if (rail && RF(rail, 0x68, int8_t) != 1 && RF(rail, 0x68, int8_t) != 2 &&
            !RF(rail, 0x39, uint8_t)) {
        room = GPTR_TO(const float, (uint32_t)func_00581C5C((int)data_0070C8E0[0]));
    }

    const float *position = (const float *)(actor + 0x3D0);
    float alpha = 1.0f;
    if (!room || !(room[1] <= position[0] && position[0] <= room[4] &&
                   room[2] <= position[1] && position[1] <= room[5] &&
                   room[3] <= position[2] && position[2] <= room[6])) {
        const char *player_position = RP(RP(data_0070FB60, 0), 0x1C);
        float height = position[1] - RF(player_position, 4, float);
        int32_t height_bits;
        memcpy(&height_bits, &height, sizeof(height_bits));
        /* EU 00273C6C compares the signed float representation against 5.0f. */
        if (height_bits > 0x40A00000) {
            float fade = (height - 5.0f) * 0.2f;
            if (fade < 0.0f)
                fade = 0.0f;
            else if (fade > 1.0f)
                fade = 1.0f;
            alpha = 1.0f - fade;
        }
    }

    return RVFN(uint32_t (*)(void *, int, float), model, 0x18)(model, 0, alpha);
}
