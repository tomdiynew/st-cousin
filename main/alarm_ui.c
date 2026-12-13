/* Menu card "Alarms": alarms and the countdown timer on the board's own screen (see alarm_ui.h). */
#include "alarm_ui.h"

#include <stdio.h>
#include <string.h>

#include "alarm.h"
#include "button.h"
#include "gfx.h"
#include "screen.h"
#include "settings.h"
#include "ui.h"

#define ACC    UI_RGB(255, 150, 40)
#define C_BG   UI_RGB(14, 16, 22)
#define C_SEL  UI_RGB(40, 44, 58)
#define C_TXT  UI_RGB(235, 235, 235)
#define C_DIM  UI_RGB(150, 154, 162)
#define C_ON   UI_RGB(60, 190, 110)
#define C_RED  UI_RGB(240, 80, 70)
#define ROW0   42
#define LROW_H 26
#define LROW_N 6   // rows on screen: 42 .. 198
#define EDIT_H 30
#define HINT_Y (228 - SCR_CUT_B)

enum { V_LIST, V_EDIT, V_TIMER };
enum { F_HOUR, F_MIN, F_REP, F_ON, F_DEL, F_COUNT };

static int     s_view, s_sel, s_top;
static int     s_idx, s_field, s_rep_i;  // alarm being edited (== alarm_count(): a new one), field, repeat option
static bool    s_del_armed, s_changed;
static alarm_t s_ed;
static uint8_t s_custom;  // the alarm's own day set when it is none of the presets
static int     s_tmin = 4;

static const int MINUTES[] = {1, 2, 3, 5, 10, 15, 20, 25, 30, 45, 60, 90, 120};
#define NMIN ((int)(sizeof MINUTES / sizeof MINUTES[0]))

static const struct {
    uint8_t     days;
    const char* name;
} REP[] = {{0x1F, "Mon-Fri"}, {0x7F, "Every day"}, {0x60, "Sat, Sun"}, {0, "Once"}};
#define NREP ((int)(sizeof REP / sizeof REP[0]))

static void days_str(uint8_t d, char* out, int n)
{
    for (int i = 0; i < NREP; i++) {
        if (REP[i].days == d) {
            snprintf(out, n, "%s", REP[i].name);
            return;
        }
    }
    static const char* const D2[7] = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};
    int                      o     = 0;
    out[0]                         = 0;
    for (int i = 0; i < 7 && o < n - 4; i++) {
        if (d >> i & 1) {
            o += snprintf(out + o, n - o, "%s%s", o ? " " : "", D2[i]);
        }
    }
}

static int nrows(void)
{
    const int n = alarm_count();
    return 1 + n + (n < ALARM_MAX ? 1 : 0);  // timer, the alarms, "+ New alarm"
}

void alarm_ui_open(void)
{
    s_view = V_LIST;
    s_sel  = alarm_count() ? 1 : 0;
    s_top  = 0;
}

static void open_edit(int idx)
{
    s_idx = idx;
    if (idx < alarm_count()) {
        alarm_get(idx, &s_ed);
    } else {
        s_ed = (alarm_t){.on = 1, .hh = 7, .mi = 0, .days = 0x1F};
    }
    s_custom = 0xFF;
    s_rep_i  = -1;
    for (int i = 0; i < NREP; i++) {
        if (REP[i].days == s_ed.days) {
            s_rep_i = i;
        }
    }
    if (s_rep_i < 0) {
        s_custom = s_ed.days;
        s_rep_i  = NREP;  // the extra "custom" option
    }
    s_field     = F_HOUR;
    s_del_armed = false;
    s_changed   = idx >= alarm_count();
    s_view      = V_EDIT;
}

