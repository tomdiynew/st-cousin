/*
 * st-cousin: classic ESP32 + 1.50" 240x280 GC9306, one key (BOOT), four modes (README).
 *
 *  - Power on: always mode 1 (Christmas: dancing Santa + the song).
 *  - Short press: the main menu (list of the modes). In the menu a short press moves to the next mode, a long press
 *    opens it: the choice is stored in NVS for the next boot only and the chip restarts into it (one radio stack
 *    per boot, no PSRAM). Opening the running mode just closes the menu.
 *  - Long press outside the menu: the mode's own action (none yet).
 *
 * Frames are composed strip by strip into two DMA buffers (same scheme as esp32-c3-eyes).
 */
#include <stdio.h>

#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "board.h"
#include "button.h"
#include "gfx.h"
#include "lcd.h"
#include "modes.h"
#include "panel.h"
#include "net.h"
#include "alarm.h"
#include "logbuf.h"
#include "menu.h"
#include "lights_ui.h"
#include "alarm_ui.h"
#include "song.h"
#include "lights.h"
#include "settings.h"
#include "todo.h"
#include "setup_screen.h"
#include "wifi.h"
#include "screen.h"
#include "ui.h"

static const char* TAG = "buddy";

#define W SCR_W
#define H SCR_H

#define LINES_PER_CHUNK   40
#define MAX_TRANSFER_SIZE (W * LINES_PER_CHUNK * sizeof(uint16_t))
#define FRAME_MS          33

static esp_lcd_panel_handle_t    s_panel;
static esp_lcd_panel_io_handle_t s_io;
static SemaphoreHandle_t         s_trans_done;

static int     s_mode;          // running mode
static int     s_menu = -1;     // highlighted mode in the main menu, -1 = menu closed
static bool    s_alarms_show;   // menu card "Alarms" (alarm_ui.c)
static bool    s_lights_show;   // menu card "Lights": strip settings on the screen (lights_ui.c)
static bool    s_info_show;     // menu card "Settings" opened: QR code of the web page (any key: back to the menu)
static bool    s_setup_show;    // Wi-Fi setup card on screen (own hotspot open; any key hides it)
static bool    s_started;       // the running mode's start() ran (power-on: not yet, the menu is open first)

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static bool on_trans_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t* edata, void* user_ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_trans_done, &woken);
    return woken == pdTRUE;
}

/* Mode for this boot: the one picked in the menu before the restart (key "once", used up here),
 * else the power-on setting (web page): a mode, or -1 = the menu over a silent Christmas scene */
static int boot_mode(void)
{
    nvs_handle_t h;
    uint8_t      m = 0xFF;
    if (nvs_open("buddy", NVS_READWRITE, &h) == ESP_OK) {
        if (nvs_get_u8(h, "once", &m) == ESP_OK) {
            nvs_erase_key(h, "once");
            nvs_commit(h);
        }
        nvs_close(h);
    }
    if (m < MODE_COUNT) {
        return m;
    }
    return g_set.boot < MODE_COUNT ? g_set.boot : -1;
}

void buddy_restart_into(int m)
{
    nvs_handle_t h;
    if (nvs_open("buddy", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "once", (uint8_t)m);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "restarting into mode %d %s", m + 1, g_modes[m].name);
    lcd_backlight(false);
    esp_restart();
}

static void toast_render(int64_t now, uint16_t* strip, int y0, int y1);

/* Helper on CPU0 for modes with a frame() hook: draws the lower half of each strip while the main task (CPU1) draws
 * the upper half. CPU0 otherwise only decodes the MP3 and runs Wi-Fi. */
static SemaphoreHandle_t s_half_go, s_half_done;
static struct {
    int64_t   now;
    uint16_t* buf;
    int       y0, y1;
} s_half;
static void half_task(void* arg)
{
    (void)arg;
    for (;;) {
        xSemaphoreTake(s_half_go, portMAX_DELAY);
        g_modes[s_mode].render(s_half.now, s_half.buf, s_half.y0, s_half.y1);
        xSemaphoreGive(s_half_done);
    }
}

static int64_t s_t_draw, s_t_wait;  // time spent drawing / waiting for the SPI, since the last fps line
static int     s_frames_sent;       // frames with at least one strip sent, since the last fps line

/* A strip that looks the same as when it was last sent is not sent again: a still picture (stop-motion Christmas
 * between steps, calendar, to-do ...) causes no SPI traffic and so cannot tear. Hash per strip position. */
#define N_STRIPS ((H + LINES_PER_CHUNK - 1) / LINES_PER_CHUNK)
static uint32_t s_sent_hash[N_STRIPS];
static bool     s_sent_valid;  // false: send every strip of the next frame (first frame, after a MADCTL change)

