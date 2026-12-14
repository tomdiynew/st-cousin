/* See trello.h. Network + settings side (not in the simulator; the screen is in trello_ui.c). */
#include "auth.h"
#include "trello.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "beeper.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "wifi.h"
#include "settings.h"
#include "cal_data.h"
#include "cal_net.h"

static const char* TAG = "trello";

#define EVERY_MS (5 * 60 * 1000)

/* words per kind (index = TR_KIND_*), NVS keys w1..w7 */
#define WORDS_N 48
static struct {
    char key[40], tok[100], board[32];
    char w[TR_KIND_COUNT][WORDS_N];
} s_cfg = {.w = {[TR_KIND_TODO] = "to do,todo,backlog", [TR_KIND_DEV] = "develop,progress,doing,translat,coding",
                 [TR_KIND_REVIEW] = "review", [TR_KIND_QA] = "qa,test", [TR_KIND_PASSED] = "done,passed",
                 [TR_KIND_RELEASE] = "release", [TR_KIND_DELIVERED] = "deliver,shipped,released,archive"}};
static const char* const KIND_KEY[TR_KIND_COUNT] = {"", "todo", "dev", "review", "qa", "passed", "release", "delivered"};
static const uint8_t     KIND_ORDER[] = {TR_KIND_DELIVERED, TR_KIND_RELEASE, TR_KIND_PASSED, TR_KIND_QA,
                                         TR_KIND_REVIEW, TR_KIND_DEV, TR_KIND_TODO};

static trello_snap_t     s_snap;
static portMUX_TYPE      s_mux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t      s_task;
static volatile bool     s_force;  // refresh pressed: the board too, now
static char              s_perm[24], s_exp[16], s_user[40];
static char              s_watch[TRELLO_WATCH][12];  // watched cards' short links (NVS "watch", comma-separated)
static int               s_nwatch;  // what the token may do (asked Trello once per token)
static char              s_ids[TRELLO_MAX_LISTS][25];  // list ids, same order as s_snap.lists (fetch task only)

static void copy(char* d, size_t n, const char* s)  // like strlcpy
{
    size_t i = 0;
    for (; s[i] && i + 1 < n; i++) {
        d[i] = s[i];
    }
    d[i] = 0;
}

static bool configured(void) { return s_cfg.key[0] && s_cfg.tok[0] && s_cfg.board[0]; }

