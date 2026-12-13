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

/* Rows at the bottom hidden by the enclosure (user, 2026-12-13: the calendar's holiday line was half covered,
 * about 14 px). Everything that matters is laid out above SCR_VIS_H; backgrounds still fill to SCR_H. */
#define SCR_CUT_B 14
#define SCR_VIS_H (SCR_H - SCR_CUT_B)

/* The panel's corners are rounded (radius ~44 px, user 2026-12-13: the calendar's "WED" just touched it).
 * Keep text near the top corners SCR_EDGE px in from the sides; edge bars: gfx_top_bar / gfx_round_frame. */
#define SCR_CORNER_R 44
#define SCR_EDGE     24
