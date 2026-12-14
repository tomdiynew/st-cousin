/* Trello mode screen (see trello.h). View 0 = the three counts, views 1.. = the lists, 5 per page. */
#include <stdio.h>

#include "gfx.h"
#include "modes.h"
#include "screen.h"
#include "settings.h"
#include "trello.h"
#include "ui.h"
#include "wifi.h"

#define PER_PAGE 5

static int s_view;

static const uint16_t KIND_COL[] = {UI_RGB(120, 126, 140), UI_RGB(255, 150, 50), UI_RGB(60, 200, 120), UI_RGB(80, 86, 100)};

void trello_step(int dir)
{
    trello_snap_t t;
    trello_snapshot(&t);
    const int pages = 1 + (t.nlists + PER_PAGE - 1) / PER_PAGE;
    s_view          = ((s_view + dir) % pages + pages) % pages;
}

void trello_long(void)
{
    trello_refresh();
    buddy_toast("Refreshing...");
}

static void ago(int64_t now, int64_t t, char* out, int n)
{
    const int s = (int)((now - t) / 1000);
    if (s < 60) {
        snprintf(out, n, "Updated just now");
    } else if (s < 3600) {
        snprintf(out, n, "Updated %d min ago", s / 60);
    } else {
        snprintf(out, n, "Updated %d h ago", s / 3600);
    }
}

static void tile(int x, int w, int v, const char* label, uint16_t col, uint16_t* s, int y0, int y1)
{
    ui_rrect(x, 46, w, 112, 14, UI_RGB(28, 32, 44), s, y0, y1);
    ui_rrect(x + 14, 46, w - 28, 4, 2, col, s, y0, y1);
    char n[12];
    snprintf(n, sizeof n, "%d", v);
    ui_text_center(&ui_font_xl, n, x + w / 2, 94, col, s, y0, y1);
    ui_text_center(&ui_font_s, label, x + w / 2, 138, UI_RGB(190, 194, 204), s, y0, y1);
}

void trello_render(int64_t now, uint16_t* s, int y0, int y1)
{
    static trello_snap_t t;
    if (y0 == 0) {
        trello_snapshot(&t);  // once per frame
    }
    gfx_vgrad(0, SCR_H, 0x0E1420, 0x07090E, s, y0, y1);
    const int      cx    = SCR_W / 2;
    const uint16_t blue  = UI_RGB(70, 150, 230);
    const uint16_t grey  = UI_RGB(150, 154, 162);
    ui_text_center(&ui_font_m, t.board[0] ? t.board : "Trello", cx, 20, UI_RGB(230, 234, 240), s, y0, y1);
    if (t.state == TR_NOCFG) {
        ui_text_center(&ui_font_m, "Not set up yet", cx, 80, blue, s, y0, y1);
        ui_text_center(&ui_font_s, "Open the web page, tab Trello,", cx, 112, grey, s, y0, y1);
        ui_text_center(&ui_font_s, "and enter the API key, token and board:", cx, 130, grey, s, y0, y1);
        char u[40];
        snprintf(u, sizeof u, "http://%s/#trello", wifi_ip() ? wifi_ip() : "st-cousin.local");
        ui_text_center(&ui_font_m, u, cx, 162, UI_RGB(230, 234, 240), s, y0, y1);
        return;
    }
    if (!t.have) {
        ui_text_center(&ui_font_m, t.state == TR_ERR ? t.err : wifi_ip() ? "Loading..." : "Waiting for Wi-Fi", cx, 100,
                       t.state == TR_ERR ? UI_RGB(255, 110, 90) : blue, s, y0, y1);
        if (t.state == TR_ERR) {
            ui_text_center(&ui_font_s, "Check the settings on the web page, tab Trello", cx, 130, grey, s, y0, y1);
        }
        ui_text_center(&ui_font_s, "hold OK  refresh", cx, 222 - SCR_CUT_B, UI_RGB(120, 124, 134), s, y0, y1);
        return;
    }
    char line[64];
    if (s_view == 0) {
        const int w = (SCR_W - 2 * 16 - 2 * 8) / 3;
        tile(16, w, t.total, "Open", blue, s, y0, y1);
        tile(16 + w + 8, w, t.qa, "QA review", KIND_COL[TR_KIND_QA], s, y0, y1);
        tile(16 + 2 * (w + 8), w, t.dev, "In dev", KIND_COL[TR_KIND_DEV], s, y0, y1);
    } else {
        const int first = (s_view - 1) * PER_PAGE;
        for (int i = 0; i < PER_PAGE && first + i < t.nlists; i++) {
            const int y = 52 + i * 26;
            gfx_circle(24, y, 5, KIND_COL[t.lists[first + i].kind], 1, s, y0, y1);
            ui_text(&ui_font_m, t.lists[first + i].name, 38, y - 11, UI_RGB(225, 228, 236), s, y0, y1);
            snprintf(line, sizeof line, "%d", t.lists[first + i].n);
            ui_text(&ui_font_m, line, SCR_W - 20 - ui_text_width(&ui_font_m, line), y - 11, UI_RGB(225, 228, 236), s, y0, y1);
        }
    }
    if (t.state == TR_ERR) {
        ui_text_center(&ui_font_s, t.err, cx, 186, UI_RGB(255, 110, 90), s, y0, y1);
    } else {
        ago(now, t.updated_ms, line, sizeof line);
        ui_text_center(&ui_font_s, line, cx, 186, grey, s, y0, y1);
    }
    ui_text_center(&ui_font_s, g_set.keys ? "< >  lists       hold OK  refresh" : "Hold: refresh", cx, 222 - SCR_CUT_B,
                   UI_RGB(120, 124, 134), s, y0, y1);
}
