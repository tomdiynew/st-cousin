#pragma once

/* Menu card "Alarms": the alarms and the countdown timer on the board's own screen.
 * List  : < > choose, OK open, Back menu.   One key: short next, long open, double menu.
 * Alarm : OK next field, < > change, Back save + list (hour, minute in 5 min steps, repeat, on/off, delete).
 * Timer : < > minutes, OK start / stop, Back list.
 * The web page (Alarms tab) can still do everything, incl. labels and odd minutes. */
#include <stdbool.h>
#include <stdint.h>

void alarm_ui_open(void);
bool alarm_ui_key(int ev);  // false = leave
void alarm_ui_render(int64_t now_ms, uint16_t* strip, int y0, int y1);