static void edit_change(int dir)
{
    const int nopt = NREP + (s_custom != 0xFF);
    switch (s_field) {
    case F_HOUR:
        s_ed.hh = (uint8_t)((s_ed.hh + dir + 24) % 24);
        break;
    case F_MIN: {  // 5 min steps from the nearest multiple of 5
        int m   = dir > 0 ? s_ed.mi / 5 * 5 + 5 : (s_ed.mi + 4) / 5 * 5 - 5;
        s_ed.mi = (uint8_t)((m + 60) % 60);
        break;
    }
    case F_REP:
        s_rep_i   = (s_rep_i + dir + nopt) % nopt;
        s_ed.days = s_rep_i < NREP ? REP[s_rep_i].days : s_custom;
        break;
    case F_ON:
        s_ed.on = !s_ed.on;
        break;
    default:
        if (s_del_armed) {  // second press: gone
            if (s_idx < alarm_count()) {
                alarm_del(s_idx);
            }
            s_view = V_LIST;
            s_sel  = s_idx < alarm_count() ? s_idx + 1 : (alarm_count() ? alarm_count() : 0);
            return;
        }
        s_del_armed = true;
        return;
    }
    s_changed = true;
}

static void edit_done(void)
{
    if (s_changed) {
        alarm_put(s_idx, &s_ed);
    }
    s_view = V_LIST;
    s_sel  = 1 + s_idx;
    if (s_sel >= nrows()) {
        s_sel = nrows() - 1;
    }
}

static void timer_toggle(void)
{
    if (alarm_timer_left() >= 0) {
        alarm_timer_cancel();
    } else {
        alarm_timer_start(MINUTES[s_tmin] * 60, NULL);
    }
}

bool alarm_ui_key(int ev)
{
    const bool four = g_set.keys;
    const bool back = ev == BUTTON_BACK || (!four && ev == BUTTON_DOUBLE);
    switch (s_view) {
    case V_LIST: {
        if (back) {
            return false;
        }
        const int n = nrows();
        if (ev == BUTTON_LEFT || ev == BUTTON_RIGHT || (!four && ev == BUTTON_SHORT)) {
            s_sel = (s_sel + (ev == BUTTON_LEFT ? -1 : 1) + n) % n;
        } else if ((four && ev == BUTTON_SHORT) || (!four && ev == BUTTON_LONG)) {
            if (s_sel == 0) {
                s_view = V_TIMER;
            } else {
                open_edit(s_sel - 1);  // past the last alarm = "+ New alarm"
            }
        }
        break;
    }
    case V_EDIT:
        if (back) {
            edit_done();
        } else if (ev == BUTTON_SHORT) {
            s_field     = (s_field + 1) % (s_idx < alarm_count() ? F_COUNT : F_DEL);  // a new one has nothing to delete
            s_del_armed = false;
        } else if (ev == BUTTON_LEFT || ev == BUTTON_RIGHT) {
            edit_change(ev == BUTTON_LEFT ? -1 : 1);
        } else if (ev == BUTTON_LONG && !four) {
            edit_change(1);
        }
        break;
    default:  // timer
        if (back) {
            s_view = V_LIST;
        } else if ((four && ev == BUTTON_SHORT) || (!four && ev == BUTTON_LONG)) {
            timer_toggle();
        } else if (alarm_timer_left() < 0) {
            if (ev == BUTTON_LEFT || ev == BUTTON_RIGHT) {
                s_tmin = (s_tmin + (ev == BUTTON_LEFT ? -1 : 1) + NMIN) % NMIN;
            } else if (!four && ev == BUTTON_SHORT) {
                s_tmin = (s_tmin + 1) % NMIN;
            }
        }
        break;
    }
    return true;
}

/* ------------------------------------------------------------------ drawing -------------------------------- */

static void fit(const ui_font_t* f, char* t, int w)  // cut with "..." to w px
{
    if (ui_text_width(f, t) <= w) {
        return;
    }
    for (int n = (int)strlen(t); n > 0; n--) {
        strcpy(t + n, "...");
        if (ui_text_width(f, t) <= w) {
            return;
        }
        t[n] = 0;
    }
}

static void timer_str(int left, char* out, int n)
{
    if (left >= 3600) {
        snprintf(out, n, "%d:%02d:%02d", left / 3600, left / 60 % 60, left % 60);
    } else {
        snprintf(out, n, "%d:%02d", left / 60, left % 60);
    }
}

static void ltext(const ui_font_t* f, const char* t, int x, int cy, uint16_t c, uint16_t* s, int y0, int y1)
{
    ui_text_center(f, t, x + ui_text_width(f, t) / 2, cy, c, s, y0, y1);  // left-aligned, centred on the row
}

