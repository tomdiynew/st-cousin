/* Mode 3: calendar. See calendar.h; data from cal_net.c (time, weather) and cal_data.c (lunar, holidays). */
#include "calendar.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "cal_data.h"
#include "cal_net.h"
#include "gfx.h"
#include "screen.h"
#include "settings.h"
#include "ui.h"

#define W SCR_W
#define H SCR_H

#define C_BG     UI_RGB(14, 16, 22)
#define C_BAR    UI_RGB(26, 29, 38)
#define C_TXT    UI_RGB(236, 238, 242)
#define C_DIM    UI_RGB(141, 147, 160)
#define C_FAINT  UI_RGB(100, 105, 117)
#define C_ACCENT UI_RGB(30, 150, 100)
#define C_GREEN  UI_RGB(92, 214, 160)
#define C_RED    UI_RGB(255, 106, 94)
#define C_SUN    UI_RGB(255, 194, 74)
#define C_CLOUD  UI_RGB(184, 190, 201)
#define C_RAIN   UI_RGB(127, 184, 255)
#define C_CARD   UI_RGB(26, 29, 38)
#define C_CARD0  UI_RGB(26, 42, 36)

enum { V_TODAY, V_MONTH, V_WEATHER, V_COUNT };

static int     s_view;
static int64_t s_view_at;  // when the view last changed (auto rotation)

/* Everything a frame shows, worked out once a second (at the first strip) */
static struct {
    bool          synced;
    int           y, m, d, wd, hh, mi;
    lunar_t       lunar;
    bool          lunar_ok;
    int           term, term_ago;
    const char*   next_hol;
    int           next_days;
    int           week;
    cal_weather_t w;
    bool          w_ok;
    int           w_age_min;
    char          w_upd[8];  // local time of the forecast, "19:00"
    /* month grid */
    int           first_col, ndays, prev_ndays, rows;
    uint8_t       hol[32];   // 1 = a holiday that day
} S;
static time_t s_calc_at = -1;

static const char* const MONTHS[] = {"January", "February", "March",     "April",   "May",      "June",
                                     "July",    "August",   "September", "October", "November", "December"};
static const char* const DAYS[]   = {"MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY", "FRIDAY", "SATURDAY", "SUNDAY"};
static const char* const DAY3[]   = {"MON", "TUE", "WED", "THU", "FRI", "SAT", "SUN"};
static const char* const DAYS3[]  = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};

static void recompute(void)
{
    time_t utc;
    S.synced = cal_time_now(&utc);
    if (utc == s_calc_at) {
        return;
    }
    s_calc_at   = utc;
    S.w_ok      = cal_weather_get(&S.w);
    if (!S.synced) {
        return;
    }
    const long local = (long)utc + g_set.tz_off;
    long       day   = local >= 0 ? local / 86400 : (local - 86399) / 86400;
    const long sec   = local - day * 86400;
    S.hh             = (int)(sec / 3600);
    S.mi             = (int)(sec / 60 % 60);
    int y, m, d;
    cal_from_day_number(day, &y, &m, &d);
    {  // all of it once a second: cheap enough, and settings changes show at once
        S.y = y, S.m = m, S.d = d;
        S.wd       = cal_weekday(y, m, d);
        S.week     = cal_iso_week(y, m, d);
        S.lunar_ok = lunar_from_solar(y, m, d, &S.lunar);
        S.term     = solar_term(y, m, d, &S.term_ago);
        S.next_hol = cal_next_holiday(y, m, d, g_set.cal_hol, g_set.cal_cn, &S.next_days);
        S.ndays    = cal_days_in_month(y, m);
        S.prev_ndays = cal_days_in_month(m == 1 ? y - 1 : y, m == 1 ? 12 : m - 1);
        const int wd1 = cal_weekday(y, m, 1);
        S.first_col   = g_set.cal_week ? (wd1 + 1) % 7 : wd1;
        S.rows        = (S.first_col + S.ndays + 6) / 7;
        for (int i = 1; i <= S.ndays; i++) {
            S.hol[i] = cal_holiday(y, m, i, g_set.cal_hol, g_set.cal_cn, NULL) != NULL;
        }
    }
    if (S.w_ok) {
        S.w_age_min      = (int)((utc - S.w.at) / 60);
        const long t     = (long)S.w.at + g_set.tz_off;
        const long s     = ((t % 86400) + 86400) % 86400;
        snprintf(S.w_upd, sizeof S.w_upd, "%02ld:%02ld", s / 3600, s / 60 % 60);
    }
}

