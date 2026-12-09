/* See net.h. Wi-Fi networks, password and the update token are in secrets.h (not in git). */
#include "net.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "modes.h"
#include "mdns.h"
#include "secrets.h"
#include "settings.h"
#include "song.h"

static const char* TAG = "net";

#define HOSTNAME "desk-buddy"

static const char* const SSIDS[] = WIFI_SSIDS;
#define N_SSIDS ((int)(sizeof SSIDS / sizeof SSIDS[0]))

static esp_netif_t* s_netif;
static int          s_ssid;  // index into SSIDS being tried / used
static int          s_mode;
static char         s_ip[16];  // "" until connected

/* ------------------------------------------------------------------ Wi-Fi --------------------------------- */

static void use_ssid(int i)
{
    wifi_config_t c = {0};
    snprintf((char*)c.sta.ssid, sizeof c.sta.ssid, "%s", SSIDS[i]);
    snprintf((char*)c.sta.password, sizeof c.sta.password, "%s", WIFI_PASS);
    esp_wifi_set_config(WIFI_IF_STA, &c);
}

static void on_wifi(void* arg, esp_event_base_t base, int32_t id, void* data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_ip[0] = 0;
        s_ssid  = (s_ssid + 1) % N_SSIDS;  // try the next network
        use_ssid(s_ssid);
        vTaskDelay(pdMS_TO_TICKS(1000));
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t* e = data;
        snprintf(s_ip, sizeof s_ip, IPSTR, IP2STR(&e->ip_info.ip));
        ESP_LOGI(TAG, "online: %s, %s, http://" HOSTNAME ".local", SSIDS[s_ssid], s_ip);
    }
}

static void wifi_start(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_netif = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(s_netif, HOSTNAME);
    const wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL);
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_wifi_set_mode(WIFI_MODE_STA);
    use_ssid(0);
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    ESP_ERROR_CHECK(esp_wifi_start());
    if (mdns_init() == ESP_OK) {  // http://desk-buddy.local
        mdns_hostname_set(HOSTNAME);
        mdns_instance_name_set("Desk Buddy");
        mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
    }
}

const char* net_ip(void) { return s_ip[0] ? s_ip : NULL; }

/* ------------------------------------------------------------------ HTTP ---------------------------------- */

static bool authorized(httpd_req_t* req)
{
    char tok[80] = "";
    if (httpd_req_get_hdr_value_str(req, "X-Token", tok, sizeof tok) == ESP_OK && strcmp(tok, ADMIN_TOKEN) == 0) {
        return true;
    }
    httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "bad token");
    return false;
}

static void restart_soon(void* arg)
{
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
}

static esp_err_t reply(httpd_req_t* req, esp_err_t err, const char* what, const char* label, int size)
{
    char m[160];
    httpd_resp_set_type(req, "application/json");
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "%s failed: %s", what, esp_err_to_name(err));
        snprintf(m, sizeof m, "{\"ok\":false,\"error\":\"%s\"}", esp_err_to_name(err));
        httpd_resp_set_status(req, "500 Internal Server Error");
        return httpd_resp_sendstr(req, m);
    }
    ESP_LOGI(TAG, "%s: %d bytes to %s, restarting", what, size, label);
    snprintf(m, sizeof m, "{\"ok\":true,\"partition\":\"%s\",\"size\":%d}", label, size);
    httpd_resp_sendstr(req, m);
    xTaskCreate(restart_soon, "restart", 2048, NULL, 5, NULL);
    return ESP_OK;
}

/* Receive the request body in 4 KB pieces and hand each to `sink` */
static esp_err_t receive(httpd_req_t* req, esp_err_t (*sink)(void* ctx, size_t off, const void* p, size_t n), void* ctx)
{
    char* buf = malloc(4096);
    if (!buf) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err  = ESP_OK;
    size_t    off  = 0;
    int       left = req->content_len;
    while (err == ESP_OK && left > 0) {
        const int r = httpd_req_recv(req, buf, left < 4096 ? left : 4096);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            err = ESP_FAIL;
            break;
        }
        err = sink(ctx, off, buf, r);
        off += r;
        left -= r;
    }
    free(buf);
    return err;
}

