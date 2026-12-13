#pragma once

/* Menu card "Lights": on/off, effect, brightness, when, speed of the LED strip on the board's screen.
 * Four keys: OK next row, < > change, Back save + menu. One key: short next row, long change, double done.
 * Brightness goes 10..100 %; the current cap (g_set.led_ma, set by power supply on the web page) still applies. */
#include <stdbool.h>
#include <stdint.h>

void lights_ui_open(void);
bool lights_ui_key(int ev);  // false = leave (settings saved)
void lights_ui_render(uint16_t* strip, int y0, int y1);
