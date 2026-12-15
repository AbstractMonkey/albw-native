#pragma once
#include "../platform/platform.h"

int albw_strip_active(void);
int albw_strip_preview(uint32_t layout);
int albw_strip_input(PlatInput *p, uint32_t edge, int field_ready);
uint32_t albw_menu_stick_edges(const PlatInput *p);