static void head(const char* title, uint16_t* s, int y0, int y1)
{
    gfx_rect(0, y0, SCR_W, y1 - y0, C_BG, s, y0, y1);
    gfx_top_bar(ACC, s, y0, y1);
    ui_text_center(&ui_font_m, title, SCR_W / 2, 22, C_TXT, s, y0, y1);
}

static void render_list(uint16_t* s, int y0, int y1)
{
    head("Alarms", s, y0, y1);
    const int n = nrows(), na = alarm_count();
    if (s_sel < s_top) {
        s_top = s_sel;
    } else if (s_sel >= s_top + LROW_N) {
        s_top = s_sel - LROW_N + 1;
    }
    char t[80];
    for (int r = s_top; r < n && r < s_top + LROW_N; r++) {
        const int top = ROW0 + (r - s_top) * LROW_H, cy = top + LROW_H / 2;
        if (top >= y1 || top + LROW_H <= y0) {
            continue;
        }
        const bool sel = r == s_sel;
        if (sel) {
            ui_rrect(8, top + 1, SCR_W - 16, LROW_H - 2, 8, C_SEL, s, y0, y1);
        }
        if (r == 0) {  // the countdown timer
            alarm_draw_bell(26, cy, 18, ACC, s, y0, y1);
            ltext(&ui_font_m, "Timer", 42, cy, sel ? C_TXT : C_DIM, s, y0, y1);
            const int left = alarm_timer_left();
            if (left >= 0) {
                timer_str(left, t, sizeof t);
                strcat(t, " left");
            } else {
                snprintf(t, sizeof t, "Off");
            }
            ui_text_center(&ui_font_s, t, SCR_W - 22 - ui_text_width(&ui_font_s, t) / 2, cy, left >= 0 ? ACC : C_DIM, s, y0, y1);
        } else if (r <= na) {
            alarm_t a;
            alarm_get(r - 1, &a);
            snprintf(t, sizeof t, "%02d:%02d", a.hh, a.mi);
            ltext(&ui_font_m, t, 20, cy, a.on ? C_TXT : C_DIM, s, y0, y1);
            char d[40];
            days_str(a.days, d, sizeof d);
            if (a.label[0]) {
                snprintf(t, sizeof t, "%s  %s", d, a.label);
            } else {
                snprintf(t, sizeof t, "%s", d);
            }
            fit(&ui_font_s, t, SCR_W - 82 - 64);
            ui_text_center(&ui_font_s, t, 82 + ui_text_width(&ui_font_s, t) / 2, cy, C_DIM, s, y0, y1);
            ui_rrect(SCR_W - 62, cy - 9, 42, 18, 9, a.on ? C_ON : UI_RGB(60, 64, 76), s, y0, y1);
            ui_text_center(&ui_font_s, a.on ? "On" : "Off", SCR_W - 41, cy, a.on ? UI_RGB(10, 30, 16) : C_DIM, s, y0, y1);
        } else {
            ltext(&ui_font_m, "+  New alarm", 20, cy, sel ? ACC : C_DIM, s, y0, y1);
        }
    }
    if (n > LROW_N) {  // scroll marks
        if (s_top > 0) {
            gfx_tri(SCR_W / 2 - 5, ROW0 - 1, SCR_W / 2 + 5, ROW0 - 1, SCR_W / 2, ROW0 - 6, C_DIM, 1, s, y0, y1);
        }
        if (s_top + LROW_N < n) {
            const int b = ROW0 + LROW_N * LROW_H;
            gfx_tri(SCR_W / 2 - 5, b + 1, SCR_W / 2 + 5, b + 1, SCR_W / 2, b + 6, C_DIM, 1, s, y0, y1);
        }
    }
    ui_text_center(&ui_font_s, g_set.keys ? "< >  choose      OK  open      Back  menu" : "Short: next   Long: open   Double: menu",
                   SCR_W / 2, HINT_Y, C_DIM, s, y0, y1);
}

