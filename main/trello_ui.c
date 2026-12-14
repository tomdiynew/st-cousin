/* Trello mode screen (see trello.h). View 0 = the three counts, views 1.. = the lists (a name too long for one line takes two). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "modes.h"
#include "screen.h"
#include "settings.h"
#include "trello.h"
#include "ui.h"
#include "wifi.h"

#define LIST_Y0  30   // list area: rows from here ...
#define LIST_Y1  184  // ... to here
#define LINE_H   21   // one text line in a row
#define ROW_GAP  5
#define MAX_PAGES 16

static int s_view;

static const uint16_t KIND_COL[TR_KIND_COUNT] = {
    UI_RGB(120, 126, 140),  // other
    UI_RGB(110, 130, 170),  // to do
    UI_RGB(60, 200, 120),   // dev
    UI_RGB(160, 120, 255),  // code review
    UI_RGB(255, 150, 50),   // QA
    UI_RGB(40, 200, 200),   // passed QA
    UI_RGB(80, 160, 255),   // ready for release
    UI_RGB(80, 86, 100),    // delivered
};
/* views: 0 QA desk, 1..nw watched cards, then the QA queue, then the list pages */
#define N_FIXED(t) (2 + (t)->nw)

static uint16_t age_col(int d)
{
    return d < 0 ? UI_RGB(110, 114, 124) : d < 2 ? UI_RGB(60, 200, 120) : d < 5 ? UI_RGB(255, 180, 50) : UI_RGB(255, 90, 80);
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
        const int h = ui_wrap2(&ui_font_m, t->lists[i].name, name_w(t, i), a, b, sizeof a) * LINE_H + ROW_GAP;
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
    trello_snap_t* t = malloc(sizeof *t);
    if (!t) {
        return;
    }
    trello_snapshot(t);
    int       first[MAX_PAGES + 1];
    const int n = N_FIXED(t) + pages(t, first);
    free(t);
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
    static trello_snap_t* tp;  // allocated in this mode only (no static RAM taken in the other modes)
    if (!tp && !(tp = malloc(sizeof *tp))) {
        return;
    }
#define t (*tp)  // the code below reads t.xxx
    if (y0 == 0) {
        trello_snapshot(tp);  // once per frame
    }
    gfx_vgrad(0, SCR_H, 0x0E1420, 0x07090E, s, y0, y1);
    const int      cx    = SCR_W / 2;
    const uint16_t blue  = UI_RGB(70, 150, 230);
    const uint16_t grey  = UI_RGB(150, 154, 162);
    ui_text_center(t.have ? &ui_font_s : &ui_font_m, t.board[0] ? t.board : "Trello", cx, t.have ? 14 : 20,
                   t.have ? UI_RGB(170, 176, 188) : UI_RGB(230, 234, 240), s, y0, y1);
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
    static int first[MAX_PAGES + 1], np;
    if (y0 == 0) {
        np = pages(&t, first);
        static uint32_t seen_moves;
        if (t.moved_seq != seen_moves) {  // a watched card moved: show it
            if (seen_moves) {
                s_view = 1 + t.moved_idx;
            }
            seen_moves = t.moved_seq;
        }
        if (s_view >= N_FIXED(&t) + np) {
            s_view = N_FIXED(&t) + np - 1;  // the lists got fewer
        }
    }
    const uint16_t fg = UI_RGB(225, 228, 236), dim = UI_RGB(150, 154, 166), card = UI_RGB(28, 32, 44);
    if (s_view == 0) {  /* QA desk */
        const uint16_t qa = KIND_COL[TR_KIND_QA];
        ui_rrect(14, 30, 116, 122, 14, card, s, y0, y1);
        ui_rrect(30, 30, 84, 4, 2, qa, s, y0, y1);
        ui_text_center(&ui_font_s, "In QA review", 72, 48, dim, s, y0, y1);
        snprintf(line, sizeof line, "%d", t.qa);
        ui_text_center(&ui_font_xl, line, 72, 84, qa, s, y0, y1);
        if (t.qa > 0) {
            snprintf(line, sizeof line, "oldest %d day%s", t.qa_oldest_d, t.qa_oldest_d == 1 ? "" : "s");
            ui_text_center(&ui_font_s, line, 72, 118, age_col(t.qa_oldest_d), s, y0, y1);
            if (t.qa_stale) {
                snprintf(line, sizeof line, "%d waiting 3+ days", t.qa_stale);
            } else {
                snprintf(line, sizeof line, "none waiting long");
            }
            ui_text_center(&ui_font_s, line, 72, 137, t.qa_stale ? UI_RGB(255, 90, 80) : UI_RGB(60, 200, 120), s, y0, y1);
        } else {
            ui_text_center(&ui_font_s, "queue is empty", 72, 126, UI_RGB(60, 200, 120), s, y0, y1);
        }
        static const struct {
            const char* label;
            int         kind;
        } R[] = {{"Code review", TR_KIND_REVIEW}, {"Passed QA", TR_KIND_PASSED}, {"To release", TR_KIND_RELEASE}};
        for (int i = 0; i < 3; i++) {
            const int y = 30 + i * 41;
            ui_rrect(138, y, SCR_W - 138 - 10, 38, 10, card, s, y0, y1);
            gfx_circle(149, y + 19, 4, KIND_COL[R[i].kind], 1, s, y0, y1);
            ui_text_center(&ui_font_s, R[i].label, 157 + ui_text_width(&ui_font_s, R[i].label) / 2, y + 19, dim, s, y0, y1);
            snprintf(line, sizeof line, "%d", t.kind_n[R[i].kind]);
            ui_text_center(&ui_font_m, line, SCR_W - 20 - ui_text_width(&ui_font_m, line) / 2, y + 19, fg, s, y0, y1);
        }
        /* the flow: one bar, a segment per stage before delivery */
        static const int FLOW[] = {TR_KIND_TODO, TR_KIND_DEV, TR_KIND_REVIEW, TR_KIND_QA, TR_KIND_PASSED, TR_KIND_RELEASE};
        int sum = 0;
        for (int i = 0; i < 6; i++) {
            sum += t.kind_n[FLOW[i]];
        }
        if (sum > 0) {
            int x = 14;
            for (int i = 0; i < 6; i++) {
                const int w = i == 5 ? SCR_W - 14 - x : (SCR_W - 28) * t.kind_n[FLOW[i]] / sum;
                if (w > 0) {
                    gfx_rect(x, 160, w > 1 ? w - 1 : w, 8, KIND_COL[FLOW[i]], s, y0, y1);
                }
                x += w;
            }
        }
        if (t.ship_this >= 0 || t.ship_last >= 0) {
            snprintf(line, sizeof line, "Delivered this month %d  -  last month %d", t.ship_this < 0 ? 0 : t.ship_this,
                     t.ship_last < 0 ? 0 : t.ship_last);
        } else {
            snprintf(line, sizeof line, "To do %d  -  In dev %d  -  Open %d", t.kind_n[TR_KIND_TODO], t.dev, t.total);
        }
        ui_text_center(&ui_font_s, line, cx, 180, dim, s, y0, y1);
    } else if (s_view <= t.nw) {  /* a watched card */
        const int i = s_view - 1;
        snprintf(line, sizeof line, "Watching %d of %d", i + 1, t.nw);
        ui_text_center(&ui_font_s, line, cx, 32, dim, s, y0, y1);
        int y = 42;
        if (!t.w[i].name[0]) {
            ui_text_center(&ui_font_m, t.w[i].err[0] ? t.w[i].err : "Loading...", cx, 100, t.w[i].err[0] ? UI_RGB(255, 110, 90) : dim, s, y0, y1);
        } else {
            char a[72], b[72];
            const int nl = ui_wrap2(&ui_font_m, t.w[i].name, SCR_W - 28, a, b, sizeof a);
            ui_text(&ui_font_m, a, 14, y, fg, s, y0, y1);
            if (nl == 2) {
                ui_text(&ui_font_m, b, 14, y + LINE_H, fg, s, y0, y1);
            }
            y += nl * LINE_H + 6;
            /* where it is: the list as a coloured pill, then how long it has been quiet */
            const char* ls = t.w[i].closed ? "Archived" : t.w[i].list;
            const int   pw = ui_text_width(&ui_font_s, ls) + 20;
            ui_rrect(14, y, pw, 20, 10, KIND_COL[t.w[i].kind], s, y0, y1);
            ui_text_center(&ui_font_s, ls, 14 + pw / 2, y + 10, UI_RGB(16, 18, 24), s, y0, y1);
            if (t.w[i].age_d >= 0) {
                snprintf(line, sizeof line, t.w[i].age_d ? "quiet %d d" : "changed today", t.w[i].age_d);
                ui_text(&ui_font_s, line, 14 + pw + 10, y + 3, age_col(t.w[i].age_d), s, y0, y1);
            }
            y += 26;
            if (t.w[i].due[0]) {
                snprintf(line, sizeof line, "Due %s%s", t.w[i].due + 5, t.w[i].due_done ? "  (done)" : "");
                ui_text(&ui_font_s, line, 14, y, t.w[i].due_done ? UI_RGB(60, 200, 120) : UI_RGB(255, 180, 50), s, y0, y1);
                y += 18;
            }
            for (int k = 0; k < 2 && y < 170; k++) {
                if (!t.w[i].act[k][0]) {
                    continue;
                }
                char a2[96], b2[96];
                const int n2 = ui_wrap2(&ui_font_s, t.w[i].act[k], SCR_W - 40, a2, b2, sizeof a2);
                gfx_circle(18, y + 7, 3, k ? UI_RGB(90, 94, 106) : UI_RGB(70, 150, 230), 1, s, y0, y1);
                ui_text(&ui_font_s, a2, 28, y, k ? dim : fg, s, y0, y1);
                if (n2 == 2 && y + 16 < 176) {
                    ui_text(&ui_font_s, b2, 28, y + 16, k ? dim : fg, s, y0, y1);
                    y += 16;
                }
                y += 20;
            }
            if (t.w[i].err[0]) {
                ui_text_center(&ui_font_s, t.w[i].err, cx, 182, UI_RGB(255, 110, 90), s, y0, y1);
            }
        }
    } else if (s_view == 1 + t.nw) {  /* QA queue, oldest first */
        snprintf(line, sizeof line, "QA queue  (%d)", t.qa);
        ui_text_center(&ui_font_m, line, cx, 38, KIND_COL[TR_KIND_QA], s, y0, y1);
        int y = 52, shown = 0;
        for (int i = 0; i < t.nqa; i++) {
            char      a[56], b[56];
            const int nl = ui_wrap2(&ui_font_s, t.qa_cards[i].name, SCR_W - 62 - 14, a, b, sizeof a);
            if (y + nl * 16 > 172) {
                break;
            }
            const int d = t.qa_cards[i].age_d;
            ui_rrect(14, y, 40, 16, 8, age_col(d), s, y0, y1);
            if (d >= 0) {
                snprintf(line, sizeof line, "%dd", d);
            } else {
                snprintf(line, sizeof line, "?");
            }
            ui_text_center(&ui_font_s, line, 34, y + 8, UI_RGB(20, 20, 26), s, y0, y1);
            ui_text(&ui_font_s, a, 62, y + 1, fg, s, y0, y1);
            if (nl == 2) {
                ui_text(&ui_font_s, b, 62, y + 17, fg, s, y0, y1);
            }
            y += nl * 16 + 6;
            shown++;
        }
        if (!t.qa) {
            ui_text_center(&ui_font_m, "Nothing waiting for QA", cx, 100, UI_RGB(60, 200, 120), s, y0, y1);
        } else if (t.qa > shown) {
            snprintf(line, sizeof line, "+ %d more", t.qa - shown);
            ui_text_center(&ui_font_s, line, cx, 180, dim, s, y0, y1);
        }
    } else {  /* every list with its count */
        int y = LIST_Y0;
        for (int i = first[s_view - N_FIXED(&t)]; i < first[s_view - N_FIXED(&t) + 1]; i++) {
            char      a[32], b[32];
            const int nl = ui_wrap2(&ui_font_m, t.lists[i].name, name_w(&t, i), a, b, sizeof a);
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
        ui_text_center(&ui_font_s, t.err, cx, 196, UI_RGB(255, 110, 90), s, y0, y1);
    } else {
        ago(now, t.updated_ms, line, sizeof line);
        ui_text_center(&ui_font_s, line, cx, 196, UI_RGB(110, 114, 124), s, y0, y1);
    }
    /* page dots */
    const int nv = N_FIXED(&t) + np;
    for (int i = 0; i < nv; i++) {
        const float dx = cx + (i - (nv - 1) / 2.f) * 12;
        gfx_circle(dx, 211, i == s_view ? 3.5f : 2.2f, i == s_view ? fg : UI_RGB(80, 84, 96), 1, s, y0, y1);
    }
}
#undef t
