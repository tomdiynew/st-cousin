/*
 * Desk buddy: classic ESP32 + 1.50" 240x280 GC9306, one key (BOOT), five modes (README).
 *
 *  - Boot: the mode saved in NVS (first boot: 1 Christmas) starts.
 *  - Short press: overlay with the next mode; more presses within SWITCH_MS go further. SWITCH_MS after the last
 *    press the choice is saved to NVS and the chip restarts into it (one radio stack per boot, no PSRAM).
 *  - Long press (>= 1 s): the mode's own action; during the overlay it cancels the switch.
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
#include "screen.h"
#include "ui.h"

static const char* TAG = "buddy";

#define W SCR_W
#define H SCR_H

#define LINES_PER_CHUNK   40
#define MAX_TRANSFER_SIZE (W * LINES_PER_CHUNK * sizeof(uint16_t))
#define SWITCH_MS         1200
#define FRAME_MS          33

static esp_lcd_panel_handle_t    s_panel;
static esp_lcd_panel_io_handle_t s_io;
static SemaphoreHandle_t         s_trans_done;

static int     s_mode;          // running mode
static int     s_target = -1;   // mode chosen in the overlay, -1 = no overlay
static int64_t s_switch_at;     // ms: when the overlay commits

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static bool on_trans_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t* edata, void* user_ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_trans_done, &woken);
    return woken == pdTRUE;
}

static int load_mode(void)
{
    nvs_handle_t h;
    uint8_t      m = MODE_XMAS;
    if (nvs_open("buddy", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, "mode", &m);
        nvs_close(h);
    }
    return m < MODE_COUNT ? m : MODE_XMAS;
}

static void save_mode(int m)
{
    nvs_handle_t h;
    if (nvs_open("buddy", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "mode", (uint8_t)m);
        nvs_commit(h);
        nvs_close(h);
    }
}

/* Mode-switch overlay: big name of the target mode, one dot per mode, a bar running out until the switch */
static void overlay_render(int64_t now, uint16_t* strip, int y0, int y1)
{
    const mode_def_t* d = &g_modes[s_target];
    ui_dim_rrect(0, 0, W, H, 0, strip, y0, y1);
    ui_rrect(20, 40, W - 40, H - 80, 18, UI_RGB(24, 26, 34), strip, y0, y1);
    ui_rrect(20, 40, W - 40, 8, 4, d->accent, strip, y0, y1);
    char num[12];
    snprintf(num, sizeof num, "%d", s_target + 1);
    ui_text_center(&ui_font_xl, num, W / 2, 82, d->accent, strip, y0, y1);
    ui_text_center(&ui_font_l, d->title, W / 2, 124, UI_RGB(255, 255, 255), strip, y0, y1);
    for (int i = 0; i < MODE_COUNT; i++) {
        const int cx = W / 2 + (i * 2 - (MODE_COUNT - 1)) * 12;
        ui_rrect(cx - 5, 150, 10, 10, 5, i == s_target ? d->accent : UI_RGB(70, 74, 84), strip, y0, y1);
    }
    const int left = (int)(s_switch_at - now);
    const int bw   = (W - 80) * (left > 0 ? left : 0) / SWITCH_MS;
    gfx_rect(40, 172, W - 80, 3, UI_RGB(50, 54, 64), strip, y0, y1);
    gfx_rect(40, 172, bw, 3, d->accent, strip, y0, y1);
    ui_text_center(&ui_font_s, s_target == s_mode ? "Short press: next mode" : "Release: switching in 1 s", W / 2, 186,
                   UI_RGB(150, 154, 162), strip, y0, y1);
}