static uint32_t strip_hash(const uint16_t* p, int n_px)
{
    const uint32_t* w = (const uint32_t*)p;  // FNV-1a over 32-bit words (W is even: whole pixel pairs)
    uint32_t        h = 2166136261u;
    for (int i = 0; i < n_px / 2; i++) {
        h = (h ^ w[i]) * 16777619u;
    }
    return h;
}

static void    draw_frame(uint16_t* bufs[2], int64_t now)
{
    int64_t tA = esp_timer_get_time();
    /* The last strip of a frame is still going out while the first strip of the next one is drawn: the other
     * buffer is free by then. So cur and pending carry over from frame to frame. */
    static int  cur     = 0;
    static bool pending = false;
    bool        sent    = false;
    if (s_menu >= 0) {
        menu_tick(now);
    }
    if (g_modes[s_mode].frame) {
        g_modes[s_mode].frame(now);
    }
    for (int y0 = 0; y0 < H; y0 += LINES_PER_CHUNK) {
        const int y1 = y0 + LINES_PER_CHUNK < H ? y0 + LINES_PER_CHUNK : H;
        if (alarm_ringing()) {
            alarm_render(now, bufs[cur], y0, y1);
        } else if (s_setup_show) {
            setup_screen_render(bufs[cur], y0, y1);
        } else if (s_alarms_show) {
            alarm_ui_render(now, bufs[cur], y0, y1);
        } else if (panel_shown()) {
            panel_render(bufs[cur], y0, y1);
            alarm_badge_render(bufs[cur], y0, y1);
        } else if (s_lights_show) {
            lights_ui_render(bufs[cur], y0, y1);
            alarm_badge_render(bufs[cur], y0, y1);
        } else if (s_info_show) {
            settings_screen_render(button_held_ms(), bufs[cur], y0, y1);
            alarm_badge_render(bufs[cur], y0, y1);
        } else {
            if (g_modes[s_mode].frame && s_half_go) {
                const int ym = (y0 + y1) / 2;
                s_half.now = now, s_half.buf = bufs[cur] + (ym - y0) * W, s_half.y0 = ym, s_half.y1 = y1;
                xSemaphoreGive(s_half_go);
                g_modes[s_mode].render(now, bufs[cur], y0, ym);
                xSemaphoreTake(s_half_done, portMAX_DELAY);
            } else {
                g_modes[s_mode].render(now, bufs[cur], y0, y1);
            }
            if (s_menu >= 0) {
                menu_render(s_started ? s_mode : -1, g_set.keys, bufs[cur], y0, y1);
            }
            toast_render(now, bufs[cur], y0, y1);
            alarm_badge_render(bufs[cur], y0, y1);
        }
        const int      si   = y0 / LINES_PER_CHUNK;
        const uint32_t hash = strip_hash(bufs[cur], W * (y1 - y0));
        int64_t        tB   = esp_timer_get_time();
        s_t_draw += tB - tA;
        if (s_sent_valid && hash == s_sent_hash[si]) {
            tA = tB;
            continue;  // unchanged: bufs[cur] is not going out, draw the next strip into it
        }
        s_sent_hash[si] = hash;
        sent            = true;
        if (pending) {
            xSemaphoreTake(s_trans_done, portMAX_DELAY);
        }
        tA = esp_timer_get_time();
        s_t_wait += tA - tB;
        esp_lcd_panel_draw_bitmap(s_panel, 0, y0, W, y1, bufs[cur]);
        pending = true;
        cur ^= 1;
    }
    s_sent_valid = true;
    s_frames_sent += sent;
}

/* A short message over everything for 1.5 s */
static char    s_toast[32];
static int64_t s_toast_until;
void           buddy_toast(const char* text)
{
    snprintf(s_toast, sizeof s_toast, "%s", text);
    s_toast_until = now_ms() + 1500;
}

static void toast_render(int64_t now, uint16_t* strip, int y0, int y1)
{
    if (now >= s_toast_until) {
        return;
    }
    const int w = ui_text_width(&ui_font_m, s_toast) + 32;
    ui_rrect((W - w) / 2, SCR_VIS_H - 52, w, 36, 18, UI_RGB(40, 44, 56), strip, y0, y1);
    ui_text_center(&ui_font_m, s_toast, W / 2, SCR_VIS_H - 34, UI_RGB(255, 255, 255), strip, y0, y1);
}

/* Four-key mode starts the first time left / right / back is pressed (saved; the System tab can reset it) */
static void four_keys_seen(void)
{
    if (!g_set.keys) {
        g_set.keys = 1;
        settings_save();
        button_set_fast(true);
        ESP_LOGI(TAG, "four front keys found");
    }
}