static esp_err_t ota_sink(void* ctx, size_t off, const void* p, size_t n) { return esp_ota_write(*(esp_ota_handle_t*)ctx, p, n); }

static esp_err_t ota_post(httpd_req_t* req)
{
    if (!authorized(req)) {
        return ESP_OK;
    }
    const esp_partition_t* next = esp_ota_get_next_update_partition(NULL);
    if (!next || req->content_len <= 0 || req->content_len > next->size) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "image too large or empty");
    }
    esp_ota_handle_t h;
    esp_err_t        err = esp_ota_begin(next, req->content_len, &h);
    if (err == ESP_OK) {
        err = receive(req, ota_sink, &h);
        if (err == ESP_OK) {
            err = esp_ota_end(h);  // also checks the image
        } else {
            esp_ota_abort(h);
        }
    }
    if (err == ESP_OK) {
        err = esp_ota_set_boot_partition(next);
    }
    return reply(req, err, "ota", next->label, req->content_len);
}

static esp_err_t part_sink(void* ctx, size_t off, const void* p, size_t n)
{
    return esp_partition_write((const esp_partition_t*)ctx, off, p, n);
}

/* Raw data partition: erase it all (so the rest reads 0xFF), then write the body from offset 0 */
static esp_err_t part_post(httpd_req_t* req)
{
    if (!authorized(req)) {
        return ESP_OK;
    }
    const char*            label = req->uri + strlen("/api/part/");
    const esp_partition_t* p     = NULL;
    if (!strcmp(label, "song")) {
        p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, label);
    }
    if (!p) {
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "no such partition (song)");
    }
    if (req->content_len <= 0 || req->content_len > p->size) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "empty or larger than the partition");
    }
    esp_err_t err = esp_partition_erase_range(p, 0, p->size);
    if (err == ESP_OK) {
        err = receive(req, part_sink, (void*)p);
    }
    return reply(req, err, p->label, p->label, req->content_len);
}

static esp_err_t info_get(httpd_req_t* req)
{
    const esp_app_desc_t*  app = esp_app_get_description();
    const esp_partition_t* run = esp_ota_get_running_partition();
    esp_ota_img_states_t   st  = ESP_OTA_IMG_UNDEFINED;
    esp_ota_get_state_partition(run, &st);
    esp_netif_ip_info_t ip = {0};
    esp_netif_get_ip_info(s_netif, &ip);
    wifi_ap_record_t ap = {0};
    esp_wifi_sta_get_ap_info(&ap);
    char m[400];
    snprintf(m, sizeof m,
             "{\"version\":\"%s\",\"built\":\"%s %s\",\"mode\":%d,\"partition\":\"%s\",\"state\":\"%s\","
             "\"free_heap\":%u,\"min_free_heap\":%u,\"uptime_s\":%lld,\"ssid\":\"%s\",\"rssi\":%d,\"ip\":\"" IPSTR "\"}",
             app->version, app->date, app->time, s_mode + 1, run ? run->label : "?",
             st == ESP_OTA_IMG_PENDING_VERIFY ? "pending" : (st == ESP_OTA_IMG_VALID ? "valid" : "factory"),
             (unsigned)esp_get_free_heap_size(), (unsigned)esp_get_minimum_free_heap_size(),
             (long long)(esp_timer_get_time() / 1000000), (const char*)ap.ssid, ap.rssi, IP2STR(&ip.ip));
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, m);
}

/* ------------------------------------------------------------------ settings page ------------------------- */

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");

static esp_err_t page_get(httpd_req_t* req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, index_html_start, index_html_end - index_html_start);
}

