/* Trello mode screen (see trello.h). View 0 = the three counts, views 1.. = the lists (a name too long for one line takes two). */
#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "modes.h"
#include "screen.h"
#include "settings.h"
#include "trello.h"
#include "ui.h"
#include "wifi.h"

#define LIST_Y0  38   // list area: rows from here ...
#define LIST_Y1  172  // ... to here
#define LINE_H   21   // one text line in a row
#define ROW_GAP  5
#define MAX_PAGES 16

static int s_view;

static const uint16_t KIND_COL[] = {UI_RGB(120, 126, 140), UI_RGB(255, 150, 50), UI_RGB(60, 200, 120), UI_RGB(80, 86, 100)};

/* name into one or two lines that fit `w` px: break at the last space that fits (else mid-word);
 * a second line that is still too long ends in ".." */
static int split(const char* name, int w, char* l1, char* l2, int n)
{
    snprintf(l1, n, "%s", name);
    l2[0] = 0;
    if (ui_text_width(&ui_font_m, l1) <= w) {
        return 1;
    }
    int cut = (int)strlen(l1);
    while (cut > 1) {  // longest start that fits
        l1[cut] = 0;
        if (ui_text_width(&ui_font_m, l1) <= w) {
            break;
        }
        cut--;
    }
    int brk = cut;
    for (int i = cut; i > cut / 2; i--) {  // prefer a space in the second half
        if (name[i] == ' ' || name[i] == '-') {
            brk = name[i] == '-' ? i + 1 : i;
            break;
        }
    }
    snprintf(l1, n, "%.*s", brk, name);
    const char* rest = name + brk;
    while (*rest == ' ') {
        rest++;
    }
    snprintf(l2, n, "%s", rest);
    if (ui_text_width(&ui_font_m, l2) > w) {
        for (int k = (int)strlen(l2) - 1; k > 0 && ui_text_width(&ui_font_m, l2) > w; k--) {
            snprintf(l2 + k, n - k, "..");  // keeps l2[0..k) and ends in ".."
        }
    }
    return 2;
}

static int name_w(const trello_snap_t* t, int i)  // room for the name next to the count
{
    char c[12];
    snprintf(c, sizeof c, "%d", t->lists[i].n);
    return SCR_W - 38 - 20 - ui_text_width(&ui_font_m, c) - 12;
}

/* first list of every page (greedy: as many rows as fit) -> number of list pages */
static int pages(const trello_snap_t* t, int* first)
{
    int np = 0, y = LIST_Y1;
    for (int i = 0; i < t->nlists; i++) {
        char      a[32], b[32];
        const int h = split(t->lists[i].name, name_w(t, i), a, b, sizeof a) * LINE_H + ROW_GAP;
        if (y + h > LIST_Y1 && np < MAX_PAGES) {
            first[np++] = i;
            y           = LIST_Y0;
        }
        y += h;
    }
    first[np] = t->nlists;
    return np;
}

void trello_step(int dir)
{
    static trello_snap_t t;
    trello_snapshot(&t);
    int       first[MAX_PAGES + 1];
    const int n = 1 + pages(&t, first);
    s_view      = ((s_view + dir) % n + n) % n;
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
        static int first[MAX_PAGES + 1], np;
        if (y0 == 0) {
            np = pages(&t, first);
        }
        if (s_view > np) {
            s_view = np;  // the lists got fewer
        }
        int y = LIST_Y0;
        for (int i = s_view >= 1 ? first[s_view - 1] : 0; s_view >= 1 && i < first[s_view]; i++) {
            char      a[32], b[32];
            const int nl = split(t.lists[i].name, name_w(&t, i), a, b, sizeof a);
            const uint16_t fg = UI_RGB(225, 228, 236);
            gfx_circle(24, y + 11, 5, KIND_COL[t.lists[i].kind], 1, s, y0, y1);
            ui_text(&ui_font_m, a, 38, y, fg, s, y0, y1);
            if (nl == 2) {
                ui_text(&ui_font_m, b, 38, y + LINE_H, fg, s, y0, y1);
            }
            snprintf(line, sizeof line, "%d", t.lists[i].n);
            ui_text(&ui_font_m, line, SCR_W - 20 - ui_text_width(&ui_font_m, line), y, fg, s, y0, y1);
            y += nl * LINE_H + ROW_GAP;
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