/* ------------------------------------------------------------------ drawing helpers ----------------------- */

static int cap_h(const ui_font_t* f) { return f->ascent - f->cap; }

/* Width of text in which '^' is a degree ring */
static int deg_r(const ui_font_t* f) { return cap_h(f) / 6 + 1; }
static int tw(const ui_font_t* f, const char* s)
{
    int  w = 0;
    char ch[2] = {0, 0};
    for (; *s; s++) {
        if (*s == '^') {
            w += deg_r(f) * 2 + 3;
        } else {
            ch[0] = *s;
            w += ui_text_width(f, ch);
        }
    }
    return w;
}

/* Text with the top of its capitals at `ycap`; align 0 = left of x, 1 = centred on x, 2 = right of it ends at x.
 * '^' draws a degree ring. Returns the width. */
static int txt(const ui_font_t* f, const char* s, int x, int ycap, int align, uint16_t col, uint16_t bg,
               uint16_t* strip, int y0, int y1)
{
    const int w = tw(f, s);
    x -= align == 1 ? w / 2 : align == 2 ? w : 0;
    const int top = ycap - f->cap;
    if (top > y1 || top + f->line_h < y0) {
        return w;
    }
    char run[64];
    int  n = 0;
    for (const char* p = s;; p++) {
        if (*p == '^' || !*p) {
            run[n] = 0;
            if (n) {
                ui_text(f, run, x, top, col, strip, y0, y1);
                x += ui_text_width(f, run);
                n = 0;
            }
            if (!*p) {
                break;
            }
            const int r = deg_r(f);
            gfx_circle(x + 1.5f + r, ycap + r, r + 0.6f, col, 1, strip, y0, y1);
            gfx_circle(x + 1.5f + r, ycap + r, r - 1.1f, bg, 1, strip, y0, y1);
            x += r * 2 + 3;
        } else if (n < (int)sizeof run - 1) {
            run[n++] = *p;
        }
    }
    return w;
}

/* Temperature in the chosen unit, rounded, with a degree ring: "14^" */
static void temp_str(char* out, size_t n, float c)
{
    const float v = g_set.cal_unit ? c * 9 / 5 + 32 : c;
    snprintf(out, n, "%d^", (int)lroundf(v));
}

static bool in_rows(int top, int h, int y0, int y1) { return top < y1 && top + h > y0; }

/* ------------------------------------------------------------------ weather icons -------------------------- */

typedef enum { I_SUN, I_PART, I_CLOUD, I_FOG, I_DRIZZLE, I_RAIN, I_SNOW, I_THUNDER } icon_t;

static icon_t icon_of(int code)
{
    if (code <= 1) return I_SUN;
    if (code == 2) return I_PART;
    if (code == 3) return I_CLOUD;
    if (code == 45 || code == 48) return I_FOG;
    if (code >= 51 && code <= 57) return I_DRIZZLE;
    if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return I_RAIN;
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return I_SNOW;
    if (code >= 95) return I_THUNDER;
    return I_CLOUD;
}

static const char* weather_name(int code)
{
    static const char* const n[] = {"Clear", "Partly cloudy", "Cloudy", "Fog", "Drizzle", "Rain", "Snow", "Thunder"};
    if (code == 1) return "Mainly clear";
    if (code >= 80 && code <= 82) return "Showers";
    return n[icon_of(code)];
}

static void sun(float cx, float cy, float r, uint16_t* s, int y0, int y1)
{
    for (int i = 0; i < 8; i++) {
        const float a = i * (float)M_PI / 4, c = cosf(a), d = sinf(a);
        gfx_capsule(cx + c * r * 1.45f, cy + d * r * 1.45f, cx + c * r * 1.9f, cy + d * r * 1.9f, r * 0.16f, C_SUN, 1, s,
                    y0, y1);
    }
    gfx_circle(cx, cy, r, C_SUN, 1, s, y0, y1);
}

