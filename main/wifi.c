/* See wifi.h */
#include "auth.h"
#include "wifi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "nvs.h"
#include "secrets.h"

static const char* TAG = "wifi";

#define HOSTNAME      "st-cousin"
#define TRY_MS        15000      // one attempt at one network
#define NEW_TRY_MS    20000      // a network just typed in on the page
#define FORCED_AP_MS  (10 * 60 * 1000)

typedef struct {
    char ssid[33];
    char pass[65];
} net_t;

typedef struct {
    uint8_t n;
    net_t   e[WIFI_MAX];
} nets_t;

static nets_t        s_nets;
static esp_netif_t*  s_sta;
static esp_netif_t*  s_ap;
static char          s_ip[16];        // "" while offline
static char          s_cur[33];       // network we are on / trying
static volatile bool s_connected;
static volatile bool s_failed;        // last attempt got a disconnect
static volatile bool s_ap_on;
static volatile bool s_ap_forced;
static int64_t       s_ap_since;

/* a network typed in on the page */
static net_t         s_new;
static volatile bool s_new_req;
static volatile int  s_new_state;     // 0 none, 1 trying, 2 ok, 3 failed
static SemaphoreHandle_t s_lock;

static int64_t ms(void) { return esp_timer_get_time() / 1000; }

/* ------------------------------------------------------------------ saved list ---------------------------- */

static void nets_save(void)
{
    nvs_handle_t h;
    if (nvs_open("wifi", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_blob(h, "nets", &s_nets, sizeof s_nets);
        nvs_commit(h);
        nvs_close(h);
    }
}

static void nets_load(void)
{
    nvs_handle_t h;
    size_t       n = sizeof s_nets;
    if (nvs_open("wifi", NVS_READONLY, &h) == ESP_OK) {
        const esp_err_t err = nvs_get_blob(h, "nets", &s_nets, &n);
        nvs_close(h);
        if (err == ESP_OK && n == sizeof s_nets && s_nets.n <= WIFI_MAX) {
            return;
        }
    }
#ifdef WIFI_SSIDS  // first boot: the networks the firmware used to have built in
    static const char* const seed[] = WIFI_SSIDS;
    memset(&s_nets, 0, sizeof s_nets);
    for (int i = 0; i < (int)(sizeof seed / sizeof seed[0]) && s_nets.n < WIFI_MAX; i++) {
        snprintf(s_nets.e[s_nets.n].ssid, 33, "%s", seed[i]);
        snprintf(s_nets.e[s_nets.n].pass, 65, "%s", WIFI_PASS);
        s_nets.n++;
    }
    nets_save();
    ESP_LOGI(TAG, "seeded %d networks from secrets.h", s_nets.n);
#endif
}

/* put `n` first (newest = tried first), dropping an older entry with the same name or the oldest one */
static void nets_put_first(const net_t* n)
{
    nets_t out = {0};
    out.e[out.n++] = *n;
    for (int i = 0; i < s_nets.n && out.n < WIFI_MAX; i++) {
        if (strcmp(s_nets.e[i].ssid, n->ssid)) {
            out.e[out.n++] = s_nets.e[i];
        }
    }
    s_nets = out;
    nets_save();
}

/* ------------------------------------------------------------------ captive DNS --------------------------- */

/* Answers every A query with 192.168.4.1 while the hotspot is on */
static void dns_task(void* arg)
{
    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (s < 0 || bind(s, (struct sockaddr*)&a, sizeof a) < 0) {
        ESP_LOGE(TAG, "dns: no socket");
        if (s >= 0) {
            close(s);
        }
        vTaskDelete(NULL);
    }
    struct timeval tv = {.tv_sec = 1};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    uint8_t buf[300];
    while (s_ap_on) {
        struct sockaddr_in from;
        socklen_t          fl = sizeof from;
        int                n  = recvfrom(s, buf, sizeof buf - 16, 0, (struct sockaddr*)&from, &fl);
        if (n < 12) {
            continue;
        }
        int q = 12;  // skip the question name
        while (q < n && buf[q]) {
            q += buf[q] + 1;
        }
        q += 5;  // zero byte, QTYPE, QCLASS
        if (q > n || buf[2] & 0x80) {
            continue;
        }
        const bool is_a = buf[q - 4] == 0 && buf[q - 3] == 1;
        buf[2]          = 0x84;  // response, authoritative
        buf[3]          = 0x00;
        buf[6]          = 0;
        buf[7]          = is_a ? 1 : 0;  // answers
        buf[8] = buf[9] = buf[10] = buf[11] = 0;
        n                                    = q;
        if (is_a) {
            const uint8_t ans[] = {0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 30, 0, 4, 192, 168, 4, 1};
            memcpy(buf + n, ans, sizeof ans);
            n += sizeof ans;
        }
        sendto(s, buf, n, 0, (struct sockaddr*)&from, fl);
    }
    close(s);
    vTaskDelete(NULL);
}

/* ------------------------------------------------------------------ hotspot ------------------------------- */

static void ap_start(bool forced)
{
    s_ap_forced = forced;
    s_ap_since  = ms();
    if (s_ap_on) {
        return;
    }
    wifi_config_t c = {.ap = {.ssid = WIFI_AP_SSID, .ssid_len = strlen(WIFI_AP_SSID), .channel = 1, .max_connection = 4,
                              .authmode = WIFI_AUTH_OPEN}};
    esp_wifi_set_mode(WIFI_MODE_APSTA);
    esp_wifi_set_config(WIFI_IF_AP, &c);
    esp_wifi_set_ps(WIFI_PS_NONE);
    s_ap_on = true;
    xTaskCreate(dns_task, "dns", 3072, NULL, 4, NULL);
    ESP_LOGW(TAG, "hotspot \"%s\" open: join it, the setup page opens (http://192.168.4.1)", WIFI_AP_SSID);
}

static void ap_stop(void)
{
    if (!s_ap_on) {
        return;
    }
    s_ap_on = false;  // the DNS task ends within a second
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_ps(WIFI_PS_NONE);  // on USB power: no sleep, so mDNS (st-cousin.local) and hooks answer at once
    ESP_LOGI(TAG, "hotspot closed");
}

static int ap_clients(void)
{
    wifi_sta_list_t l;
    return s_ap_on && esp_wifi_ap_get_sta_list(&l) == ESP_OK ? l.num : 0;
}

/* ------------------------------------------------------------------ station ------------------------------- */

static void on_event(void* arg, esp_event_base_t base, int32_t id, void* data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        s_failed    = true;
        s_ip[0]     = 0;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t* e = data;
        snprintf(s_ip, sizeof s_ip, IPSTR, IP2STR(&e->ip_info.ip));
        s_connected = true;
        ESP_LOGI(TAG, "online: %s, %s, http://" HOSTNAME ".local", s_cur, s_ip);
    }
}

