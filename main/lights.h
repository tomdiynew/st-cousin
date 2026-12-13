#pragma once
#include <stdint.h>

/* WS2812B strip on BOARD_LED_STRIP that dances to the Christmas song.
 * song.c feeds the loudness of every decoded MP3 frame with the time it will actually be heard
 * (the I2S DMA buffer delays the sound), a 50 Hz task finds the beats and draws the strip.
 * No song playing = the strip fades out. Settings (g_set.led_*): on/off, pixel count, brightness. */
void lights_init(void);

/* rms: loudness of a frame (0..32767, before the volume), play_at_us: esp_timer time it reaches the speaker */
void lights_feed(int rms, int64_t play_at_us);

/* Wiring test: every pixel lit, red / green / blue / white for a second each, for `ms` (POST /api/action?do=ledtest&s=N) */
void lights_test(int ms);