/* Christmas music stops while the menu is open and starts from the top when the mode comes back */
static void menu_show(void)
{
    s_menu = s_mode;
    menu_open(s_menu);
    if (s_mode == MODE_XMAS && s_started) {
        song_stop();
    }
    ESP_LOGI(TAG, "menu");
}

static void menu_close(void)
{
    s_menu = -1;
    if (s_mode == MODE_XMAS && s_started) {
        song_play();
    }
}

static void open_picked(void)
{
    if (s_menu == MENU_SETTINGS) {
        s_info_show = true;
        return;
    }
    if (s_menu == MENU_ALARMS) {
        alarm_ui_open();
        s_alarms_show = true;
        return;
    }
    if (s_menu == MENU_LIGHTS) {
        lights_ui_open();
        s_lights_show = true;
        return;
    }
    if (s_menu == s_mode) {
        if (!s_started) {  // it only sat behind the power-on menu: start it
            s_menu = -1;
            if (g_modes[s_mode].start) {
                g_modes[s_mode].start();
            }
            s_started = true;
        } else {
            menu_close();
        }
    } else {
        buddy_restart_into(s_menu);
    }
}

/* Keys:
 *  one key  : short = menu / next card, long = the mode's action / open the card
 *  four keys: OK short = menu / open, OK long = the mode's action; left/right = the mode's previous/next
 *             (calendar view, to-do page, Claude session, Christmas volume), in the menu: slide;
 *             back = the menu, from anywhere (in the menu it does nothing) */
static void handle_key(button_event_t ev)
{
    const bool four = g_set.keys;
    const int  dir  = ev == BUTTON_LEFT ? -1 : ev == BUTTON_RIGHT ? 1 : 0;
    if (s_menu < 0 && g_modes[s_mode].on_key && g_modes[s_mode].on_key(ev)) {
        return;
    }
    if (s_menu < 0) {
        if (ev == BUTTON_SHORT || ev == BUTTON_DOUBLE || ev == BUTTON_BACK) {
            menu_show();  // back = always the menu (Christmas music stops)
        } else if (ev == BUTTON_LONG && g_panels[s_mode].n) {
            panel_open(s_mode);  // long OK: this mode's settings (its own, its light, its sound)
        } else if (ev == BUTTON_LONG && g_modes[s_mode].on_long) {
            g_modes[s_mode].on_long();
        } else if ((ev == BUTTON_LEFT || ev == BUTTON_RIGHT) && g_modes[s_mode].on_step) {
            g_modes[s_mode].on_step(dir);
        }
        return;
    }
    if (ev == BUTTON_LEFT || ev == BUTTON_RIGHT) {
        menu_step(dir);
        s_menu = menu_sel();
    } else if (ev == BUTTON_BACK) {
        // already in the menu: stay there
    } else if ((ev == BUTTON_SHORT || ev == BUTTON_DOUBLE) && !four) {
        menu_step(ev == BUTTON_DOUBLE ? 2 : 1);
        s_menu = menu_sel();
    } else if (ev == BUTTON_SHORT || ev == BUTTON_LONG) {
        open_picked();
    }
}