static void connect_to(const net_t* n)
{
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(100));
    s_failed = false;
    wifi_config_t c = {0};
    memcpy(c.sta.ssid, n->ssid, strlen(n->ssid));
    memcpy(c.sta.password, n->pass, strlen(n->pass));
    c.sta.threshold.authmode = n->pass[0] ? WIFI_AUTH_WEP : WIFI_AUTH_OPEN;
    snprintf(s_cur, sizeof s_cur, "%s", n->ssid);
    esp_wifi_set_config(WIFI_IF_STA, &c);
    esp_wifi_connect();
    ESP_LOGI(TAG, "trying \"%s\"", n->ssid);
}

static void wifi_task(void* arg)
{
    int     idx = -1, attempts = 0;
    int64_t attempt_at = -TRY_MS, offline_since = ms(), online_since = 0, new_at = 0;
    bool    trying_new = false;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(250));
        const int64_t now = ms();

        if (s_new_req) {  // a network typed in on the page: try it first, alone
            s_new_req   = false;
            trying_new  = true;
            new_at      = now;
            s_new_state = 1;
            connect_to(&s_new);
            continue;
        }
        if (trying_new) {
            if (s_connected) {
                xSemaphoreTake(s_lock, portMAX_DELAY);
                nets_put_first(&s_new);
                xSemaphoreGive(s_lock);
                s_new_state = 2;
                trying_new  = false;
                idx         = 0;
                ESP_LOGI(TAG, "\"%s\" works, saved", s_new.ssid);
            } else if (now - new_at > NEW_TRY_MS || (s_failed && now - new_at > 8000)) {
                s_new_state = 3;
                trying_new  = false;
                idx         = -1;  // back to the saved list, from the top
                attempt_at  = -TRY_MS;
                ESP_LOGW(TAG, "\"%s\" did not connect, back to the saved networks", s_new.ssid);
            }
            continue;
        }

        if (s_connected) {
            offline_since = 0;
            attempts      = 0;
            if (!online_since) {
                online_since = now;
            }
            // close our own hotspot once we are back online and nobody uses it
            if (s_ap_on && ap_clients() == 0 &&
                (s_ap_forced ? now - s_ap_since > FORCED_AP_MS : now - online_since > 30000)) {
                ap_stop();
            }
            continue;
        }
        online_since = 0;
        if (!offline_since) {
            offline_since = now;
        }
        if (!s_ap_on && (s_nets.n == 0 || now - offline_since > WIFI_AP_AFTER_S * 1000)) {
            ap_start(false);
        }
        if (s_ap_on && s_ap_forced && now - s_ap_since > FORCED_AP_MS && ap_clients() == 0) {
            s_ap_forced = false;  // falls back to the offline rule
        }
        if (s_nets.n == 0) {
            continue;
        }
        if (ap_clients() > 0 && attempts >= s_nets.n) {
            continue;  // someone is on the setup page: stop hopping channels (it would drop them)
        }
        if (now - attempt_at > TRY_MS || (s_failed && now - attempt_at > 3000)) {
            idx = (idx + 1) % s_nets.n;
            xSemaphoreTake(s_lock, portMAX_DELAY);
            const net_t n = s_nets.e[idx];
            xSemaphoreGive(s_lock);
            connect_to(&n);
            attempt_at = now;
            attempts++;
        }
    }
}