static bool s_loaded;
static void load(void)
{
    if (s_loaded) {
        return;
    }
    s_loaded = true;
    nvs_handle_t h;
    if (nvs_open("trello", NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    size_t n;
#define GET(k, f) (n = sizeof s_cfg.f, nvs_get_str(h, k, s_cfg.f, &n))
    GET("key", key), GET("tok", tok), GET("board", board);
#undef GET
    for (int k = 1; k < TR_KIND_COUNT; k++) {
        const char nk[] = {'w', (char)('0' + k), 0};
        n               = WORDS_N;
        nvs_get_str(h, nk, s_cfg.w[k], &n);
    }
    char wl[TRELLO_WATCH * 12 + 4] = "";
    n                              = sizeof wl;
    if (nvs_get_str(h, "watch", wl, &n) == ESP_OK) {
        for (char* t = strtok(wl, ","); t && s_nwatch < TRELLO_WATCH; t = strtok(NULL, ",")) {
            snprintf(s_watch[s_nwatch++], 12, "%.11s", t);
        }
    }
    nvs_close(h);
}

static void save(void)
{
    nvs_handle_t h;
    if (nvs_open("trello", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_str(h, "key", s_cfg.key), nvs_set_str(h, "tok", s_cfg.tok), nvs_set_str(h, "board", s_cfg.board);
    for (int k = 1; k < TR_KIND_COUNT; k++) {
        const char nk[] = {'w', (char)('0' + k), 0};
        nvs_set_str(h, nk, s_cfg.w[k]);
    }
    char wl[TRELLO_WATCH * 12 + 4] = "";
    for (int i = 0; i < s_nwatch; i++) {
        strcat(wl, i ? "," : ""), strcat(wl, s_watch[i]);
    }
    nvs_set_str(h, "watch", wl);
    nvs_commit(h);
    nvs_close(h);
}

void trello_snapshot(trello_snap_t* out)
{
    load();
    taskENTER_CRITICAL(&s_mux);
    *out = s_snap;
    taskEXIT_CRITICAL(&s_mux);
    if (!configured()) {
        out->state = TR_NOCFG;
    }
}

void trello_refresh(void)
{
    if (s_task) {
        xTaskNotifyGive(s_task);
    }
}

static void set_err(const char* e)
{
    taskENTER_CRITICAL(&s_mux);
    s_snap.state = TR_ERR;
    snprintf(s_snap.err, sizeof s_snap.err, "%s", e);
    taskEXIT_CRITICAL(&s_mux);
    ESP_LOGW(TAG, "%s", e);
}

/* does any comma-separated word of `words` occur in `name` (case-insensitive)? */
static bool matches(const char* name, const char* words)
{
    char w[24];
    while (*words) {
        int n = 0;
        while (*words == ' ' || *words == ',') {
            words++;
        }
        while (*words && *words != ',' && n < (int)sizeof w - 1) {
            w[n++] = (char)tolower((unsigned char)*words++);
        }
        while (n && w[n - 1] == ' ') {
            n--;
        }
        w[n] = 0;
        if (!n) {
            continue;
        }
        for (const char* p = name; *p; p++) {
            int i = 0;
            while (w[i] && p[i] && tolower((unsigned char)p[i]) == w[i]) {
                i++;
            }
            if (!w[i]) {
                return true;
            }
        }
    }
    return false;
}

/* a code point outside ASCII -> a look-alike ASCII sign, or 0 = drop it (emoji etc.: the fonts are ASCII only) */
static char ascii_of(unsigned cp)
{
    if (cp == 0x2013 || cp == 0x2014 || cp == 0x2010 || cp == 0x2011 || cp == 0x2212) {
        return '-';
    }
    if (cp == 0x2018 || cp == 0x2019 || cp == 0x2032) {
        return '\'';
    }
    if (cp == 0x201C || cp == 0x201D) {
        return '"';
    }
    if (cp == 0x2192 || cp == 0x27A1) {
        return '>';
    }
    if (cp == 0x2190) {
        return '<';
    }
    if (cp == 0xA0 || cp == 0x2009 || cp == 0x202F || cp == 0x3000) {
        return ' ';
    }
    if (cp == 0x2022 || cp == 0xB7) {
        return '-';
    }
    if (cp >= 0xC0 && cp <= 0x17F) {  // Latin letters with accents: the base letter is near enough
        static const char L[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
        if (cp < 0x100) {
            return L[cp - 0xC0];
        }
        return 0;
    }
    return 0;
}

/* a JSON string value at p (just after the opening quote) into out as ASCII: \uXXXX and UTF-8 are decoded,
 * mapped by ascii_of(), runs of spaces collapsed and the ends trimmed */
static const char* json_str(const char* p, char* out, int n)
{
    int o = 0;
    while (*p && *p != '"') {
        unsigned cp = (unsigned char)*p++;
        if (cp == '\\' && *p) {
            cp = (unsigned char)*p++;
            if (cp == 'u') {
                char hex[5] = {0};
                for (int i = 0; i < 4 && *p; i++) {
                    hex[i] = *p++;
                }
                cp = (unsigned)strtoul(hex, NULL, 16);  // surrogate halves map to nothing (dropped)
            } else if (cp == 'n' || cp == 't' || cp == 'r') {
                cp = ' ';
            }
        } else if (cp >= 0x80) {
            int more = cp >= 0xF0 ? 3 : cp >= 0xE0 ? 2 : cp >= 0xC0 ? 1 : 0;
            cp &= more == 3 ? 0x07 : more == 2 ? 0x0F : 0x1F;
            while (more-- && ((unsigned char)*p & 0xC0) == 0x80) {
                cp = cp << 6 | ((unsigned char)*p++ & 0x3F);
            }
        }
        const char c = cp < 0x80 ? (char)cp : ascii_of(cp);
        if (c < 32 || c >= 127 || (c == ' ' && (o == 0 || out[o - 1] == ' '))) {
            continue;
        }
        if (o < n - 1) {
            out[o++] = c;
        }
    }
    while (o && out[o - 1] == ' ') {
        o--;
    }
    out[o] = 0;
    return *p ? p + 1 : p;
}

/* GET url; small bodies into buf (len n), else each chunk goes to `chunk` */
typedef void (*chunk_fn)(const char* d, int len);
static int get(const char* path, char* buf, int n, chunk_fn chunk)
{
    static char url[600];
    if (snprintf(url, sizeof url, "https://api.trello.com/1/%s%skey=%s&token=%s", path, strchr(path, '?') ? "&" : "?",
                 s_cfg.key, s_cfg.tok) >= (int)sizeof url) {
        ESP_LOGE(TAG, "URL too long: %.60s", path);  // a cut token reads as "invalid app token"
        return -1;
    }
    esp_http_client_config_t cfg = {.url = url, .timeout_ms = 15000, .crt_bundle_attach = esp_crt_bundle_attach,
                                    .buffer_size = 2048, .buffer_size_tx = 1024};
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) {
        return -1;
    }
    int status = -1, got = 0;
    if (esp_http_client_open(c, 0) == ESP_OK) {
        esp_http_client_fetch_headers(c);
        status = esp_http_client_get_status_code(c);
        char* tmp = chunk ? malloc(1024) : NULL;
        int   r;
        while ((!chunk || tmp) && (r = esp_http_client_read(c, chunk ? tmp : buf + got, chunk ? 1024 : n - 1 - got)) > 0) {
            if (chunk) {
                chunk(tmp, r);
            } else {
                got += r;
                if (got >= n - 1) {
                    break;
                }
            }
        }
        free(tmp);
        if (buf) {
            buf[got] = 0;
        }
    }
    esp_http_client_cleanup(c);
    return status;
}

/* "2026-12-10..." -> days since 1970 (-1 if not a date) */
static long day_of(const char* p)
{
    if (p[4] != '-' || p[7] != '-') {
        return -1;
    }
    return cal_day_number(atoi(p), atoi(p + 5), atoi(p + 8));
}

/* card stream: count `"idList":"<24 hex>"` per list and pair it with the card's `"dateLastActivity":"<date>"` (either
 * order) for the QA ages; matches may straddle two chunks */
static int     s_cnt[TRELLO_MAX_LISTS + 1], s_cards;
static uint8_t s_kind[TRELLO_MAX_LISTS + 1];
static long    s_today;  // days since 1970 (UTC), -1 = clock not set
static int     s_oldest, s_stale, s_pend_list, s_pend_day;
static char    s_carry[64];
static char*   s_cbuf;  // 1024 + 64, only during a fetch
static int     s_carry_n;
static void card_age(int k, long day)
{
    if (s_kind[k] == TR_KIND_QA && s_today >= 0 && day >= 0) {
        const int age = (int)(s_today - day);
        s_oldest      = age > s_oldest ? age : s_oldest;
        s_stale += age >= 3;
    }
}
static void card_chunk(const char* d, int len)
{
    static const char PL_[] = "\"idList\":\"", PD_[] = "\"dateLastActivity\":\"";
    enum { PL = sizeof PL_ - 1, PD = sizeof PD_ - 1, M = PL + 25 };  // M >= PD + 10 too
    char* b = s_cbuf;
    memcpy(b, s_carry, s_carry_n);
    memcpy(b + s_carry_n, d, len);
    const int n = s_carry_n + len;
    int       i = 0;
    while (i + M <= n) {
        if (!memcmp(b + i, PL_, PL)) {
            int k = 0;
            while (k < s_snap.nlists && memcmp(s_ids[k], b + i + PL, 24)) {
                k++;
            }
            s_cnt[k]++;  // k == nlists: a list we do not know (closed or past TRELLO_MAX_LISTS)
            s_cards++;
            if (s_pend_day >= 0) {
                card_age(k, s_pend_day), s_pend_day = -1;
            } else {
                s_pend_list = k;
            }
            i += PL + 24;
        } else if (!memcmp(b + i, PD_, PD)) {
            const long day = day_of(b + i + PD);
            if (s_pend_list >= 0) {
                card_age(s_pend_list, day), s_pend_list = -1;
            } else {
                s_pend_day = day < 0 ? -2 : (int)day;  // -2: had a date field but no date
            }
            i += PD + 10;
        } else {
            i++;
        }
    }
    s_carry_n = n - i;
    memcpy(s_carry, b + i, s_carry_n);
}

/* GET lists/<id>/cards: names + ages of the cards in a QA list into t->qa_cards (oldest first) */
static void qa_queue(trello_snap_t* t, const char* id, char* body, int n)
{
    char path[96];
    snprintf(path, sizeof path, "lists/%.24s/cards?fields=name,dateLastActivity", id);
    if (get(path, body, n, NULL) != 200) {
        return;
    }
    char* p = strstr(body, "{\"id\":\"");
    while (p) {
        char* next = strstr(p + 1, "{\"id\":\"");
        char  keep = 0;
        if (next) {
            keep  = *next;
            *next = 0;
        }
        const char* nm = strstr(p, "\"name\":\"");
        const char* dt = strstr(p, "\"dateLastActivity\":\"");
        char        name[56] = "?";
        if (nm) {
            json_str(nm + 8, name, sizeof name);
        }
        const long day = dt ? day_of(dt + 20) : -1;
        const int  age = s_today >= 0 && day >= 0 ? (int)(s_today - day) : -1;
        if (next) {
            *next = keep;
        }
        /* insert sorted by age, oldest first; keep TRELLO_QA_CARDS */
        int at = t->nqa;
        while (at > 0 && t->qa_cards[at - 1].age_d < age) {
            at--;
        }
        if (at < TRELLO_QA_CARDS) {
            const int last = t->nqa < TRELLO_QA_CARDS ? t->nqa : TRELLO_QA_CARDS - 1;
            memmove(&t->qa_cards[at + 1], &t->qa_cards[at], (last - at) * sizeof t->qa_cards[0]);
            copy(t->qa_cards[at].name, sizeof t->qa_cards[0].name, name);
            t->qa_cards[at].age_d = (int16_t)age;
            if (t->nqa < TRELLO_QA_CARDS) {
                t->nqa++;
            }
        }
        p = next;
    }
}

#define BODY_N 6144
static void fetch_in(char* body);
static void fetch(void)
{
    char* body = malloc(BODY_N);
    s_cbuf     = malloc(1024 + 64);
    if (body && s_cbuf) {
        fetch_in(body);
    } else {
        set_err("Out of memory");
    }
    free(body);
    free(s_cbuf);
    s_cbuf = NULL;
}

static void fetch_in(char* body)
{
    char path[96];
    snprintf(path, sizeof path, "boards/%s?fields=name&lists=open&list_fields=name", s_cfg.board);
    int st = get(path, body, BODY_N, NULL);
    if (st != 200) {
        set_err(st == 401 ? "Key or token rejected" : st == 400 || st == 404 ? "Board not found" : st < 0 ? "No connection to Trello" : "Trello error");
        if (st > 0) {
            ESP_LOGW(TAG, "HTTP %d: %.80s", st, body);
        }
        return;
    }
    /* {"id":"..","name":"Board","lists":[{"id":"..","name":".."},..]} */
    trello_snap_t t = {0};
    const char*   l = strstr(body, "\"lists\":[");
    const char*   p = strstr(body, "\"name\":\"");
    if (p && (!l || p < l)) {
        json_str(p + 8, t.board, sizeof t.board);
    }
    for (p = l; p && t.nlists < TRELLO_MAX_LISTS;) {
        const char* id = strstr(p, "\"id\":\"");
        if (!id) {
            break;
        }
        memcpy(s_ids[t.nlists], id + 6, 24);
        s_ids[t.nlists][24] = 0;
        const char* nm      = strstr(id, "\"name\":\"");
        if (!nm) {
            break;
        }
        p = json_str(nm + 8, t.lists[t.nlists].name, sizeof t.lists[0].name);
        t.lists[t.nlists].kind = TR_KIND_OTHER;
        for (size_t o = 0; o < sizeof KIND_ORDER; o++) {
            if (matches(t.lists[t.nlists].name, s_cfg.w[KIND_ORDER[o]])) {
                t.lists[t.nlists].kind = KIND_ORDER[o];
                break;
            }
        }
        s_kind[t.nlists] = t.lists[t.nlists].kind;
        t.nlists++;
    }
    taskENTER_CRITICAL(&s_mux);
    s_snap.nlists = t.nlists;  // card_chunk looks the ids up against this count
    taskEXIT_CRITICAL(&s_mux);
    s_kind[t.nlists] = TR_KIND_OTHER;
    memset(s_cnt, 0, sizeof s_cnt);
    s_cards = s_carry_n = s_oldest = s_stale = 0;
    s_pend_list = s_pend_day = -1;
    time_t utc;
    s_today = cal_time_now(&utc) ? (long)(utc / 86400) : -1;
    snprintf(path, sizeof path, "boards/%s/cards/open?fields=idList,dateLastActivity", s_cfg.board);
    st = get(path, NULL, 0, card_chunk);
    if (st != 200) {
        set_err(st == 401 ? "Key or token rejected" : st < 0 ? "No connection to Trello" : "Trello error (cards)");
        return;
    }
    /* this / last month's "Delivered <Month> <year>" list */
    static const char* const MON[] = {"january", "february", "march", "april", "may", "june", "july", "august",
                                      "september", "october", "november", "december"};
    int y = 0, m = 0, dd;
    if (s_today >= 0) {
        cal_from_day_number(s_today, &y, &m, &dd);
    }
    char this_m[24], last_m[24];
    snprintf(this_m, sizeof this_m, "%s", m ? MON[m - 1] : "-");
    snprintf(last_m, sizeof last_m, "%s", m ? MON[(m + 10) % 12] : "-");
    char ty[8], ly[8];
    snprintf(ty, sizeof ty, "%d", y);
    snprintf(ly, sizeof ly, "%d", m == 1 ? y - 1 : y);
    t.ship_this = t.ship_last = -1;
    for (int i = 0; i < t.nlists; i++) {
        t.lists[i].n = s_cnt[i];
        t.kind_n[t.lists[i].kind] += s_cnt[i];
        if (t.lists[i].kind == TR_KIND_DELIVERED && m) {
            if (matches(t.lists[i].name, this_m) && matches(t.lists[i].name, ty)) {
                t.ship_this = (t.ship_this < 0 ? 0 : t.ship_this) + s_cnt[i];
            } else if (matches(t.lists[i].name, last_m) && matches(t.lists[i].name, ly)) {
                t.ship_last = (t.ship_last < 0 ? 0 : t.ship_last) + s_cnt[i];
            }
        }
    }
    t.kind_n[TR_KIND_OTHER] += s_cnt[t.nlists];
    for (int k = 0; k < TR_KIND_COUNT; k++) {
        t.total += k == TR_KIND_DELIVERED ? 0 : t.kind_n[k];
    }
    t.qa          = t.kind_n[TR_KIND_QA];
    t.dev         = t.kind_n[TR_KIND_DEV];
    t.qa_oldest_d = s_oldest;
    t.qa_stale    = s_stale;
    for (int i = 0; i < t.nlists; i++) {
        if (t.lists[i].kind == TR_KIND_QA) {
            qa_queue(&t, s_ids[i], body, BODY_N);
        }
    }
    t.state      = TR_OK;
    t.have       = true;
    t.updated_ms = esp_timer_get_time() / 1000;
    taskENTER_CRITICAL(&s_mux);
    t.nw        = s_snap.nw;  // the watched cards are fetched on their own (watch_fetch)
    t.moved_seq = s_snap.moved_seq;
    t.moved_idx = s_snap.moved_idx;
    memcpy(t.w, s_snap.w, sizeof t.w);
    s_snap = t;
    taskEXIT_CRITICAL(&s_mux);
    if (!s_perm[0]) {  /* the token itself: read-only? expires? whose? (GET /1/tokens/<token>, /1/members/me) */
        char tp[140];
        snprintf(tp, sizeof tp, "tokens/%s?fields=dateExpires,permissions", s_cfg.tok);
        if (get(tp, body, BODY_N, NULL) == 200) {
            copy(s_perm, sizeof s_perm, strstr(body, "\"write\":true") ? "read + WRITE" : "read only");
            const char* e = strstr(body, "\"dateExpires\":");
            if (e && e[14] == '"') {
                snprintf(s_exp, sizeof s_exp, "%.10s", e + 15);
            } else {
                copy(s_exp, sizeof s_exp, "never");
            }
            ESP_LOGI(TAG, "token: %s, expires %s", s_perm, s_exp);
        }
        if (get("members/me?fields=username", body, BODY_N, NULL) == 200) {
            const char* u = strstr(body, "\"username\":\"");
            if (u) {
                json_str(u + 12, s_user, sizeof s_user);
            }
        }
    }
    ESP_LOGI(TAG, "%s: %d cards in %d lists, total %d, QA %d, dev %d", t.board, s_cards, t.nlists, t.total, t.qa, t.dev);
}

/* "2026-12-14T09:41:07.123Z" -> UTC seconds (0 if not a date) */
static int64_t utc_of(const char* p)
{
    const long d = day_of(p);
    if (d < 0 || p[10] != 'T') {
        return 0;
    }
    return (int64_t)d * 86400 + atoi(p + 11) * 3600 + atoi(p + 14) * 60 + atoi(p + 17);
}

/* first "key":"value" after p (and before end, if given) as ASCII into out; false if none */
static bool str_after(const char* p, const char* end, const char* key, char* out, int n)
{
    char k[32];
    snprintf(k, sizeof k, "\"%s\":\"", key);
    const char* q = p ? strstr(p, k) : NULL;
    if (!q || (end && q >= end)) {
        out[0] = 0;
        return false;
    }
    json_str(q + strlen(k), out, n);
    return true;
}

/* one watched card: name, list, due, age, the last two moves / comments, in one request */
static void watch_one(int i, char* body, int n, bool* moved)
{
    char path[300];
    snprintf(path, sizeof path,
             "cards/%s?fields=name,dateLastActivity,due,dueComplete,closed&list=true&list_fields=name"
             "&actions=commentCard,updateCard:idList,createCard&actions_limit=2&action_fields=type,date,data"
             "&action_memberCreator_fields=fullName",
             s_watch[i]);
    const int st = get(path, body, n, NULL);
    typeof(s_snap.w[0]) w = {0};
    copy(w.id, sizeof w.id, s_watch[i]);
    w.age_d = -1;
    if (st != 200) {
        ESP_LOGW(TAG, "card %s: HTTP %d %.100s", s_watch[i], st, st > 0 ? body : "");
        copy(w.err, sizeof w.err, st == 404 || st == 400 ? "Card not found" : st == 401 ? "No access to this card" : st < 0 ? "No connection" : "Trello error");
    } else {
        const char* acts = strstr(body, "\"actions\":[");
        const char* lst  = strstr(body, "\"list\":{");
        str_after(body, NULL, "name", w.name, sizeof w.name);
        if (lst) {
            str_after(lst, NULL, "name", w.list, sizeof w.list);
        }
        w.kind = TR_KIND_OTHER;
        for (size_t o = 0; o < sizeof KIND_ORDER; o++) {
            if (matches(w.list, s_cfg.w[KIND_ORDER[o]])) {
                w.kind = KIND_ORDER[o];
                break;
            }
        }
        char d[32];
        if (str_after(body, acts, "due", d, sizeof d)) {
            copy(w.due, sizeof w.due, d);
        }
        w.due_done = strstr(body, "\"dueComplete\":true") != NULL;
        w.closed   = strstr(body, "\"closed\":true") != NULL && (!acts || strstr(body, "\"closed\":true") < acts);
        if (str_after(body, acts, "dateLastActivity", d, sizeof d) && s_today >= 0) {
            w.age_d = (int16_t)(s_today - day_of(d));
        }
        /* actions: the objects of the "actions" array, found by brace depth (field order is not fixed) */
        const char* obj[3] = {0};
        const char* obj_end[3] = {0};
        int         nobj = 0;
        if (acts) {
            int  depth = 0;
            bool str = false;
            for (const char* q = acts + 10; *q && nobj < 2; q++) {
                if (str) {
                    if (*q == '\\' && q[1]) {
                        q++;
                    } else if (*q == '"') {
                        str = false;
                    }
                } else if (*q == '"') {
                    str = true;
                } else if (*q == '{') {
                    if (depth++ == 0) {
                        obj[nobj] = q;
                    }
                } else if (*q == '}') {
                    if (--depth == 0) {
                        obj_end[nobj++] = q;
                    }
                } else if (*q == ']' && depth == 0) {
                    break;
                }
            }
        }
        for (int k = 0; k < nobj; k++) {
            const char* a    = obj[k];
            const char* next = obj_end[k];
            char        type[24], who[40], what[80], dt[32];
            str_after(a, next, "type", type, sizeof type);
            str_after(a, next, "date", dt, sizeof dt);
            if (!str_after(a, next, "fullName", who, sizeof who)) {
                copy(who, sizeof who, "Someone");
            }
            char* sp = strchr(who, ' ');
            if (sp) {
                sp[2] = 0;  // "Anna B"
                if (!sp[1]) {
                    *sp = 0;
                }
            }
            if (!strcmp(type, "commentCard")) {
                str_after(a, next, "text", what, sizeof what);
                snprintf(w.act[k], sizeof w.act[k], "%.39s: \"%.50s\"", who, what);
            } else if (!strcmp(type, "createCard")) {
                snprintf(w.act[k], sizeof w.act[k], "%s created it", who);
            } else {
                const char* la = strstr(a, "\"listAfter\":{");
                if (la && (!next || la < next)) {
                    str_after(la, next, "name", what, sizeof what);
                } else {
                    copy(what, sizeof what, "another list");
                }
                snprintf(w.act[k], sizeof w.act[k], "%.39s moved it to %.40s", who, what);
            }
            w.act_t[k] = utc_of(dt);
        }
    }
    taskENTER_CRITICAL(&s_mux);
    if (i < TRELLO_WATCH) {
        const bool was = !strcmp(s_snap.w[i].id, w.id) && s_snap.w[i].list[0];
        if (was && w.list[0] && strcmp(s_snap.w[i].list, w.list)) {
            s_snap.moved_seq++;
            s_snap.moved_idx = i;
            *moved           = true;
        }
        if (!w.err[0] || !was) {
            s_snap.w[i] = w;
        } else {
            copy(s_snap.w[i].err, sizeof w.err, w.err);  // keep the last good data, show the error
        }
    }
    taskEXIT_CRITICAL(&s_mux);
}

static void watch_fetch(void)
{
    if (!s_nwatch) {
        return;
    }
    char* body = malloc(BODY_N);
    if (!body) {
        return;
    }
    time_t utc;
    s_today    = cal_time_now(&utc) ? (long)(utc / 86400) : -1;
    bool moved = false;
    for (int i = 0; i < s_nwatch; i++) {
        watch_one(i, body, BODY_N, &moved);
    }
    free(body);
    taskENTER_CRITICAL(&s_mux);
    s_snap.nw = s_nwatch;
    taskEXIT_CRITICAL(&s_mux);
    if (moved && g_set.trello_snd) {
        beeper_play(BEEP_DONE, g_set.trello_vol);
    }
}

static void task(void* arg)
{
    int64_t next_board = 0;
    while (1) {
        if (configured()) {
            if (!wifi_ip()) {
                taskENTER_CRITICAL(&s_mux);
                if (s_snap.state != TR_OK) {
                    s_snap.state = TR_WAIT;
                }
                taskEXIT_CRITICAL(&s_mux);
                ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(3000));
                continue;
            }
            const int64_t now = esp_timer_get_time() / 1000;
            if (now >= next_board || s_force) {
                s_force = false;
                fetch();
                next_board = now + (s_snap.state == TR_ERR ? 60000 : EVERY_MS);
            }
            watch_fetch();
        }
        /* every minute (the watched cards); the board every 5 */
        if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(60000))) {
            s_force = true;
        }
    }
}

void trello_start(void)
{
    load();
    s_snap.state = TR_WAIT;
    if (!s_task) {
        xTaskCreate(task, "trello", 8192, NULL, 3, &s_task);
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
        o[k++] = *s;
    }
    o[k] = 0;
}

static esp_err_t trello_get(httpd_req_t* req)
{
    trello_snap_t* tp = malloc(sizeof *tp);
    char*          m  = malloc(6000);
    if (!tp || !m) {
        free(tp), free(m);
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
    }
    trello_snapshot(tp);
    char        b[120];
    esc_json(b, sizeof b, tp->board);
    int o = snprintf(m, (size_t)6000, "{\"words\":{");
    for (int k = 1; k < TR_KIND_COUNT; k++) {
        o += snprintf(m + o, (size_t)6000 - o, "%s\"%s\":\"%s\"", k > 1 ? "," : "", KIND_KEY[k], s_cfg.w[k]);  // words are clean()ed
    }
    o += snprintf(m + o, (size_t)6000 - o, "},\"kind_n\":[");
    for (int k = 0; k < TR_KIND_COUNT; k++) {
        o += snprintf(m + o, (size_t)6000 - o, "%s%d", k ? "," : "", tp->kind_n[k]);
    }
    o += snprintf(m + o, (size_t)6000 - o, "],\"ship_this\":%d,\"ship_last\":%d,\"qa_oldest_d\":%d,\"qa_stale\":%d,\"queue\":[",
                  tp->ship_this, tp->ship_last, tp->qa_oldest_d, tp->qa_stale);
    for (int i = 0; i < tp->nqa; i++) {
        esc_json(b, sizeof b, tp->qa_cards[i].name);
        o += snprintf(m + o, (size_t)6000 - o, "%s{\"name\":\"%s\",\"age_d\":%d}", i ? "," : "", b, tp->qa_cards[i].age_d);
    }
    o += snprintf(m + o, (size_t)6000 - o, "],\"watch\":[");
    time_t utc;
    const int64_t now_utc = cal_time_now(&utc) ? (int64_t)utc : 0;
    for (int i = 0; i < s_nwatch; i++) {  // ids always; the rest once fetched in the Trello mode
        copy(tp->w[i].id, sizeof tp->w[i].id, s_watch[i]);
        char nm[150], ls[60], a0[200], a1[200];
        esc_json(nm, sizeof nm, tp->w[i].name), esc_json(ls, sizeof ls, tp->w[i].list);
        esc_json(a0, sizeof a0, tp->w[i].act[0]), esc_json(a1, sizeof a1, tp->w[i].act[1]);
        o += snprintf(m + o, (size_t)6000 - o,
                      "%s{\"id\":\"%s\",\"name\":\"%s\",\"list\":\"%s\",\"kind\":%d,\"age_d\":%d,\"due\":\"%s\",\"done\":%d,"
                      "\"closed\":%d,\"err\":\"%s\",\"act\":[\"%s\",\"%s\"],\"ago_s\":[%lld,%lld]}",
                      i ? "," : "", tp->w[i].id, nm, ls, tp->w[i].kind, tp->w[i].age_d, tp->w[i].due, tp->w[i].due_done,
                      tp->w[i].closed, tp->w[i].err, a0, a1,
                      tp->w[i].act_t[0] && now_utc ? (long long)(now_utc - tp->w[i].act_t[0]) : -1LL,
                      tp->w[i].act_t[1] && now_utc ? (long long)(now_utc - tp->w[i].act_t[1]) : -1LL);
    }
    esc_json(b, sizeof b, tp->board);
    o += snprintf(m + o, (size_t)6000 - o,
                     "],\"key\":%d,\"token\":%d,\"board\":\"%s\",\"running\":%d,"
                     "\"state\":%d,\"err\":\"%s\",\"name\":\"%s\",\"have\":%d,\"total\":%d,\"qa_n\":%d,\"dev_n\":%d,\"ago_s\":%lld,\"perm\":\"%s\",\"expires\":\"%s\",\"user\":\"%s\",\"lists\":[",
                     s_cfg.key[0] != 0, s_cfg.tok[0] != 0, s_cfg.board, s_task != NULL, tp->state, tp->err, b, tp->have,
                     tp->total, tp->qa, tp->dev, tp->have ? (long long)(esp_timer_get_time() / 1000 - tp->updated_ms) / 1000 : -1LL, s_perm, s_exp, s_user);
    for (int i = 0; i < tp->nlists && o < (int)(size_t)6000 - 80; i++) {
        esc_json(b, sizeof b, tp->lists[i].name);
        o += snprintf(m + o, (size_t)6000 - o, "%s{\"name\":\"%s\",\"n\":%d,\"kind\":%d}", i ? "," : "", b, tp->lists[i].n, tp->lists[i].kind);
    }
    snprintf(m + o, (size_t)6000 - o, "]}");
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

/* keep letters, digits and a few safe signs (the values go into a URL or a JSON string) */
static void clean(char* s, const char* extra)
{
    char* o = s;
    for (; *s; s++) {
        if (isalnum((unsigned char)*s) || strchr(extra, *s)) {
            *o++ = *s;
        }
    }
    *o = 0;
}

/* POST /api/trello: key, token, board (short link, id or the board's URL), words per kind (KIND_KEY); refresh=1; forget=1 */
static esp_err_t trello_post(httpd_req_t* req)
{
    char body[1024];
    const int   n = req->content_len < (int)sizeof body - 1 ? req->content_len : (int)sizeof body - 1;
    for (int got = 0; got < n;) {
        const int r = httpd_req_recv(req, body + got, n - got);
        if (r <= 0) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "no body");
        }
        got += r;
        body[got] = 0;
    }
    char v[200];
    bool changed = false;
    if (httpd_query_key_value(body, "forget", v, sizeof v) == ESP_OK && atoi(v)) {
        s_cfg.key[0] = s_cfg.tok[0] = 0;
        changed      = true;
    }
    if (httpd_query_key_value(body, "key", v, sizeof v) == ESP_OK) {
        url_dec(v), clean(v, "");
        if (v[0]) {  // empty = keep
            copy(s_cfg.key, sizeof s_cfg.key, v), changed = true;
        }
    }
    if (httpd_query_key_value(body, "token", v, sizeof v) == ESP_OK) {
        url_dec(v), clean(v, "");
        if (v[0]) {
            copy(s_cfg.tok, sizeof s_cfg.tok, v), changed = true;
        }
    }
    if (httpd_query_key_value(body, "board", v, sizeof v) == ESP_OK) {
        url_dec(v);
        const char* b = strstr(v, "/b/");  // https://trello.com/b/AbCd1234/name -> AbCd1234
        char        s[32];
        copy(s, sizeof s, b ? b + 3 : v);
        char* slash = strchr(s, '/');
        if (slash) {
            *slash = 0;
        }
        clean(s, "");
        copy(s_cfg.board, sizeof s_cfg.board, s), changed = true;
    }
    for (int k = 1; k < TR_KIND_COUNT; k++) {  // words: todo=..&dev=..&review=..&qa=..&passed=..&release=..&delivered=..
        if (httpd_query_key_value(body, KIND_KEY[k], v, sizeof v) == ESP_OK) {
            url_dec(v), clean(v, ", -_");
            copy(s_cfg.w[k], WORDS_N, v), changed = true;
        }
    }
    if (httpd_query_key_value(body, "watch_add", v, sizeof v) == ESP_OK && s_nwatch < TRELLO_WATCH) {
        url_dec(v);
        const char* c = strstr(v, "/c/");  // https://trello.com/c/PjTcOPhx/4424-... -> PjTcOPhx
        char        id[12];
        copy(id, sizeof id, c ? c + 3 : v);
        char* sl = strpbrk(id, "/?#");
        if (sl) {
            *sl = 0;
        }
        clean(id, "");
        bool dup = false;
        for (int i = 0; i < s_nwatch; i++) {
            dup |= !strcmp(s_watch[i], id);
        }
        if (id[0] && !dup) {
            copy(s_watch[s_nwatch++], 12, id);
            save();
            s_force = true;
            trello_refresh();
        }
    }
    if (httpd_query_key_value(body, "watch_del", v, sizeof v) == ESP_OK) {
        const int i = atoi(v);
        if (i >= 0 && i < s_nwatch) {
            memmove(s_watch[i], s_watch[i + 1], (s_nwatch - i - 1) * 12);
            s_nwatch--;
            taskENTER_CRITICAL(&s_mux);
            memmove(&s_snap.w[i], &s_snap.w[i + 1], (TRELLO_WATCH - i - 1) * sizeof s_snap.w[0]);
            memset(&s_snap.w[TRELLO_WATCH - 1], 0, sizeof s_snap.w[0]);
            s_snap.nw = s_nwatch;
            taskEXIT_CRITICAL(&s_mux);
            save();
        }
    }
    if (changed) {
        s_perm[0] = s_exp[0] = s_user[0] = 0;  // ask Trello again about the (new) token
        save();
    }
    if (changed || (httpd_query_key_value(body, "refresh", v, sizeof v) == ESP_OK)) {
        trello_refresh();
    }
    return trello_get(req);
}

void trello_register_http(void* srv)
{
    load();
    const httpd_uri_t g = {.uri = "/api/trello", .method = HTTP_GET, .handler = trello_get};
    const httpd_uri_t p = {.uri = "/api/trello", .method = HTTP_POST, .handler = trello_post};
    auth_register((httpd_handle_t)srv, &g, false);
    auth_register((httpd_handle_t)srv, &p, false);
}