static void cloud(float cx, float cy, float z, uint16_t col, uint16_t* s, int y0, int y1)
{
    gfx_circle(cx - 0.17f * z, cy + 0.02f * z, 0.17f * z, col, 1, s, y0, y1);
    gfx_circle(cx + 0.04f * z, cy - 0.07f * z, 0.23f * z, col, 1, s, y0, y1);
    gfx_circle(cx + 0.24f * z, cy + 0.05f * z, 0.15f * z, col, 1, s, y0, y1);
    gfx_capsule(cx - 0.2f * z, cy + 0.08f * z, cx + 0.25f * z, cy + 0.08f * z, 0.12f * z, col, 1, s, y0, y1);
}

/* Icon of size z (about z x z pixels) centred on (cx, cy) */
static void icon(int code, float cx, float cy, float z, uint16_t* s, int y0, int y1)
{
    if (!in_rows((int)(cy - z / 2) - 2, (int)z + 4, y0, y1)) {
        return;
    }
    const icon_t i = icon_of(code);
    switch (i) {
    case I_SUN:
        sun(cx, cy, z * 0.22f, s, y0, y1);
        break;
    case I_PART:
        sun(cx - z * 0.14f, cy - z * 0.14f, z * 0.15f, s, y0, y1);
        cloud(cx + z * 0.06f, cy + z * 0.1f, z * 0.85f, C_CLOUD, s, y0, y1);
        break;
    case I_CLOUD:
        cloud(cx, cy, z, C_CLOUD, s, y0, y1);
        break;
    case I_FOG:
        for (int k = 0; k < 3; k++) {
            const float y = cy - z * 0.2f + k * z * 0.2f, dx = k == 1 ? z * 0.06f : 0;
            gfx_capsule(cx - z * 0.32f + dx, y, cx + z * 0.32f + dx, y, z * 0.05f, C_CLOUD, 1, s, y0, y1);
        }
        break;
    default: {
        cloud(cx, cy - z * 0.12f, z, C_CLOUD, s, y0, y1);
        const float yb = cy + z * 0.18f;
        for (int k = -1; k <= 1; k++) {
            const float x = cx + k * z * 0.2f;
            if (i == I_SNOW || i == I_DRIZZLE) {
                gfx_circle(x, yb + z * 0.08f, z * (i == I_SNOW ? 0.055f : 0.04f), i == I_SNOW ? C_TXT : C_RAIN, 1, s,
                           y0, y1);
            } else if (i == I_RAIN) {
                gfx_capsule(x + z * 0.04f, yb, x - z * 0.04f, yb + z * 0.18f, z * 0.035f, C_RAIN, 1, s, y0, y1);
            }
        }
        if (i == I_THUNDER) {
            gfx_tri(cx + z * 0.06f, yb - z * 0.04f, cx - z * 0.12f, yb + z * 0.16f, cx + z * 0.01f, yb + z * 0.16f,
                    C_SUN, 1, s, y0, y1);
            gfx_tri(cx + z * 0.02f, yb + z * 0.12f, cx + z * 0.12f, yb + z * 0.12f, cx - z * 0.08f, yb + z * 0.34f,
                    C_SUN, 1, s, y0, y1);
        }
    }
    }
}

/* ------------------------------------------------------------------ views ---------------------------------- */

#define BAR_Y 212

static void bottom_bar(uint16_t* s, int y0, int y1) { gfx_rect(0, BAR_Y, W, H - BAR_Y, C_BAR, s, y0, y1); }

/* "Christmas in 16 days" etc., centred in the bottom bar; the smaller font if it does not fit */
static void holiday_line(uint16_t* s, int y0, int y1)
{
    char a[48], b[24];
    if (!S.next_hol) {
        snprintf(a, sizeof a, "%s", "");
        b[0] = 0;
    } else if (S.next_days == 0) {
        snprintf(a, sizeof a, "Today: ");
        snprintf(b, sizeof b, "%s", S.next_hol);
    } else if (S.next_days == 1) {
        snprintf(a, sizeof a, "%s ", S.next_hol);
        snprintf(b, sizeof b, "tomorrow");
    } else {
        snprintf(a, sizeof a, "%s in ", S.next_hol);
        snprintf(b, sizeof b, "%d days", S.next_days);
    }
    const ui_font_t* f = &ui_font_m;
    if (tw(f, a) + tw(f, b) > W - 16) {
        f = &ui_font_s;
    }
    const int x   = (W - tw(f, a) - tw(f, b)) / 2;
    const int cy  = BAR_Y + (H - BAR_Y - cap_h(f)) / 2;
    const int wa  = txt(f, a, x, cy, 0, C_TXT, C_BAR, s, y0, y1);
    txt(f, b, x + wa, cy, 0, C_RED, C_BAR, s, y0, y1);
}

