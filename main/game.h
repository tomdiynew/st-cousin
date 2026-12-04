#pragma once
#include <stdint.h>

/* Mode 5: NES emulator (main/game.c) */
void game_start(void);
void game_render(int64_t now, uint16_t* strip, int y0, int y1);
void game_press_start(void);  // long press: tap START
int  game_frames(void);
