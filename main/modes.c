/* Mode table */
#include "modes.h"

#include <stdio.h>

#include "esp_log.h"
#include "calendar.h"
#include "claude.h"
#include "todo.h"
#include "games.h"
#include "eyecare.h"
#include "trello.h"
#include "sites.h"
#include "dance.h"
#include "gfx.h"
#include "screen.h"
#include "settings.h"
#include "song.h"
#include "ui.h"

/* Mode 1: the dancing Santa from esp32-c3-eyes + the song */
static int64_t s_xmas_t0 = -1;
static void    xmas_start(void) { song_start(); }
static void    xmas_render(int64_t now, uint16_t* strip, int y0, int y1)
{
    (void)now;
    dance_render(strip, y0, y1);
}
static void xmas_frame(int64_t now)
{
    if (s_xmas_t0 < 0) {
        s_xmas_t0 = now;
    }
    dance_set_time(now - s_xmas_t0);
}

static void todo_mode_render(int64_t now, uint16_t* s, int y0, int y1) { todo_render(now, s, y0, y1, UI_RGB(70, 120, 230)); }

/* Christmas: left / right = volume -/+ 10 % (saved); back is handled in main.c (stop, menu) */
static void xmas_step(int dir)
{
    if (dir == 0) {
        song_replay();
        return;
    }
    const int v     = g_set.xmas_vol + dir * 10;
    g_set.xmas_vol  = (uint8_t)(v < 0 ? 0 : v > 100 ? 100 : v);
    settings_save();
    char t[24];
    snprintf(t, sizeof t, "Volume %d%%", g_set.xmas_vol);
    buddy_toast(t);
}

const mode_def_t g_modes[MODE_COUNT] = {
    [MODE_XMAS]    = {"xmas", "Christmas", UI_RGB(206, 52, 52), xmas_start, xmas_render, song_replay, xmas_step, NULL, xmas_frame},
    [MODE_CLAUDE]  = {"claude", "Claude Status", UI_RGB(206, 98, 70), claude_start, claude_render, claude_long, claude_step},
    [MODE_CAL]     = {"calendar", "Calendar", UI_RGB(30, 150, 100), NULL, calendar_render, calendar_long, calendar_step},
    [MODE_TODO]    = {"todo", "To-do", UI_RGB(70, 120, 230), NULL, todo_mode_render, todo_next_page, todo_step},
    [MODE_GAMES]   = {"games", "Games", UI_RGB(150, 90, 220), games_start, games_render, NULL, NULL, games_key},
    [MODE_EYE]     = {"eyecare", "Eye Care", UI_RGB(230, 160, 80), eye_start, eye_render, eye_long, eye_step, eye_key},
    [MODE_TRELLO]  = {"trello", "Trello", UI_RGB(40, 130, 220), trello_start, trello_render, trello_long, trello_step},
    [MODE_SITES]   = {"sites", "Sites", UI_RGB(40, 180, 120), sites_start, sites_render, sites_long, sites_step},
};
