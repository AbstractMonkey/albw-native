/* Wave 3C sound-effect rumble observer: wraps nw::snd::SoundArchivePlayer::detail_SetupSoundImpl
 * (USA 0040A7EC) via native/wraps.txt without touching game code or introducing any saved state.
 * Keeps zero global/static mutable state (native/sdk/rumble_sfx.o produces 0 ssmap ranges). */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "../platform/rumble_hooks.h"

uint32_t func_0040A7EC__decomp(uint32_t player, uint32_t handle, uint32_t sound_id,
                               uint32_t ambient_info, uint32_t actor, int32_t hold_flag,
                               uint32_t start_info);
uint32_t func_0056CAD4(uint32_t archive, uint32_t sound_id);   /* SoundArchive::GetItemLabel */
uint32_t func_0056CB18(uint32_t archive, uint32_t sound_id);   /* SoundArchive::GetSoundType (2=stream) */

uint32_t func_0040A7EC(uint32_t player, uint32_t handle, uint32_t sound_id,
                       uint32_t ambient_info, uint32_t actor, int32_t hold_flag,
                       uint32_t start_info) {
    uint32_t r = func_0040A7EC__decomp(player, handle, sound_id, ambient_info, actor, hold_flag, start_info);
    if (r == 0u && player >= 0x10000u) {
        uint32_t archive = 0;
        memcpy(&archive, (const void *)(uintptr_t)(player + 4u), 4);
        if (archive >= 0x10000u && func_0056CB18(archive, sound_id) != 2u) {
            uint32_t lbl = func_0056CAD4(archive, sound_id);
            if (lbl >= 0x10000u) rumble_hooks_sfx_name((const char *)(uintptr_t)lbl);
        }
    }
    return r;
}