void wifi_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    nets_load();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_sta = esp_netif_create_default_wifi_sta();
    s_ap  = esp_netif_create_default_wifi_ap();
    esp_netif_set_hostname(s_sta, HOSTNAME);

    /* the phone gets 192.168.4.1 as its DNS server, so every name lands on our page */
    esp_netif_dns_info_t dns = {.ip.type = ESP_IPADDR_TYPE_V4};
    dns.ip.u_addr.ip4.addr   = ESP_IP4TOADDR(192, 168, 4, 1);
    uint8_t offer            = 1;
    esp_netif_dhcps_stop(s_ap);
    esp_netif_set_dns_info(s_ap, ESP_NETIF_DNS_MAIN, &dns);
    esp_netif_dhcps_option(s_ap, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer, sizeof offer);
    esp_netif_dhcps_option(s_ap, ESP_NETIF_OP_SET, ESP_NETIF_CAPTIVEPORTAL_URI, "http://192.168.4.1",
                           strlen("http://192.168.4.1"));
    esp_netif_dhcps_start(s_ap);

    const wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, on_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_ps(WIFI_PS_NONE);  // on USB power: no sleep, so mDNS (st-cousin.local) and hooks answer at once
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "%d saved networks", s_nets.n);
    xTaskCreate(wifi_task, "wifi_mgr", 3584, NULL, 5, NULL);
}

const char* wifi_ip(void) { return s_ip[0] ? s_ip : NULL; }
bool        wifi_ap_active(void) { return s_ap_on; }
void        wifi_setup_now(void) { ap_start(true); }

/* ------------------------------------------------------------------ HTTP ---------------------------------- */

static void json_str(char* out, size_t n, const char* s)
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

static void url_decode(char* s)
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

static int read_body(httpd_req_t* req, char* buf, int size)
{
    const int n   = req->content_len < size - 1 ? req->content_len : size - 1;
    int       got = 0;
    while (got < n) {
        const int r = httpd_req_recv(req, buf + got, n - got);
        if (r <= 0) {
            return -1;
        }
        got += r;
    }
    buf[got] = 0;
    return got;
}

/* GET /api/wifi: saved list (no passwords), where we are, hotspot, the last "add" result */
static esp_err_t status_get(httpd_req_t* req)
{
    static const char* const st[] = {"", "trying", "ok", "failed"};
    char                     m[900], e[70];
    int                      o = snprintf(m, sizeof m, "{\"saved\":[");
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < s_nets.n; i++) {
        json_str(e, sizeof e, s_nets.e[i].ssid);
        o += snprintf(m + o, sizeof m - o, "%s\"%s\"", i ? "," : "", e);
    }
    xSemaphoreGive(s_lock);
    json_str(e, sizeof e, s_connected ? s_cur : "");
    o += snprintf(m + o, sizeof m - o, "],\"connected\":\"%s\",\"ip\":\"%s\",\"ap\":%s,\"ap_ssid\":\"%s\",\"ap_clients\":%d,",
                  e, s_ip, s_ap_on ? "true" : "false", WIFI_AP_SSID, ap_clients());
    json_str(e, sizeof e, s_new.ssid);
    snprintf(m + o, sizeof m - o, "\"add\":{\"ssid\":\"%s\",\"state\":\"%s\"}}", e, st[s_new_state]);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, m);
}

