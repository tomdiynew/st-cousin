/* See sites.h. Checking + settings (not in the simulator; the screen is in sites_ui.c). */
#include "sites.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "auth.h"
#include "beeper.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lights.h"
#include "nvs.h"
#include "settings.h"
#include "wifi.h"

static const char* TAG = "sites";

typedef struct {
    char name[24];
    char url[100];
} site_cfg_t;

static site_cfg_t   s_cfg[SITES_MAX];
static int          s_n;
sites_opts_t g_sites_opt = {.every = 10, .led = 1, .snd = 1, .vol = 40};
static bool         s_loaded;
static sites_snap_t s_snap = {.checking = -1};
static portMUX_TYPE s_mux  = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_task;

static int64_t ms_now(void) { return esp_timer_get_time() / 1000; }

static void load(void)
{
    if (s_loaded) {
        return;
    }
    s_loaded = true;
    nvs_handle_t h;
    if (nvs_open("sites", NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    size_t n = sizeof s_cfg;
    if (nvs_get_blob(h, "list", s_cfg, &n) == ESP_OK) {
        s_n = (int)(n / sizeof s_cfg[0]);
    }
    nvs_get_u8(h, "every", &g_sites_opt.every);
    nvs_get_u8(h, "led", &g_sites_opt.led);
    nvs_get_u8(h, "snd", &g_sites_opt.snd);
    nvs_get_u8(h, "vol", &g_sites_opt.vol);
    nvs_close(h);
}

static void save(void)
{
    nvs_handle_t h;
    if (nvs_open("sites", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    if (s_n) {
        nvs_set_blob(h, "list", s_cfg, s_n * sizeof s_cfg[0]);
    } else {
        nvs_erase_key(h, "list");
    }
    nvs_set_u8(h, "every", g_sites_opt.every);
    nvs_set_u8(h, "led", g_sites_opt.led);
    nvs_set_u8(h, "snd", g_sites_opt.snd);
    nvs_set_u8(h, "vol", g_sites_opt.vol);
    nvs_commit(h);
    nvs_close(h);
}

/* the snapshot follows the list (names / URLs); a site that moved keeps nothing */
static void sync_snap(void)
{
    taskENTER_CRITICAL(&s_mux);
    for (int i = 0; i < s_n; i++) {
        if (strcmp(s_snap.s[i].url, s_cfg[i].url)) {
            memset(&s_snap.s[i], 0, sizeof s_snap.s[i]);
            memcpy(s_snap.s[i].url, s_cfg[i].url, sizeof s_cfg[i].url);
        }
        memcpy(s_snap.s[i].name, s_cfg[i].name, sizeof s_cfg[i].name);
    }
    s_snap.n         = s_n;
    s_snap.every_min = g_sites_opt.every;
    s_snap.up = s_snap.down = 0;
    for (int i = 0; i < s_n; i++) {
        s_snap.up += s_snap.s[i].state == SITE_UP;
        s_snap.down += s_snap.s[i].state == SITE_DOWN;
    }
    taskEXIT_CRITICAL(&s_mux);
}

void sites_snapshot(sites_snap_t* out)
{
    load();
    taskENTER_CRITICAL(&s_mux);
    *out = s_snap;
    taskEXIT_CRITICAL(&s_mux);
    if (!s_snap.n && s_n) {
        sync_snap();
        taskENTER_CRITICAL(&s_mux);
        *out = s_snap;
        taskEXIT_CRITICAL(&s_mux);
    }
}

void sites_opts_save(void)
{
    save();
    sync_snap();
}

void sites_check_now(void)
{
    if (s_task) {
        xTaskNotifyGive(s_task);
    }
}

/* one request: status code (0 = no answer) and time; the body is not read */
static int probe(const char* url, int* ms, char* err, int en)
{
    esp_http_client_config_t cfg = {.url = url, .timeout_ms = 10000, .crt_bundle_attach = esp_crt_bundle_attach,
                                    .buffer_size = 4096, .buffer_size_tx = 1024, .disable_auto_redirect = true,
                                    .user_agent = "st-cousin site check"};
    const int64_t t0 = esp_timer_get_time();
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) {
        snprintf(err, en, "Bad address");
        return 0;
    }
    int       code = 0;
    esp_err_t e    = esp_http_client_open(c, 0);
    if (e == ESP_OK) {
        if (esp_http_client_fetch_headers(c) >= 0 || esp_http_client_get_status_code(c) > 0) {
            code = esp_http_client_get_status_code(c);
        }
    }
    *ms = (int)((esp_timer_get_time() - t0) / 1000);
    if (!code) {
        snprintf(err, en, e == ESP_ERR_HTTP_CONNECT ? "No answer" : e == ESP_OK ? "No reply" : "Can't connect");
    } else {
        snprintf(err, en, "HTTP %d", code);
    }
    esp_http_client_cleanup(c);
    return code;
}

static bool is_up(int code) { return code > 0 && (code < 400 || code == 401 || code == 403); }

static void round_of_checks(void)
{
    bool new_down = false, new_up = false;
    for (int i = 0; i < s_n && i < SITES_MAX; i++) {
        char url[100];
        memcpy(url, s_cfg[i].url, sizeof url);
        taskENTER_CRITICAL(&s_mux);
        s_snap.checking = i;
        taskEXIT_CRITICAL(&s_mux);
        int  ms, code;
        char err[20];
        code = probe(url, &ms, err, sizeof err);
        if (!is_up(code)) {  // once more before calling it down
            vTaskDelay(pdMS_TO_TICKS(5000));
            code = probe(url, &ms, err, sizeof err);
        }
        const bool up = is_up(code);
        taskENTER_CRITICAL(&s_mux);
        if (!strcmp(s_snap.s[i].url, url)) {  // the list may have changed meanwhile
            const uint8_t st = up ? SITE_UP : SITE_DOWN;
            if (st != s_snap.s[i].state) {
                new_down |= st == SITE_DOWN;
                new_up |= st == SITE_UP && s_snap.s[i].state == SITE_DOWN;
                s_snap.s[i].since_ms = ms_now();
            }
            s_snap.s[i].state = st;
            s_snap.s[i].code  = (int16_t)code;
            s_snap.s[i].ms    = (uint16_t)(ms > 65535 ? 65535 : ms);
            memcpy(s_snap.s[i].err, up ? "" : err, sizeof s_snap.s[i].err);
            s_snap.s[i].hist = s_snap.s[i].hist << 1 | up;
            if (s_snap.s[i].nhist < SITES_HIST) {
                s_snap.s[i].nhist++;
            }
        }
        taskEXIT_CRITICAL(&s_mux);
        ESP_LOGI(TAG, "%s: %s (%d ms)", url, up ? "up" : err, ms);
    }
    taskENTER_CRITICAL(&s_mux);
    s_snap.checking   = -1;
    s_snap.checked_ms = ms_now();
    taskEXIT_CRITICAL(&s_mux);
    sync_snap();
    if (new_down && g_sites_opt.snd) {
        beeper_play(BEEP_ATTENTION, g_sites_opt.vol);
    } else if (new_up && g_sites_opt.snd == 2) {
        beeper_play(BEEP_DONE, g_sites_opt.vol);
    }
}

static void show_led(void)
{
    if (g_sites_opt.led && g_set.led_on && s_snap.down) {
        lights_lamp(0xFF1800, 30);  // red while something is down
    } else {
        lights_lamp(0, 0);
    }
}

static void task(void* arg)
{
    while (1) {
        if (s_n && wifi_ip()) {
            round_of_checks();
        }
        show_led();
        const int64_t wait = (int64_t)(g_sites_opt.every ? g_sites_opt.every : 10) * 60000;
        taskENTER_CRITICAL(&s_mux);
        s_snap.next_ms = ms_now() + wait;
        taskEXIT_CRITICAL(&s_mux);
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(s_n && !wifi_ip() ? 5000 : wait));
    }
}

void sites_start(void)
{
    load();
    sync_snap();
    if (!s_task) {
        xTaskCreate(task, "sites", 8192, NULL, 3, &s_task);
    }
}

/* ---- web page ---- */
static void esc_json(char* o, int n, const char* s)
{
    int k = 0;
    for (; *s && k < n - 2; s++) {
        if (*s == '"' || *s == '\\') {
            o[k++] = '\\';
        }
        if ((unsigned char)*s >= 32) {
            o[k++] = *s;
        }
    }
    o[k] = 0;
}

static esp_err_t sites_get(httpd_req_t* req)
{
    sites_snap_t* tp = malloc(sizeof *tp);
    char*         m  = malloc(4096);
    if (!tp || !m) {
        free(tp), free(m);
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
    }
    sites_snapshot(tp);
    const int64_t now = ms_now();
    int o = snprintf(m, (size_t)4096, "{\"every\":%d,\"led\":%d,\"snd\":%d,\"vol\":%d,\"running\":%d,\"checking\":%d,\"ago_s\":%lld,\"next_s\":%lld,\"sites\":[",
                     g_sites_opt.every, g_sites_opt.led, g_sites_opt.snd, g_sites_opt.vol, s_task != NULL, tp->checking, tp->checked_ms ? (long long)(now - tp->checked_ms) / 1000 : -1LL,
                     tp->next_ms ? (long long)(tp->next_ms - now) / 1000 : -1LL);
    for (int i = 0; i < s_n && o < (int)(size_t)4096 - 300; i++) {
        char n[64], u[220];
        esc_json(n, sizeof n, s_cfg[i].name), esc_json(u, sizeof u, s_cfg[i].url);
        int up = 0;
        for (int b = 0; b < tp->s[i].nhist; b++) {
            up += tp->s[i].hist >> b & 1;
        }
        o += snprintf(m + o, (size_t)4096 - o,
                      "%s{\"name\":\"%s\",\"url\":\"%s\",\"state\":%d,\"code\":%d,\"ms\":%d,\"err\":\"%s\",\"checks\":%d,\"ups\":%d,\"hist\":%lu,\"for_s\":%lld}",
                      i ? "," : "", n, u, tp->s[i].state, tp->s[i].code, tp->s[i].ms, tp->s[i].err, tp->s[i].nhist, up,
                      (unsigned long)tp->s[i].hist, tp->s[i].since_ms ? (long long)(now - tp->s[i].since_ms) / 1000 : -1LL);
    }
    snprintf(m + o, (size_t)4096 - o, "]}");
    httpd_resp_set_type(req, "application/json");
    const esp_err_t e = httpd_resp_sendstr(req, m);
    free(tp), free(m);
    return e;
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

static void printable(char* s)
{
    char* o = s;
    for (; *s; s++) {
        if (*s > 32 - (o != s) && *s < 127 && *s != '"' && *s != '\\') {  // spaces only inside
            *o++ = *s;
        }
    }
    *o = 0;
}

/* POST /api/sites: op=set&i=N&name=..&url=.. (i = count adds), op=del&i=N, op=up&i=N (move up), op=check;
 * every=MIN (1..60), led=0|1, snd=0|1|2, vol=0..100, test=1 (down sound) | 2 (back-up sound) */
static esp_err_t sites_post(httpd_req_t* req)
{
    char b[600];
    const int   len = req->content_len < (int)sizeof b - 1 ? req->content_len : (int)sizeof b - 1;
    for (int got = 0; got < len;) {
        const int r = httpd_req_recv(req, b + got, len - got);
        if (r <= 0) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "no body");
        }
        got += r;
        b[got] = 0;
    }
    load();
    char op[8] = "", v[200];
    int  i     = -1;
    httpd_query_key_value(b, "op", op, sizeof op);
    if (httpd_query_key_value(b, "i", v, sizeof v) == ESP_OK) {
        i = atoi(v);
    }
    bool changed = false, check = false;
    if (!strcmp(op, "set") && i >= 0 && i <= s_n && i < SITES_MAX) {
        site_cfg_t c = i < s_n ? s_cfg[i] : (site_cfg_t){0};
        if (httpd_query_key_value(b, "url", v, sizeof v) == ESP_OK) {
            url_dec(v), printable(v);
            if (v[0] && !strstr(v, "://")) {  // "example.com" -> "https://example.com"
                char t[100];
                snprintf(t, sizeof t, "https://%.90s", v);
                strcpy(v, t);
            }
            snprintf(c.url, sizeof c.url, "%.99s", v);
        }
        if (httpd_query_key_value(b, "name", v, sizeof v) == ESP_OK) {
            url_dec(v), printable(v);
            snprintf(c.name, sizeof c.name, "%.23s", v);
        }
        if (!c.name[0]) {  // name from the host
            const char* h = strstr(c.url, "://");
            snprintf(c.name, sizeof c.name, "%.23s", h ? h + 3 : c.url);
            char* sl = strchr(c.name, '/');
            if (sl) {
                *sl = 0;
            }
        }
        if (c.url[0]) {
            s_cfg[i] = c;
            s_n += i == s_n;
            changed = check = true;
        }
    } else if (!strcmp(op, "del") && i >= 0 && i < s_n) {
        memmove(&s_cfg[i], &s_cfg[i + 1], (s_n - i - 1) * sizeof s_cfg[0]);
        taskENTER_CRITICAL(&s_mux);
        memmove(&s_snap.s[i], &s_snap.s[i + 1], (SITES_MAX - i - 1) * sizeof s_snap.s[0]);
        memset(&s_snap.s[SITES_MAX - 1], 0, sizeof s_snap.s[0]);
        taskEXIT_CRITICAL(&s_mux);
        s_n--;
        changed = true;
    } else if (!strcmp(op, "up") && i > 0 && i < s_n) {
        const site_cfg_t c = s_cfg[i];
        s_cfg[i]           = s_cfg[i - 1];
        s_cfg[i - 1]       = c;
        taskENTER_CRITICAL(&s_mux);
        typeof(s_snap.s[0]) x = s_snap.s[i];
        s_snap.s[i]           = s_snap.s[i - 1];
        s_snap.s[i - 1]       = x;
        taskEXIT_CRITICAL(&s_mux);
        changed = true;
    } else if (!strcmp(op, "check")) {
        check = true;
    }
    if (httpd_query_key_value(b, "every", v, sizeof v) == ESP_OK) {
        const int e = atoi(v);
        g_sites_opt.every     = (uint8_t)(e < 1 ? 1 : e > 60 ? 60 : e);
        changed     = true;
    }
    if (httpd_query_key_value(b, "led", v, sizeof v) == ESP_OK) {
        g_sites_opt.led   = atoi(v) ? 1 : 0;
        changed = true;
    }
    if (httpd_query_key_value(b, "snd", v, sizeof v) == ESP_OK) {
        const int x = atoi(v);
        g_sites_opt.snd       = (uint8_t)(x < 0 ? 0 : x > 2 ? 2 : x);
        changed     = true;
    }
    if (httpd_query_key_value(b, "vol", v, sizeof v) == ESP_OK) {
        const int x = atoi(v);
        g_sites_opt.vol       = (uint8_t)(x < 0 ? 0 : x > 100 ? 100 : x);
        changed     = true;
    }
    if (httpd_query_key_value(b, "test", v, sizeof v) == ESP_OK) {  // play the sound at the set volume
        beeper_play(atoi(v) == 2 ? BEEP_DONE : BEEP_ATTENTION, g_sites_opt.vol);
    }
    if (changed) {
        save();
        sync_snap();
        if (s_task) {
            show_led();
        }
    }
    if (check) {
        sites_check_now();
    }
    return sites_get(req);
}

void sites_register_http(void* srv)
{
    const httpd_uri_t g = {.uri = "/api/sites", .method = HTTP_GET, .handler = sites_get};
    const httpd_uri_t p = {.uri = "/api/sites", .method = HTTP_POST, .handler = sites_post};
    auth_register((httpd_handle_t)srv, &g, false);
    auth_register((httpd_handle_t)srv, &p, false);
}
