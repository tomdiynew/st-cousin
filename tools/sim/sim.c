/*
 * st-cousin simulator: runs the real firmware (main/main.c, modes.c, dance.c, ui/gfx)
 * on the Mac. Only the ESP-IDF layer is replaced (tools/sim/stub): the LCD writes into a 280x240 picture, the key
 * comes from a script, NVS mode comes from the environment and esp_restart() starts this program again in the
 * chosen mode (as the board does).
 *
 *   tools/sim/build.sh                       # -> build/sim/sim
 *   build/sim/sim OUTDIR MODE SCRIPT END_MS [FPS]
 *     MODE    first mode, 1..4 (the firmware itself always powers on in 1)
 *     SCRIPT  key presses on one timeline over all restarts, e.g. "3000:short,3400:short,20000:long"
 *             (short / double / long)
 *     END_MS  stop at this time; frames OUTDIR/f_00000.ppm ... at FPS (default 15)
 * A restart shows a black screen for SIM_RESTART_MS (default 900 ms, as measured on the board).
 */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "alarm.h"
#include "button.h"
#include "lcd.h"
#include "screen.h"
#include "sim_stub.h"

extern void app_main(void);

static const char* s_outdir;
static char**      s_argv;
static int         s_mode;           // 0-based, from argv
static int         s_saved = -1;     // mode saved by save_mode()
static int64_t     s_t0;             // timeline time of this boot (ms)
static int64_t     s_end;
static int         s_fps = 15;
static int         s_frame;          // next frame file number
static int64_t     s_next_cap;       // timeline ms of the next frame to write
static int64_t     s_boot_us;        // wall clock at boot

/* ------------------------------------------------------------------ time ----------------------------------- */

static int64_t wall_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}
/* the firmware's clock starts at 0 at every boot, like esp_timer.
 * SIM_VCLOCK=1: a virtual clock that only moves when the main task sleeps (vTaskDelay), so every frame is exactly
 * FRAME_MS apart and two runs give the same pictures (used to compare drawing changes pixel by pixel) */
static bool      s_vclock;
static int64_t   s_vclock_us;
static pthread_t s_main_thread;
int64_t esp_timer_get_time(void) { return s_vclock ? s_vclock_us : wall_us() - s_boot_us; }
static int64_t timeline_ms(void) { return s_t0 + esp_timer_get_time() / 1000; }

uint32_t esp_get_free_heap_size(void) { return 0; }

static void capture_until(int64_t t, const uint16_t* fb);
static bool s_backlight;
static uint16_t s_fb[SCR_W * SCR_H];
void vTaskDelay(TickType_t ticks)
{
    if (pthread_equal(pthread_self(), s_main_thread)) {
        /* the main loop sleeps after each frame: the screen holds the picture now (strips that did not change are
         * not sent, so a frame can end without a draw_bitmap) */
        capture_until(timeline_ms(), s_backlight ? s_fb : NULL);
    }
    if (s_vclock && pthread_equal(pthread_self(), s_main_thread)) {
        s_vclock_us += (int64_t)ticks * 1000;
        return;
    }
    usleep(ticks * 1000);
}
void vTaskDelete(TaskHandle_t t) { pthread_exit(NULL); }

typedef struct {
    void (*fn)(void*);
    void* arg;
} start_t;
static void* thread_main(void* p)
{
    start_t s = *(start_t*)p;
    free(p);
    s.fn(s.arg);
    return NULL;
}
BaseType_t xTaskCreatePinnedToCore(void (*fn)(void*), const char* name, uint32_t stack, void* arg, int prio,
                                   TaskHandle_t* out, int core)
{
    start_t* s = malloc(sizeof *s);
    s->fn      = fn;
    s->arg     = arg;
    pthread_t      t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 1 << 20);
    pthread_create(&t, &a, thread_main, s);
    return pdPASS;
}

struct sim_sem {
    volatile int n;
};
SemaphoreHandle_t xSemaphoreCreateBinary(void) { return calloc(1, sizeof(struct sim_sem)); }
BaseType_t        xSemaphoreTake(SemaphoreHandle_t s, TickType_t t)
{
    while (!s->n) {
        usleep(100);
    }
    s->n = 0;
    return pdTRUE;
}
BaseType_t xSemaphoreGiveFromISR(SemaphoreHandle_t s, BaseType_t* woken)
{
    s->n = 1;
    return pdTRUE;
}

