/* Menu card "Lights": the LED strip settings on the board's own screen (see lights_ui.h). */
#include "lights_ui.h"

#include <stdio.h>

#include "button.h"
#include "gfx.h"
#include "lights.h"
#include "screen.h"
#include "settings.h"
#include "ui.h"

#define ACC   UI_RGB(255, 200, 60)
#define NROWS 5
#define ROW0  44
#define ROW_H 30

enum { R_ON, R_FX, R_BRI, R_WHEN, R_SPD };

static int  s_row;
static bool s_dirty;

static const char* const FX_NAME[LED_FX_COUNT] = {"Music", "Solid", "Breathe", "Rainbow", "Comet",
                                                  "Twinkle", "Wave", "Fire", "Chase"};

void lights_ui_open(void)
{
    s_row   = R_ON;
    s_dirty = false;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void change(int dir)
{
    switch (s_row) {
    case R_ON:
        g_set.led_on = !g_set.led_on;
        break;
    case R_FX:
        g_set.led_fx = (uint8_t)((g_set.led_fx + dir + LED_FX_COUNT) % LED_FX_COUNT);
        break;
    case R_BRI:  // 10 % steps; the current cap (g_set.led_ma) still holds the strip below the safe current
        g_set.led_bri = (uint8_t)clampi((g_set.led_bri + 5) / 10 * 10 + dir * 10, 10, 100);
        break;
    case R_WHEN:
        g_set.led_when = !g_set.led_when;
        break;
    default:
        g_set.led_spd = (uint8_t)clampi(g_set.led_spd + dir, 1, 10);
        break;
    }
    s_dirty = true;
    if (g_set.led_on) {
        lights_preview(4000);  // show the change on the strip right away
    }
}

bool lights_ui_key(int ev)
{
    const bool four = g_set.keys;
    const bool back = ev == BUTTON_BACK || (!four && ev == BUTTON_DOUBLE);
    if (back) {
        if (s_dirty) {
            settings_save();
            s_dirty = false;
        }
        return false;
    }
    if (ev == BUTTON_SHORT) {
        s_row = (s_row + 1) % NROWS;
    } else if (ev == BUTTON_LEFT || ev == BUTTON_RIGHT) {
        change(ev == BUTTON_LEFT ? -1 : 1);
    } else if (ev == BUTTON_LONG && !four) {
        change(1);
    }
    return true;
}

void lights_ui_render(uint16_t* s, int y0, int y1)
{
    gfx_rect(0, y0, SCR_W, y1 - y0, UI_RGB(14, 16, 22), s, y0, y1);
    gfx_rect(0, 0, SCR_W, 6, ACC, s, y0, y1);
    ui_text_center(&ui_font_m, "Lights", SCR_W / 2, 24, UI_RGB(235, 235, 235), s, y0, y1);
    char v[NROWS][24];
    snprintf(v[R_ON], sizeof v[0], "%s", g_set.led_on ? "On" : "Off");
    snprintf(v[R_FX], sizeof v[0], "%s", FX_NAME[g_set.led_fx < LED_FX_COUNT ? g_set.led_fx : 0]);
    snprintf(v[R_BRI], sizeof v[0], "%d %%", g_set.led_bri);
    snprintf(v[R_WHEN], sizeof v[0], "%s", g_set.led_when ? "Always" : "With song");
    snprintf(v[R_SPD], sizeof v[0], "%d", g_set.led_spd);
    static const char* const LABEL[NROWS] = {"Lights", "Effect", "Brightness", "When", "Speed"};
    for (int r = 0; r < NROWS; r++) {
        const int top = ROW0 + r * ROW_H, cy = top + ROW_H / 2;
        if (top >= y1 || top + ROW_H <= y0) {
            continue;
        }
        const bool sel = r == s_row;
        if (sel) {
            ui_rrect(8, top + 1, SCR_W - 16, ROW_H - 2, 8, UI_RGB(40, 44, 58), s, y0, y1);
        }
        ui_text_center(&ui_font_m, LABEL[r], 18 + ui_text_width(&ui_font_m, LABEL[r]) / 2, cy, sel ? UI_RGB(255, 255, 255) : UI_RGB(170, 174, 184), s, y0, y1);
        const uint16_t vc = r == R_ON && !g_set.led_on ? UI_RGB(150, 154, 162) : sel ? ACC : UI_RGB(220, 222, 228);
        const int      vw = ui_text_width(&ui_font_m, v[r]);
        const int      vx = SCR_W - 34 - vw / 2;
        ui_text_center(&ui_font_m, v[r], vx, cy, vc, s, y0, y1);
        if (sel) {
            ui_text_center(&ui_font_m, "<", vx - vw / 2 - 12, cy, ACC, s, y0, y1);
            ui_text_center(&ui_font_m, ">", SCR_W - 20, cy, ACC, s, y0, y1);
        }
        if (r == R_BRI) {  // a small bar under the label
            const int bw = 56;
            gfx_rect(120, cy - 2, bw, 4, UI_RGB(50, 54, 66), s, y0, y1);
            gfx_rect(120, cy - 2, bw * g_set.led_bri / 100, 4, ACC, s, y0, y1);
        }
    }
    /* the safe limit: brightness never pushes the strip past the current set for the power supply */
    char      t[48];
    const int lim = lights_limit_pct();
    const int ma  = (g_set.led_ma < 1 ? 1 : g_set.led_ma) * 100;
    if (lim >= 0 && lim < 100) {
        snprintf(t, sizeof t, "Safe limit %d.%d A: held at %d %%", ma / 1000, ma % 1000 / 100, g_set.led_bri * lim / 100);
    } else {
        snprintf(t, sizeof t, "Safe limit %d.%d A (power supply)", ma / 1000, ma % 1000 / 100);
    }
    ui_text_center(&ui_font_s, t, SCR_W / 2, 200, lim >= 0 && lim < 100 ? UI_RGB(255, 170, 90) : UI_RGB(130, 134, 144), s, y0, y1);
    ui_text_center(&ui_font_s, g_set.keys ? "OK  next    < >  change    Back  done" : "Short: next   Long: change   Double: done",
                   SCR_W / 2, 228 - SCR_CUT_B, UI_RGB(150, 154, 162), s, y0, y1);
}
