/* See panel.h */
#include "panel.h"

#include <stdio.h>

#include "button.h"
#include "gfx.h"
#include "modes.h"
#include "screen.h"
#include "settings.h"
#include "sites.h"
#include "ui.h"

#define ROW0  44
#define ROW_H 30
#define VIS   5  // rows on screen at once (more: the list scrolls)

static int  s_mode = -1;  // open panel, -1 = none
static int  s_row, s_top;
static bool s_dirty;

void panel_open(int mode)
{
    if (mode < 0 || mode >= MODE_COUNT || !g_panels[mode].n) {
        return;
    }
    s_mode = mode, s_row = 0, s_top = 0, s_dirty = false;
}

void panel_close(void)
{
    if (s_mode >= 0 && s_dirty) {
        settings_save();
        if (s_mode == MODE_SITES) {
            sites_opts_save();
        }
    }
    s_mode = -1;
}

bool panel_shown(void) { return s_mode >= 0; }

void panel_key(int ev)
{
    if (s_mode < 0 || ev == BUTTON_DOWN || ev == BUTTON_UP) {
        return;
    }
    const panel_def_t* p    = &g_panels[s_mode];
    const bool         four = g_set.keys;
    if (ev == BUTTON_BACK || (!four && ev == BUTTON_DOUBLE)) {
        panel_close();
        return;
    }
    if (ev == BUTTON_SHORT) {
        s_row = (s_row + 1) % p->n;
    } else if (ev == BUTTON_LEFT || ev == BUTTON_RIGHT || (ev == BUTTON_LONG && !four)) {
        const prow_t* r = &p->rows[s_row];
        if (!r->value) {
            panel_close();
            r->change(1);
            return;
        }
        r->change(ev == BUTTON_LEFT ? -1 : 1);
        s_dirty = true;
    }
    if (s_row < s_top) {
        s_top = s_row;
    } else if (s_row >= s_top + VIS) {
        s_top = s_row - VIS + 1;
    }
}

void panel_render(uint16_t* s, int y0, int y1)
{
    if (s_mode < 0) {
        return;
    }
    const panel_def_t* p   = &g_panels[s_mode];
    const uint16_t     acc = g_modes[s_mode].accent;
    gfx_rect(0, y0, SCR_W, y1 - y0, UI_RGB(14, 16, 22), s, y0, y1);
    gfx_top_bar(acc, s, y0, y1);
    char t[48];
    snprintf(t, sizeof t, "%s settings", g_modes[s_mode].title);
    ui_text_center(&ui_font_m, t, SCR_W / 2, 24, UI_RGB(235, 235, 235), s, y0, y1);
    for (int k = 0; k < VIS && s_top + k < p->n; k++) {
        const int     r   = s_top + k;
        const prow_t* row = &p->rows[r];
        const int     top = ROW0 + k * ROW_H, cy = top + ROW_H / 2;
        if (top >= y1 || top + ROW_H <= y0) {
            continue;
        }
        const bool sel = r == s_row;
        if (sel) {
            ui_rrect(8, top + 1, SCR_W - 16, ROW_H - 2, 8, UI_RGB(40, 44, 58), s, y0, y1);
        }
        ui_text_center(&ui_font_m, row->label, 18 + ui_text_width(&ui_font_m, row->label) / 2, cy,
                       sel ? UI_RGB(255, 255, 255) : UI_RGB(170, 174, 184), s, y0, y1);
        char v[24];
        if (row->value) {
            row->value(v, sizeof v);
        } else {
            snprintf(v, sizeof v, sel ? "Go" : "");
        }
        const int vw = ui_text_width(&ui_font_m, v);
        const int vx = SCR_W - 34 - vw / 2;
        ui_text_center(&ui_font_m, v, vx, cy, sel ? acc : UI_RGB(220, 222, 228), s, y0, y1);
        if (sel) {
            if (row->value) {
                ui_text_center(&ui_font_m, "<", vx - vw / 2 - 12, cy, acc, s, y0, y1);
            }
            ui_text_center(&ui_font_m, ">", SCR_W - 20, cy, acc, s, y0, y1);
        }
    }
    if (p->n > VIS) {  /* scroll marks */
        if (s_top > 0) {
            ui_text_center(&ui_font_s, "^", SCR_W - 10, ROW0 + 4, UI_RGB(130, 134, 144), s, y0, y1);
        }
        if (s_top + VIS < p->n) {
            ui_text_center(&ui_font_s, "v", SCR_W - 10, ROW0 + VIS * ROW_H - 6, UI_RGB(130, 134, 144), s, y0, y1);
        }
    }
    ui_text_center(&ui_font_s, g_set.keys ? "OK  next    < >  change    Back  done" : "Short: next   Long: change   Double: done",
                   SCR_W / 2, 212, UI_RGB(150, 154, 162), s, y0, y1);
}
