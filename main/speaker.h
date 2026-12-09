#pragma once
#include <stdint.h>

/* Mode 2: Bluetooth speaker. Classic BT A2DP sink "st-cousin" (no PIN), SBC → I2S to the MAX98357A.
 * AVRCP: the phone's volume slider sets our volume, track title / artist come from the phone,
 * long press = play / pause. Wi-Fi stays off in this mode (RAM, and no radio sharing with the audio). */
void speaker_start(void);
void speaker_render(int64_t now, uint16_t* strip, int y0, int y1);
void speaker_long(void);
