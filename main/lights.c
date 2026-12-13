#include "lights.h"

#include <math.h>
#include <string.h>

#include "board.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"
#include "settings.h"

static const char* TAG = "lights";

#define MAX_PIXELS 150
#define FRAME_MS   20
#define RING       64
#define LIMIT_MA   (g_set.led_ma < 1 ? 100.0f : g_set.led_ma * 100.0f)  // web page: by power supply

static led_strip_handle_t s_strip;
static portMUX_TYPE       s_mux = portMUX_INITIALIZER_UNLOCKED;
static struct {
    int64_t t;
    int     rms;
} s_ring[RING];
static int s_head, s_tail;  // written by the song task, read by the lights task
static volatile int64_t s_test_until;
static int64_t          s_intro_t0;  // power-on show: a rainbow comet runs the strip once, then a flash that fades

void lights_test(int ms) { s_test_until = esp_timer_get_time() + (int64_t)ms * 1000; }

void lights_feed(int rms, int64_t play_at_us)
{
    if (!s_strip) {
        return;
    }
    taskENTER_CRITICAL(&s_mux);
    s_ring[s_head] = (typeof(s_ring[0])){play_at_us, rms};
    s_head         = (s_head + 1) % RING;
    if (s_head == s_tail) {
        s_tail = (s_tail + 1) % RING;  // full: drop the oldest
    }
    taskEXIT_CRITICAL(&s_mux);
}

/* the newest loudness that is being heard now; false if nothing has played for a while */
static bool heard_now(int64_t now, int* rms, int64_t* last_t)
{
    bool got = false;
    taskENTER_CRITICAL(&s_mux);
    while (s_tail != s_head && s_ring[s_tail].t <= now) {
        *rms    = s_ring[s_tail].rms;
        *last_t = s_ring[s_tail].t;
        s_tail  = (s_tail + 1) % RING;
        got     = true;
    }
    taskEXIT_CRITICAL(&s_mux);
    return got;
}

typedef struct {
    float r, g, b;
} rgb_t;

static rgb_t hue(float h)  // 0..1 round the colour wheel, full saturation
{
    h = (h - floorf(h)) * 6;
    const float x = 1 - fabsf(fmodf(h, 2) - 1);
    switch ((int)h) {
    case 0: return (rgb_t){1, x, 0};
    case 1: return (rgb_t){x, 1, 0};
    case 2: return (rgb_t){0, 1, x};
    case 3: return (rgb_t){0, x, 1};
    case 4: return (rgb_t){x, 0, 1};
    default: return (rgb_t){1, 0, x};
    }
}

#define INTRO_RUN_US  1400000  // the comet from the first pixel to the last
#define INTRO_END_US  2400000  // + the rainbow flash fading out

/* Power-on show; false once it is over */
static bool intro(int64_t now, int n, rgb_t* px)
{
    const int64_t t = now - s_intro_t0;
    if (t >= INTRO_END_US) {
        return false;
    }
    const int tail = n / 4 + 4;
    if (t < INTRO_RUN_US) {
        const float head = (float)t / INTRO_RUN_US * (n + tail) ;  // runs off the end so the tail leaves too
        for (int i = 0; i < n; i++) {
            const float d = head - i;  // pixels behind the head
            if (d < 0 || d > tail) {
                px[i] = (rgb_t){0, 0, 0};
            } else if (d < 1) {
                px[i] = (rgb_t){1, 1, 1};  // white-hot head
            } else {
                const float f = 1 - d / tail;
                const rgb_t c = hue(i / (float)n + t / 2.0e6f);
                px[i]         = (rgb_t){c.r * f * f, c.g * f * f, c.b * f * f};
            }
        }
    } else {
        const float f = 1 - (float)(t - INTRO_RUN_US) / (INTRO_END_US - INTRO_RUN_US);  // whole-strip rainbow, fading
        for (int i = 0; i < n; i++) {
            const rgb_t c = hue(i / (float)n + t / 1.0e6f);
            px[i]         = (rgb_t){c.r * f, c.g * f, c.b * f};
        }
        if (f > 0.5f) {
            px[esp_random() % n] = (rgb_t){1, 1, 1};
        }
    }
    return true;
}

/* Christmas colours: red, green, gold, white, ice blue */
static const rgb_t PALETTE[] = {{1, 0.05f, 0.02f}, {0.05f, 1, 0.1f}, {1, 0.6f, 0.05f}, {1, 0.9f, 0.75f}, {0.2f, 0.5f, 1}};
#define NPAL (sizeof PALETTE / sizeof PALETTE[0])

