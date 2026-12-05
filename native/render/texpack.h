#ifndef ALBW_TEXPACK_H
#define ALBW_TEXPACK_H
#include <stddef.h>
#include <stdint.h>
/* Replacement textures in the Citra/Azahar format (issues 1 and 4), e.g. Henriko Magnifico's 4K pack.
 * A pack is a folder of tex1_<w>x<h>_<CityHash64 of the texture's raw bytes>_<PICA format>_mip0.png files.
 * The folder: ALBW_TEXTURE_PACK=<dir>, else <data dir>/albw-port/texture-pack. <dir> may be the folder with
 * the PNGs or any folder above it (user/load/textures/<title id>/ as extracted from a pack zip). */

/* Replacement for the texture whose level-0 bytes are `raw` (size `rawsize`): malloc'ed RGBA8, first row = image
 * bottom (GL order), *ow x *oh; NULL when there is none. Free with free(). Synchronous: hash, file read and PNG
 * decode on the calling thread. */
uint8_t *texpack_load(int fmt, int w, int h, const void *raw, size_t rawsize, int *ow, int *oh);
int texpack_active(void);   /* 1 when a pack folder was found */

/* ---------------------------------------------------------------- asynchronous lookups (T2-4)
 * A worker thread does the hash, file read and PNG decode so a room change does not stall the frame on them.
 * The renderer queues a lookup when it uploads a texture (and draws the game's own texture meanwhile), then
 * drains finished replacements once a frame (render_frame_end) and uploads them. The worker never touches game
 * memory (texpack_request copies the bytes) nor GL, so save states need nothing from it: a finished result is
 * matched to its texture by the caller's (tag, seq) and dropped when the texture changed since.
 * ALBW_NO_ASYNC_TEXPACK=1: no worker; texpack_async_enabled() is 0 and the renderer calls texpack_load. */
enum {
    TEXPACK_SYNC = 0,     /* not queued (async off, queue full, shut down): call texpack_load instead */
    TEXPACK_QUEUED = 1,   /* queued: a hit comes back through texpack_poll (a miss never does) */
};
int texpack_async_enabled(void);   /* 1: a pack is active and ALBW_NO_ASYNC_TEXPACK is not set */
/* Queue a lookup of the texture whose level-0 bytes are raw[0..rawsize). The bytes are copied before this
 * returns: the caller's memory may change or go away at once. tag / seq come back with the result. */
int texpack_request(int fmt, int w, int h, const void *raw, size_t rawsize, uint64_t tag, uint32_t seq);
typedef struct {
    uint64_t tag;
    uint32_t seq;
    int w, h;          /* replacement size */
    uint8_t *rgba;     /* malloc'ed RGBA8, GL row order (like texpack_load); the caller frees it */
} TexpackResult;
int texpack_poll(TexpackResult *out);   /* 1: one finished replacement taken (FIFO), 0: none ready */
int texpack_pending(void);              /* lookups queued or running + results not yet polled */
void texpack_quiesce(void);             /* wait until the worker has no queued or running lookup */
void texpack_async_pause(int on);       /* hold the worker before its next lookup (tests, debugging) */
void texpack_shutdown(void);            /* stop and join the worker, drop queued lookups and unpolled results;
                                           later requests answer TEXPACK_SYNC (also run at exit) */
void texpack_shutdown_bounded(void);    /* bounded (~0.5 s) worker stop before _exit(0) (bypasses atexit) */
#endif