static void view_today(uint16_t* s, int y0, int y1)
{
    char buf[48];
    txt(&ui_font_s, g_set.city, W - 14, 16, 2, C_DIM, C_BG, s, y0, y1);
    if (!S.synced) {
        txt(&ui_font_clock, "--:--", 12, 40, 0, C_FAINT, C_BG, s, y0, y1);
        txt(&ui_font_m, "Waiting for the time", 14, 94, 0, C_DIM, C_BG, s, y0, y1);
        bottom_bar(s, y0, y1);
        txt(&ui_font_s, "Needs Wi-Fi (see the settings page)", W / 2, BAR_Y + 10, 1, C_DIM, C_BAR, s, y0, y1);
        return;
    }
    txt(&ui_font_m, DAYS[S.wd], 14, 14, 0, C_DIM, C_BG, s, y0, y1);
    int hh = S.hh;
    if (!g_set.cal_24h) {
        hh = hh % 12 ? hh % 12 : 12;
    }
    snprintf(buf, sizeof buf, g_set.cal_24h ? "%02d:%02d" : "%d:%02d", hh, S.mi);
    const int cw = txt(&ui_font_clock, buf, 12, 38, 0, C_TXT, C_BG, s, y0, y1);
    if (!g_set.cal_24h) {
        txt(&ui_font_m, S.hh < 12 ? "AM" : "PM", 12 + cw + 6, 38, 0, C_DIM, C_BG, s, y0, y1);
    }
    snprintf(buf, sizeof buf, "%d %s %d", S.d, MONTHS[S.m - 1], S.y);
    txt(&ui_font_m, buf, 14, 94, 0, C_TXT, C_BG, s, y0, y1);
    gfx_rect(14, 117, W - 28, 1, UI_RGB(42, 46, 58), s, y0, y1);

    /* left: lunar date and solar term */
    if (g_set.cal_lunar && S.lunar_ok) {
        txt(&ui_font_s, "LUNAR", 14, 128, 0, C_DIM, C_BG, s, y0, y1);
        snprintf(buf, sizeof buf, "%sonth %d, day %d", S.lunar.leap ? "Leap m" : "M", S.lunar.month, S.lunar.day);
        txt(&ui_font_m, buf, 14, 143, 0, C_TXT, C_BG, s, y0, y1);
        snprintf(buf, sizeof buf, "%s%s", S.term_ago == 0 ? "Today: " : "", solar_term_name(S.term));
        const int w1 = txt(&ui_font_s, buf, 14, 164, 0, C_DIM, C_BG, s, y0, y1);
        gfx_circle(14 + w1 + 6, 168.5f, 1.6f, C_DIM, 1, s, y0, y1);
        txt(&ui_font_s, lunar_animal(S.lunar.year), 14 + w1 + 12, 164, 0, C_DIM, C_BG, s, y0, y1);
    } else {
        txt(&ui_font_s, "WEEK", 14, 128, 0, C_DIM, C_BG, s, y0, y1);
        snprintf(buf, sizeof buf, "Week %d", S.week);
        txt(&ui_font_m, buf, 14, 143, 0, C_TXT, C_BG, s, y0, y1);
    }
    /* right: today's weather */
    if (S.w_ok) {
        icon(S.w.now_code, 188, 146, 38, s, y0, y1);
        temp_str(buf, sizeof buf, S.w.now_t);
        txt(&ui_font_lb, buf, 212, 128, 0, C_TXT, C_BG, s, y0, y1);
        char lo[8], hi[8];
        temp_str(lo, sizeof lo, S.w.lo[0]);
        temp_str(hi, sizeof hi, S.w.hi[0]);
        snprintf(buf, sizeof buf, "%s - %s", lo, hi);
        txt(&ui_font_s, buf, 212, 156, 0, C_DIM, C_BG, s, y0, y1);
        if (S.w.pop[0] >= 0) {
            snprintf(buf, sizeof buf, "Rain %d%%", S.w.pop[0]);
            txt(&ui_font_s, buf, 212, 172, 0, C_RAIN, C_BG, s, y0, y1);
        }
    } else {
        txt(&ui_font_s, "Weather...", W - 14, 150, 2, C_FAINT, C_BG, s, y0, y1);
    }
    bottom_bar(s, y0, y1);
    holiday_line(s, y0, y1);
}

