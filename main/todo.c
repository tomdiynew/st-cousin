/* See todo.h */
#include "auth.h"
#include "todo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "gfx.h"
#include "nvs.h"
#include "screen.h"
#include "ui.h"

typedef struct {
    uint8_t done;
    char    text[47];  // ASCII
} item_t;

static item_t s_it[TODO_MAX];
static int    s_n;
static int    s_page;

#define ROWS  7
#define ROW_H 22
#define TOP   44

static void save(void)
{
    nvs_handle_t h;
    if (nvs_open("buddy", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_blob(h, "todo", s_it, sizeof(item_t) * s_n);
        nvs_commit(h);
        nvs_close(h);
    }
}

void todo_init(void)
{
    nvs_handle_t h;
    if (nvs_open("buddy", NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof s_it;
        if (nvs_get_blob(h, "todo", s_it, &len) == ESP_OK) {
            s_n = (int)(len / sizeof(item_t));
        }
        nvs_close(h);
    }
}

int todo_open_count(void)
{
    int k = 0;
    for (int i = 0; i < s_n; i++) {
        k += !s_it[i].done;
    }
    return k;
}

static int pages(void) { return s_n ? (s_n + ROWS - 1) / ROWS : 1; }

void todo_next_page(void) { s_page = (s_page + 1) % pages(); }
void todo_step(int dir) { s_page = dir == 0 ? 0 : (s_page + dir + pages()) % pages(); }

/* Fit `t` into `max_w` pixels, cutting with "..." */
static void fit(const ui_font_t* f, const char* t, int max_w, char* out, int n)
{
    snprintf(out, n, "%s", t);
    if (ui_text_width(f, out) <= max_w) {
        return;
    }
    for (int len = (int)strlen(out); len > 0; len--) {
        out[len] = 0;
        char tmp[64];
        snprintf(tmp, sizeof tmp, "%s...", out);
        if (ui_text_width(f, tmp) <= max_w) {
            snprintf(out, n, "%s", tmp);
            return;
        }
    }
}

void todo_render(int64_t now, uint16_t* s, int y0, int y1, uint16_t accent)
{
    const uint16_t bg = UI_RGB(14, 16, 22), txt = UI_RGB(236, 238, 242), dim = UI_RGB(110, 115, 128);
    for (int i = 0; i < SCR_W * (y1 - y0); i++) {
        s[i] = bg;
    }
    gfx_top_bar(accent, s, y0, y1);
    if (s_page >= pages()) {
        s_page = 0;
    }
    ui_text(&ui_font_lb, "To-do", SCR_EDGE - 2, 14 - ui_font_lb.cap, txt, s, y0, y1);
    char buf[64];
    const int open = todo_open_count();
    buf[0] = 0;
    if (s_n) {
        snprintf(buf, sizeof buf, "%d left", open);
    }
    ui_text(&ui_font_s, buf, SCR_W - SCR_EDGE - ui_text_width(&ui_font_s, buf), 24 - ui_font_s.cap, UI_RGB(141, 147, 160), s,
            y0, y1);
    if (!s_n) {
        ui_text_center(&ui_font_m, "Nothing to do", SCR_W / 2, 110, dim, s, y0, y1);
        ui_text_center(&ui_font_s, "Add items in the To-do tab", SCR_W / 2, 140, dim, s, y0, y1);
        ui_text_center(&ui_font_s, "of the settings page", SCR_W / 2, 158, dim, s, y0, y1);
        return;
    }
    for (int r = 0; r < ROWS; r++) {
        const int i = s_page * ROWS + r;
        if (i >= s_n) {
            break;
        }
        const int top = TOP + r * ROW_H;
        if (top > y1 || top + ROW_H < y0) {
            continue;
        }
        const item_t* it = &s_it[i];
        const float   cy = top + ROW_H / 2.0f;
        if (it->done) {
            gfx_circle(22, cy, 8, accent, 1, s, y0, y1);
            gfx_capsule(18, cy, 21, cy + 3, 1.2f, UI_RGB(255, 255, 255), 1, s, y0, y1);
            gfx_capsule(21, cy + 3, 26.5f, cy - 3, 1.2f, UI_RGB(255, 255, 255), 1, s, y0, y1);
        } else {
            gfx_circle(22, cy, 8, UI_RGB(141, 147, 160), 1, s, y0, y1);
            gfx_circle(22, cy, 6.5f, bg, 1, s, y0, y1);
        }
        fit(&ui_font_m, it->text, SCR_W - 40 - 10, buf, sizeof buf);
        const int ty = (int)cy - (ui_font_m.ascent - ui_font_m.cap) / 2 - ui_font_m.cap;
        ui_text(&ui_font_m, buf, 38, ty, it->done ? dim : txt, s, y0, y1);
        if (it->done) {
            gfx_rect(38, (int)cy, ui_text_width(&ui_font_m, buf), 1, dim, s, y0, y1);
        }
        if (r < ROWS - 1 && i + 1 < s_n) {
            gfx_rect(38, top + ROW_H - 1, SCR_W - 50, 1, UI_RGB(32, 35, 45), s, y0, y1);
        }
    }
    if (pages() > 1) {
        snprintf(buf, sizeof buf, "Page %d/%d  -  long press: next", s_page + 1, pages());
        ui_text_center(&ui_font_s, buf, SCR_W / 2, 228 - SCR_CUT_B, UI_RGB(141, 147, 160), s, y0, y1);
    }
}

/* ------------------------------------------------------------------ web API -------------------------------- */
#ifndef SIM
#include "esp_http_server.h"

static esp_err_t todo_get(httpd_req_t* req)
{
    char out[TODO_MAX * 64 + 32];
    int  o = snprintf(out, sizeof out, "{\"list\":[");
    for (int i = 0; i < s_n; i++) {
        o += snprintf(out + o, sizeof out - o, "%s{\"done\":%d,\"text\":\"%s\"}", i ? "," : "", s_it[i].done,
                      s_it[i].text);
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

/* POST /api/todo: op=add&text=..., op=toggle&i=N, op=del&i=N, op=up&i=N, op=clear (removes the done ones),
 * op=edit&i=N&text=... */
static esp_err_t todo_post(httpd_req_t* req)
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
    char op[8] = "", v[160], text[sizeof s_it[0].text] = "";
    httpd_query_key_value(body, "op", op, sizeof op);
    const int i = httpd_query_key_value(body, "i", v, sizeof v) == ESP_OK ? atoi(v) : -1;
    if (httpd_query_key_value(body, "text", v, sizeof v) == ESP_OK) {
        url_dec(v);
        int o = 0;
        for (const char* p = v; *p && o < (int)sizeof text - 1; p++) {
            if (*p >= 32 && *p < 127 && *p != '"' && *p != '\\') {
                text[o++] = *p;
            }
        }
        text[o] = 0;
    }
    if (!strcmp(op, "add") && *text && s_n < TODO_MAX) {
        s_it[s_n].done = 0;
        strcpy(s_it[s_n++].text, text);
    } else if (!strcmp(op, "edit") && *text && i >= 0 && i < s_n) {
        strcpy(s_it[i].text, text);
    } else if (!strcmp(op, "toggle") && i >= 0 && i < s_n) {
        s_it[i].done ^= 1;
    } else if (!strcmp(op, "del") && i >= 0 && i < s_n) {
        memmove(&s_it[i], &s_it[i + 1], sizeof(item_t) * (s_n - i - 1));
        s_n--;
    } else if (!strcmp(op, "up") && i > 0 && i < s_n) {
        const item_t t = s_it[i];
        s_it[i]        = s_it[i - 1];
        s_it[i - 1]    = t;
    } else if (!strcmp(op, "clear")) {
        int o = 0;
        for (int k = 0; k < s_n; k++) {
            if (!s_it[k].done) {
                s_it[o++] = s_it[k];
            }
        }
        s_n = o;
    } else if (!strcmp(op, "add")) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, s_n >= TODO_MAX ? "list full (20)" : "empty text");
    }
    save();
    return todo_get(req);
}

void todo_register_http(void* srv)
{
    const httpd_uri_t g = {.uri = "/api/todo", .method = HTTP_GET, .handler = todo_get};
    const httpd_uri_t p = {.uri = "/api/todo", .method = HTTP_POST, .handler = todo_post};
    auth_register((httpd_handle_t)srv, &g, false);
    auth_register((httpd_handle_t)srv, &p, false);
}
#endif
