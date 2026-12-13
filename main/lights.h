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

/* Show the chosen effect for `ms` even without music (web page "Preview") */
void lights_preview(int ms);

/* For /api/info: what the strip shows now, e.g. {"fx":2,"playing":1,"on":1,"fps":50,"frames":1234} */
int lights_status(char* out, int n);

/* How much of the brightness setting the current cap (g_set.led_ma) lets through in the last second, in %;
 * 100 = not limited, -1 = the strip is not being drawn now */
int lights_limit_pct(void);

/* Eye-care lamp (mode MODE_EYE): the whole strip one steady colour, 0xRRGGBB, at `pct` % (fades ~1 s).
 * Works even with "LED strip on" switched off; 0 = lamp off (back to the normal effects) */
void lights_lamp(uint32_t rgb, int pct);

/* Effects (settings led_fx); colours = settings led_col[0..2] */
enum { LED_FX_MUSIC, LED_FX_SOLID, LED_FX_BREATHE, LED_FX_RAINBOW, LED_FX_COMET, LED_FX_TWINKLE, LED_FX_WAVE, LED_FX_FIRE,
       LED_FX_THEATER, LED_FX_COUNT };
