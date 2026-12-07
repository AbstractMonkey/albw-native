/* PICA fog register commands in a command list (pure: no GL, no game memory).
 *
 * The game's per-material draw (001708A0) and a few other draw callbacks write the fog registers as
 * raw command words among native markers: 0xE0 (byte 0 = fog mode, byte 2 bit 16 = z flip), 0xE1
 * (colour), 0xE6 (LUT index) and 0xE8..0xEF (LUT data). The renderer runs only native markers, so
 * sdk/h3d.c (h3d_translate_fog) finds those commands with this walker and records them as ROP_FOG.
 *
 * The walk follows the hardware layout: command headers on 8-byte boundaries, a header word {param,
 * header} followed by `count` extra parameters and padded to an even word count. A 2-word native
 * marker {token, mark} is skipped as one unit; anything else that is not a well-formed command is
 * skipped 8 bytes at a time. A command is a fog command when every register it writes is a fog
 * register and, for 0xE0, its byte mask leaves byte 1 (the combiner buffer bits, not fog) and byte 3
 * alone. A run is a maximal sequence of consecutive fog commands; zero padding between them does
 * not end a run. */
#ifndef ALBW_FOGCMD_H
#define ALBW_FOGCMD_H

#include <stdint.h>

typedef struct {
    uint32_t first;   /* word index of the run's first command */
    uint32_t end;     /* word index after the run's last command (and its padding word) */
    uint32_t ncmd;    /* fog commands in the run */
} FogRun;

/* the register written by word k (0 = the header's own parameter) of the command at w[0..1] */
static inline uint32_t fogcmd_reg(uint32_t header, uint32_t k) {
    return (header >> 31) ? (header & 0xFFFF) + k : (header & 0xFFFF);
}

/* 1 when the command with this header only writes fog registers (see above) */
int fogcmd_is_fog(uint32_t header);

/* Next run at or after word *pos of w[0..n) (*pos must be even: the walk keeps 8-byte alignment
 * relative to w). Fills *run and sets *pos to run->end; returns 0 (and *pos = n) when there is
 * none. `mark` is the second word of a native marker (RENDER_MARK). */
int fogcmd_next_run(const uint32_t *w, uint32_t n, uint32_t *pos, uint32_t mark, FogRun *run);

/* Call fn(ctx, reg, value, byte mask) for every register write of the run's commands, in order. */
void fogcmd_writes(const uint32_t *w, const FogRun *run, uint32_t mark,
                   void (*fn)(void *ctx, uint32_t reg, uint32_t value, uint32_t mask), void *ctx);

#endif
