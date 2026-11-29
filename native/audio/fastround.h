/* lrintf on 32-bit ARM: one VFP instruction (vcvtr: round by the FPSCR mode, nearest), where bionic's
 * lrintf saves and restores the floating-point environment on every call (the mixer calls it per
 * sample: 1/5 of the sound thread on a Pixel 6). Other targets keep the library's lrintf. */
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>
#if defined(__arm__) && defined(__ARM_FP)
static inline long albw_lrintf_vfp(float x) {
    float t;
    __asm__("vcvtr.s32.f32 %0, %1" : "=t"(t) : "t"(x));
    int32_t r;
    memcpy(&r, &t, sizeof r);
    return r;
}
#define lrintf albw_lrintf_vfp
#endif
