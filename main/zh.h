#pragma once
#include <stdint.h>

#include "zh_ids.h"

/* Pre-rendered Chinese strings (tools/make_zh_texts.py) */
int  zh_width(int id);
int  zh_height(int id);
/* top-left at (x, y), blended over the strip rows [y0, y1) */
void zh_draw(int id, int x, int y, uint16_t color, uint16_t* strip, int y0, int y1);
/* centred on (cx, cy) */
void zh_draw_center(int id, int cx, int cy, uint16_t color, uint16_t* strip, int y0, int y1);
