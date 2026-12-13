#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Mode "Eye Care": the LED strip becomes a steady, flicker-free reading lamp in a warm white
 * (colour temperature + brightness from the settings, saved), and every 20 minutes the screen asks
 * for a 20-second look into the distance (the 20-20-20 rule; g_set.eye_rem: 0 off, 1 screen + soft chime, 2 screen).
 * Keys: left / right = brightness -/+ 10 %, OK long = next colour temperature; during a break any key skips it. */
#define EYE_K_COUNT 5
extern const uint32_t    EYE_K_RGB[EYE_K_COUNT];   // 0xRRGGBB of each colour temperature
extern const char* const EYE_K_NAME[EYE_K_COUNT];  // "3000 K soft warm"

void eye_start(void);
void eye_render(int64_t now_ms, uint16_t* strip, int y0, int y1);
void eye_long(void);
void eye_step(int dir);
bool eye_key(int ev);
