/*
 * LAN music player (see netplay.h).
 *
 *   reader task:  HTTP GET http://<music_srv>/stream/<id>?t=<s>&k=64  ->  stream buffer (MP3 bytes, 16 KB ~ 2 s at 64 kbps)
 *   player task:  stream buffer -> Helix MP3 decoder -> volume -> audio_out (I2S / DAC), like the Christmas song
 *
 * The server re-encodes every track to MP3 mono 32 kHz 64 kbps (2 s buffered: measured, 32 KB left only ~16 KB heap), so the board never sees big frames or odd formats.
 * Buffers (stream buffer, decoder, PCM) are allocated when playing starts and freed when it stops: no PSRAM, and
 * the other modes need their memory. Pause = stop decoding (the reader then blocks, TCP stalls the server; no data lost).
 * Every command bumps s_gen; the player task notices, drops the current track and carries out the new request.
 */
#include "netplay.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio_out.h"
#include "beeper.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "lights.h"
#include "modes.h"
#include "mp3dec.h"
#include "settings.h"
#include "song.h"

static const char* TAG = "netplay";

#define SB_BIG     (16 * 1024)  // compressed bytes buffered (64 kbps = 8 KB/s): 2 s, plenty on a LAN
#define SB_MIN     (8 * 1024)   // 1 s: less is not worth playing
#define HEAP_KEEP  (44 * 1024)  // left free: the HTTP stream itself takes ~20 KB (TCP window, client), Wi-Fi needs the rest; Christmas mode has ~58 KB here
#define INBUF      4096         // decoder input window (an MP3 frame is at most 1441 bytes)
#define FRAME_MAX  1500
#define PCM_N      (MAX_NSAMP * MAX_NCHAN * MAX_NGRAN)

typedef enum { ST_IDLE, ST_CONNECTING, ST_BUFFERING, ST_PLAYING, ST_PAUSED } np_state_t;
static const char* ST_NAME[] = {"idle", "connecting", "buffering", "playing", "paused"};

typedef enum { OP_STOP, OP_PLAY, OP_NEXT } np_op_t;
typedef struct {
    np_op_t op;
    char    id[16];
    char    title[160];  // UTF-8, only for the page (the screen font is ASCII)
    int     dur;         // seconds, from the server's list
    int     t;           // start second
} np_req_t;

static SemaphoreHandle_t s_mx;
static TaskHandle_t      s_task;
static np_req_t          s_req;       // the latest command (under s_mx)
static volatile uint32_t s_gen;       // bumped with every command (under s_mx)
static np_req_t          s_cur;       // what plays now (under s_mx)
static volatile np_state_t s_state;
static volatile bool     s_paused;
static volatile int64_t  s_pos_ms;
static volatile int      s_underruns;
static char              s_err[64];   // last error, shown on the page (under s_mx)

static StreamBufferHandle_t s_sb;
static int                  s_sb_size;
static HMP3Decoder          s_dec;
static uint8_t*             s_in;
static int16_t*             s_pcm;

/* reader <-> player for the current connection */
static volatile bool s_rd_run;   // reader task alive
static volatile bool s_rd_stop;  // player asks the reader to quit
static volatile bool s_rd_eof;   // reader got to the end (or failed)

bool netplay_busy(void) { return s_state != ST_IDLE; }

static void set_err(const char* e)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
    snprintf(s_err, sizeof s_err, "%s", e);
    xSemaphoreGive(s_mx);
    if (*e) {
        ESP_LOGW(TAG, "%s", e);
    }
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

/* cut a UTF-8 string to fit n bytes (with the 0) without splitting a character */
static void utf8_fit(char* s, size_t n)
{
    size_t len = strlen(s);
    if (len < n) {
        return;
    }
    len = n - 1;
    while (len > 0 && ((unsigned char)s[len] & 0xC0) == 0x80) {
        len--;
    }
    s[len] = 0;
}

/* id = hex only (it goes into a URL) */
static bool id_ok(const char* id)
{
    return *id && strspn(id, "0123456789abcdef") == strlen(id);
}

/* ------------------------------------------------------------------ reader -------------------------------- */

