#pragma once

/* Games mode: a 2x2 picker with four small games (Dino, Snake, Bricks, Blocks).
 * Four keys: < > choose / steer, OK play / action, Back pause -> games -> menu.
 * One key: short = next game, long = play, press = action, double click = back. Best scores in NVS. */
#include <stdbool.h>
#include <stdint.h>

void games_start(void);
void games_render(int64_t now_ms, uint16_t* strip, int y0, int y1);
bool games_key(int ev);  // see mode_def_t.on_key
