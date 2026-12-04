#pragma once

/* Screen orientation of the drawn picture.
 *   0: portrait 240x280 (FPC connector at the bottom, as before)
 *   1: landscape 280x240, picture turned 90 degrees clockwise compared with portrait
 *   2: landscape 280x240, turned 90 degrees counter-clockwise
 * The panel itself is always 240x280; lcd.c turns its scan direction (MADCTL) to match. */
#ifndef SCREEN_ROTATION
#define SCREEN_ROTATION 1
#endif

#if SCREEN_ROTATION
#define SCR_W 280
#define SCR_H 240
#else
#define SCR_W 240
#define SCR_H 280
#endif
