/* See alarm.h */
#include "auth.h"
#include "alarm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "beeper.h"
#include "clock.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "gfx.h"
#include "nvs.h"
#include "screen.h"
#include "settings.h"
#include "ui.h"

static const char* TAG = "alarm";

static alarm_t s_al[ALARM_MAX];
static int     s_n;
static int     s_ringing = -1;     // index ringing (ALARM_MAX = test / snooze), -1 = none
static int64_t s_ring_at;          // esp_timer time it started ringing (monotonic: clock jumps can't affect it)
static long    s_last_fired = -1;  // local minute last checked as fired (no double ring in one minute)
static long    s_snooze_min = -1;  // local minute a snoozed alarm rings again
static char    s_ring_label[24];
static int     s_ring_hh, s_ring_mi;
static int64_t s_ring_t0;

#define RING_MAX_MIN 3
#define SNOOZE_MIN   5

static void save(void)
{
    nvs_handle_t h;
    if (nvs_open("buddy", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_blob(h, "alarms", s_al, sizeof(alarm_t) * s_n);
        nvs_commit(h);
        nvs_close(h);
    }
}

void alarm_init(void)
{
    nvs_handle_t h;
    if (nvs_open("buddy", NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof s_al;
        if (nvs_get_blob(h, "alarms", s_al, &len) == ESP_OK) {
            s_n = (int)(len / sizeof(alarm_t));
        }
        nvs_close(h);
    }
}

static void ring(int idx, int hh, int mi, const char* label)
{
    s_ringing = idx;
    s_ring_at = esp_timer_get_time();
    s_ring_hh = hh, s_ring_mi = mi;
    snprintf(s_ring_label, sizeof s_ring_label, "%s", label && *label ? label : "Alarm");
    s_ring_t0 = 0;
    beeper_play(BEEP_ALARM, g_set.alarm_vol);
    ESP_LOGI(TAG, "ringing %02d:%02d %s", hh, mi, s_ring_label);
}

static void stop(void)
{
    s_ringing = -1;
    beeper_stop();
}

static int64_t s_timer_end;  // esp_timer time the countdown ends, 0 = none
static char    s_timer_label[24];

void alarm_timer_start(int seconds, const char* label)
{
    s_timer_end = esp_timer_get_time() + (int64_t)seconds * 1000000;
    if (label && *label) {
        snprintf(s_timer_label, sizeof s_timer_label, "%s", label);
    } else {
        snprintf(s_timer_label, sizeof s_timer_label, "Timer %d min", (seconds + 30) / 60);
    }
    ESP_LOGI(TAG, "timer %d s: %s", seconds, s_timer_label);
}

void alarm_timer_cancel(void) { s_timer_end = 0; }

int alarm_timer_left(void)
{
    if (!s_timer_end) {
        return -1;
    }
    const int64_t left = s_timer_end - esp_timer_get_time();
    return left > 0 ? (int)((left + 999999) / 1000000) : 0;
}

void alarm_badge_render(uint16_t* s, int y0, int y1)
{
    const int left = alarm_timer_left();
    if (left < 0 || s_ringing >= 0 || y0 > 30) {
        return;
    }
    char buf[40];
    if (left >= 3600) {
        snprintf(buf, sizeof buf, "%d:%02d:%02d", left / 3600, left / 60 % 60, left % 60);
    } else {
        snprintf(buf, sizeof buf, "%d:%02d", left / 60, left % 60);
    }
    const int w = ui_text_width(&ui_font_s, buf) + 16;
    ui_rrect(SCR_W - w - 4, 4, w, 22, 11, UI_RGB(255, 150, 40), s, y0, y1);
    ui_text_center(&ui_font_s, buf, SCR_W - 4 - w / 2, 15, UI_RGB(20, 20, 24), s, y0, y1);
}

void alarm_tick(void)
{
    local_t t;
    const bool have_clock = clock_local(&t);
    if (s_timer_end && esp_timer_get_time() >= s_timer_end && s_ringing < 0) {
        s_timer_end = 0;
        ring(ALARM_MAX, have_clock ? t.hh : 0, have_clock ? t.mi : 0, s_timer_label);
        return;
    }
    if (s_ringing >= 0) {
        if (esp_timer_get_time() - s_ring_at >= (int64_t)RING_MAX_MIN * 60 * 1000000) {
            ESP_LOGI(TAG, "not answered, stopped");
            stop();
        }
        return;
    }
    if (!have_clock) {
        return;
    }
    const long minute = t.day * 1440 + t.hh * 60 + t.mi;  // day = days since 1970: no wrap at month/year end
    if (minute == s_last_fired) {
        return;
    }
    if (s_snooze_min >= 0 && minute >= s_snooze_min) {  // >=: a clock step forward must not skip it
        s_last_fired = minute;
        s_snooze_min = -1;
        ring(ALARM_MAX, t.hh, t.mi, s_ring_label);
        return;
    }
    for (int i = 0; i < s_n; i++) {
        alarm_t* a = &s_al[i];
        if (!a->on || a->hh != t.hh || a->mi != t.mi || (a->days && !(a->days >> t.wd & 1))) {
            continue;
        }
        s_last_fired = minute;
        if (!a->days) {
            a->on = 0;  // a one-off alarm
            save();
        }
        ring(i, a->hh, a->mi, a->label);
        return;
    }
}

bool alarm_ringing(void) { return s_ringing >= 0; }

void alarm_key(bool long_press)
{
    if (s_ringing < 0) {
        return;
    }
    if (long_press) {
        local_t t;
        if (clock_local(&t)) {
            s_snooze_min = t.day * 1440 + t.hh * 60 + t.mi + SNOOZE_MIN;
        }
        ESP_LOGI(TAG, "snooze %d min", SNOOZE_MIN);
    } else {
        s_snooze_min = -1;
        ESP_LOGI(TAG, "stopped");
    }
    stop();
}

void alarm_test(void)
{
    local_t t;
    const bool ok = clock_local(&t);
    ring(ALARM_MAX, ok ? t.hh : 0, ok ? t.mi : 0, "Test");
}

bool alarm_next(char* out, int n)
{
    local_t t;
    if (!clock_local(&t)) {
        return false;
    }
    static const char* const D[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    const int now = t.hh * 60 + t.mi;
    int       best = -1, best_d = 0, best_i = 0;
    for (int i = 0; i < s_n; i++) {
        if (!s_al[i].on) {
            continue;
        }
        const int m = s_al[i].hh * 60 + s_al[i].mi;
        for (int k = 0; k < 8; k++) {
            const int wd = (t.wd + k) % 7;
            if ((k == 0 && m <= now) || (s_al[i].days && !(s_al[i].days >> wd & 1))) {
                continue;
            }
            const int in = k * 1440 + m - now;
            if (best < 0 || in < best) {
                best = in, best_d = k, best_i = i;
            }
            break;
        }
    }
    if (best < 0) {
        return false;
    }
    if (best_d == 0) {
        snprintf(out, n, "%02d:%02d", s_al[best_i].hh, s_al[best_i].mi);
    } else {
        snprintf(out, n, "%s %02d:%02d", best_d == 1 ? "Tmrw" : D[(t.wd + best_d) % 7], s_al[best_i].hh,
                 s_al[best_i].mi);
    }
    return true;
}

/* ------------------------------------------------------------------ screen --------------------------------- */

static void bell(float cx, float cy, float z, uint16_t col, float tilt, uint16_t* s, int y0, int y1)
{
    const float dx = tilt * z;
    gfx_circle(cx + dx * 0.3f, cy - z * 0.12f, z * 0.3f, col, 1, s, y0, y1);
    gfx_tri(cx - z * 0.3f + dx * 0.3f, cy - z * 0.1f, cx + z * 0.3f + dx * 0.3f, cy - z * 0.1f, cx + z * 0.45f + dx,
            cy + z * 0.3f, col, 1, s, y0, y1);
    gfx_tri(cx - z * 0.3f + dx * 0.3f, cy - z * 0.1f, cx - z * 0.45f + dx, cy + z * 0.3f, cx + z * 0.45f + dx,
            cy + z * 0.3f, col, 1, s, y0, y1);
    gfx_capsule(cx - z * 0.48f + dx, cy + z * 0.32f, cx + z * 0.48f + dx, cy + z * 0.32f, z * 0.05f, col, 1, s, y0, y1);
    gfx_circle(cx + dx * 1.2f, cy + z * 0.44f, z * 0.08f, col, 1, s, y0, y1);
    gfx_circle(cx + dx * 0.3f, cy - z * 0.45f, z * 0.06f, col, 1, s, y0, y1);
}

void alarm_draw_bell(float cx, float cy, float z, uint16_t col, uint16_t* s, int y0, int y1)
{
    bell(cx, cy, z, col, 0, s, y0, y1);
}

int  alarm_count(void) { return s_n; }
void alarm_get(int i, alarm_t* out)
{
    if (i >= 0 && i < s_n) {
        *out = s_al[i];
    }
}
void alarm_put(int i, const alarm_t* a)
{
    if (i < 0 || i > s_n || i >= ALARM_MAX) {
        return;
    }
    s_al[i] = *a;
    if (i == s_n) {
        s_n++;
    }
    save();
}
void alarm_del(int i)
{
    if (i < 0 || i >= s_n) {
        return;
    }
    memmove(&s_al[i], &s_al[i + 1], sizeof(alarm_t) * (s_n - i - 1));
    s_n--;
    save();
}

void alarm_render(int64_t now, uint16_t* s, int y0, int y1)
{
    if (!s_ring_t0) {
        s_ring_t0 = now;
    }
    const int64_t  t     = now - s_ring_t0;
    const bool     flash = (t / 500) % 2;
    const uint16_t bg    = flash ? UI_RGB(60, 24, 10) : UI_RGB(14, 16, 22);
    for (int i = 0; i < SCR_W * (y1 - y0); i++) {
        s[i] = bg;
    }
    gfx_top_bar(UI_RGB(255, 150, 40), s, y0, y1);
    const float tilt = (t / 120) % 2 ? 0.18f : -0.18f;
    bell(SCR_W / 2, 56, 56, UI_RGB(255, 194, 74), tilt, s, y0, y1);
    char buf[8];
    snprintf(buf, sizeof buf, "%02d:%02d", s_ring_hh, s_ring_mi);
    ui_text_center(&ui_font_clock, buf, SCR_W / 2, 132, UI_RGB(255, 255, 255), s, y0, y1);
    ui_text_center(&ui_font_m, s_ring_label, SCR_W / 2, 182, UI_RGB(255, 210, 160), s, y0, y1);
    ui_text_center(&ui_font_s, "Any key: stop      Hold OK: snooze 5 min", SCR_W / 2, 222 - SCR_CUT_B,
                   UI_RGB(170, 174, 184), s, y0, y1);
}

/* ------------------------------------------------------------------ web API -------------------------------- */
#ifndef SIM
#include "esp_http_server.h"

static esp_err_t alarms_get(httpd_req_t* req)
{
    char out[900];
    int  o = snprintf(out, sizeof out, "{\"vol\":%d,\"ringing\":%s,\"timer_left\":%d,\"timer_label\":\"%s\",\"list\":[",
                      g_set.alarm_vol, s_ringing >= 0 ? "true" : "false", alarm_timer_left(),
                      s_timer_end ? s_timer_label : "");
    for (int i = 0; i < s_n; i++) {
        o += snprintf(out + o, sizeof out - o, "%s{\"on\":%d,\"time\":\"%02d:%02d\",\"days\":%d,\"label\":\"%s\"}",
                      i ? "," : "", s_al[i].on, s_al[i].hh, s_al[i].mi, s_al[i].days, s_al[i].label);
    }
    snprintf(out + o, sizeof out - o, "]}");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, out);
}

static void url_dec(char* s)
{
    char* o = s;
    for (; *s; s++) {
        if (*s == '+') {
            *o++ = ' ';
        } else if (*s == '%' && s[1] && s[2]) {
            const char hex[3] = {s[1], s[2], 0};
            *o++              = (char)strtol(hex, NULL, 16);
            s += 2;
        } else {
            *o++ = *s;
        }
    }
    *o = 0;
}

/* POST /api/alarms: op=set&i=N&on=1&time=07:30&days=31&label=Work (i = s_n adds), op=del&i=N, op=test, op=stop,
 * vol=NN */
static esp_err_t alarms_post(httpd_req_t* req)
{
    char      body[256] = "";
    const int n         = req->content_len < (int)sizeof body - 1 ? req->content_len : (int)sizeof body - 1;
    for (int got = 0; got < n;) {
        const int r = httpd_req_recv(req, body + got, n - got);
        if (r <= 0) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "no body");
        }
        got += r;
        body[got] = 0;
    }
    char op[8] = "", v[64];
    httpd_query_key_value(body, "op", op, sizeof op);
    const int i = httpd_query_key_value(body, "i", v, sizeof v) == ESP_OK ? atoi(v) : -1;
    if (httpd_query_key_value(body, "vol", v, sizeof v) == ESP_OK) {
        const int vol   = atoi(v);
        g_set.alarm_vol = (uint8_t)(vol < 0 ? 0 : vol > 100 ? 100 : vol);
        settings_save();
    }
    if (!strcmp(op, "set") && i >= 0 && i <= s_n && i < ALARM_MAX) {
        alarm_t a = i < s_n ? s_al[i] : (alarm_t){.on = 1, .hh = 7, .mi = 0, .days = 0x1F};
        if (httpd_query_key_value(body, "on", v, sizeof v) == ESP_OK) {
            a.on = atoi(v) ? 1 : 0;
        }
        if (httpd_query_key_value(body, "time", v, sizeof v) == ESP_OK) {
            url_dec(v);
            int hh, mi;
            if (sscanf(v, "%d:%d", &hh, &mi) == 2 && hh >= 0 && hh < 24 && mi >= 0 && mi < 60) {
                a.hh = (uint8_t)hh, a.mi = (uint8_t)mi;
            }
        }
        if (httpd_query_key_value(body, "days", v, sizeof v) == ESP_OK) {
            a.days = (uint8_t)(atoi(v) & 0x7F);
        }
        if (httpd_query_key_value(body, "label", v, sizeof v) == ESP_OK) {
            url_dec(v);
            int o = 0;
            for (const char* p = v; *p && o < (int)sizeof a.label - 1; p++) {
                if (*p >= 32 && *p < 127 && *p != '"' && *p != '\\') {
                    a.label[o++] = *p;
                }
            }
            a.label[o] = 0;
        }
        s_al[i] = a;
        if (i == s_n) {
            s_n++;
        }
        save();
    } else if (!strcmp(op, "del") && i >= 0 && i < s_n) {
        memmove(&s_al[i], &s_al[i + 1], sizeof(alarm_t) * (s_n - i - 1));
        s_n--;
        save();
    } else if (!strcmp(op, "timer")) {  // op=timer&min=30[&sec=0][&label=Tea]; min=0&sec=0 cancels
        int sec = 0;
        if (httpd_query_key_value(body, "min", v, sizeof v) == ESP_OK) {
            sec += atoi(v) * 60;
        }
        if (httpd_query_key_value(body, "sec", v, sizeof v) == ESP_OK) {
            sec += atoi(v);
        }
        char label[24] = "";
        if (httpd_query_key_value(body, "label", v, sizeof v) == ESP_OK) {
            url_dec(v);
            int o = 0;
            for (const char* p = v; *p && o < (int)sizeof label - 1; p++) {
                if (*p >= 32 && *p < 127 && *p != '"' && *p != '\\') {
                    label[o++] = *p;
                }
            }
            label[o] = 0;
        }
        if (sec > 0 && sec <= 24 * 3600) {
            alarm_timer_start(sec, label);
        } else {
            alarm_timer_cancel();
        }
    } else if (!strcmp(op, "test")) {
        alarm_test();
    } else if (!strcmp(op, "stop")) {
        alarm_key(false);
    }
    return alarms_get(req);
}

void alarm_register_http(void* srv)
{
    const httpd_uri_t g = {.uri = "/api/alarms", .method = HTTP_GET, .handler = alarms_get};
    const httpd_uri_t p = {.uri = "/api/alarms", .method = HTTP_POST, .handler = alarms_post};
    auth_register((httpd_handle_t)srv, &g, false);
    auth_register((httpd_handle_t)srv, &p, false);
}
#endif