#define GRID_X  7
#define GRID_W  38
#define GRID_Y  60
#define GRID_RH 25

static void view_month(uint16_t* s, int y0, int y1)
{
    char buf[32];
    if (!S.synced) {
        txt(&ui_font_m, "Waiting for the time", W / 2, 110, 1, C_DIM, C_BG, s, y0, y1);
        return;
    }
    snprintf(buf, sizeof buf, "%s %d", MONTHS[S.m - 1], S.y);
    const int tw0 = txt(&ui_font_lb, buf, 12, 14, 0, C_TXT, C_BG, s, y0, y1);
    snprintf(buf, sizeof buf, "Week %d", S.week);
    if (12 + tw0 + 10 + tw(&ui_font_s, buf) <= W - 12) {  // only where the month name leaves room
        txt(&ui_font_s, buf, W - 12, 24, 2, C_DIM, C_BG, s, y0, y1);
    }
    for (int c = 0; c < 7; c++) {
        const int wd = g_set.cal_week ? (c + 6) % 7 : c;  // weekday shown in column c
        txt(&ui_font_s, DAY3[wd], GRID_X + GRID_W * c + GRID_W / 2, 45, 1, wd == 6 ? C_RED : C_DIM, C_BG, s, y0, y1);
    }
    /* rows are fitted to 5 or 6 weeks */
    const int rh = S.rows > 5 ? GRID_RH : GRID_RH + 5;
    for (int r = 0; r < S.rows; r++) {
        const int top = GRID_Y + r * rh;
        if (!in_rows(top, rh, y0, y1)) {
            continue;
        }
        for (int c = 0; c < 7; c++) {
            const int idx = r * 7 + c - S.first_col + 1;  // day of this month, may be outside 1..ndays
            const int wd  = g_set.cal_week ? (c + 6) % 7 : c;
            const int cx  = GRID_X + GRID_W * c + GRID_W / 2;
            const bool other = idx < 1 || idx > S.ndays;
            const int  dn    = idx < 1 ? S.prev_ndays + idx : idx > S.ndays ? idx - S.ndays : idx;
            const bool today = !other && idx == S.d;
            uint16_t   col   = other ? C_FAINT : wd == 6 ? UI_RGB(255, 138, 128) : C_TXT;
            uint16_t   bg    = C_BG;
            if (today) {
                ui_rrect(cx - 15, top + 1, 30, 20, 10, C_ACCENT, s, y0, y1);
                col = UI_RGB(255, 255, 255);
                bg  = C_ACCENT;
            }
            snprintf(buf, sizeof buf, "%d", dn);
            txt(&ui_font_m, buf, cx, top + 4, 1, col, bg, s, y0, y1);
            if (!other && S.hol[idx]) {
                gfx_circle(cx, top + 23.5f, 1.8f, C_RED, 1, s, y0, y1);
            }
        }
    }
    bottom_bar(s, y0, y1);
    if (S.next_hol) {
        int yy, mm, dd;
        cal_from_day_number(cal_day_number(S.y, S.m, S.d) + S.next_days, &yy, &mm, &dd);
        char line[64];
        snprintf(line, sizeof line, "Next: %s, %s %d", S.next_hol, DAYS3[cal_weekday(yy, mm, dd)], dd);
        if (mm != S.m) {
            snprintf(line, sizeof line, "Next: %s, %d %.3s", S.next_hol, dd, MONTHS[mm - 1]);
        }
        const ui_font_t* f = tw(&ui_font_m, line) + 12 > W - 16 ? &ui_font_s : &ui_font_m;
        const int        w = tw(f, line) + 10;
        const int        x = (W - w) / 2, cy = BAR_Y + (H - BAR_Y - cap_h(f)) / 2;
        gfx_circle(x + 3, cy + cap_h(f) / 2.0f, 3, C_RED, 1, s, y0, y1);
        txt(f, line, x + 10, cy, 0, C_TXT, C_BAR, s, y0, y1);
    }
}

