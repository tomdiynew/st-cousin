/* Mode table. Phase 1: every mode is a placeholder page (mode 1 is done); later phases replace start/render/on_long. */
#include "modes.h"

#include <stdio.h>

#include "esp_log.h"
#include "dance.h"
#include "game.h"
#include "gfx.h"
#include "screen.h"
#include "song.h"
#include "ui.h"

static const char* TAG = "modes";
static int64_t     s_long_at = -100000;  // when the last long press came (placeholder feedback)
static int64_t     s_now;

static void placeholder(int m, int64_t now, uint16_t* strip, int y0, int y1)
{
    const mode_def_t* d   = &g_modes[m];
    const uint16_t    bg  = UI_RGB(14, 16, 22);
    const uint16_t    txt = UI_RGB(235, 235, 235), dim = UI_RGB(140, 144, 152);
    s_now                 = now;
    for (int i = 0; i < SCR_W * (y1 - y0); i++) {
        strip[i] = bg;
    }
    gfx_rect(0, 0, SCR_W, 6, d->accent, strip, y0, y1);
    char num[12];
    snprintf(num, sizeof num, "%d", m + 1);
    ui_rrect(SCR_W / 2 - 30, 24, 60, 60, 30, d->accent, strip, y0, y1);
    ui_text_center(&ui_font_xl, num, SCR_W / 2, 54, UI_RGB(255, 255, 255), strip, y0, y1);
    ui_text_center(&ui_font_l, d->title, SCR_W / 2, 116, txt, strip, y0, y1);
    ui_text_center(&ui_font_m, "Coming soon", SCR_W / 2, 152, dim, strip, y0, y1);
    if (now - s_long_at < 800) {
        ui_rrect(SCR_W / 2 - 70, 170, 140, 26, 13, d->accent, strip, y0, y1);
        ui_text_center(&ui_font_m, "long press", SCR_W / 2, 183, UI_RGB(255, 255, 255), strip, y0, y1);
    }
    ui_text_center(&ui_font_s, "Short press: menu", SCR_W / 2, 206, dim, strip, y0, y1);
    ui_text_center(&ui_font_s, "Long press: mode action", SCR_W / 2, 226, dim, strip, y0, y1);
}

static void ph_long(void)
{
    s_long_at = s_now;
    ESP_LOGI(TAG, "long press (placeholder)");
}

/* Mode 1: the dancing Santa from esp32-c3-eyes + the song */
static int64_t s_xmas_t0 = -1;
static void    xmas_start(void) { song_start(); }
static void    xmas_render(int64_t now, uint16_t* strip, int y0, int y1)
{
    if (s_xmas_t0 < 0) {
        s_xmas_t0 = now;
    }
    if (y0 == 0) {
        dance_set_time(now - s_xmas_t0);
    }
    dance_render(strip, y0, y1);
}

#define PH(n)                                                                                                     \
    static void ph_render_##n(int64_t now, uint16_t* s, int y0, int y1) { placeholder(n, now, s, y0, y1); }
PH(1)
PH(2)
PH(3)

const mode_def_t g_modes[MODE_COUNT] = {
    [MODE_XMAS]    = {"xmas", "Christmas", UI_RGB(206, 52, 52), xmas_start, xmas_render, NULL},
    [MODE_SPEAKER] = {"speaker", "BT Speaker", UI_RGB(40, 110, 230), NULL, ph_render_1, ph_long},
    [MODE_CLAUDE]  = {"claude", "Claude Status", UI_RGB(206, 98, 70), NULL, ph_render_2, ph_long},
    [MODE_CAL]     = {"calendar", "Calendar", UI_RGB(30, 150, 100), NULL, ph_render_3, ph_long},
    [MODE_GAME]    = {"game", "NES Games", UI_RGB(230, 160, 20), game_start, game_render, game_press_start},
};
