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
    char    bt_name[32];   // Bluetooth name, used the next time the speaker mode starts
    uint8_t bt_vol;        // 0..127 (AVRCP), also changed by the phone's volume slider
} settings_t;

extern settings_t g_set;

void      settings_load(void);
esp_err_t settings_save(void);