struct sim_timer {
    esp_timer_create_args_t a;
    uint64_t                period;
};
static void* timer_main(void* p)
{
    struct sim_timer* t    = p;
    int64_t           next = wall_us();
    for (;;) {
        next += (int64_t)t->period;
        const int64_t d = next - wall_us();
        if (d > 0) {
            usleep((useconds_t)d);
        }
        t->a.callback(t->a.arg);
    }
    return NULL;
}
esp_err_t esp_timer_create(const esp_timer_create_args_t* a, esp_timer_handle_t* out)
{
    *out      = calloc(1, sizeof **out);
    (*out)->a = *a;
    return ESP_OK;
}
esp_err_t esp_timer_start_periodic(esp_timer_handle_t t, uint64_t period_us)
{
    t->period = period_us;
    pthread_t th;
    pthread_create(&th, NULL, timer_main, t);
    return ESP_OK;
}

/* ------------------------------------------------------------------ flash ---------------------------------- */

esp_err_t nvs_flash_init(void) { return ESP_OK; }
esp_err_t nvs_flash_erase(void) { return ESP_OK; }
esp_err_t nvs_open(const char* ns, int mode, nvs_handle_t* h) { return ESP_OK; }
esp_err_t nvs_get_u8(nvs_handle_t h, const char* key, uint8_t* v)
{
    if (strcmp(key, "once")) {
        return ESP_ERR_NOT_FOUND;  // settings: defaults
    }
    *v = (uint8_t)s_mode;
    return ESP_OK;
}
esp_err_t nvs_set_u8(nvs_handle_t h, const char* key, uint8_t v)
{
    if (!strcmp(key, "once")) {
        s_saved = v;
    }
    return ESP_OK;
}
esp_err_t nvs_get_str(nvs_handle_t h, const char* key, char* v, size_t* n) { return ESP_ERR_NOT_FOUND; }
esp_err_t nvs_set_str(nvs_handle_t h, const char* key, const char* v) { return ESP_OK; }
esp_err_t nvs_get_i32(nvs_handle_t h, const char* key, int32_t* v) { return ESP_ERR_NOT_FOUND; }
esp_err_t nvs_set_blob(nvs_handle_t h, const char* key, const void* v, size_t n) { return ESP_OK; }
/* SIM_TODO=1: a sample to-do list */
esp_err_t nvs_get_blob(nvs_handle_t h, const char* key, void* v, size_t* n)
{
    static const char* const t[] = {"+Buy milk and eggs", "Call the plumber about the sink", "+Book train to Milan",
                                    "Wrap Christmas presents for the whole family", "Pay electricity bill",
                                    "Return library books", "Water the plants", "Send cards", "Back up the laptop"};
    if (!strcmp(key, "alarms") && getenv("SIM_ALARMS")) {  // SIM_ALARMS=1: three sample alarms
        static const alarm_t a[3] = {{1, 7, 30, 0x1F, ""}, {0, 9, 0, 0x60, "Weekend run"}, {1, 22, 15, 0, "Pills"}};
        memcpy(v, a, sizeof a);
        *n = sizeof a;
        return ESP_OK;
    }
    if (strcmp(key, "todo") || !getenv("SIM_TODO")) {
        return ESP_ERR_NOT_FOUND;
    }
    char* p = v;
    int   k = atoi(getenv("SIM_TODO"));
    k       = k > 0 && k <= 9 ? k : 9;
    for (int i = 0; i < k; i++, p += 48) {
        memset(p, 0, 48);
        p[0] = t[i][0] == '+';
        strcpy(p + 1, t[i] + (t[i][0] == '+'));
    }
    *n = 48 * k;
    return ESP_OK;
}

/* sounds: none in the simulator */
#include "beeper.h"
volatile bool g_audio_hold;
void beeper_play(beep_t kind, int volume_pct) {}
void beeper_stop(void) {}
bool beeper_busy(void) { return false; }
esp_err_t nvs_set_i32(nvs_handle_t h, const char* key, int32_t v) { return ESP_OK; }

/* calendar: SIM_TIME = UTC seconds (unset = not synced), SIM_NOWEATHER = no forecast; fixed sample forecast */
#include "cal_net.h"
void cal_net_start(void) {}
bool cal_time_now(time_t* utc)
{
    *utc = getenv("SIM_TIME") ? (time_t)atoll(getenv("SIM_TIME")) : 0;
    return *utc > 0;
}
bool cal_weather_get(cal_weather_t* w)
{
    static const cal_weather_t sample = {true, 1796842800, 14.3f, 61, {61, 3, 2, 0, 95},
                                         {15.2f, 14, 15.4f, 16.2f, 17}, {9.1f, 8, 7.6f, 7, 8.2f}, {70, 30, 10, 0, 45}};
    *w = sample;
    if (getenv("SIM_NOWEATHER")) {
        w->ok = false;
    }
    return w->ok;
}
esp_err_t nvs_erase_key(nvs_handle_t h, const char* key) { return ESP_OK; }
esp_err_t nvs_commit(nvs_handle_t h) { return ESP_OK; }
void      nvs_close(nvs_handle_t h) {}

