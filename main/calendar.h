#pragma once
#include <stdint.h>

/* Mode 3, calendar: four views (Today, Month, 5-day weather, To-do), long press = next view */
void calendar_render(int64_t now_ms, uint16_t* strip, int y0, int y1);
void calendar_long(void);
