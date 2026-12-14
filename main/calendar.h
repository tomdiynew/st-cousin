#pragma once
#include <stdint.h>

/* Mode 3, calendar: four views (Today, Month, 5-day weather, To-do), left/right = previous/next view */
void calendar_render(int64_t now_ms, uint16_t* strip, int y0, int y1);
void calendar_long(void);
void calendar_step(int dir);  // left -1 / right +1 / back 0 = home
