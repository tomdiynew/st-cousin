/* Sites mode screen (see sites.h): down sites first, a page of rows, left / right = page, hold OK = check now. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "modes.h"
#include "screen.h"
#include "settings.h"
#include "sites.h"
#include "ui.h"
#include "wifi.h"

#define Y0      44
#define Y1      184
#define LINE_H  21
#define GAP     6
#define MAXP    SITES_MAX

static int s_page;

static const uint16_t COL[] = {UI_RGB(120, 126, 140), UI_RGB(60, 200, 120), UI_RGB(255, 80, 70)};

/* display order: down, unknown, up (list order inside each group) */
static int order(const sites_snap_t* t, int* o)
{
    int n = 0;
    static const uint8_t G[] = {SITE_DOWN, SITE_UNKNOWN, SITE_UP};
    for (int g = 0; g < 3; g++) {
        for (int i = 0; i < t->n; i++) {
            if (t->s[i].state == G[g]) {
                o[n++] = i;
            }
        }
    }
    return n;
}

static void right_text(const sites_snap_t* t, int i, char* out, int n)
{
    if (t->s[i].state == SITE_DOWN) {
        snprintf(out, n, "%s", t->s[i].err);
    } else if (t->s[i].state == SITE_UP) {
        snprintf(out, n, "%d ms", t->s[i].ms);
    } else {
        snprintf(out, n, "-");
    }
}

static int row_lines(const sites_snap_t* t, int i, char* a, char* b, int n)
{
    char r[24];
    right_text(t, i, r, sizeof r);
    return ui_wrap2(&ui_font_m, t->s[i].name, SCR_W - 36 - 18 - ui_text_width(&ui_font_s, r) - 10, a, b, n);
}

static int pages(const sites_snap_t* t, const int* o, int no, int* first)
{
    int np = 0, y = Y1;
    for (int k = 0; k < no; k++) {
        char      a[32], b[32];
        const int h = row_lines(t, o[k], a, b, sizeof a) * LINE_H + GAP;
        if (y + h > Y1 && np < MAXP) {
            first[np++] = k;
            y           = Y0;
        }
        y += h;
    }
    first[np] = no;
    return np;
}

void sites_step(int dir)
{
    sites_snap_t* t = malloc(sizeof *t);
    if (!t) {
        return;
    }
    sites_snapshot(t);
    int o[SITES_MAX], first[MAXP + 1];
    const int np = pages(t, o, order(t, o), first);
    free(t);
    s_page       = np ? ((s_page + dir) % np + np) % np : 0;
}

void sites_long(void)
{
    sites_check_now();
    buddy_toast("Checking now...");
}

void sites_render(int64_t now, uint16_t* s, int y0, int y1)
{
    static sites_snap_t* tp;  // allocated in this mode only
    static int           o[SITES_MAX], first[MAXP + 1], no, np;
    if (!tp && !(tp = malloc(sizeof *tp))) {
        return;
    }
#define t (*tp)
    if (y0 == 0) {
        sites_snapshot(tp);
        no = order(&t, o);
        np = pages(&t, o, no, first);
        if (s_page >= np) {
            s_page = np ? np - 1 : 0;
        }
    }
    gfx_vgrad(0, SCR_H, 0x0C1418, 0x06090C, s, y0, y1);
    const int cx = SCR_W / 2;
    char      line[64];
    if (!t.n) {
        ui_text_center(&ui_font_m, "Site monitor", cx, 40, UI_RGB(230, 234, 240), s, y0, y1);
        ui_text_center(&ui_font_s, "No sites yet. Add them on the web page,", cx, 90, UI_RGB(150, 154, 166), s, y0, y1);
        ui_text_center(&ui_font_s, "tab Sites:", cx, 108, UI_RGB(150, 154, 166), s, y0, y1);
        snprintf(line, sizeof line, "http://%s/#sites", wifi_ip() ? wifi_ip() : "st-cousin.local");
        ui_text_center(&ui_font_m, line, cx, 140, UI_RGB(230, 234, 240), s, y0, y1);
        return;
    }
    /* header: big summary */
    if (t.down) {
        snprintf(line, sizeof line, "%d down", t.down);
        ui_rrect(14, 8, SCR_W - 28, 28, 14, UI_RGB(110, 24, 24), s, y0, y1);
        ui_text_center(&ui_font_m, line, cx, 22, UI_RGB(255, 210, 200), s, y0, y1);
    } else if (t.up == t.n) {
        snprintf(line, sizeof line, "All %d sites up", t.n);
        ui_rrect(14, 8, SCR_W - 28, 28, 14, UI_RGB(18, 70, 44), s, y0, y1);
        ui_text_center(&ui_font_m, line, cx, 22, UI_RGB(190, 250, 210), s, y0, y1);
    } else {
        snprintf(line, sizeof line, "%d up, %d not checked yet", t.up, t.n - t.up - t.down);
        ui_text_center(&ui_font_m, line, cx, 22, UI_RGB(210, 214, 224), s, y0, y1);
    }
    int y = Y0;
    for (int k = np ? first[s_page] : 0; np && k < first[s_page + 1]; k++) {
        const int i = o[k];
        char      a[32], b[32], r[24];
        const int nl = row_lines(&t, i, a, b, sizeof a);
        uint16_t  c  = COL[t.s[i].state];
        if (t.checking == i && ((now / 300) & 1)) {
            c = UI_RGB(255, 200, 60);  // blinks while being checked
        }
        gfx_circle(22, y + 11, 6, c, 1, s, y0, y1);
        ui_text(&ui_font_m, a, 36, y, UI_RGB(228, 232, 240), s, y0, y1);
        if (nl == 2) {
            ui_text(&ui_font_m, b, 36, y + LINE_H, UI_RGB(228, 232, 240), s, y0, y1);
        }
        right_text(&t, i, r, sizeof r);
        ui_text(&ui_font_s, r, SCR_W - 18 - ui_text_width(&ui_font_s, r), y + 5,
                t.s[i].state == SITE_DOWN ? UI_RGB(255, 120, 100) : UI_RGB(140, 146, 158), s, y0, y1);
        y += nl * LINE_H + GAP;
    }
    if (t.checking >= 0) {
        snprintf(line, sizeof line, "Checking %d of %d...", t.checking + 1, t.n);
    } else if (t.checked_ms) {
        const int ago = (int)((now - t.checked_ms) / 60000), nx = (int)((t.next_ms - now + 59999) / 60000);
        snprintf(line, sizeof line, "Checked %s%d min ago  -  next in %d min", ago ? "" : "<", ago ? ago : 1, nx < 0 ? 0 : nx);
    } else {
        snprintf(line, sizeof line, wifi_ip() ? "First check soon..." : "Waiting for Wi-Fi");
    }
    ui_text_center(&ui_font_s, line, cx, 196, UI_RGB(110, 114, 124), s, y0, y1);
    for (int i = 0; i < np && np > 1; i++) {
        const float dx = cx + (i - (np - 1) / 2.f) * 12;
        gfx_circle(dx, 211, i == s_page ? 3.5f : 2.2f, i == s_page ? UI_RGB(225, 228, 236) : UI_RGB(80, 84, 96), 1, s, y0, y1);
    }
}
#undef t