static void view_weather(uint16_t* s, int y0, int y1)
{
    char buf[48];
    const int cw = txt(&ui_font_lb, g_set.city, 12, 14, 0, C_TXT, C_BG, s, y0, y1);
    if (!S.w_ok) {
        txt(&ui_font_m, "Waiting for the weather", W / 2, 110, 1, C_DIM, C_BG, s, y0, y1);
        bottom_bar(s, y0, y1);
        txt(&ui_font_s, "Open-Meteo, needs Wi-Fi", W / 2, BAR_Y + 10, 1, C_DIM, C_BAR, s, y0, y1);
        return;
    }
    char t[8];
    temp_str(t, sizeof t, S.w.now_t);
    snprintf(buf, sizeof buf, "Now %s  %s", t, weather_name(S.w.now_code));
    const ui_font_t* f = 12 + cw + 12 + tw(&ui_font_m, buf) <= W - 12 ? &ui_font_m : &ui_font_s;
    txt(f, buf, W - 12, f == &ui_font_m ? 19 : 22, 2, C_DIM, C_BG, s, y0, y1);
    for (int i = 0; i < CAL_DAYS; i++) {
        const int x = 7 + i * 54, top = 48, h = 158;
        if (!in_rows(top, h, y0, y1)) {
            continue;
        }
        const uint16_t card = i == 0 ? C_CARD0 : C_CARD;
        ui_rrect(x, top, 50, h, 9, card, s, y0, y1);
        const int cx = x + 25;
        const char* name = "TODAY";
        if (i > 0) {
            name = S.synced ? DAY3[(S.wd + i) % 7] : "";
        }
        txt(&ui_font_s, name, cx, top + 10, 1, i == 0 ? C_GREEN : C_TXT, card, s, y0, y1);
        icon(S.w.code[i], cx, top + 46, 34, s, y0, y1);
        temp_str(t, sizeof t, S.w.hi[i]);
        txt(&ui_font_lb, t, cx + 2, top + 72, 1, C_TXT, card, s, y0, y1);
        temp_str(t, sizeof t, S.w.lo[i]);
        txt(&ui_font_m, t, cx + 2, top + 104, 1, C_DIM, card, s, y0, y1);
        if (S.w.pop[i] >= 0) {
            snprintf(buf, sizeof buf, "%d%%", S.w.pop[i]);
            txt(&ui_font_s, buf, cx, top + 132, 1, C_RAIN, card, s, y0, y1);
        }
    }
    bottom_bar(s, y0, y1);
    snprintf(buf, sizeof buf, S.synced ? "Updated %s  -  Open-Meteo" : "Open-Meteo", S.w_upd);
    txt(&ui_font_s, buf, W / 2, BAR_Y + 10, 1, C_DIM, C_BAR, s, y0, y1);
}

/* ------------------------------------------------------------------ mode hooks ----------------------------- */

static int64_t s_now;

void calendar_start(void) { cal_net_start(); }

void calendar_long(void)
{
    s_view    = (s_view + 1) % V_COUNT;
    s_view_at = s_now;
}

void calendar_render(int64_t now, uint16_t* s, int y0, int y1)
{
    s_now = now;
    if (y0 == 0) {
        recompute();
        if (g_set.cal_rot && now - s_view_at >= g_set.cal_rot * 1000LL) {
            s_view    = (s_view + 1) % V_COUNT;
            s_view_at = now;
        }
    }
    for (int i = 0; i < W * (y1 - y0); i++) {
        s[i] = C_BG;
    }
    gfx_rect(0, 0, W, 6, C_ACCENT, s, y0, y1);
    /* view dots, top right of the bar */
    for (int v = 0; v < V_COUNT; v++) {
        gfx_circle(W - 30 + v * 9, 3, 2, v == s_view ? UI_RGB(255, 255, 255) : UI_RGB(20, 90, 60), 1, s, y0, y1);
    }
    switch (s_view) {
    case V_TODAY:
        view_today(s, y0, y1);
        break;
    case V_MONTH:
        view_month(s, y0, y1);
        break;
    default:
        view_weather(s, y0, y1);
    }
}