static void json_str(char* out, size_t n, const char* s)  // minimal JSON string escaping
{
    size_t o = 0;
    for (; *s && o + 3 < n; s++) {
        if (*s == '"' || *s == '\\') {
            out[o++] = '\\';
        }
        out[o++] = (unsigned char)*s < 32 ? ' ' : *s;
    }
    out[o] = 0;
}

static esp_err_t settings_get(httpd_req_t* req)
{
    const esp_app_desc_t* app = esp_app_get_description();
    char                  name[70], m[512];
    json_str(name, sizeof name, g_set.bt_name);
    snprintf(m, sizeof m,
             "{\"boot\":%d,\"xmas_vol\":%d,\"xmas_loop\":%d,\"xmas_gap\":%d,\"bt_name\":\"%s\",\"bt_vol\":%d,"
             "\"mode\":%d,\"version\":\"%s\",\"built\":\"%s %s\",\"commit\":\"%s\",\"ip\":\"%s\","
             "\"free_heap\":%u,\"uptime_s\":%lld}",
             g_set.boot == SET_BOOT_MENU ? -1 : g_set.boot, g_set.xmas_vol, g_set.xmas_loop, g_set.xmas_gap, name,
             g_set.bt_vol, s_mode, app->version, app->date, app->time, GIT_COMMIT, s_ip,
             (unsigned)esp_get_free_heap_size(), (long long)(esp_timer_get_time() / 1000000));
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, m);
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* URL-decode in place ("+" = space, %XX) */
static void url_decode(char* s)
{
    char* o = s;
    for (; *s; s++) {
        if (*s == '+') {
            *o++ = ' ';
        } else if (*s == '%' && s[1] && s[2]) {
            char hex[3] = {s[1], s[2], 0};
            *o++        = (char)strtol(hex, NULL, 16);
            s += 2;
        } else {
            *o++ = *s;
        }
    }
    *o = 0;
}

/* POST /api/settings, body "key=value&..." (any subset of the GET fields), saved to NVS at once */
static esp_err_t settings_post(httpd_req_t* req)
{
    char body[256];
    const int n = req->content_len < (int)sizeof body - 1 ? req->content_len : (int)sizeof body - 1;
    int got = 0;
    while (got < n) {
        const int r = httpd_req_recv(req, body + got, n - got);
        if (r <= 0) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "no body");
        }
        got += r;
    }
    body[got] = 0;
    char v[96];
    if (httpd_query_key_value(body, "boot", v, sizeof v) == ESP_OK) {
        const int b = atoi(v);
        g_set.boot  = b >= 0 && b < MODE_COUNT ? (uint8_t)b : SET_BOOT_MENU;
    }
    if (httpd_query_key_value(body, "xmas_vol", v, sizeof v) == ESP_OK) {
        g_set.xmas_vol = (uint8_t)clampi(atoi(v), 0, 100);
    }
    if (httpd_query_key_value(body, "xmas_loop", v, sizeof v) == ESP_OK) {
        g_set.xmas_loop = atoi(v) ? 1 : 0;
    }
    if (httpd_query_key_value(body, "xmas_gap", v, sizeof v) == ESP_OK) {
        g_set.xmas_gap = (uint8_t)clampi(atoi(v), 0, 60);
    }
    if (httpd_query_key_value(body, "bt_vol", v, sizeof v) == ESP_OK) {
        g_set.bt_vol = (uint8_t)clampi(atoi(v), 0, 127);
    }
    if (httpd_query_key_value(body, "bt_name", v, sizeof v) == ESP_OK) {
        url_decode(v);
        if (v[0]) {
            v[sizeof g_set.bt_name - 1] = 0;
            memcpy(g_set.bt_name, v, sizeof g_set.bt_name);
        }
    }
    const esp_err_t err = settings_save();
    ESP_LOGI(TAG, "settings saved: boot %d, xmas vol %d loop %d gap %d, bt \"%s\" vol %d", g_set.boot, g_set.xmas_vol,
             g_set.xmas_loop, g_set.xmas_gap, g_set.bt_name, g_set.bt_vol);
    if (err != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, esp_err_to_name(err));
    }
    return settings_get(req);
}

