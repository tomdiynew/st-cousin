/* See claude.h */
#include "auth.h"
#include "claude.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "beeper.h"
#include "button.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "gfx.h"
#include "robot_eyes.h"
#include "screen.h"
#include "settings.h"
#include "ui.h"

static const char* TAG = "claude";

typedef struct {
    char           sid[16];
    char           proj[28];
    char           tool[24];
    claude_state_t st;
    int64_t        since;  // ms: state began
    int64_t        last;   // ms: last event
} sess_t;

static sess_t  s_s[CLAUDE_MAX];
static int     s_pin = -1;  // session picked by long press (-1 = the most urgent)
static bool    s_active;    // this mode is on screen
static robot_eyes_t s_eyes;
static int     s_expr = -1, s_prev = -1;
static int64_t s_expr_t0;

#define EYES_H      176
#define STALE_MS    (30 * 60 * 1000)  // forget a session with no events for 30 min
#define SLEEP_MS    (10 * 60 * 1000)  // done/ready for 10 min: the face falls asleep
#define WORK_IDLE   (5 * 60 * 1000)   // "working" with no event for 5 min: probably gone quiet

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static sess_t* find(const char* sid, bool create)
{
    sess_t* free_s = NULL;
    sess_t* oldest = &s_s[0];
    for (int i = 0; i < CLAUDE_MAX; i++) {
        if (s_s[i].sid[0] && !strcmp(s_s[i].sid, sid)) {
            return &s_s[i];
        }
        if (!s_s[i].sid[0] && !free_s) {
            free_s = &s_s[i];
        }
        if (s_s[i].last < oldest->last) {
            oldest = &s_s[i];
        }
    }
    if (!create) {
        return NULL;
    }
    sess_t* s = free_s ? free_s : oldest;
    memset(s, 0, sizeof *s);
    snprintf(s->sid, sizeof s->sid, "%s", sid);
    return s;
}

void claude_event(const char* sid, const char* ev, const char* proj, const char* tool, const char* kind)
{
    const int64_t t = now_ms();
    if (!strcmp(ev, "SessionEnd")) {
        sess_t* s = find(sid, false);
        if (s) {
            memset(s, 0, sizeof *s);
        }
        return;
    }
    sess_t* s = find(sid, true);
    if (proj && *proj) {
        snprintf(s->proj, sizeof s->proj, "%s", proj);
    }
    claude_state_t st = s->st;
    if (!strcmp(ev, "SessionStart")) {
        st = CS_READY;
        s->tool[0] = 0;
    } else if (!strcmp(ev, "UserPromptSubmit")) {
        st = CS_WORKING;
        snprintf(s->tool, sizeof s->tool, "Thinking");
    } else if (!strcmp(ev, "PreToolUse")) {
        st = CS_WORKING;
        snprintf(s->tool, sizeof s->tool, "%s", tool && *tool ? tool : "Tool");
    } else if (!strcmp(ev, "PostToolUse")) {
        st = CS_WORKING;
    } else if (!strcmp(ev, "PermissionRequest") ||
               (!strcmp(ev, "Notification") && kind && strstr(kind, "permission"))) {
        st = CS_WAITING;
    } else if (!strcmp(ev, "Notification")) {
        if (st == CS_WORKING) {
            st = CS_DONE;  // "waiting for your input": finished its turn
        }
    } else if (!strcmp(ev, "Stop")) {
        st = CS_DONE;
    }
    if (st != s->st) {
        s->since = t;
        if (s_active && g_set.claude_snd) {
            if (st == CS_WAITING && g_set.claude_snd != 3) {
                beeper_play(BEEP_ATTENTION, g_set.claude_vol);
            } else if (st == CS_DONE && s->st == CS_WORKING && g_set.claude_snd != 2) {
                beeper_play(BEEP_DONE, g_set.claude_vol);
            }
        }
    }
    s->st   = st;
    s->last = t;
    ESP_LOGI(TAG, "%s %s %s -> %d", s->proj, ev, tool ? tool : "", st);
}

/* The session to show: the pinned one, else the most urgent (newest on a tie) */
static sess_t* pick(int64_t t, int* count);

int claude_light(int64_t* since_ms)
{
    if (!s_active) {
        return -1;
    }
    int           count;
    const int64_t t = now_ms();
    sess_t*       s = pick(t, &count);
    *since_ms       = s ? s->since : 0;
    if (!s) {
        return CL_LIGHT_OFF;
    }
    switch (s->st) {
    case CS_WAITING: return CL_LIGHT_WAITING;
    case CS_WORKING: return t - s->last > WORK_IDLE ? CL_LIGHT_QUIET : CL_LIGHT_WORKING;
    case CS_DONE: return t - s->since > SLEEP_MS ? CL_LIGHT_OFF : CL_LIGHT_DONE;
    default: return CL_LIGHT_OFF;
    }
}