/* ------------------------------------------------------------------ screen --------------------------------- */

static void write_frame(const uint16_t* fb)
{
    char path[512];
    snprintf(path, sizeof path, "%s/f_%05d.ppm", s_outdir, s_frame++);
    FILE* f = fopen(path, "wb");
    fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
    for (int i = 0; i < SCR_W * SCR_H; i++) {
        const uint16_t v = fb ? (uint16_t)((fb[i] >> 8) | (fb[i] << 8)) : 0;  // panel byte order -> RGB565
        const unsigned char p[3] = {(unsigned char)(((v >> 11) & 0x1F) * 255 / 31),
                                    (unsigned char)(((v >> 5) & 0x3F) * 255 / 63),
                                    (unsigned char)((v & 0x1F) * 255 / 31)};
        fwrite(p, 1, 3, f);
    }
    fclose(f);
}

/* write every frame due up to timeline time t (fb NULL = black) */
static void capture_until(int64_t t, const uint16_t* fb)
{
    while (s_next_cap <= t && s_next_cap < s_end) {
        write_frame(fb);
        s_next_cap = (int64_t)(s_frame) * 1000 / s_fps;
    }
    if (t >= s_end) {
        fprintf(stderr, "sim: end at %lld ms, %d frames\n", (long long)t, s_frame);
        exit(0);
    }
}

struct sim_panel {
    int dummy;
};
static struct sim_panel    s_panel;
static esp_lcd_panel_io_callbacks_t s_cbs;

esp_err_t lcd_init(esp_lcd_panel_handle_t* ret_panel, esp_lcd_panel_io_handle_t* ret_io, size_t max_transfer_bytes)
{
    *ret_panel = &s_panel;
    *ret_io    = (esp_lcd_panel_io_handle_t)&s_panel;
    return ESP_OK;
}
void sim_alarm_hook(void);
void lcd_backlight(bool on)
{
    s_backlight = on;
    if (on) {
        sim_alarm_hook();
    }
}

esp_err_t esp_lcd_panel_io_register_event_callbacks(esp_lcd_panel_io_handle_t io, const esp_lcd_panel_io_callbacks_t* c,
                                                    void* ctx)
{
    s_cbs = *c;
    return ESP_OK;
}

esp_err_t esp_lcd_panel_draw_bitmap(esp_lcd_panel_handle_t p, int x0, int y0, int x1, int y1, const void* data)
{
    const uint16_t* src = data;
    for (int y = y0; y < y1; y++) {
        memcpy(s_fb + y * SCR_W + x0, src + (y - y0) * (x1 - x0), (size_t)(x1 - x0) * 2);
    }
    s_cbs.on_color_trans_done(NULL, NULL, NULL);
    return ESP_OK;
}

void esp_restart(void)
{
    const int64_t t   = timeline_ms();
    const int     gap = getenv("SIM_RESTART_MS") ? atoi(getenv("SIM_RESTART_MS")) : 900;
    capture_until(t + gap, NULL);  // black while the chip reboots
    char mode[8], t0[24], frame[16];
    snprintf(mode, sizeof mode, "%d", (s_saved >= 0 ? s_saved : s_mode) + 1);
    snprintf(t0, sizeof t0, "%lld", (long long)(t + gap));
    snprintf(frame, sizeof frame, "%d", s_frame);
    setenv("SIM_T0", t0, 1);
    setenv("SIM_FRAME", frame, 1);
    s_argv[2] = mode;
    fprintf(stderr, "sim: restart into mode %s at %s ms\n", mode, t0);
    execv(s_argv[0], s_argv);
    perror("execv");
    exit(1);
}

/* ------------------------------------------------------------------ key ------------------------------------ */

typedef struct {
    int64_t        t;
    button_event_t ev;
} key_t_;
static key_t_ s_keys[64];
static int    s_nkeys, s_key_i;