static void reader_task(void* arg)
{
    char* url = arg;
    esp_http_client_config_t cfg = {.url = url, .timeout_ms = 4000, .buffer_size = 2048};
    esp_http_client_handle_t c   = esp_http_client_init(&cfg);
    char*                    buf = malloc(1024);
    bool                     ok  = false;
    if (c && buf && esp_http_client_open(c, 0) == ESP_OK) {
        esp_http_client_fetch_headers(c);
        const int st = esp_http_client_get_status_code(c);
        if (st != 200) {
            char e[48];
            snprintf(e, sizeof e, "music server answered HTTP %d", st);
            set_err(e);
        } else {
            ok = true;
            while (!s_rd_stop) {
                const int r = esp_http_client_read(c, buf, 1024);
                if (r <= 0) {
                    if (r < 0 || !esp_http_client_is_complete_data_received(c)) {
                        if (r < 0 && !s_rd_stop) {
                            set_err("connection to the music server lost");
                        }
                    }
                    break;  // end of the track (the server closes the connection)
                }
                for (int off = 0; off < r && !s_rd_stop;) {
                    off += (int)xStreamBufferSend(s_sb, buf + off, r - off, pdMS_TO_TICKS(100));
                }
            }
        }
    } else if (!s_rd_stop) {
        set_err("cannot reach the music server");
    }
    (void)ok;
    if (c) {
        esp_http_client_cleanup(c);
    }
    free(buf);
    free(url);
    s_rd_eof = true;
    s_rd_run = false;
    vTaskDelete(NULL);
}

static void reader_stop(void)
{
    s_rd_stop = true;
    for (int i = 0; i < 300 && s_rd_run; i++) {  // up to 6 s (an HTTP read can block for the 4 s timeout)
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (s_sb) {
        xStreamBufferReset(s_sb);
    }
}

/* ------------------------------------------------------------------ player -------------------------------- */

static bool buffers_get(void)
{
    if (!s_dec) {
        s_dec = MP3InitDecoder();
    }
    if (!s_in) {
        s_in = malloc(INBUF);
    }
    if (!s_pcm) {
        s_pcm = malloc(PCM_N * sizeof(int16_t));
    }
    if (!s_sb && s_dec && s_in && s_pcm) {  // as big as memory allows, keeping HEAP_KEEP for the rest
        int sz         = (int)esp_get_free_heap_size() - HEAP_KEEP;
        const int blk  = (int)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) - 1024;
        sz             = sz > blk ? blk : sz;
        sz             = sz > SB_BIG ? SB_BIG : sz;
        if (sz >= SB_MIN) {
            s_sb_size = sz & ~1023;
            s_sb      = xStreamBufferCreate(s_sb_size, 1);
        }
    }
    return s_sb && s_dec && s_in && s_pcm;
}

static void buffers_free(void)
{
    if (s_sb) {
        vStreamBufferDelete(s_sb);
        s_sb = NULL;
    }
    if (s_dec) {
        MP3FreeDecoder(s_dec);
        s_dec = NULL;
    }
    free(s_in);
    s_in = NULL;
    free(s_pcm);
    s_pcm = NULL;
}

static bool newer(uint32_t gen) { return s_gen != gen; }

