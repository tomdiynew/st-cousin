/* See logbuf.h */
#include "auth.h"
#include "logbuf.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"

#define LB_SIZE  3072
#define LB_MAGIC 0x4C4F4721

RTC_NOINIT_ATTR static struct {
    uint32_t magic;
    uint32_t head;  // total bytes written (position = head % LB_SIZE)
    char     buf[LB_SIZE];
} s_lb;

static char*      s_prev;  // the previous boot's log, oldest first
static int        s_prev_len;
static vprintf_like_t s_orig;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static int lb_vprintf(const char* fmt, va_list ap)
{
    char    tmp[200];
    va_list ap2;
    va_copy(ap2, ap);
    const int n = vsnprintf(tmp, sizeof tmp, fmt, ap2);
    va_end(ap2);
    portENTER_CRITICAL(&s_mux);
    for (int i = 0; i < n && i < (int)sizeof tmp - 1; i++) {
        s_lb.buf[s_lb.head++ % LB_SIZE] = tmp[i];
    }
    portEXIT_CRITICAL(&s_mux);
    return s_orig(fmt, ap);
}

static void copy_out(char* dst, int* len)
{
    const uint32_t h = s_lb.head;
    const int      n = h < LB_SIZE ? (int)h : LB_SIZE;
    for (int i = 0; i < n; i++) {
        dst[i] = s_lb.buf[(h - n + i) % LB_SIZE];
    }
    *len = n;
}

void logbuf_init(void)
{
    if (s_lb.magic == LB_MAGIC && s_lb.head) {
        s_prev = malloc(LB_SIZE);
        if (s_prev) {
            copy_out(s_prev, &s_prev_len);
        }
    }
    s_lb.magic = LB_MAGIC;
    s_lb.head  = 0;
    s_orig     = esp_log_set_vprintf(lb_vprintf);
}

static esp_err_t log_get(httpd_req_t* req)
{
    static const char* const R[] = {"unknown", "power-on", "external", "software", "panic (crash)", "interrupt watchdog",
                                    "task watchdog", "other watchdog", "deep sleep", "brownout (power dip)", "SDIO"};
    const int r = esp_reset_reason();
    char      head[96];
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    snprintf(head, sizeof head, "reset reason: %s\n\n===== previous boot, last lines =====\n",
             r >= 0 && r < (int)(sizeof R / sizeof R[0]) ? R[r] : "?");
    httpd_resp_sendstr_chunk(req, head);
    if (s_prev_len) {
        httpd_resp_send_chunk(req, s_prev, s_prev_len);
    } else {
        httpd_resp_sendstr_chunk(req, "(none: power-on)\n");
    }
    httpd_resp_sendstr_chunk(req, "\n===== this boot =====\n");
    char* now = malloc(LB_SIZE);
    if (now) {
        int n;
        portENTER_CRITICAL(&s_mux);
        copy_out(now, &n);
        portEXIT_CRITICAL(&s_mux);
        httpd_resp_send_chunk(req, now, n);
        free(now);
    }
    return httpd_resp_send_chunk(req, NULL, 0);
}

void logbuf_register_http(void* srv)
{
    const httpd_uri_t g = {.uri = "/api/log", .method = HTTP_GET, .handler = log_get};
    auth_register((httpd_handle_t)srv, &g, false);
}
