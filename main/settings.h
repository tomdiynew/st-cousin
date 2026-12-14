#pragma once
#include <stdint.h>

#include "esp_err.h"

/* User settings, kept in NVS namespace "buddy" and edited from the board's own web page (net.c, www/index.html).
 * Every field is read live where it is used, so most changes apply at once. */
#define SET_BOOT_MENU 0xFF

typedef struct {
    uint8_t boot;          // what power-on opens: SET_BOOT_MENU or a mode (buddy_mode_t)
    uint8_t xmas_vol;      // 0..100 %, live
    uint8_t xmas_loop;     // 1 = repeat the song, 0 = once (long press / web page: play again)
    uint8_t xmas_gap;      // seconds of silence between repeats
    /* calendar (mode 3) */
    char    city[40];      // ASCII name shown on screen
    char    lat[12], lon[12];  // decimal degrees as text (sent to Open-Meteo as is)
    uint8_t cal_unit;      // 0 = Celsius, 1 = Fahrenheit
    uint8_t cal_24h;       // 1 = 24-hour clock
    uint8_t cal_week;      // first day of the week: 0 = Monday, 1 = Sunday
    uint8_t cal_hol;       // holiday country, CAL_HOL_* (cal_data.h)
    uint8_t keys;          // 1 = four front keys (left / OK / right / back), 0 = one key; set by the first left/right/back press
    uint8_t cal_rot;       // seconds per view when rotating by itself, 0 = only by long press
    uint8_t alarm_vol;     // 0..100 %
    uint8_t claude_snd;    // chime: 0 off, 1 needs you + done, 2 needs you only, 3 done only
    uint8_t claude_vol;    // its volume 0..100 %
    uint8_t trello_snd;    // 1 = chime when a watched Trello card moves
    uint8_t trello_vol;    // its volume
    uint8_t led_on;        // 1 = the LED strip follows the Christmas song
    uint8_t led_n;         // pixels on the strip (1..150)
    uint8_t led_bri;       // 0..100 %
    uint8_t flip;          // 1 = picture turned 180 degrees (user, 2026-12-13: default)
    uint8_t led_ma;        // strip current limit in 100 mA steps (5 = 0.5 A for USB power)
    uint8_t led_fx;        // effect, LED_FX_* (lights.h)
    uint8_t led_when;      // 0 = only while the Christmas song plays, 1 = always (every mode)
    uint8_t led_spd;       // effect speed 1..10
    uint8_t led_claude;    // 1 = in Claude mode the strip shows Claude's state
    uint8_t led_clbri;     // strip brightness in Claude mode, 5..100 % (the current cap still applies)
    uint8_t eye_bri;       // eye-care lamp brightness 10..100 %
    uint8_t eye_k;         // eye-care lamp colour temperature, index into EYE_K (eyecare.h)
    uint8_t eye_rem;       // 1 = 20-20-20 reminder in the eye-care lamp mode
    uint32_t led_col[3];   // the user's colours, 0xRRGGBB
    int32_t tz_off;        // seconds east of UTC at the city, from the last weather reply
} settings_t;

extern settings_t g_set;

void      settings_load(void);
esp_err_t settings_save(void);