static void draw_frame(uint16_t* bufs[2], int64_t now)
{
    int  cur     = 0;
    bool pending = false;
    for (int y0 = 0; y0 < H; y0 += LINES_PER_CHUNK) {
        const int y1 = y0 + LINES_PER_CHUNK < H ? y0 + LINES_PER_CHUNK : H;
        g_modes[s_mode].render(now, bufs[cur], y0, y1);
        if (s_target >= 0) {
            overlay_render(now, bufs[cur], y0, y1);
        }
        if (pending) {
            xSemaphoreTake(s_trans_done, portMAX_DELAY);
        }
        esp_lcd_panel_draw_bitmap(s_panel, 0, y0, W, y1, bufs[cur]);
        pending = true;
        cur ^= 1;
    }
    xSemaphoreTake(s_trans_done, portMAX_DELAY);
}

static void handle_key(button_event_t ev, int64_t now)
{
    if (ev == BUTTON_SHORT || ev == BUTTON_DOUBLE) {
        const int step = ev == BUTTON_DOUBLE ? 2 : 1;
        s_target       = ((s_target < 0 ? s_mode : s_target) + step) % MODE_COUNT;
        s_switch_at    = now + SWITCH_MS;
        ESP_LOGI(TAG, "switch -> %d %s?", s_target + 1, g_modes[s_target].name);
    } else if (ev == BUTTON_LONG) {
        if (s_target >= 0) {
            s_target = -1;  // cancel the switch
            ESP_LOGI(TAG, "switch cancelled");
        } else if (g_modes[s_mode].on_long) {
            g_modes[s_mode].on_long();
        }
    }
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    s_mode = load_mode();
    ESP_LOGI(TAG, "mode %d %s (reset reason %d)", s_mode + 1, g_modes[s_mode].name, esp_reset_reason());

    gpio_reset_pin(BOARD_LED);
    gpio_set_direction(BOARD_LED, GPIO_MODE_OUTPUT);
    gpio_set_level(BOARD_LED, 1);

    ESP_ERROR_CHECK(lcd_init(&s_panel, &s_io, MAX_TRANSFER_SIZE));
    s_trans_done      = xSemaphoreCreateBinary();
    uint16_t* bufs[2] = {heap_caps_malloc(MAX_TRANSFER_SIZE, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL),
                         heap_caps_malloc(MAX_TRANSFER_SIZE, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)};
    assert(s_trans_done && bufs[0] && bufs[1]);
    const esp_lcd_panel_io_callbacks_t cbs = {.on_color_trans_done = on_trans_done};
    ESP_ERROR_CHECK(esp_lcd_panel_io_register_event_callbacks(s_io, &cbs, NULL));

    if (g_modes[s_mode].start) {
        g_modes[s_mode].start();
    }
    draw_frame(bufs, now_ms());
    lcd_backlight(true);
    gpio_set_level(BOARD_LED, 0);
    button_init();
    button_flush();  // ignore a BOOT key still held from the reset
    ESP_LOGI(TAG, "ready, free heap %u", (unsigned)esp_get_free_heap_size());

    int64_t fps_t = now_ms();
    int     frames = 0;
    while (1) {
        const int64_t t0 = now_ms();
        button_event_t ev;
        while ((ev = button_get(0)) != BUTTON_NONE) {
            handle_key(ev, t0);
        }
        if (s_target >= 0 && t0 >= s_switch_at) {
            if (s_target == s_mode) {
                s_target = -1;  // went round to the same mode: nothing to do
            } else {
                ESP_LOGI(TAG, "restarting into mode %d %s", s_target + 1, g_modes[s_target].name);
                save_mode(s_target);
                lcd_backlight(false);
                esp_restart();
            }
        }
        draw_frame(bufs, t0);
        frames++;
        if (t0 - fps_t >= 10000) {
            ESP_LOGI(TAG, "%.1f fps, free heap %u", frames * 1000.0 / (t0 - fps_t), (unsigned)esp_get_free_heap_size());
            fps_t  = t0;
            frames = 0;
        }
        const int64_t spent = now_ms() - t0;
        vTaskDelay(pdMS_TO_TICKS(spent < FRAME_MS ? FRAME_MS - spent : 1));
    }
}