static void render_edit(uint16_t* s, int y0, int y1)
{
    head(s_idx < alarm_count() ? "Alarm" : "New alarm", s, y0, y1);
    static const char* const LABEL[F_COUNT] = {"Hour", "Minute", "Repeat", "Alarm", "Delete"};
    const int                nf             = s_idx < alarm_count() ? F_COUNT : F_DEL;
    char                     v[F_COUNT][24];
    snprintf(v[F_HOUR], sizeof v[0], "%02d", s_ed.hh);
    snprintf(v[F_MIN], sizeof v[0], "%02d", s_ed.mi);
    days_str(s_ed.days, v[F_REP], sizeof v[0]);
    snprintf(v[F_ON], sizeof v[0], "%s", s_ed.on ? "On" : "Off");
    snprintf(v[F_DEL], sizeof v[0], "%s", s_del_armed ? "Again: delete" : s_field == F_DEL ? "Press < >" : "");
    for (int r = 0; r < nf; r++) {
        const int top = ROW0 + r * EDIT_H, cy = top + EDIT_H / 2;
        if (top >= y1 || top + EDIT_H <= y0) {
            continue;
        }
        const bool sel = r == s_field;
        if (sel) {
            ui_rrect(8, top + 1, SCR_W - 16, EDIT_H - 2, 8, C_SEL, s, y0, y1);
        }
        const uint16_t lc = r == F_DEL ? C_RED : sel ? UI_RGB(255, 255, 255) : UI_RGB(170, 174, 184);
        ui_text_center(&ui_font_m, LABEL[r], 18 + ui_text_width(&ui_font_m, LABEL[r]) / 2, cy, lc, s, y0, y1);
        if (!v[r][0]) {
            continue;
        }
        const ui_font_t* f  = r == F_DEL ? &ui_font_s : &ui_font_m;
        const uint16_t   vc = r == F_DEL ? C_RED : (r == F_ON && !s_ed.on) ? C_DIM : sel ? ACC : UI_RGB(220, 222, 228);
        const int        vw = ui_text_width(f, v[r]);
        const int        vx = SCR_W - 34 - vw / 2;
        ui_text_center(f, v[r], vx, cy, vc, s, y0, y1);
        if (sel && r != F_DEL) {
            ui_text_center(&ui_font_m, "<", vx - vw / 2 - 12, cy, ACC, s, y0, y1);
            ui_text_center(&ui_font_m, ">", SCR_W - 20, cy, ACC, s, y0, y1);
        }
    }
    ui_text_center(&ui_font_s, g_set.keys ? "OK  next    < >  change    Back  save" : "Short: next   Long: change   Double: save",
                   SCR_W / 2, HINT_Y, C_DIM, s, y0, y1);
}

static void render_timer(uint16_t* s, int y0, int y1)
{
    head("Timer", s, y0, y1);
    const int left = alarm_timer_left();
    char      t[24];
    if (left >= 0) {
        timer_str(left, t, sizeof t);
        ui_text_center(&ui_font_clock, t, SCR_W / 2, 104, ACC, s, y0, y1);
        ui_text_center(&ui_font_m, "left", SCR_W / 2, 152, C_DIM, s, y0, y1);
        ui_text_center(&ui_font_s, g_set.keys ? "OK  stop          Back  list" : "Long: stop     Double: back", SCR_W / 2,
                       HINT_Y, C_DIM, s, y0, y1);
    } else {
        snprintf(t, sizeof t, "%d", MINUTES[s_tmin]);
        ui_text_center(&ui_font_clock, t, SCR_W / 2, 104, C_TXT, s, y0, y1);
        ui_text_center(&ui_font_m, "minutes", SCR_W / 2, 152, C_DIM, s, y0, y1);
        ui_text_center(&ui_font_l, "<", 52, 104, ACC, s, y0, y1);
        ui_text_center(&ui_font_l, ">", SCR_W - 52, 104, ACC, s, y0, y1);
        ui_text_center(&ui_font_s, g_set.keys ? "< >  minutes      OK  start      Back  list" : "Short: more   Long: start   Double: back",
                       SCR_W / 2, HINT_Y, C_DIM, s, y0, y1);
    }
}

void alarm_ui_render(int64_t now, uint16_t* s, int y0, int y1)
{
    (void)now;
    if (s_view == V_LIST) {
        render_list(s, y0, y1);
    } else if (s_view == V_EDIT) {
        render_edit(s, y0, y1);
    } else {
        render_timer(s, y0, y1);
    }
}
