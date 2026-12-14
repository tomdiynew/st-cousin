/* See eyecare.h */
#include "eyecare.h"

#include <stdio.h>

#include "beeper.h"
#include "button.h"
#include "esp_timer.h"
#include "gfx.h"
#include "lights.h"
#include "modes.h"
#include "screen.h"
#include "settings.h"
#include "ui.h"

#ifndef WORK_MS
#define WORK_MS (20 * 60 * 1000)  // 20 minutes of looking close ... (the simulator may set it shorter)
#endif
#define BREAK_MS (20 * 1000)       // ... then 20 seconds far away

/* Black-body white points in sRGB (the strip code applies gamma 2 on top) */
const uint32_t    EYE_K_RGB[EYE_K_COUNT]  = {0xFFA957, 0xFFB46B, 0xFFC489, 0xFFD1A3, 0xFFE4CE};
const char* const EYE_K_NAME[EYE_K_COUNT] = {"2700 K  warm", "3000 K  soft warm", "3500 K  warm white",
                                             "4000 K  neutral", "5000 K  daylight"};

static int64_t s_due;        // ms: next break starts
static int64_t s_break_end;  // ms: break running until then, 0 = none

static int64_t ms(void) { return esp_timer_get_time() / 1000; }
static int     kidx(void) { return g_set.eye_k < EYE_K_COUNT ? g_set.eye_k : 1; }
static int     bri(void) { return g_set.eye_bri < 10 ? 10 : g_set.eye_bri > 100 ? 100 : g_set.eye_bri; }
static void    apply(void) { lights_lamp(EYE_K_RGB[kidx()], bri()); }

void eye_start(void)
{
    s_due       = ms() + WORK_MS;
    s_break_end = 0;
    apply();
}

void eye_step(int dir)
{
    if (!dir) {
        apply();  // the settings panel changed the colour
        return;
    }
    const int v   = bri() + dir * 10;
    g_set.eye_bri = (uint8_t)(v < 10 ? 10 : v > 100 ? 100 : v);
    settings_save();
    apply();
    char t[32];
    snprintf(t, sizeof t, "Brightness %d%%", g_set.eye_bri);
    buddy_toast(t);
}

void eye_long(void)
{
    g_set.eye_k = (uint8_t)((kidx() + 1) % EYE_K_COUNT);
    settings_save();
    apply();
    buddy_toast(EYE_K_NAME[g_set.eye_k]);
}

bool eye_key(int ev)
{
    if (!s_break_end || ev == BUTTON_DOWN || ev == BUTTON_UP || ev == BUTTON_BACK) {
        return false;
    }
    s_break_end = 0;  // any key skips the break
    s_due       = ms() + WORK_MS;
    return true;
}

static uint16_t c565(uint32_t c, int k16)  // 0xRRGGBB scaled by k16/16
{
    return UI_RGB((c >> 16 & 255) * k16 / 16, (c >> 8 & 255) * k16 / 16, (c & 255) * k16 / 16);
}

static void break_screen(int64_t now, uint16_t* s, int y0, int y1)
{
    gfx_vgrad(0, SCR_H, 0x0C1A14, 0x06100C, s, y0, y1);
    const int cx = SCR_W / 2;
    ui_text_center(&ui_font_l, "Eye break", cx, 48, UI_RGB(170, 230, 190), s, y0, y1);
    ui_text_center(&ui_font_m, "Look at something far away", cx, 92, UI_RGB(225, 235, 228), s, y0, y1);
    ui_text_center(&ui_font_s, "6 m / 20 ft or more, and blink", cx, 116, UI_RGB(150, 170, 160), s, y0, y1);
    const int left = (int)((s_break_end - now + 999) / 1000);
    char      n[12];
    snprintf(n, sizeof n, "%d", left < 0 ? 0 : left);
    const float frac = (float)(s_break_end - now) / BREAK_MS;
    gfx_circle(cx, 162, 30, UI_RGB(40, 90, 64), 1, s, y0, y1);
    gfx_circle(cx, 162, 30 * (frac < 0 ? 0 : frac), UI_RGB(70, 160, 110), 1, s, y0, y1);
    ui_text_center(&ui_font_lb, n, cx, 162, UI_RGB(255, 255, 255), s, y0, y1);
    ui_text_center(&ui_font_s, "Any key: skip", cx, 222 - SCR_CUT_B, UI_RGB(120, 140, 130), s, y0, y1);
}

void eye_render(int64_t now, uint16_t* s, int y0, int y1)
{
    /* timing (render runs on one core: this mode has no frame hook) */
    if (y0 == 0) {
        if (!s_due) {
            s_due = now + WORK_MS;
        }
        if (s_break_end && now >= s_break_end) {
            s_break_end = 0;
            s_due       = now + WORK_MS;
        } else if (!s_break_end && g_set.eye_rem && now >= s_due) {
            s_break_end = now + BREAK_MS;
            if (g_set.eye_rem == 1) {
                beeper_play(BEEP_DONE, g_set.alarm_vol / 3 + 5);
            }
        } else if (!g_set.eye_rem) {
            s_due = now + WORK_MS;  // reminder off: keep pushing it ahead
        }
        apply();  // picks up changes made on the web page
    }
    if (s_break_end) {
        break_screen(now, s, y0, y1);
        return;
    }
    const uint32_t lamp = EYE_K_RGB[kidx()];
    const int      b    = bri(), cx = SCR_W / 2;
    gfx_vgrad(0, SCR_H, 0x1C140E, 0x0A0806, s, y0, y1);
    ui_text_center(&ui_font_m, "Eye Care", cx, 20, UI_RGB(210, 190, 170), s, y0, y1);
    /* the glow: soft rings round a disc in the lamp colour, bigger and brighter with the brightness */
    const float r = 30 + b * 0.12f;
    for (int i = 3; i >= 1; i--) {
        gfx_circle(cx, 86, r + i * 9, c565(lamp, 16), 0.06f + 0.04f * (4 - i) * b / 100, s, y0, y1);
    }
    gfx_circle(cx, 86, r, c565(lamp, 6 + b / 10), 1, s, y0, y1);
    char t[40];
    snprintf(t, sizeof t, "%d%%", b);
    ui_text_center(&ui_font_lb, t, cx, 86, UI_RGB(40, 26, 14), s, y0, y1);
    ui_text_center(&ui_font_m, EYE_K_NAME[kidx()], cx, 146, UI_RGB(240, 220, 200), s, y0, y1);
    /* brightness bar */
    ui_rrect(40, 162, SCR_W - 80, 8, 4, UI_RGB(60, 48, 38), s, y0, y1);
    ui_rrect(40, 162, (SCR_W - 80) * b / 100, 8, 4, c565(lamp, 16), s, y0, y1);
    const int lim = lights_limit_pct();
    if (lim >= 0 && lim < 95) {
        snprintf(t, sizeof t, "Power supply caps the strip at %d%%", b * lim / 100);
        ui_text_center(&ui_font_s, t, cx, 184, UI_RGB(255, 170, 70), s, y0, y1);
    } else if (g_set.eye_rem) {
        const int m = (int)((s_due - now) / 60000) + 1;
        snprintf(t, sizeof t, "Eye break in %d min", m < 1 ? 1 : m);
        ui_text_center(&ui_font_s, t, cx, 184, UI_RGB(150, 190, 165), s, y0, y1);
    }
    ui_text_center(&ui_font_s, g_set.keys ? "< >  brightness     hold OK  warmth" : "Hold: warmth", cx, 222 - SCR_CUT_B,
                   UI_RGB(140, 126, 112), s, y0, y1);
}
