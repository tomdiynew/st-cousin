/* See auth.h */
#include "auth.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "nvs.h"
#include "psa/crypto.h"
#include "secrets.h"
#include "wifi.h"

static const char* TAG = "auth";

#define ITER 2000  // password hash: SHA-256 over and over (makes guessing from a stolen hash slow)

static uint8_t s_salt[16], s_hash[32], s_key[32];  // s_key signs the session cookie
static bool    s_has_pw;
static int     s_fails;
static int64_t s_lock_until;

static void sha256(const void* a, size_t na, const void* b, size_t nb, uint8_t out[32])
{
    static uint8_t buf[160];
    size_t         ol;
    if (na + nb > sizeof buf) {
        nb = sizeof buf - na;
    }
    memcpy(buf, a, na);
    memcpy(buf + na, b, nb);
    psa_hash_compute(PSA_ALG_SHA_256, buf, na + nb, out, 32, &ol);
}

static void pw_hash(const char* pw, const uint8_t salt[16], uint8_t out[32])
{
    sha256(salt, 16, pw, strlen(pw), out);
    for (int i = 0; i < ITER; i++) {
        sha256(out, 32, salt, 16, out);
    }
}

/* session value = hex of SHA256(key || "st-cousin session"): HMAC-like, the key never leaves the board */
static void session(char out[65])
{
    uint8_t h[32];
    sha256(s_key, 32, "st-cousin session", 17, h);
    for (int i = 0; i < 32; i++) {
        sprintf(out + 2 * i, "%02x", h[i]);
    }
}