static void lights_task(void* arg)
{
    static rgb_t px[MAX_PIXELS];
    float        level = 0, avg = 0, peak = 2000, flash = 0, offset = 0;
    int          rms = 0, beat_col = 0;
    int64_t      last_t = 0, last_beat = 0;
    bool         was_on = false;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(FRAME_MS));
        const int64_t now = esp_timer_get_time();
        const int     n   = g_set.led_n < 1 ? 1 : g_set.led_n > MAX_PIXELS ? MAX_PIXELS : g_set.led_n;
        const bool    fresh = heard_now(now, &rms, &last_t);
        const bool    playing = now - last_t < 400000;  // frames keep coming while the song plays
        if (!playing) {
            rms = 0;
        }
        /* loudness relative to the recent peak (automatic gain), beat = clearly above the running average */
        if (fresh || !playing) {
            peak = fmaxf(rms, peak * 0.997f);
            if (peak < 1500) {
                peak = 1500;
            }
            const float e = rms / peak;
            if (playing && e > avg * 1.35f + 0.05f && e > 0.35f && now - last_beat > 180000) {
                last_beat = now;
                flash     = 1;
                beat_col  = (beat_col + 1) % NPAL;
            }
            avg = avg * 0.9f + e * 0.1f;  // ~0.4 s at the song's ~28 frames/s
        }
        const float target = playing ? rms / peak : 0;
        level += (target - level) * (target > level ? 0.6f : 0.12f);  // fast attack, slow release
        flash *= 0.85f;                                               // ~120 ms
        offset += 0.02f + level * 0.15f;                              // colours drift faster when loud

        if (g_set.led_on && intro(now, n, px)) {
            float       ma = 0;
            const float bri = g_set.led_bri < 30 ? 0.3f : g_set.led_bri / 100.0f;  // a bit brighter than the music
            for (int i = 0; i < n; i++) {
                ma += (px[i].r + px[i].g + px[i].b) * bri * 20;
            }
            const float k = bri * (ma > LIMIT_MA ? LIMIT_MA / ma : 1);
            for (int i = 0; i < n; i++) {
                led_strip_set_pixel(s_strip, i, (uint32_t)(px[i].r * k * 255), (uint32_t)(px[i].g * k * 255), (uint32_t)(px[i].b * k * 255));
            }
            led_strip_refresh(s_strip);
            was_on = true;
            continue;
        }
        if (now < s_test_until) {  // wiring test: whole strip in one colour, full set brightness (current cap applies)
            static const rgb_t T[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}};
            const rgb_t        c   = T[(now / 1000000) % 4];
            float              kk  = g_set.led_bri < 20 ? 0.2f : g_set.led_bri / 100.0f;
            const float        ma  = n * (c.r + c.g + c.b) * kk * 20;
            if (ma > LIMIT_MA) {
                kk *= LIMIT_MA / ma;
            }
            for (int i = 0; i < n; i++) {
                led_strip_set_pixel(s_strip, i, (uint32_t)(c.r * kk * 255), (uint32_t)(c.g * kk * 255), (uint32_t)(c.b * kk * 255));
            }
            led_strip_refresh(s_strip);
            was_on = true;
            continue;
        }
        if (!g_set.led_on || (!playing && level < 0.01f && flash < 0.01f)) {
            if (was_on) {
                led_strip_clear(s_strip);
                was_on = false;
            }
            continue;
        }
        was_on = true;

        /* base: red / green bands that drift; a bar from the middle outwards as wide as the loudness */
        const float half = n / 2.0f, lit = level * half;
        float       ma   = 0;
        for (int i = 0; i < n; i++) {
            const float d    = fabsf(i + 0.5f - half);
            const float bar  = d < lit ? 1.0f : fmaxf(0, 1 - (d - lit) * 0.5f);
            const float v    = 0.06f + 0.94f * bar * (0.35f + 0.65f * level);
            const int   band = ((int)floorf((i + offset * 4) / 3)) & 1;
            const rgb_t c    = PALETTE[band];
            const rgb_t f    = PALETTE[beat_col];
            px[i].r          = c.r * v * (1 - flash) + f.r * flash;
            px[i].g          = c.g * v * (1 - flash) + f.g * flash;
            px[i].b          = c.b * v * (1 - flash) + f.b * flash;
        }
        if (flash > 0.6f) {  // sparkles on the beat
            for (int k = 0; k < n / 8 + 1; k++) {
                const int i = esp_random() % n;
                px[i]       = (rgb_t){1, 1, 1};
            }
        }
        /* brightness setting, then the current cap (about 20 mA per colour at full) */
        const float bri = g_set.led_bri / 100.0f;
        for (int i = 0; i < n; i++) {
            ma += (px[i].r + px[i].g + px[i].b) * bri * 20;
        }
        const float k = bri * (ma > LIMIT_MA ? LIMIT_MA / ma : 1);
        for (int i = 0; i < n; i++) {
            /* gamma 2: low levels look less washed out */
            const float r = px[i].r * k, g = px[i].g * k, b = px[i].b * k;
            led_strip_set_pixel(s_strip, i, (uint32_t)(r * r * 255), (uint32_t)(g * g * 255), (uint32_t)(b * b * 255));
        }
        for (int i = n; i < MAX_PIXELS && i < n + 8; i++) {  // pixels just past a lowered count go dark
            led_strip_set_pixel(s_strip, i, 0, 0, 0);
        }
        led_strip_refresh(s_strip);
    }
}

void lights_init(void)
{
    const led_strip_config_t sc = {
        .strip_gpio_num         = BOARD_LED_STRIP,
        .max_leds               = MAX_PIXELS,
        .led_model              = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    };
    const led_strip_rmt_config_t rc = {
        .clk_src           = RMT_CLK_SRC_DEFAULT,
        .resolution_hz     = 10 * 1000 * 1000,
        .mem_block_symbols = 256,  // 4 of the 8 RMT blocks: few refills, so Wi-Fi interrupts cannot garble the data
    };
    if (led_strip_new_rmt_device(&sc, &rc, &s_strip) != ESP_OK) {
        ESP_LOGE(TAG, "no RMT channel for the LED strip");
        s_strip = NULL;
        return;
    }
    led_strip_clear(s_strip);
    s_intro_t0 = esp_timer_get_time();
    xTaskCreatePinnedToCore(lights_task, "lights", 3072, NULL, 4, NULL, 1);
    ESP_LOGI(TAG, "WS2812B on GPIO%d, %d pixels, brightness %d%%, %s", BOARD_LED_STRIP, g_set.led_n, g_set.led_bri,
             g_set.led_on ? "on" : "off");
}