void           net_start(int mode) {}  // no network and no sound in the simulator
void           song_start(void) {}
void           song_replay(void) {}
void           song_stop(void) {}
void           song_play(void) {}
bool           wifi_ap_active(void) { return getenv("SIM_SETUP") != NULL; }
void           wifi_setup_now(void) {}
const char*    wifi_ip(void) { return getenv("SIM_OFFLINE") ? NULL : "10.188.253.123"; }
void           button_init(void) {}
void           button_flush(void) {}
void           button_set_fast(bool f) { (void)f; }
uint32_t       button_held_ms(void) { return 0; }
bool           button_is_down(button_event_t k) { (void)k; return false; }
button_event_t button_get(TickType_t timeout)
{
    const int64_t t = timeline_ms();
    while (s_key_i < s_nkeys && s_keys[s_key_i].t < s_t0) {
        s_key_i++;  // pressed before this boot
    }
    if (s_key_i < s_nkeys && s_keys[s_key_i].t <= t) {
        fprintf(stderr, "sim: key %d at %lld ms\n", s_keys[s_key_i].ev, (long long)t);
        return s_keys[s_key_i++].ev;
    }
    return BUTTON_NONE;
}

static void parse_script(const char* s)
{
    char* buf = strdup(s);
    for (char* tok = strtok(buf, ","); tok && s_nkeys < 64; tok = strtok(NULL, ",")) {
        char* c = strchr(tok, ':');
        if (!c) {
            continue;
        }
        s_keys[s_nkeys].t  = atoll(tok);
        s_keys[s_nkeys].ev = strcmp(c + 1, "long") == 0     ? BUTTON_LONG
                             : strcmp(c + 1, "double") == 0 ? BUTTON_DOUBLE
                             : strcmp(c + 1, "left") == 0   ? BUTTON_LEFT
                             : strcmp(c + 1, "right") == 0  ? BUTTON_RIGHT
                             : strcmp(c + 1, "back") == 0   ? BUTTON_BACK
                             : strcmp(c + 1, "down") == 0   ? BUTTON_DOWN
                             : strcmp(c + 1, "up") == 0     ? BUTTON_UP
                                                            : BUTTON_SHORT;  // "short" / "ok"
        s_nkeys++;
    }
}

int main(int argc, char** argv)
{
    if (argc < 5) {
        fprintf(stderr, "usage: %s OUTDIR MODE(1-5) SCRIPT END_MS [FPS]\n", argv[0]);
        return 1;
    }
    s_argv   = argv;
    s_outdir = argv[1];
    s_mode   = atoi(argv[2]) - 1;
    parse_script(argv[3]);
    s_end      = atoll(argv[4]);
    s_fps      = argc > 5 ? atoi(argv[5]) : 15;
    s_t0       = getenv("SIM_T0") ? atoll(getenv("SIM_T0")) : 0;
    s_frame    = getenv("SIM_FRAME") ? atoi(getenv("SIM_FRAME")) : 0;
    s_next_cap = (int64_t)s_frame * 1000 / s_fps;
    s_boot_us  = wall_us();
    s_vclock   = getenv("SIM_VCLOCK") != NULL;
    s_main_thread = pthread_self();
    app_main();
    return 0;
}

