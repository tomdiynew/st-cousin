/*
 * Mode 5 "游戏机": nofrendo NES emulator (components/nofrendo) running the ROM in the "roms" flash partition.
 * The ROM is the user's own file, flashed with tools/flash_rom.sh (never committed).
 *
 * This file is nofrendo's OS layer (osd_*). The emulator runs in its own task on core 1 and hands every finished
 * frame (256 x 224, 8-bit palette indices) to custom_blit(); game_render() draws the latest frame into the strip
 * buffers of main.c, centred on the 280 x 240 screen, so the mode-switch overlay works as in every other mode.
 *
 * Input: no gamepad yet. A long press on the key presses START for a moment (enough to start a game / pause).
 * No sound yet (the amplifier is not fitted).
 */
#include "game.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gfx.h"
#include "screen.h"
#include "ui.h"

/* nofrendo headers: old C, bool is an enum there */
#undef bool
#undef true
#undef false
#define bool  nof_bool
#define true  nof_true
#define false nof_false
#include <bitmap.h>
#include <event.h>
#include <nes.h>
#include <nesinput.h>
#include <nofconfig.h>
#include <nofrendo.h>
#include <osd.h>
#include <vid_drv.h>
#undef bool
#undef true
#undef false

static const char* TAG = "game";

#define NES_W      256
#define NES_H      NES_VISIBLE_HEIGHT  // 224
#define SAMPLERATE 22050

static const uint8_t* volatile* s_lines;  // rows of the last finished frame (owned by nofrendo)
static uint16_t                 s_pal[256];
static volatile int             s_frames;
static volatile int64_t         s_start_until;  // ms: hold START until then
static const char*              s_error;
static const void*              s_rom;

/* ------------------------------------------------------------------ OS layer for nofrendo ------------------ */

char* osd_getromdata(void)
{
    return (char*)s_rom;
}

int osd_main(int argc, char* argv[])
{
    static char cfg[] = "na";
    config.filename   = cfg;
    return main_loop("rom", system_autodetect);
}

void  osd_fullname(char* fullname, const char* shortname) { strncpy(fullname, shortname, 256); }
char* osd_newextension(char* string, char* ext) { return string; }
int   osd_makesnapname(char* filename, int len) { return -1; }

static void (*s_timer_fn)(void);
static void timer_cb(void* arg) { s_timer_fn(); }

int osd_installtimer(int frequency, void* func, int funcsize, void* counter, int countersize)
{
    s_timer_fn                      = func;
    const esp_timer_create_args_t a = {.callback = timer_cb, .name = "nes"};
    esp_timer_handle_t            t;
    esp_timer_create(&a, &t);
    esp_timer_start_periodic(t, 1000000 / frequency);
    ESP_LOGI(TAG, "timer %d Hz", frequency);
    return 0;
}

/* sound: not yet (no amplifier fitted) */
void osd_setsound(void (*playfunc)(void* buffer, int length)) {}
void osd_getsoundinfo(sndinfo_t* info)
{
    info->sample_rate = SAMPLERATE;
    info->bps         = 16;
}

/* video */
/* the esp32-nesemu port never allocates the frame buffer the PPU draws into: do it here (256 x 240, 8 bit) */
static int v_init(int w, int h) { return vid_setmode(NES_SCREEN_WIDTH, NES_SCREEN_HEIGHT); }
static void      v_shutdown(void) {}
static int       v_set_mode(int w, int h) { return 0; }
static void      v_clear(uint8 color) {}
static bitmap_t* s_bmp;
static char      s_dummy[1];
static bitmap_t* v_lock_write(void)
{
    s_bmp = bmp_createhw((uint8*)s_dummy, NES_W, NES_H, NES_W * 2);
    return s_bmp;
}
static void v_free_write(int n, rect_t* r) { bmp_destroy(&s_bmp); }
static void v_set_palette(rgb_t* pal)
{
    for (int i = 0; i < 256; i++) {
        s_pal[i] = UI_RGB(pal[i].r, pal[i].g, pal[i].b);
    }
}
static void v_custom_blit(bitmap_t* bmp, int n, rect_t* r)
{
    s_lines = (const uint8_t* volatile*)bmp->line;
    s_frames++;
    static int64_t t0;
    const int64_t  t = esp_timer_get_time() / 1000;
    if (t - t0 >= 10000) {
        static int f0;
        if (t0) ESP_LOGI(TAG, "NES %.1f frames/s drawn", (s_frames - f0) * 1000.0 / (t - t0));
        t0 = t;
        f0 = s_frames;
    }
}
static viddriver_t s_drv = {"desk-buddy", v_init, v_shutdown, v_set_mode, v_set_palette,
                            v_clear,      v_lock_write, v_free_write, v_custom_blit, 0};

