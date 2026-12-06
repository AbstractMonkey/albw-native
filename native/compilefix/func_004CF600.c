/* compilefix: USA 004CF600 (EU 004CF5D8), model_InFrustum: bounding sphere (centre +0x140 through
 * the model matrix, radius +0x14C times the largest scale) against the culling frustum's planes.
 * Callers: mapRoomVis_Update 00232F40 and the render list 00233450, both only decide what is
 * DRAWN. Port change (BOOT_LOG 160v / review): the sphere is tested a little larger (radius x1.3
 * + 0.6 at the default ALBW_CULL_MARGIN=15) so models and map pieces are drawn before they reach
 * the screen edge instead of popping in on screen. The game's own frustum (003FB1D0) stays as in
 * the original, so on-screen checks of game logic are unchanged. ALBW_CULL_MARGIN=0: original. */
char *getenv(const char *name);
int atoi(const char *s);
static void albw_cull_slack(float *grow, float *add) {
    /* read each call (cheap): a cached static would be restored by save states */
    const char *e = getenv("ALBW_CULL_MARGIN");
    int pct = e ? atoi(e) : 15;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    *grow = 1.0f + 2.0f * (float)pct / 100.0f;
    *add = 4.0f * (float)pct / 100.0f;
}
#include "ghidra_types.h"

extern int func_00115074(float *param_1,float *param_2,float *param_3);

// USA 004CF600 <- EU 004CF5D8 (Ghidra, non-matching)

int func_004CF600(int model,float *world_mtx,int frustum)

{
  int plane_base;
  int plane_idx;
  float max_scale;
  _Alignas(8) unsigned char albw_frame[0x20];
  #define center_x (*(float *)(albw_frame + 0x0))
  #define center_y (*(float *)(albw_frame + 0x4))
  #define center_z (*(float *)(albw_frame + 0x8))
  if (*(int *)(model + 0x13c) < 0) {
    return *(int *)(model + 0x13c);
  }
  /* Transform local bounding-sphere centre (+0x140) into world space */
  func_00115074(&center_x,world_mtx,(float *)(model + 0x140));
  max_scale = *(float *)(model + 0x78);
  if (max_scale < *(float *)(model + 0x74)) {
    max_scale = *(float *)(model + 0x74);
  }
  if (max_scale <= *(float *)(model + 0x7c)) {
    max_scale = *(float *)(model + 0x7c);
  }
  float cull_grow, cull_add;
  albw_cull_slack(&cull_grow, &cull_add);
  plane_idx = 0;
  if (*(byte *)(frustum + 0x79) != 0) {
    do {
      plane_base = frustum + plane_idx * 0x10;
      if (*(float *)(model + 0x14c) * max_scale * cull_grow + cull_add <
          *(float *)(plane_base + 0x1c) * center_y + *(float *)(plane_base + 0x20) * center_z +
          *(float *)(plane_base + 0x24) + *(float *)(plane_base + 0x18) * center_x) {
        return 0;
      }
      plane_idx = plane_idx + 1;
    } while (plane_idx < (int)(uint)*(byte *)(frustum + 0x79));
  }
  return 1;
}