static void switch_task(void* arg)
{
    vTaskDelay(pdMS_TO_TICKS(500));  // let the reply go out first
    buddy_restart_into((int)(intptr_t)arg);
}

/* POST /api/action?do=mode&m=N | replay | restart */
static esp_err_t action_post(httpd_req_t* req)
{
    char q[64], what[16] = "", m[8] = "";
    httpd_req_get_url_query_str(req, q, sizeof q);
    httpd_query_key_value(q, "do", what, sizeof what);
    httpd_resp_set_type(req, "application/json");
    if (!strcmp(what, "mode") && httpd_query_key_value(q, "m", m, sizeof m) == ESP_OK && atoi(m) >= 0 &&
        atoi(m) < MODE_COUNT) {
        httpd_resp_sendstr(req, "{\"ok\":true}");
        xTaskCreate(switch_task, "switch", 3072, (void*)(intptr_t)atoi(m), 5, NULL);
        return ESP_OK;
    }
    if (!strcmp(what, "replay") && s_mode == MODE_XMAS) {
        song_replay();
        return httpd_resp_sendstr(req, "{\"ok\":true}");
    }
    if (!strcmp(what, "restart")) {
        httpd_resp_sendstr(req, "{\"ok\":true}");
        xTaskCreate(restart_soon, "restart", 2048, NULL, 5, NULL);
        return ESP_OK;
    }
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "unknown action");
}

/* A freshly flashed image starts "pending verify". It counts as good once it has been on Wi-Fi for 15 s; if that
 * never happens within 3 minutes, roll back to the previous image (a bad update cannot strand the board offline). */
static void verify_task(void* arg)
{
    int connected_s = 0;
    for (int s = 0; s < 180; s++) {
        wifi_ap_record_t ap;
        connected_s = esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? connected_s + 1 : 0;
        if (connected_s >= 15) {
            esp_ota_mark_app_valid_cancel_rollback();
            ESP_LOGI(TAG, "new firmware confirmed");
            vTaskDelete(NULL);
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    ESP_LOGE(TAG, "new firmware never got online: rolling back");
    esp_ota_mark_app_invalid_rollback_and_reboot();
    vTaskDelete(NULL);
}

void net_confirm_firmware(void)
{
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "new firmware confirmed (offline mode)");
    }
}

void net_start(int mode)
{
    s_mode = mode;
    wifi_start();

    httpd_config_t cfg    = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size        = 6144;
    cfg.recv_wait_timeout = 30;  // erasing a data partition takes a few seconds
    cfg.uri_match_fn      = httpd_uri_match_wildcard;
    httpd_handle_t srv;
    if (httpd_start(&srv, &cfg) != ESP_OK) {
        ESP_LOGE(TAG, "http server failed");
        return;
    }
    const httpd_uri_t uris[] = {
        {.uri = "/", .method = HTTP_GET, .handler = page_get},
        {.uri = "/api/info", .method = HTTP_GET, .handler = info_get},
        {.uri = "/api/settings", .method = HTTP_GET, .handler = settings_get},
        {.uri = "/api/settings", .method = HTTP_POST, .handler = settings_post},
        {.uri = "/api/action", .method = HTTP_POST, .handler = action_post},
        {.uri = "/api/ota", .method = HTTP_POST, .handler = ota_post},
        {.uri = "/api/part/*", .method = HTTP_POST, .handler = part_post},
    };
    for (int i = 0; i < (int)(sizeof uris / sizeof uris[0]); i++) {
        httpd_register_uri_handler(srv, &uris[i]);
    }

    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
        xTaskCreate(verify_task, "ota_verify", 3072, NULL, 4, NULL);
    }
}