static sess_t* pick(int64_t t, int* count)
{
    sess_t* best = NULL;
    *count       = 0;
    for (int i = 0; i < CLAUDE_MAX; i++) {
        sess_t* s = &s_s[i];
        if (!s->sid[0]) {
            continue;
        }
        if (t - s->last > STALE_MS) {
            memset(s, 0, sizeof *s);
            continue;
        }
        (*count)++;
        if (!best || s->st > best->st || (s->st == best->st && s->last > best->last)) {
            best = s;
        }
    }
    if (s_pin >= 0 && s_s[s_pin].sid[0]) {
        return &s_s[s_pin];
    }
    s_pin = -1;
    return best;
}

void claude_start(void)
{
    s_active = true;
    re_init(&s_eyes, SCR_W, EYES_H);
    s_eyes.swap_bytes = 1;
}

void claude_step(int dir)
{
    if (dir == 0) {
        s_pin = -1;  // back to the most urgent session
        return;
    }
    const int from = s_pin < 0 ? 0 : s_pin;
    for (int k = 1; k <= CLAUDE_MAX; k++) {
        const int i = ((from + dir * k) % CLAUDE_MAX + CLAUDE_MAX) % CLAUDE_MAX;
        if (s_s[i].sid[0]) {
            s_pin = i;
            return;
        }
    }
    s_pin = -1;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void claude_long(void)  /* the next live session after the pinned (or the shown) one */
{
    int n = 0;
    for (int k = 1; k <= CLAUDE_MAX; k++) {
        const int i = ((s_pin < 0 ? 0 : s_pin) + k) % CLAUDE_MAX;
        if (s_s[i].sid[0]) {
            s_pin = i;
            n++;
            break;
        }
    }
    if (!n) {
        s_pin = -1;
    }
}


void claude_render(int64_t now, uint16_t* strip, int y0, int y1)
{
    if (!s_active) {
        claude_start();
    }

    const int64_t t = now_ms();
    int           count;
    sess_t*       s = pick(t, &count);
    /* face and text for the state */
    re_expr_t      ex    = RE_SLEEPY;
    const char*    head  = "Sleeping";
    uint16_t       col   = UI_RGB(120, 126, 140);
    char           sub[64] = "No Claude session";
    if (s) {
        snprintf(sub, sizeof sub, "%s", s->proj[0] ? s->proj : "Claude Code");
        switch (s->st) {
        case CS_WAITING:
            ex = RE_SURPRISED, head = "Needs you!", col = UI_RGB(255, 150, 40);
            break;
        case CS_WORKING:
            if (t - s->last > WORK_IDLE) {
                ex = RE_CONFUSED, head = "Quiet...", col = UI_RGB(180, 160, 255);
            } else {
                ex = RE_NEUTRAL, head = "Working", col = UI_RGB(110, 190, 255);
                if (s->tool[0]) {
                    snprintf(sub, sizeof sub, "%s  -  %s", s->proj[0] ? s->proj : "Claude", s->tool);
                }
            }
            break;
        case CS_DONE:
            if (t - s->since > SLEEP_MS) {
                ex = RE_SLEEPY, head = "Idle", col = UI_RGB(120, 126, 140);
            } else {
                ex = t - s->since < 8000 ? RE_HAPPY : RE_WINK, head = "Done", col = UI_RGB(92, 214, 160);
            }
            break;
        default:
            ex = t - s->since > SLEEP_MS ? RE_SLEEPY : RE_NEUTRAL, head = "Ready", col = UI_RGB(200, 204, 214);
        }
    }
    if (y0 == 0) {
        if ((int)ex != s_expr) {
            s_prev    = s_expr;
            s_expr    = ex;
            s_expr_t0 = now;
        }
        re_set(&s_eyes, (re_expr_t)s_expr, s_prev, (uint32_t)(now - s_expr_t0), 0);
    }
    if (y0 < EYES_H) {
        re_render(&s_eyes, strip, y0, y1 < EYES_H ? y1 : EYES_H);
    }
    const int from = y0 > EYES_H ? y0 : EYES_H;
    for (int i = (from - y0) * SCR_W; i < SCR_W * (y1 - y0); i++) {
        strip[i] = 0;
    }
    /* waiting: a flashing frame round the screen */
    if (s && s->st == CS_WAITING && (now / 400) % 2 == 0) {
        gfx_round_frame(5, col, strip, y0, y1);
    }
    ui_text_center(&ui_font_lb, head, SCR_W / 2, EYES_H + 4, col, strip, y0, y1);
    char fitted[64];
    snprintf(fitted, sizeof fitted, "%s", sub);
    while (ui_text_width(&ui_font_m, fitted) > SCR_W - 24 && strlen(fitted) > 4) {
        fitted[strlen(fitted) - 4] = 0;
        strcat(fitted, "...");
    }
    ui_text_center(&ui_font_m, fitted, SCR_W / 2, EYES_H + 30, UI_RGB(170, 174, 184), strip, y0, y1);
    if (count > 1) {
        char n[16];
        snprintf(n, sizeof n, "+%d", count - 1);
        ui_text(&ui_font_s, n, SCR_W - SCR_EDGE - 4 - ui_text_width(&ui_font_s, n), 16, UI_RGB(141, 147, 160), strip, y0, y1);
    }
}

/* ------------------------------------------------------------------ web API -------------------------------- */
#ifndef SIM
#include "esp_http_server.h"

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

static void ascii(char* s)
{
    char* o = s;
    for (; *s; s++) {
        if (*s >= 32 && *s < 127 && *s != '"' && *s != '\\') {
            *o++ = *s;
        }
    }
    *o = 0;
}

static esp_err_t claude_get(httpd_req_t* req)
{
    static const char* const ST[] = {"ready", "done", "working", "waiting"};
    char                     out[600];
    int                      o = snprintf(out, sizeof out, "{\"sound\":%d,\"vol\":%d,\"lights\":%d,\"bri\":%d,\"sessions\":[", g_set.claude_snd, g_set.claude_vol, g_set.led_claude, g_set.led_clbri);
    const int64_t            t = now_ms();
    bool                     first = true;
    for (int i = 0; i < CLAUDE_MAX; i++) {
        if (!s_s[i].sid[0]) {
            continue;
        }
        o += snprintf(out + o, sizeof out - o, "%s{\"project\":\"%s\",\"state\":\"%s\",\"tool\":\"%s\",\"ago_s\":%lld}",
                      first ? "" : ",", s_s[i].proj, ST[s_s[i].st], s_s[i].tool, (long long)((t - s_s[i].last) / 1000));
        first = false;
    }
    snprintf(out + o, sizeof out - o, "]}");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, out);
}