void osd_getvideoinfo(vidinfo_t* info)
{
    info->default_width  = NES_W;
    info->default_height = NES_H;
    info->driver         = &s_drv;
}
void osd_togglefullscreen(int code) {}

/* input: START held while s_start_until is in the future */
void osd_getinput(void)
{
    static int    old;
    const int     start = esp_timer_get_time() / 1000 < s_start_until;
    if (start != old) {
        event_t h = event_get(event_joypad1_start);
        if (h) {
            h(start ? INP_STATE_MAKE : INP_STATE_BREAK);
        }
        old = start;
    }
}
void osd_getmouse(int* x, int* y, int* button) {}

static int logprint(const char* s) { return printf("%s", s); }
int        osd_init(void)
{
    log_chain_logfunc(logprint);
    return 0;
}
void osd_shutdown(void) {}
void osd_idle(void) { vTaskDelay(1); }

/* ------------------------------------------------------------------ mode ---------------------------------- */

static void emu_task(void* arg)
{
    ESP_LOGI(TAG, "emulator start, free heap %u", (unsigned)esp_get_free_heap_size());
    nofrendo_main(0, NULL);
    s_error = "emulator stopped";
    ESP_LOGE(TAG, "%s", s_error);
    vTaskDelete(NULL);
}

void game_start(void)
{
    const esp_partition_t* part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x41, "roms");
    esp_partition_mmap_handle_t h;
    if (!part || esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA, &s_rom, &h) != ESP_OK) {
        s_error = "no roms partition";
    } else if (memcmp(s_rom, "NES\x1a", 4) != 0) {
        s_error = "no ROM: run tools/flash_rom.sh";
    }
    if (s_error) {
        ESP_LOGE(TAG, "%s", s_error);
        return;
    }
    const uint8_t* r = s_rom;
    ESP_LOGI(TAG, "ROM: %d x 16K PRG, %d x 8K CHR, mapper %d", r[4], r[5], (r[6] >> 4) | (r[7] & 0xF0));
    xTaskCreatePinnedToCore(emu_task, "nes", 12288, NULL, 5, NULL, 1);
}

void game_press_start(void)
{
    s_start_until = esp_timer_get_time() / 1000 + 200;
}

int game_frames(void) { return s_frames; }

void game_render(int64_t now, uint16_t* strip, int y0, int y1)
{
    const uint16_t bg = UI_RGB(0, 0, 0);
    for (int i = 0; i < SCR_W * (y1 - y0); i++) {
        strip[i] = bg;
    }
    const uint8_t* volatile* lines = s_lines;
    if (s_error || !lines) {
        ui_text_center(&ui_font_m, s_error ? s_error : "loading...", SCR_W / 2, SCR_H / 2, UI_RGB(230, 230, 230), strip,
                       y0, y1);
        return;
    }
    const int ox = (SCR_W - NES_W) / 2, oy = (SCR_H - NES_H) / 2;
    for (int y = y0 < oy ? oy : y0; y < y1 && y < oy + NES_H; y++) {
        const uint8_t* src = lines[y - oy + (NES_SCREEN_HEIGHT - NES_H) / 2];  // skip 8 overscan rows
        uint16_t*      dst = strip + (y - y0) * SCR_W + ox;
        for (int x = 0; x < NES_W; x++) {
            dst[x] = s_pal[src[x]];
        }
    }
}
