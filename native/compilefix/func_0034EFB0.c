/* USA 0034EFB0 (merged-wall camera: pitch spring between the start angle +0x180 and the target
 * +0x30, in degrees): converted Ghidra text with one fix. The 360-degree wrap test compares the
 * float bits of (end - start) with 180.0f / -180.0f (vmov r1, s3; cmp; EU 0034EFB4..D0); Ghidra
 * wrote numeric conversions, (int)(d) and (uint)(d). On x86 (uint)(-1.0f) is 0xFFFFFFFF, so any
 * small drop of the target added 360 degrees: at corners the camera swung a full circle through
 * the ground (slot 1, 160bg). Confidence: high (EU code bytes). */
#include "ghidra_types.h"

extern undefined8 func_00114608(uint param_1,uint param_2);
extern float DAT_0034f04c;
extern int DAT_0034f050;
extern float DAT_0034f054;
extern float DAT_0034f058;
extern float DAT_0034f05c;
extern float DAT_0034f060;
extern float DAT_0034f064;

// USA 0034EFB0 <- EU 0034EF8C (Ghidra, non-matching)
// GLOBAL DAT_0034f04c float
// GLOBAL DAT_0034f050 int
// GLOBAL DAT_0034f054 float
// GLOBAL DAT_0034f058 float
// GLOBAL DAT_0034f05c float
// GLOBAL DAT_0034f060 float
// GLOBAL DAT_0034f064 float

undefined8 func_0034EFB0(int cam)

{
  uint start_vel_bits;
  uint in_fpscr;
  float start_deg;
  float t_or_scale;
  float target_deg;
  float start_vel_deg;
  float t3_minus_t2;
  float t2_minus_t;
  undefined8 result_angle;
  
  start_deg = (float)VectorUnsignedToFloat
                           (*(undefined4 *)(cam + 0x180),(byte)(in_fpscr >> 0x15) & 3);
  target_deg = (float)VectorUnsignedToFloat(*(undefined4 *)(cam + 0x30),(byte)(in_fpscr >> 0x15) & 3)
  ;
  start_deg = start_deg * DAT_0034f04c;
  target_deg = target_deg * DAT_0034f04c;
  /* wrap: the ARM code compares the float BITS of (end - start) with those of 180.0f (signed)
     and -180.0f (unsigned), i.e. end - start > 180 / < -180 degrees */
  if (target_deg - start_deg > 180.0f) {
    start_deg = start_deg + DAT_0034f054;
  }
  else if (target_deg - start_deg < -180.0f) {
    target_deg = target_deg + DAT_0034f054;
  }
  start_vel_bits = *(uint *)(cam + 0x18c);
  start_vel_deg = (float)VectorUnsignedToFloat(start_vel_bits,(byte)(in_fpscr >> 0x15) & 3);
  t_or_scale = DAT_0034f04c;
  if ((int)start_vel_bits < 0) {
    t_or_scale = start_vel_deg * DAT_0034f04c;
    start_vel_deg = t_or_scale - DAT_0034f054;
  }
  if ((int)start_vel_bits >= 0) {
    start_vel_deg = start_vel_deg * t_or_scale;
  }
  /* Cubic Hermite interpolation over normalized time t in [0, 1] */
  t_or_scale = (*(float *)(cam + 0x194) - *(float *)(cam + 0x184)) /
          (*(float *)(cam + 0x188) - *(float *)(cam + 0x184));
  t2_minus_t = t_or_scale * t_or_scale - t_or_scale;
  t3_minus_t2 = t2_minus_t * t_or_scale;
  t_or_scale = t_or_scale * t_or_scale - t3_minus_t2 * DAT_0034f060;
  result_angle = func_00114608((uint)ALBW_AS_U32((((start_deg - t_or_scale * start_deg) + t_or_scale * target_deg + (t3_minus_t2 - t2_minus_t) * start_vel_deg +
                               t3_minus_t2 * DAT_0034f05c) * DAT_0034f064)),start_vel_bits);
  return result_angle;
}