/* POST /api/claude: sid, ev (hook event name), proj, tool, kind (notification type); or sound=0|1 */
static esp_err_t claude_post(httpd_req_t* req)
{
    char      body[400] = "";
    const int n         = req->content_len < (int)sizeof body - 1 ? req->content_len : (int)sizeof body - 1;
    for (int got = 0; got < n;) {
        const int r = httpd_req_recv(req, body + got, n - got);
        if (r <= 0) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "no body");
        }
        got += r;
        body[got] = 0;
    }
    char sid[16] = "", ev[24] = "", proj[64] = "", tool[64] = "", kind[32] = "", v[8];
    if ((httpd_query_key_value(body, "sound", v, sizeof v) == ESP_OK || httpd_query_key_value(body, "lights", v, sizeof v) == ESP_OK ||
         httpd_query_key_value(body, "bri", v, sizeof v) == ESP_OK || httpd_query_key_value(body, "vol", v, sizeof v) == ESP_OK ||
         httpd_query_key_value(body, "test", v, sizeof v) == ESP_OK) &&
        !auth_guard(req)) {
        return ESP_OK;
    }
    if (httpd_query_key_value(body, "sound", v, sizeof v) == ESP_OK) {
        const int x      = atoi(v);
        g_set.claude_snd = (uint8_t)(x < 0 || x > 3 ? 1 : x);
        settings_save();
        return claude_get(req);
    }
    if (httpd_query_key_value(body, "vol", v, sizeof v) == ESP_OK) {
        g_set.claude_vol = (uint8_t)clampi(atoi(v), 0, 100);
        settings_save();
        return claude_get(req);
    }
    if (httpd_query_key_value(body, "test", v, sizeof v) == ESP_OK) {  // 1 = the needs-you sound, 2 = the done sound
        beeper_play(atoi(v) == 2 ? BEEP_DONE : BEEP_ATTENTION, g_set.claude_vol);
        return claude_get(req);
    }
    if (httpd_query_key_value(body, "lights", v, sizeof v) == ESP_OK) {
        g_set.led_claude = atoi(v) ? 1 : 0;
        settings_save();
        return claude_get(req);
    }
    if (httpd_query_key_value(body, "bri", v, sizeof v) == ESP_OK) {  // strip brightness in Claude mode
        const int b     = atoi(v);
        g_set.led_clbri = (uint8_t)(b < 5 ? 5 : b > 100 ? 100 : b);
        settings_save();
        return claude_get(req);
    }
    httpd_query_key_value(body, "sid", sid, sizeof sid);
    httpd_query_key_value(body, "ev", ev, sizeof ev);
    httpd_query_key_value(body, "proj", proj, sizeof proj);
    httpd_query_key_value(body, "tool", tool, sizeof tool);
    httpd_query_key_value(body, "kind", kind, sizeof kind);
    url_dec(proj), url_dec(tool), url_dec(sid), url_dec(kind);
    ascii(proj), ascii(tool), ascii(sid), ascii(kind);
    if (!sid[0] || !ev[0]) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "sid and ev needed");
    }
    claude_event(sid, ev, proj, tool, kind);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

void claude_register_http(void* srv)
{
    const httpd_uri_t g = {.uri = "/api/claude", .method = HTTP_GET, .handler = claude_get};
    const httpd_uri_t p = {.uri = "/api/claude", .method = HTTP_POST, .handler = claude_post};
    auth_register((httpd_handle_t)srv, &g, false);
    auth_register((httpd_handle_t)srv, &p, true);  // the hook posts without a login; settings below check it
}
#endif