void app_main(void)
{
    logbuf_init();
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    settings_load();
    alarm_init();
    todo_init();
    s_mode = boot_mode();
    const bool power_on = s_mode < 0;
    if (power_on) {
        s_mode = MODE_XMAS;  // power-on: the menu opens first, nothing plays until a mode is opened
        s_menu = MODE_XMAS;
        menu_open(s_menu);
    }
    ESP_LOGI(TAG, "mode %d %s (reset reason %d)", s_mode + 1, g_modes[s_mode].name, esp_reset_reason());

    gpio_reset_pin(BOARD_AMP_SD);  // amplifier off until a mode plays something (no hiss in the menu)
    gpio_set_direction(BOARD_AMP_SD, GPIO_MODE_OUTPUT);
    gpio_set_level(BOARD_AMP_SD, BOARD_AUDIO_I2S ? 0 : 1);
    gpio_reset_pin(BOARD_LED);
    gpio_set_direction(BOARD_LED, GPIO_MODE_OUTPUT);
    gpio_set_level(BOARD_LED, 1);

    ESP_ERROR_CHECK(lcd_init(&s_panel, &s_io, MAX_TRANSFER_SIZE));
    s_trans_done      = xSemaphoreCreateBinary();
    s_half_done       = xSemaphoreCreateBinary();
    s_half_go         = xSemaphoreCreateBinary();
    xTaskCreatePinnedToCore(half_task, "half", 4096, NULL, 4, NULL, 0);
    uint16_t* bufs[2] = {heap_caps_malloc(MAX_TRANSFER_SIZE, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL),
                         heap_caps_malloc(MAX_TRANSFER_SIZE, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)};
    assert(s_trans_done && bufs[0] && bufs[1]);
    const esp_lcd_panel_io_callbacks_t cbs = {.on_color_trans_done = on_trans_done};
    ESP_ERROR_CHECK(esp_lcd_panel_io_register_event_callbacks(s_io, &cbs, NULL));

    if (!power_on) {
        if (g_modes[s_mode].start) {
            g_modes[s_mode].start();
        }
        s_started = true;
    }
    draw_frame(bufs, now_ms());
    lcd_backlight(true);
    gpio_set_level(BOARD_LED, 0);
    button_init();
    lights_init();
    button_set_fast(g_set.keys);
    button_flush();  // ignore a BOOT key still held from the reset
    ESP_LOGI(TAG, "ready, free heap %u", (unsigned)esp_get_free_heap_size());
    net_start(s_mode);  // Wi-Fi + update API + settings page
    ESP_LOGI(TAG, "network started, free heap %u", (unsigned)esp_get_free_heap_size());

    int64_t fps_t = now_ms();
    int     frames = 0;
    bool    hold_done = false, ap_was = false;
    while (1) {
        const int64_t t0 = now_ms();
        button_event_t ev;
        while ((ev = button_get(0)) != BUTTON_NONE) {
            if (ev == BUTTON_LEFT || ev == BUTTON_RIGHT || ev == BUTTON_BACK) {
                four_keys_seen();
            }
            if (ev == BUTTON_DOWN || ev == BUTTON_UP) {
                if (!alarm_ringing() && !s_setup_show && !s_info_show && !s_lights_show && !s_alarms_show && !panel_shown() && s_menu < 0 && g_modes[s_mode].on_key) {
                    g_modes[s_mode].on_key(ev);  // games react on the press itself
                }
                continue;
            }
            if (alarm_ringing()) {
                alarm_key(ev == BUTTON_LONG);  // any key stops the alarm, a long OK press snoozes
                continue;
            }
            if (s_setup_show) {
                s_setup_show = false;  // hide the setup card (the hotspot stays open)
                continue;
            }
            if (s_alarms_show) {
                s_alarms_show = alarm_ui_key(ev);  // back: to the menu, on the Alarms card
                continue;
            }
            if (panel_shown()) {
                panel_key(ev);
                continue;
            }
            if (s_lights_show) {
                s_lights_show = lights_ui_key(ev);  // back: to the menu, on the Lights card
                continue;
            }
            if (s_info_show) {
                if (ev != BUTTON_LONG) {  // a long press keeps it: held on to 8 s it opens the Wi-Fi setup
                    s_info_show = false;  // back to the menu, on the Settings card
                }
                continue;
            }
            handle_key(ev);
        }
        /* hold the key 8 s: open the setup hotspot now */
        const uint32_t held = button_held_ms();
        if (held >= 8000 && !hold_done && !(s_mode == MODE_GAMES && s_menu < 0)) {  // not while playing
            hold_done = true;
            wifi_setup_now();
        } else if (held == 0) {
            hold_done = false;
        }
        const bool ap = wifi_ap_active();
        if (ap && !ap_was) {
            s_setup_show = true;  // the hotspot just opened: show how to join it
            s_info_show  = false;
            s_lights_show = false;
            s_alarms_show = false;
            panel_close();
            s_menu       = -1;
        } else if (!ap) {
            s_setup_show = false;
        }
        ap_was = ap;
        alarm_tick();
        static uint8_t flipped = 0xFF;  // the web page's "upside down" switch, applied between frames
        if (flipped != g_set.flip) {
            flipped = g_set.flip;
            lcd_set_flip(flipped);
            s_sent_valid = false;  // the panel shows the old picture turned round: send all of it again
        }
        draw_frame(bufs, t0);
        frames++;
        if (t0 - fps_t >= 10000) {
            ESP_LOGI(TAG, "%.1f fps, draw %lld ms + wait %lld ms per frame, %.1f frames/s changed (sent), free heap %u", frames * 1000.0 / (t0 - fps_t), s_t_draw / 1000 / (frames ? frames : 1), s_t_wait / 1000 / (frames ? frames : 1), s_frames_sent * 1000.0 / (t0 - fps_t), (unsigned)esp_get_free_heap_size());
            fps_t  = t0;
            frames = 0;
            s_t_draw = s_t_wait = 0;
            s_frames_sent       = 0;
        }
        const int64_t spent = now_ms() - t0;
        vTaskDelay(pdMS_TO_TICKS(spent < FRAME_MS ? FRAME_MS - spent : 1));
    }
}
