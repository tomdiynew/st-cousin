#pragma once

#include "modes.h"

/* Cards: the modes, then "Settings" (QR code of the web page; not a mode, nothing restarts) */
#define MENU_SETTINGS MODE_COUNT
#define MENU_LIGHTS   (MODE_COUNT + 1)  // LED strip settings on the screen (lights_ui.c)
#define MENU_ALARMS   (MODE_COUNT + 2)  // alarms + countdown timer on the screen (alarm_ui.c)
#define MENU_COUNT    (MODE_COUNT + 3)
/* Main menu: the modes as cards in a row; the picked one sits big in the middle, its neighbours peek in at the
 * sides, and moving slides the row (wraps around). */
#include <stdbool.h>
#include <stdint.h>

void menu_open(int sel);  // show with `sel` picked, no animation
void menu_step(int dir);  // +1 next / -1 previous, slides
int  menu_sel(void);      // picked mode 0..MODE_COUNT-1
void menu_tick(int64_t now_ms);  // once per frame, before the strips
void menu_render(int running, bool four_keys, uint16_t* strip, int y0, int y1);  // running = mode marked "now", -1 = none
