#include "lights.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"
#include "claude.h"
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

static rgb_t col(int i)  // the user's colour i (0..2)
{
    const uint32_t c = g_set.led_col[i % 3];
    return (rgb_t){((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, (c & 255) / 255.0f};
}

static rgb_t mix(rgb_t a, rgb_t b, float t) { return (rgb_t){a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
static rgb_t scale(rgb_t a, float k) { return (rgb_t){a.r * k, a.g * k, a.b * k}; }

/* colour along the cycle col0 -> col1 -> col2 -> col0, x in any range */
static rgb_t cycle3(float x)
{
    x -= floorf(x / 3) * 3;
    const int i = (int)x;
    return mix(col(i), col(i + 1), x - i);
}

static volatile uint32_t s_lamp_rgb;
static volatile int      s_lamp_pct;  // 0 = no lamp
void lights_lamp(uint32_t rgb, int pct) { s_lamp_rgb = rgb, s_lamp_pct = pct < 0 ? 0 : pct > 100 ? 100 : pct; }

static volatile int64_t s_preview_until;
void lights_preview(int ms) { s_preview_until = esp_timer_get_time() + (int64_t)ms * 1000; }

static volatile uint32_t s_frames, s_shown;  // lights task loops / frames sent to the strip
static volatile int      s_dbg_fx = -1, s_dbg_playing, s_dbg_bri;
static volatile float    s_lim = 1;       // share of the wanted brightness the current cap let through (last frame)
static volatile int64_t  s_lim_at;        // when that frame was sent
int lights_status(char* out, int n)
{
    return snprintf(out, n, "{\"fx\":%d,\"playing\":%d,\"bri_pct\":%d,\"loops\":%lu,\"shown\":%lu}", s_dbg_fx,
                    s_dbg_playing, s_dbg_bri, (unsigned long)s_frames, (unsigned long)s_shown);
}

int lights_limit_pct(void)
{
    return esp_timer_get_time() - s_lim_at > 1000000 ? -1 : (int)(s_lim * 100 + 0.5f);
}

/* Brightness setting, current cap (about 20 mA per colour at full), gamma 2; then send */
static void show(const rgb_t* px, int n, float bri)
{
    /* gamma 2 on the colours (soft shades look right), the brightness setting stays linear */
    static rgb_t g2[MAX_PIXELS];
    float        ma = 0;
    for (int i = 0; i < n; i++) {
        const float r = fminf(fmaxf(px[i].r, 0), 1), g = fminf(fmaxf(px[i].g, 0), 1), b = fminf(fmaxf(px[i].b, 0), 1);
        g2[i]         = (rgb_t){r * r, g * g, b * b};
        ma += (g2[i].r + g2[i].g + g2[i].b) * bri * 20;
    }
    s_lim    = ma > LIMIT_MA ? LIMIT_MA / ma : 1;
    s_lim_at = esp_timer_get_time();
    const float k = bri * s_lim;
    for (int i = 0; i < n; i++) {
        led_strip_set_pixel(s_strip, i, (uint32_t)(g2[i].r * k * 255), (uint32_t)(g2[i].g * k * 255), (uint32_t)(g2[i].b * k * 255));
    }
    for (int i = n; i < MAX_PIXELS && i < n + 8; i++) {  // pixels just past a lowered count go dark
        led_strip_set_pixel(s_strip, i, 0, 0, 0);
    }
    led_strip_refresh(s_strip);
    s_shown++;
}

/* One frame of effect fx into px; t = seconds scaled by the speed setting; level / flash / beat from the music */
static void effect(int fx, float t, float dt, int n, rgb_t* px, float level, float flash, int beat, bool playing)
{
    static float heat[MAX_PIXELS], tw[MAX_PIXELS];
    static uint8_t tw_c[MAX_PIXELS];
    switch (fx) {
    case LED_FX_SOLID:
        for (int i = 0; i < n; i++) {
            px[i] = col(0);
        }
        break;
    case LED_FX_BREATHE: {  // one breath per colour, in turn
        const float ph = t * 0.25f, v = 0.5f - 0.5f * cosf(ph * 2 * (float)M_PI);
        const rgb_t c  = col((int)floorf(ph) % 3);
        for (int i = 0; i < n; i++) {
            px[i] = scale(c, 0.03f + 0.97f * v * v);
        }
        break;
    }
    case LED_FX_RAINBOW:
        for (int i = 0; i < n; i++) {
            px[i] = hue(i / (float)n - t * 0.15f);
        }
        break;
    case LED_FX_COMET: {  // a head in colour 1 with a tail fading into colour 2, over a faint colour 3
        const int   tail = n / 3 + 3;
        const float head = fmodf(t * n * 0.35f, (float)(n + tail));
        for (int i = 0; i < n; i++) {
            const float d = head - i;
            if (d >= 0 && d < 1) {
                px[i] = (rgb_t){1, 1, 1};
            } else if (d >= 1 && d < tail) {
                const float f = 1 - d / tail;
                px[i]         = scale(mix(col(1), col(0), f), f * f);
            } else {
                px[i] = scale(col(2), 0.04f);
            }
        }
        break;
    }
    case LED_FX_TWINKLE:  // stars light up in the three colours and fade
        for (int i = 0; i < n; i++) {
            tw[i] *= expf(-dt * 2.5f);
            if (tw[i] < 0.02f && (esp_random() % 1000) < (uint32_t)(dt * 900)) {
                tw[i]   = 1;
                tw_c[i] = esp_random() % 3;
            }
            px[i] = scale(col(tw_c[i]), tw[i]);
        }
        break;
    case LED_FX_WAVE:  // the three colours flow along the strip, with a soft brightness wave
        for (int i = 0; i < n; i++) {
            const float x = i * 3.0f / n - t * 0.4f;
            px[i]         = scale(cycle3(x), 0.55f + 0.45f * sinf(x * 2 * (float)M_PI));
        }
        break;
    case LED_FX_FIRE: {  // heat: cool, rise, spark; colour 1 (embers) -> colour 3 (flames) -> white
        const int cool = 550 / n + 2;  // "Fire2012": cooling 55
        for (int i = 0; i < n; i++) {
            heat[i] = fmaxf(0, heat[i] - (esp_random() % (cool + 1)) / 255.0f);
        }
        for (int i = n - 1; i >= 2; i--) {
            heat[i] = (heat[i - 1] + heat[i - 2] * 2) / 3;
        }
        if (esp_random() % 100 < 60) {
            const int y = esp_random() % (n / 6 + 1);
            heat[y]     = fminf(1, heat[y] + (160 + esp_random() % 95) / 255.0f);
        }
        for (int i = 0; i < n; i++) {
            const float h = heat[i];
            px[i] = h < 0.4f ? scale(col(0), h / 0.4f) : h < 0.8f ? mix(col(0), col(2), (h - 0.4f) / 0.4f)
                                                                  : mix(col(2), (rgb_t){1, 1, 1}, (h - 0.8f) / 0.2f);
        }
        break;
    }
    case LED_FX_THEATER: {  // every third pixel lit, marching, colours in turn
        const int step = (int)(t * 4);
        for (int i = 0; i < n; i++) {
            px[i] = (i + step) % 3 == 0 ? col((i / 3 + step / 3) % 3) : (rgb_t){0, 0, 0};
        }
        break;
    }
    default: {  // music: colour 1 / colour 2 bands that drift, a bar from the middle as wide as the loudness, beat flashes
        static float offset;
        offset += dt * (1 + level * 7);
        const float half = n / 2.0f, lit = level * half;
        const rgb_t f    = beat % 4 == 3 ? (rgb_t){1, 0.9f, 0.75f} : col(beat % 4);
        for (int i = 0; i < n; i++) {
            const float d   = fabsf(i + 0.5f - half);
            const float bar = d < lit ? 1.0f : fmaxf(0, 1 - (d - lit) * 0.5f);
            const float v   = (playing ? 0.06f : 0.25f) + 0.75f * bar * (0.35f + 0.65f * level);
            const int   bd  = ((int)floorf((i + offset * 4) / 3)) & 1;
            px[i]           = mix(scale(col(bd), v), f, flash);
        }
        if (flash > 0.6f) {  // sparkles on the beat
            for (int k = 0; k < n / 8 + 1; k++) {
                px[esp_random() % n] = (rgb_t){1, 1, 1};
            }
        }
        break;
    }
    }
}

/* Claude mode: the strip shows the state in the screen's colours. false = nothing to show (strip off) */
static bool claude_fx(int st, int64_t since_ms, float t, int n, rgb_t* px)
{
    const float  ts = (esp_timer_get_time() / 1000 - since_ms) / 1000.0f;  // seconds in this state
    const rgb_t  blue = {0.25f, 0.6f, 1}, orange = {1, 0.45f, 0.05f}, green = {0.1f, 1, 0.35f}, violet = {0.6f, 0.45f, 1};
    switch (st) {
    case CL_LIGHT_WORKING: {  // a blue scanner sweeps back and forth over a faint blue
        const float ph = fmodf(t * 0.5f, 2), pos = (ph < 1 ? ph : 2 - ph) * (n - 1);
        for (int i = 0; i < n; i++) {
            const float d = fabsf(i - pos), f = d < 6 ? 1 - d / 6 : 0;
            px[i]         = mix(scale(blue, 0.08f), (rgb_t){0.7f, 0.9f, 1}, f * f);
        }
        return true;
    }
    case CL_LIGHT_WAITING: {  // needs you: orange, pulsing fast, white sparks
        const float v = 0.25f + 0.75f * powf(0.5f + 0.5f * sinf(ts * 2 * (float)M_PI * 1.4f), 2);
        for (int i = 0; i < n; i++) {
            px[i] = scale(orange, v);
        }
        if (v > 0.9f) {
            px[esp_random() % n] = (rgb_t){1, 1, 1};
        }
        return true;
    }
    case CL_LIGHT_DONE: {  // done: a green wipe from the middle, then a slow green glow that fades over a minute
        const float half = n / 2.0f, reach = ts * n;  // the wipe takes ~0.5 s
        const float glow = ts < 2 ? 1 : fmaxf(0.06f, 1 - (ts - 2) / 60) * (0.75f + 0.25f * sinf(ts * 1.5f));
        for (int i = 0; i < n; i++) {
            const float d = fabsf(i + 0.5f - half);
            px[i]         = d < reach ? scale(green, glow) : (rgb_t){0, 0, 0};
        }
        return true;
    }
    case CL_LIGHT_QUIET: {  // working but no news for 5 min: slow violet breathing
        const float v = 0.1f + 0.4f * (0.5f - 0.5f * cosf(ts * 0.8f));
        for (int i = 0; i < n; i++) {
            px[i] = scale(violet, v);
        }
        return true;
    }
    default: return false;
    }
}

static void lights_task(void* arg)
{
    static rgb_t px[MAX_PIXELS];
    float        level = 0, avg = 0, peak = 2000, flash = 0, env = 0, t = 0;
    int          rms = 0, beat = 0;
    int64_t      last_t = 0, last_beat = 0;
    bool         was_on = false;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(FRAME_MS));
        s_frames++;
        const int64_t now     = esp_timer_get_time();
        const int     n       = g_set.led_n < 1 ? 1 : g_set.led_n > MAX_PIXELS ? MAX_PIXELS : g_set.led_n;
        const bool    fresh   = heard_now(now, &rms, &last_t);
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
                beat++;
            }
            avg = avg * 0.9f + e * 0.1f;  // ~0.4 s at the song's ~28 frames/s
        }
        const float target = playing ? rms / peak : 0;
        level += (target - level) * (target > level ? 0.6f : 0.12f);  // fast attack, slow release
        flash *= 0.85f;                                               // ~120 ms

        if (g_set.led_on && intro(now, n, px)) {
            show(px, n, g_set.led_bri < 30 ? 0.3f : g_set.led_bri / 100.0f);  // a bit brighter than the music
            was_on = true;
            continue;
        }
        if (now < s_test_until) {  // wiring test: whole strip in one colour
            static const rgb_t T[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}};
            for (int i = 0; i < n; i++) {
                px[i] = T[(now / 1000000) % 4];
            }
            show(px, n, g_set.led_bri < 20 ? 0.2f : g_set.led_bri / 100.0f);
            was_on = true;
            continue;
        }
        if (s_lamp_pct > 0) {  // eye-care lamp: every pixel the same steady colour, no animation, smooth changes
            static float lr, lg, lb, lbri;
            const uint32_t c = s_lamp_rgb;
            const float    k = was_on ? 0.06f : 1.0f;  // colour glides (~0.5 s); from dark, start at the colour
            lr += ((c >> 16 & 255) / 255.0f - lr) * k;
            lg += ((c >> 8 & 255) / 255.0f - lg) * k;
            lb += ((c & 255) / 255.0f - lb) * k;
            if (!was_on) {
                lbri = 0;
            }
            lbri += (s_lamp_pct / 100.0f - lbri) * 0.05f;  // brightness glides, ~1 s from dark
            for (int i = 0; i < n; i++) {
                px[i] = (rgb_t){lr, lg, lb};
            }
            s_dbg_fx = -2, s_dbg_playing = 0, s_dbg_bri = (int)(lbri * 100);
            show(px, n, lbri);
            was_on = true;
            continue;
        }
        int64_t   cl_since = 0;
        const int cl       = g_set.led_on && g_set.led_claude ? claude_light(&cl_since) : -1;
        if (cl >= 0) {  // Claude mode with Claude lights: the state decides (dark when idle)
            const float dt = FRAME_MS / 1000.0f;
            t += dt;
            const bool on = claude_fx(cl, cl_since, t, n, px);
            env += ((on ? 1.0f : 0.0f) - env) * 0.08f;
            if (!on && env < 0.01f) {
                env = 0;
                if (was_on) {
                    led_strip_clear(s_strip);
                    was_on = false;
                }
                continue;
            }
            if (!on) {
                for (int i = 0; i < n; i++) {
                    px[i] = scale(px[i], 0.9f);  // fade what was there
                }
            }
            was_on = true;
            show(px, n, (g_set.led_clbri < 5 ? 5 : g_set.led_clbri) / 100.0f * env);  // own brightness (Claude tab)
            continue;
        }
        /* on: always, or while the song plays (fades in and out over ~0.5 s), or during a preview */
        const bool want = g_set.led_on && (g_set.led_when || playing || now < s_preview_until);
        env += ((want ? 1.0f : 0.0f) - env) * 0.08f;
        if (!want && env < 0.01f && level < 0.01f && flash < 0.01f) {
            env = 0;
            if (was_on) {
                led_strip_clear(s_strip);
                was_on = false;
            }
            continue;
        }
        was_on         = true;
        const float dt = FRAME_MS / 1000.0f;
        t += dt * (0.2f + 0.16f * (g_set.led_spd < 1 ? 1 : g_set.led_spd > 10 ? 10 : g_set.led_spd));  // speed 5 = 1.0
        const int fx = g_set.led_fx < LED_FX_COUNT ? g_set.led_fx : LED_FX_MUSIC;
        effect(fx, t, dt, n, px, level, flash, beat, playing);
        float bri = g_set.led_bri / 100.0f * env;
        if (fx != LED_FX_MUSIC && playing) {  // every effect pulses with the song
            bri *= fminf(1, 0.65f + 0.35f * level + 0.5f * flash);
        }
        s_dbg_fx = fx, s_dbg_playing = playing, s_dbg_bri = (int)(bri * 100);
        show(px, n, bri);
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