/* Play s_cur from s_cur.t. Returns true when the track reached its end, false when stopped, replaced or failed. */
static bool play_one(uint32_t gen)
{
    char url[128];
    xSemaphoreTake(s_mx, portMAX_DELAY);
    snprintf(url, sizeof url, "http://%s/stream/%s?t=%d&k=64", g_set.music_srv, s_cur.id, s_cur.t);
    const int start_s = s_cur.t;
    xSemaphoreGive(s_mx);

    s_state  = ST_CONNECTING;
    s_pos_ms = (int64_t)start_s * 1000;
    /* the Christmas song sees netplay_busy(), goes quiet and frees its decoder: wait for that before allocating */
    for (int i = 0; i < 100 && !song_quiet(); i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (!buffers_get()) {
        ESP_LOGW(TAG, "no memory: dec %d in %d pcm %d sb %d, free %u, largest block %u", s_dec != NULL, s_in != NULL,
                 s_pcm != NULL, s_sb != NULL, (unsigned)esp_get_free_heap_size(),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
        buffers_free();
        set_err("not enough memory to play");
        return false;
    }
    set_err("");
    xStreamBufferReset(s_sb);
    s_rd_stop = false;
    s_rd_eof  = false;
    s_rd_run  = true;
    char* u   = strdup(url);
    if (!u || xTaskCreatePinnedToCore(reader_task, "np_rd", 4096, u, 5, NULL, 0) != pdPASS) {
        free(u);
        s_rd_run = false;
        set_err("cannot start the reader");
        return false;
    }
    ESP_LOGI(TAG, "play %s (free heap %u)", url, (unsigned)esp_get_free_heap_size());

    uint8_t* p       = s_in;
    int      left    = 0;
    int      rate    = 0;
    int64_t  samples = 0;
    bool     amp     = false;
    bool     ended   = false;
    s_state          = ST_BUFFERING;
    const int thresh = s_sb_size / 2;

    while (!newer(gen)) {
        const size_t avail = xStreamBufferBytesAvailable(s_sb);
        const bool   eof   = s_rd_eof && avail == 0;

        if (s_paused) {
            if (amp) {
                memset(s_pcm, 0, MAX_NSAMP * sizeof(int16_t));
                audio_out_write(s_pcm, MAX_NSAMP);
                audio_out_amp(false);
                amp = false;
            }
            s_state = ST_PAUSED;
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        if (s_state == ST_PAUSED) {
            s_state = ST_PLAYING;
        }
        if (s_state == ST_BUFFERING) {  // wait until half the buffer is full (or the track is shorter)
            if (avail < (size_t)thresh && !s_rd_eof) {
                vTaskDelay(pdMS_TO_TICKS(50));
                continue;
            }
            s_state = ST_PLAYING;
        }
        /* refill the decoder window */
        if (left < FRAME_MAX && avail > 0) {
            memmove(s_in, p, left);
            p = s_in;
            left += (int)xStreamBufferReceive(s_sb, s_in + left, INBUF - left, 0);
            continue;
        }
        if (left < FRAME_MAX && !s_rd_eof) {  // ran dry: buffer again
            s_underruns++;
            s_state = ST_BUFFERING;
            ESP_LOGW(TAG, "buffer empty (%d)", s_underruns);
            continue;
        }
        if (eof && left < 4) {
            ended = s_err[0] == 0;
            break;
        }
        const int off = MP3FindSyncWord(p, left);
        if (off < 0) {
            const int keep = left < 3 ? left : 3;
            p += left - keep;
            left = keep;
            if (eof) {
                ended = s_err[0] == 0;
                break;
            }
            continue;
        }
        p += off;
        left -= off;
        const int err = MP3Decode(s_dec, &p, &left, s_pcm, 0);
        if (err == ERR_MP3_MAINDATA_UNDERFLOW) {
            continue;
        }
        if (err == ERR_MP3_INDATA_UNDERFLOW) {
            if (eof) {
                ended = s_err[0] == 0;
                break;
            }
            continue;
        }
        if (err != ERR_MP3_NONE) {
            p++;
            left--;
            continue;
        }
        MP3FrameInfo fi;
        MP3GetLastFrameInfo(s_dec, &fi);
        if (fi.samprate != rate) {
            rate = fi.samprate;
            audio_out_start(rate);
            ESP_LOGI(TAG, "MP3 %d Hz, %d ch, %d kbps, buffer %d KB", fi.samprate, fi.nChans, fi.bitrate / 1000,
                     s_sb_size / 1024);
        }
        if (g_audio_hold) {  // an alarm or chime has the amplifier
            while (g_audio_hold && !newer(gen)) {
                vTaskDelay(pdMS_TO_TICKS(50));
            }
            audio_out_start(rate);
            amp = false;
        }
        if (!amp) {
            audio_out_amp(true);
            amp = true;
        }
        const int n   = fi.outputSamps / fi.nChans;
        const int vol = g_set.music_vol > 100 ? 100 : g_set.music_vol;
        int64_t   sq  = 0;
        for (int i = 0; i < n; i++) {
            const int32_t v = fi.nChans == 2 ? ((int32_t)s_pcm[2 * i] + s_pcm[2 * i + 1]) / 2 : s_pcm[i];
            sq += (int64_t)v * v;
            s_pcm[i] = (int16_t)(v * vol / 100);
        }
        audio_out_write(s_pcm, n);
        lights_feed((int)sqrtf((float)(sq / (n ? n : 1))),
                    esp_timer_get_time() + (int64_t)AUDIO_OUT_BUF_FRAMES * 1000000 / rate);
        samples += n;
        s_pos_ms = (int64_t)start_s * 1000 + samples * 1000 / rate;
    }
    reader_stop();
    return ended;
}

static void go_idle(void)
{
    if (s_state != ST_IDLE && s_pcm) {
        memset(s_pcm, 0, MAX_NSAMP * sizeof(int16_t));
        audio_out_write(s_pcm, MAX_NSAMP);  // a little silence: no click
        audio_out_amp(false);
    }
    s_state  = ST_IDLE;
    s_paused = false;
    buffers_free();
}

/* Ask the server for the track after `id` (order: 0 in order, 1 shuffle, 2 the same). Fills `r`; false on failure. */
static bool fetch_next(const char* id, int order, np_req_t* r)
{
    char url[128];
    snprintf(url, sizeof url, "http://%s/api/next?id=%s&order=%d&fmt=kv", g_set.music_srv, id, order);
    esp_http_client_config_t cfg  = {.url = url, .timeout_ms = 5000};
    esp_http_client_handle_t c    = esp_http_client_init(&cfg);
    char*                    body = calloc(1, 1024);
    bool                     ok   = false;
    if (c && body && esp_http_client_open(c, 0) == ESP_OK) {
        esp_http_client_fetch_headers(c);
        int n = 0, k;
        while (n < 1023 && (k = esp_http_client_read(c, body + n, 1023 - n)) > 0) {
            n += k;
        }
        body[n] = 0;
        char v[600];
        if (esp_http_client_get_status_code(c) == 200 &&
            httpd_query_key_value(body, "id", r->id, sizeof r->id) == ESP_OK && id_ok(r->id)) {
            r->dur = httpd_query_key_value(body, "d", v, sizeof v) == ESP_OK ? atoi(v) : 0;
            r->title[0] = 0;
            if (httpd_query_key_value(body, "t", v, sizeof v) == ESP_OK) {
                url_decode(v);
                utf8_fit(v, sizeof r->title);
                strcpy(r->title, v);
            }
            r->op = OP_PLAY;
            r->t  = 0;
            ok    = true;
        }
    }
    if (c) {
        esp_http_client_cleanup(c);
    }
    free(body);
    if (!ok) {
        set_err("could not get the next track");
    }
    return ok;
}

static void player_task(void* arg)
{
    uint32_t seen = 0;
    while (1) {
        if (s_gen == seen) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
            continue;
        }
        xSemaphoreTake(s_mx, portMAX_DELAY);
        seen           = s_gen;
        np_req_t r     = s_req;
        const char* id = s_cur.id;
        char        cur_id[16];
        snprintf(cur_id, sizeof cur_id, "%s", id);
        xSemaphoreGive(s_mx);

        if (r.op == OP_STOP) {
            go_idle();
            ESP_LOGI(TAG, "stopped");
            continue;
        }
        if (r.op == OP_NEXT) {  // skip: shuffle stays shuffle, otherwise the next in the list
            np_req_t nx;
            if (!fetch_next(cur_id, g_set.music_order == 1 ? 1 : 0, &nx)) {
                go_idle();
                continue;
            }
            r = nx;
        }
        xSemaphoreTake(s_mx, portMAX_DELAY);
        s_cur = r;
        xSemaphoreGive(s_mx);
        s_paused = false;

        bool ended = play_one(seen);
        while (ended && !newer(seen)) {  // the track finished: on to the next one by itself
            np_req_t nx;
            if (!fetch_next(s_cur.id, g_set.music_order, &nx) || newer(seen)) {
                break;
            }
            xSemaphoreTake(s_mx, portMAX_DELAY);
            s_cur = nx;
            xSemaphoreGive(s_mx);
            ended = play_one(seen);
        }
        if (!newer(seen)) {  // nothing new asked for: the end (error, or the server failed)
            go_idle();
        }
    }
}

static void command(const np_req_t* r)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
    s_req = *r;
    s_gen++;
    xSemaphoreGive(s_mx);
    xTaskNotifyGive(s_task);
}

void netplay_stop_wait(void)
{
    if (!s_task || s_state == ST_IDLE) {
        return;
    }
    const np_req_t r = {.op = OP_STOP};
    command(&r);
    for (int i = 0; i < 400 && s_state != ST_IDLE; i++) {  // up to 8 s (the reader may sit in a 4 s read)
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

/* ------------------------------------------------------------------ HTTP ---------------------------------- */

static void json_str(char* out, size_t n, const char* s)
{
    size_t o = 0;
    for (; *s && o + 7 < n; s++) {
        const unsigned char ch = (unsigned char)*s;
        if (ch == '"' || ch == '\\') {
            out[o++] = '\\';
            out[o++] = (char)ch;
        } else if (ch < 0x20) {
            o += snprintf(out + o, n - o, "\\u%04x", ch);
        } else {
            out[o++] = (char)ch;
        }
    }
    out[o] = 0;
}

static esp_err_t music_get(httpd_req_t* req)
{
    char title[340], err[140], m[700];
    xSemaphoreTake(s_mx, portMAX_DELAY);
    json_str(title, sizeof title, s_state == ST_IDLE ? "" : s_cur.title);
    json_str(err, sizeof err, s_err);
    const int dur = s_cur.dur;
    char      id[16];
    snprintf(id, sizeof id, "%s", s_state == ST_IDLE ? "" : s_cur.id);
    xSemaphoreGive(s_mx);
    const int buf = s_sb ? (int)(xStreamBufferBytesAvailable(s_sb) * 100 / s_sb_size) : 0;
    snprintf(m, sizeof m,
             "{\"state\":\"%s\",\"id\":\"%s\",\"title\":\"%s\",\"pos\":%.1f,\"dur\":%d,\"vol\":%d,\"order\":%d,"
             "\"srv\":\"%s\",\"err\":\"%s\",\"buf\":%d,\"underruns\":%d}",
             ST_NAME[s_state], id, title, s_pos_ms / 1000.0, dur, g_set.music_vol, g_set.music_order, g_set.music_srv,
             err, buf, s_underruns);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, m);
}

static int srv_ch(int c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == ':' || c == '-';
}

/* POST /api/music, form body: op=play&id=..&t=..&title=..&dur=.. | op=stop | op=pause | op=resume | op=next |
 * op=seek&t=..; also vol=0..100, order=0..2, srv=host:port (saved), alone or with an op */
static esp_err_t music_post(httpd_req_t* req)
{
    if (req->content_len > 1500) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "too long");
    }
    char* body = calloc(1, 1536);
    char* v    = malloc(640);
    if (!body || !v) {
        free(body);
        free(v);
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no memory");
    }
    int got = 0;
    while (got < req->content_len) {
        const int r = httpd_req_recv(req, body + got, req->content_len - got);
        if (r <= 0) {
            break;
        }
        got += r;
    }
    bool save = false;
    if (httpd_query_key_value(body, "vol", v, 640) == ESP_OK) {
        const int x     = atoi(v);
        g_set.music_vol = (uint8_t)(x < 0 ? 0 : x > 100 ? 100 : x);
        save            = true;
    }
    if (httpd_query_key_value(body, "order", v, 640) == ESP_OK) {
        const int x       = atoi(v);
        g_set.music_order = (uint8_t)(x < 0 || x > 2 ? 0 : x);
        save              = true;
    }
    if (httpd_query_key_value(body, "srv", v, 640) == ESP_OK) {
        url_decode(v);
        size_t o = 0;
        for (const char* q = v; *q && o < sizeof g_set.music_srv - 1; q++) {
            if (srv_ch(*q)) {
                g_set.music_srv[o++] = *q;
            }
        }
        g_set.music_srv[o] = 0;
        save               = true;
    }
    if (save) {
        settings_save();
    }
    const char* fail = NULL;
    if (httpd_query_key_value(body, "op", v, 640) == ESP_OK) {
        np_req_t r = {0};
        if (!strcmp(v, "play") || !strcmp(v, "seek")) {
            if (!strcmp(v, "seek")) {  // the same track from another second
                xSemaphoreTake(s_mx, portMAX_DELAY);
                r = s_cur;
                xSemaphoreGive(s_mx);
            } else if (httpd_query_key_value(body, "id", r.id, sizeof r.id) == ESP_OK && id_ok(r.id)) {
                if (httpd_query_key_value(body, "title", v, 640) == ESP_OK) {
                    url_decode(v);
                    utf8_fit(v, sizeof r.title);
                    strcpy(r.title, v);
                }
                r.dur = httpd_query_key_value(body, "dur", v, 640) == ESP_OK ? atoi(v) : 0;
            }
            r.op = OP_PLAY;
            r.t  = httpd_query_key_value(body, "t", v, 640) == ESP_OK ? atoi(v) : 0;
            if (r.t < 0) {
                r.t = 0;
            }
            if (!id_ok(r.id)) {
                fail = "no track id";
            } else if (!g_set.music_srv[0]) {
                fail = "no music server set";
            } else {
                command(&r);
            }
        } else if (!strcmp(v, "stop")) {
            r.op = OP_STOP;
            command(&r);
        } else if (!strcmp(v, "next")) {
            if (!g_set.music_srv[0] || !s_cur.id[0]) {
                fail = "nothing to skip";
            } else {
                r.op = OP_NEXT;
                command(&r);
            }
        } else if (!strcmp(v, "pause")) {
            s_paused = true;
        } else if (!strcmp(v, "resume")) {
            s_paused = false;
        } else {
            fail = "unknown op";
        }
    }
    free(body);
    free(v);
    if (fail) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, fail);
    }
    vTaskDelay(pdMS_TO_TICKS(150));  // let the player pick it up, so the reply shows the new state
    return music_get(req);
}

void netplay_register_http(httpd_handle_t srv)
{
    s_mx = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(player_task, "np_play", 6144, NULL, 6, &s_task, 0);
    const httpd_uri_t uris[] = {
        {.uri = "/api/music", .method = HTTP_GET, .handler = music_get},
        {.uri = "/api/music", .method = HTTP_POST, .handler = music_post},
    };
    for (int i = 0; i < 2; i++) {
        httpd_register_uri_handler(srv, &uris[i]);
    }
}
