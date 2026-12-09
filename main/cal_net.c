/* See cal_net.h */
#include "cal_net.h"

#include <stdlib.h>
#include <string.h>

#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_netif_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "settings.h"
#include "wifi.h"

static const char*   TAG = "cal_net";
static cal_weather_t s_w;
static portMUX_TYPE  s_mux = portMUX_INITIALIZER_UNLOCKED;

bool cal_weather_get(cal_weather_t* out)
{
    portENTER_CRITICAL(&s_mux);
    *out = s_w;
    portEXIT_CRITICAL(&s_mux);
    return out->ok;
}

bool cal_time_now(time_t* utc)
{
    time(utc);
    return *utc > 1767225600;  // after 2026-01-01: SNTP has run
}

/* ------------------------------------------------------------------ tiny JSON reading ---------------------- */

/* Pointer just after `"key":` inside [s, ...), or NULL */
static const char* key(const char* s, const char* k)
{
    char pat[48];
    snprintf(pat, sizeof pat, "\"%s\":", k);
    const char* p = s ? strstr(s, pat) : NULL;
    return p ? p + strlen(pat) : NULL;
}

/* Read up to n numbers of the array at p ("[1.5,null,3]"); null -> `none` */
static int num_array(const char* p, float* out, int n, float none)
{
    if (!p || *p != '[') {
        return 0;
    }
    p++;
    int i = 0;
    while (i < n && *p && *p != ']') {
        if (!strncmp(p, "null", 4)) {
            out[i++] = none;
            p += 4;
        } else {
            char* e;
            out[i++] = strtof(p, &e);
            if (e == p) {
                break;
            }
            p = e;
        }
        if (*p == ',') {
            p++;
        }
    }
    return i;
}

static bool parse(const char* body, cal_weather_t* w)
{
    memset(w, 0, sizeof *w);
    const char* off = key(body, "utc_offset_seconds");
    const char* cur = strstr(body, "\"current\":{");
    const char* day = strstr(body, "\"daily\":{");
    if (!off || !cur || !day) {
        return false;
    }
    const int32_t tz = (int32_t)atol(off);
    w->now_t         = strtof(key(cur, "temperature_2m") ?: "0", NULL);
    w->now_code      = atoi(key(cur, "weather_code") ?: "0");
    float code[CAL_DAYS], pop[CAL_DAYS];
    if (num_array(key(day, "weather_code"), code, CAL_DAYS, 0) < CAL_DAYS ||
        num_array(key(day, "temperature_2m_max"), w->hi, CAL_DAYS, 0) < CAL_DAYS ||
        num_array(key(day, "temperature_2m_min"), w->lo, CAL_DAYS, 0) < CAL_DAYS) {
        return false;
    }
    const int np = num_array(key(day, "precipitation_probability_max"), pop, CAL_DAYS, -1);
    for (int i = 0; i < CAL_DAYS; i++) {
        w->code[i] = (int)code[i];
        w->pop[i]  = i < np ? (int)pop[i] : -1;
    }
    if (tz != g_set.tz_off) {  // the clock follows the city's time zone (and its summer time)
        g_set.tz_off = tz;
        settings_save();
        ESP_LOGI(TAG, "time zone now UTC%+ld s", (long)tz);
    }
    time(&w->at);
    w->ok = true;
    return true;
}

static bool fetch(void)
{
    static char body[2048];
    char        url[320];
    snprintf(url, sizeof url,
             "http://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s&current=temperature_2m,weather_code"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
             "&timezone=auto&forecast_days=%d",
             g_set.lat, g_set.lon, CAL_DAYS);
    esp_http_client_config_t cfg = {.url = url, .timeout_ms = 10000};
    esp_http_client_handle_t c   = esp_http_client_init(&cfg);
    bool                     ok  = false;
    if (c && esp_http_client_open(c, 0) == ESP_OK) {
        esp_http_client_fetch_headers(c);
        const int status = esp_http_client_get_status_code(c);
        int       n = 0, r;
        while (n < (int)sizeof body - 1 && (r = esp_http_client_read(c, body + n, sizeof body - 1 - n)) > 0) {
            n += r;
        }
        body[n] = 0;
        cal_weather_t w;
        if (status == 200 && parse(body, &w)) {
            portENTER_CRITICAL(&s_mux);
            s_w = w;
            portEXIT_CRITICAL(&s_mux);
            ok = true;
            ESP_LOGI(TAG, "weather %s: now %.1f C code %d, today %.0f..%.0f", g_set.city, w.now_t, w.now_code, w.lo[0],
                     w.hi[0]);
        } else {
            ESP_LOGW(TAG, "weather: HTTP %d, %d bytes", status, n);
        }
    } else {
        ESP_LOGW(TAG, "weather: cannot connect");
    }
    if (c) {
        esp_http_client_cleanup(c);
    }
    return ok;
}

static void task(void* arg)
{
    while (!wifi_ip()) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    esp_sntp_config_t sc = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&sc);
    char    where[24] = "";
    int64_t next      = 0;  // seconds of uptime
    for (;;) {
        char now_where[24];
        snprintf(now_where, sizeof now_where, "%s,%s", g_set.lat, g_set.lon);
        const int64_t up = esp_timer_get_time() / 1000000;
        if (wifi_ip() && (up >= next || strcmp(now_where, where))) {
            if (strcmp(now_where, where)) {
                portENTER_CRITICAL(&s_mux);
                s_w.ok = false;  // another city: do not show the old one meanwhile
                portEXIT_CRITICAL(&s_mux);
                strcpy(where, now_where);
            }
            next = up + (fetch() ? 30 * 60 : 60);
        }
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

void cal_net_start(void) { xTaskCreate(task, "cal_net", 6144, NULL, 3, NULL); }