static void save(void)
{
    nvs_handle_t h;
    if (nvs_open("auth", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_u8(h, "on", s_has_pw);
    nvs_set_blob(h, "salt", s_salt, 16);
    nvs_set_blob(h, "hash", s_hash, 32);
    nvs_set_blob(h, "key", s_key, 32);
    nvs_commit(h);
    nvs_close(h);
}

void auth_init(void)
{
    nvs_handle_t h;
    uint8_t      on = 0;
    if (nvs_open("auth", NVS_READONLY, &h) == ESP_OK) {
        size_t n = 16;
        nvs_get_u8(h, "on", &on);
        nvs_get_blob(h, "salt", s_salt, &n);
        n = 32;
        nvs_get_blob(h, "hash", s_hash, &n);
        n = 32;
        nvs_get_blob(h, "key", s_key, &n);
        nvs_close(h);
    }
    s_has_pw = on;
    ESP_LOGI(TAG, "web page %s", s_has_pw ? "needs the password" : "is open (no password set)");
}

static bool cookie_ok(httpd_req_t* req)
{
    char   want[65], got[80] = "";
    size_t n = sizeof got;
    if (httpd_req_get_cookie_val(req, "stc", got, &n) != ESP_OK) {
        return false;
    }
    session(want);
    /* constant-time compare */
    uint8_t d = strlen(got) != 64;
    for (int i = 0; i < 64 && got[i]; i++) {
        d |= got[i] ^ want[i];
    }
    return !d;
}

bool auth_ok(httpd_req_t* req)
{
    if (!s_has_pw || wifi_ap_active()) {
        return true;
    }
    char tok[80] = "";
    if (strcmp(ADMIN_TOKEN, "st-cousin") &&  // the public token of release builds is no key
        httpd_req_get_hdr_value_str(req, "X-Token", tok, sizeof tok) == ESP_OK && !strcmp(tok, ADMIN_TOKEN)) {
        return true;
    }
    return cookie_ok(req);
}

bool auth_guard(httpd_req_t* req)
{
    if (auth_ok(req)) {
        return true;
    }
    httpd_resp_set_status(req, "401 Unauthorized");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"login\":true}");
    return false;
}

static esp_err_t guarded(httpd_req_t* req)
{
    if (!auth_guard(req)) {
        return ESP_OK;
    }
    return ((esp_err_t(*)(httpd_req_t*))req->user_ctx)(req);
}

void auth_register(httpd_handle_t srv, const httpd_uri_t* u, bool open)
{
    httpd_uri_t c = *u;
    if (!open) {
        c.user_ctx = (void*)u->handler;
        c.handler  = guarded;
    }
    httpd_register_uri_handler(srv, &c);
}

/* ---- endpoints ---- */
static int body_of(httpd_req_t* req, char* b, int n)
{
    const int len = req->content_len < n - 1 ? req->content_len : n - 1;
    int       got = 0;
    while (got < len) {
        const int r = httpd_req_recv(req, b + got, len - got);
        if (r <= 0) {
            return -1;
        }
        got += r;
    }
    b[got] = 0;
    return got;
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

static bool pw_matches(const char* pw)
{
    uint8_t h[32], d = 0;
    pw_hash(pw, s_salt, h);
    for (int i = 0; i < 32; i++) {
        d |= h[i] ^ s_hash[i];
    }
    return !d;
}

static esp_err_t send_cookie(httpd_req_t* req, bool set)
{
    static char hdr[160];
    if (set) {
        char v[65];
        session(v);
        snprintf(hdr, sizeof hdr, "stc=%s; Path=/; Max-Age=31536000; HttpOnly; SameSite=Strict", v);
    } else {
        snprintf(hdr, sizeof hdr, "stc=; Path=/; Max-Age=0");
    }
    httpd_resp_set_hdr(req, "Set-Cookie", hdr);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

/* POST /api/login: password=...  (5 wrong in a row: locked 60 s) */
static esp_err_t login_post(httpd_req_t* req)
{
    char b[200], pw[100] = "";
    body_of(req, b, sizeof b);
    httpd_query_key_value(b, "password", pw, sizeof pw);
    url_dec(pw);
    const int64_t now = esp_timer_get_time();
    if (now < s_lock_until) {
        httpd_resp_set_status(req, "429 Too Many Requests");
        return httpd_resp_sendstr(req, "{\"error\":\"Too many tries: wait a minute\"}");
    }
    if (!s_has_pw || pw_matches(pw)) {
        s_fails = 0;
        ESP_LOGI(TAG, "login");
        return send_cookie(req, true);
    }
    if (++s_fails >= 5) {
        s_fails      = 0;
        s_lock_until = now + 60 * 1000000LL;
    }
    ESP_LOGW(TAG, "wrong password");
    httpd_resp_set_status(req, "403 Forbidden");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"error\":\"Wrong password\"}");
}

static esp_err_t logout_post(httpd_req_t* req) { return send_cookie(req, false); }

/* GET /api/password: {"set":0|1,"ok":0|1 (this browser may change things)} */
static esp_err_t pw_get(httpd_req_t* req)
{
    char m[48];
    snprintf(m, sizeof m, "{\"set\":%d,\"ok\":%d}", s_has_pw, auth_ok(req));
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, m);
}

/* POST /api/password (signed in): new=... (empty = remove the password). New key = every browser signs out;
 * this one gets the new cookie. */
static esp_err_t pw_post(httpd_req_t* req)
{
    if (!auth_guard(req)) {
        return ESP_OK;
    }
    char b[200], pw[100] = "";
    body_of(req, b, sizeof b);
    httpd_query_key_value(b, "new", pw, sizeof pw);
    url_dec(pw);
    esp_fill_random(s_key, sizeof s_key);
    if (pw[0]) {
        if (strlen(pw) < 4) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "{\"error\":\"At least 4 characters\"}");
        }
        esp_fill_random(s_salt, sizeof s_salt);
        pw_hash(pw, s_salt, s_hash);
        s_has_pw = true;
    } else {
        memset(s_hash, 0, sizeof s_hash);
        s_has_pw = false;
    }
    save();
    ESP_LOGI(TAG, "password %s", s_has_pw ? "set" : "removed");
    return send_cookie(req, s_has_pw);
}

void auth_register_http(httpd_handle_t srv)
{
    const httpd_uri_t u[] = {
        {.uri = "/api/login", .method = HTTP_POST, .handler = login_post},
        {.uri = "/api/logout", .method = HTTP_POST, .handler = logout_post},
        {.uri = "/api/password", .method = HTTP_GET, .handler = pw_get},
        {.uri = "/api/password", .method = HTTP_POST, .handler = pw_post},
    };
    for (size_t i = 0; i < sizeof u / sizeof u[0]; i++) {
        httpd_register_uri_handler(srv, &u[i]);
    }
}