/* SIM_CLAUDE=working|waiting|done (+ SIM_CLAUDE2=1: a second session), SIM_ALARM=1: alarm ringing from the start */
#include "claude.h"
__attribute__((constructor)) static void sim_inject(void)
{
    const char* c = getenv("SIM_CLAUDE");
    if (c) {
        claude_event("a1", "SessionStart", "st-cousin", "", "");
        claude_event("a1", "PreToolUse", "st-cousin", "Bash", "");
        if (!strcmp(c, "waiting")) {
            claude_event("a1", "Notification", "st-cousin", "", "permission_prompt");
        } else if (!strcmp(c, "done")) {
            claude_event("a1", "Stop", "st-cousin", "", "");
        }
        if (getenv("SIM_CLAUDE2")) {
            claude_event("b2", "UserPromptSubmit", "stelingo", "", "");
        }
    }
}
void sim_alarm_hook(void)
{
    static bool done;
    if (getenv("SIM_ALARM") && !done) {
        done = true;
        alarm_test();
    }
}
void logbuf_init(void) {}
void lights_init(void) {}
void lights_preview(int ms) { (void)ms; }
void lights_lamp(uint32_t rgb, int pct) { (void)rgb, (void)pct; }
#include "sites.h"
void sites_start(void) {}
void sites_check_now(void) {}
sites_opts_t g_sites_opt = {10, 1, 1, 40};
void sites_opts_save(void) {}
void sites_snapshot(sites_snap_t* t)  /* SIM_SITES=1: sample sites */
{
    static const struct { const char* n; int st, ms; const char* e; } S[] = {{"tomexp.com", 1, 182, ""},
        {"printer.tomexp.com", 2, 0, "HTTP 502"}, {"stelingo.com", 1, 240, ""}, {"tomlucky.com", 1, 610, ""},
        {"A very long site name for the wrap", 1, 95, ""}, {"mini1.tomexp.com", 1, 130, ""}};
    memset(t, 0, sizeof *t);
    t->checking = -1;
    if (!getenv("SIM_SITES")) return;
    t->n = 6, t->every_min = 10, t->checked_ms = 1, t->next_ms = 7 * 60000;
    for (int i = 0; i < 6; i++) {
        snprintf(t->s[i].name, sizeof t->s[i].name, "%s", S[i].n);
        t->s[i].state = (uint8_t)S[i].st, t->s[i].ms = (uint16_t)S[i].ms;
        snprintf(t->s[i].err, sizeof t->s[i].err, "%s", S[i].e);
        t->up += S[i].st == 1, t->down += S[i].st == 2;
    }
}
#include "trello.h"
void trello_start(void) {}
void trello_refresh(void) {}
void trello_snapshot(trello_snap_t* t)  /* SIM_TRELLO=1: a sample board, else "not set up" */
{
    static const struct { const char* n; int c, k; } L[] = {
        {"To Do", 41, TR_KIND_TODO}, {"Development", 28, TR_KIND_DEV}, {"Translation", 3, TR_KIND_DEV},
        {"Code Review", 18, TR_KIND_REVIEW}, {"QA Review", 10, TR_KIND_QA}, {"Done (only for QA team)", 29, TR_KIND_PASSED},
        {"Ready for Release", 38, TR_KIND_RELEASE}, {"Delivered December 2026", 22, TR_KIND_DELIVERED},
        {"Delivered November 2026", 59, TR_KIND_DELIVERED}, {"Delivered October 2026", 28, TR_KIND_DELIVERED}};
    static const struct { const char* n; int d; } Q[] = {
        {"Login page loses the language after a password reset", 9}, {"Export to CSV: dates in the wrong time zone", 6},
        {"Scanner crashes on very old phones", 4}, {"New onboarding screens", 2}, {"Typo on the pricing page", 1},
        {"Dark mode for the settings", 0}, {"Faster image upload", 0}, {"Push notifications on iOS", 0}};
    memset(t, 0, sizeof *t);
    if (!getenv("SIM_TRELLO")) { t->state = TR_NOCFG; return; }
    snprintf(t->board, sizeof t->board, "Active Development");
    t->state = TR_OK, t->have = true, t->nlists = 10, t->updated_ms = 0;
    for (int i = 0; i < 10; i++) {
        snprintf(t->lists[i].name, sizeof t->lists[i].name, "%s", L[i].n);
        t->lists[i].n = L[i].c, t->lists[i].kind = (uint8_t)L[i].k;
        t->kind_n[L[i].k] += L[i].c;
        if (L[i].k != TR_KIND_DELIVERED) t->total += L[i].c;
    }
    t->qa = t->kind_n[TR_KIND_QA], t->dev = t->kind_n[TR_KIND_DEV];
    t->ship_this = 22, t->ship_last = 59, t->qa_oldest_d = 9, t->qa_stale = 3, t->nqa = 8;
    t->nw = 1;
    snprintf(t->w[0].name, sizeof t->w[0].name, "[STE Android] Release 2.50 with the new scanner and offline mode");
    snprintf(t->w[0].list, sizeof t->w[0].list, "QA Review");
    t->w[0].kind = TR_KIND_QA, t->w[0].age_d = 2;
    snprintf(t->w[0].due, sizeof t->w[0].due, "2026-12-18");
    snprintf(t->w[0].act[0], sizeof t->w[0].act[0], "Anna B moved it to QA Review");
    snprintf(t->w[0].act[1], sizeof t->w[0].act[1], "Marco R: \"Build 2.50.3 is on TestFlight, please check the login flow\"");
    for (int i = 0; i < 8; i++) {
        snprintf(t->qa_cards[i].name, sizeof t->qa_cards[i].name, "%s", Q[i].n);
        t->qa_cards[i].age_d = (int16_t)Q[i].d;
    }
}
int  lights_limit_pct(void) { return getenv("SIM_LEDLIM") ? atoi(getenv("SIM_LEDLIM")) : -1; }
esp_err_t lcd_set_flip(bool flip) { (void)flip; return ESP_OK; }
BaseType_t xSemaphoreGive(SemaphoreHandle_t s)
{
    s->n = 1;
    return pdTRUE;
}