/* GET /api/wifi/scan: networks in range, strongest first, one entry per name */
static esp_err_t scan_get(httpd_req_t* req)
{
    if (!s_ap_on && !s_connected) {
        esp_wifi_disconnect();  // a scan cannot run while the station is busy connecting
    }
    wifi_scan_config_t sc = {.show_hidden = false};
    esp_err_t          err = esp_wifi_scan_start(&sc, true);
    if (err != ESP_OK) {  // busy connecting: stop that attempt (the manager starts the next one) and scan again
        esp_wifi_disconnect();
        vTaskDelay(pdMS_TO_TICKS(300));
        err = esp_wifi_scan_start(&sc, true);
    }
    uint16_t           n   = 20;
    wifi_ap_record_t*  r   = calloc(n, sizeof *r);
    if (err != ESP_OK || !r || esp_wifi_scan_get_ap_records(&n, r) != ESP_OK) {
        free(r);
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "scan failed");
    }
    char* m = malloc(2048);
    int   o = snprintf(m, 2048, "[");
    for (int i = 0; i < n; i++) {
        bool dup = !r[i].ssid[0];
        for (int j = 0; j < i && !dup; j++) {
            dup = !strcmp((char*)r[i].ssid, (char*)r[j].ssid);
        }
        if (dup) {
            continue;
        }
        char e[70];
        json_str(e, sizeof e, (char*)r[i].ssid);
        o += snprintf(m + o, 2048 - o, "%s{\"ssid\":\"%s\",\"rssi\":%d,\"open\":%s}", o > 1 ? "," : "", e, r[i].rssi,
                      r[i].authmode == WIFI_AUTH_OPEN ? "true" : "false");
    }
    snprintf(m + o, 2048 - o, "]");
    free(r);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, m);
    free(m);
    return ESP_OK;
}

/* POST /api/wifi/add  ssid=..&pass=..  → tried at once; saved only if it connects (poll GET /api/wifi) */
static esp_err_t add_post(httpd_req_t* req)
{
    char body[400], v[200];
    if (read_body(req, body, sizeof body) < 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "no body");
    }
    net_t n = {0};
    if (httpd_query_key_value(body, "ssid", v, sizeof v) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "ssid missing");
    }
    url_decode(v);
    if (!v[0] || strlen(v) > 32) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad ssid");
    }
    memcpy(n.ssid, v, strlen(v));
    if (httpd_query_key_value(body, "pass", v, sizeof v) == ESP_OK) {
        url_decode(v);
        if (strlen(v) > 64 || (v[0] && strlen(v) < 8)) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "password must be 8-64 characters");
        }
        memcpy(n.pass, v, strlen(v));
    }
    s_new       = n;
    s_new_state = 1;
    s_new_req   = true;
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

/* POST /api/wifi/forget  ssid=..  or  all=1 */
static esp_err_t forget_post(httpd_req_t* req)
{
    char body[200], v[100];
    if (read_body(req, body, sizeof body) < 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "no body");
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (httpd_query_key_value(body, "all", v, sizeof v) == ESP_OK) {
        memset(&s_nets, 0, sizeof s_nets);
    } else if (httpd_query_key_value(body, "ssid", v, sizeof v) == ESP_OK) {
        url_decode(v);
        nets_t out = {0};
        for (int i = 0; i < s_nets.n; i++) {
            if (strcmp(s_nets.e[i].ssid, v)) {
                out.e[out.n++] = s_nets.e[i];
            }
        }
        s_nets = out;
    }
    nets_save();
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "%d saved networks left", s_nets.n);
    return status_get(req);
}

/* Captive portal: on our hotspot every unknown URL (the phones' connectivity checks) goes to the page */
static esp_err_t not_found(httpd_req_t* req, httpd_err_code_t err)
{
    if (!s_ap_on) {
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "not found");
    }
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/#wifi");
    return httpd_resp_sendstr(req, "<a href=\"http://192.168.4.1/#wifi\">setup</a>");  // iOS needs a body
}

void wifi_register_http(httpd_handle_t srv)
{
    const httpd_uri_t uris[] = {
        {.uri = "/api/wifi", .method = HTTP_GET, .handler = status_get},
        {.uri = "/api/wifi/scan", .method = HTTP_GET, .handler = scan_get},
        {.uri = "/api/wifi/add", .method = HTTP_POST, .handler = add_post},
        {.uri = "/api/wifi/forget", .method = HTTP_POST, .handler = forget_post},
    };
    for (int i = 0; i < (int)(sizeof uris / sizeof uris[0]); i++) {
        auth_register(srv, &uris[i], false);
    }
    httpd_register_err_handler(srv, HTTPD_404_NOT_FOUND, not_found);
}
