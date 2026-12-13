#pragma once

/* A dancing stick figure on a disco floor (pure C, previewable with tools/preview.c) */

#include <stdint.h>

#include "screen.h"

#define DANCE_W SCR_W
#define DANCE_H SCR_H

/* ms since the dance started (rounded down to the stop-motion step, DANCE_STEP_MS in dance.c) */
void dance_set_time(int64_t ms);

/* Draw rows [y0, y1) into `strip` (DANCE_W pixels per row, RGB565 in panel byte order) */
void dance_render(uint16_t* strip, int y0, int y1);
