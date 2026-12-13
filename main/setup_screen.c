/* See setup_screen.h */
#include "setup_screen.h"

#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "qrcode.h"
#include "screen.h"
#include "ui.h"
#include "wifi.h"

#define QR_MAX 33  // version 4; "WIFI:S:st-cousin;T:nopass;;" needs version 2 (25 modules)

static uint8_t s_qr[QR_MAX][QR_MAX];
static int     s_n;
static char    s_text[48];  // what s_qr holds

static void grab(esp_qrcode_handle_t q)
{
    s_n = esp_qrcode_get_size(q);
    if (s_n > QR_MAX) {
        s_n = 0;
        return;
    }
    for (int y = 0; y < s_n; y++) {
        for (int x = 0; x < s_n; x++) {
            s_qr[y][x] = esp_qrcode_get_module(q, x, y);
        }
    }
}

/* Background, accent bar and a QR code of `text` on the left */
static void qr_card(const char* text, uint16_t acc, uint16_t* strip, int y0, int y1)
{
    if (strcmp(text, s_text)) {
        snprintf(s_text, sizeof s_text, "%s", text);
        s_n                     = 0;
        esp_qrcode_config_t cfg = {.display_func = grab, .max_qrcode_version = 4, .qrcode_ecc_level = ESP_QRCODE_ECC_LOW};
        esp_qrcode_generate(&cfg, s_text);
    }
    const uint16_t bg = UI_RGB(14, 16, 22), white = UI_RGB(255, 255, 255), black = UI_RGB(0, 0, 0);
    for (int i = 0; i < SCR_W * (y1 - y0); i++) {
        strip[i] = bg;
    }
    gfx_rect(0, 0, SCR_W, 6, acc, strip, y0, y1);
    if (s_n && s_n <= 25) {
        const int m = 5, quiet = 2, side = (s_n + 2 * quiet) * m;  // 145 px for version 2
        const int qx = 12, qy = (SCR_H - side) / 2 + 3;
        ui_rrect(qx, qy, side, side, 6, white, strip, y0, y1);
        for (int y = 0; y < s_n; y++) {
            const int py = qy + (y + quiet) * m;
            if (py + m <= y0 || py >= y1) {
                continue;
            }
            for (int x = 0; x < s_n; x++) {
                if (s_qr[y][x]) {
                    gfx_rect(qx + (x + quiet) * m, py, m, m, black, strip, y0, y1);
                }
            }
        }
    }
}

void setup_screen_render(uint16_t* strip, int y0, int y1)
{
    const uint16_t txt = UI_RGB(235, 235, 235), dim = UI_RGB(140, 144, 152), acc = UI_RGB(60, 160, 255);
    qr_card("WIFI:S:" WIFI_AP_SSID ";T:nopass;;", acc, strip, y0, y1);
    const int tx = 168;
    ui_text(&ui_font_m, "Wi-Fi setup", tx, 30, txt, strip, y0, y1);
    ui_text(&ui_font_s, "1. Scan with the", tx, 68, dim, strip, y0, y1);
    ui_text(&ui_font_s, "phone camera, or", tx, 86, dim, strip, y0, y1);
    ui_text(&ui_font_s, "join Wi-Fi:", tx, 104, dim, strip, y0, y1);
    ui_text(&ui_font_m, WIFI_AP_SSID, tx, 124, acc, strip, y0, y1);
    ui_text(&ui_font_s, "2. The setup page", tx, 160, dim, strip, y0, y1);
    ui_text(&ui_font_s, "opens by itself", tx, 178, dim, strip, y0, y1);
    ui_text(&ui_font_s, "(or 192.168.4.1)", tx, 196, dim, strip, y0, y1);
}

void settings_screen_render(uint32_t held_ms, uint16_t* strip, int y0, int y1)
{
    const uint16_t txt = UI_RGB(235, 235, 235), dim = UI_RGB(140, 144, 152), acc = UI_RGB(255, 170, 60);
    const char*    ip  = wifi_ip();
    char           url[40];
    snprintf(url, sizeof url, "http://%s/", ip ? ip : "st-cousin.local");
    qr_card(url, acc, strip, y0, y1);
    const int tx = 168;
    ui_text(&ui_font_m, "Settings", tx, 30, txt, strip, y0, y1);
    if (held_ms >= 600) {  // holding OK: progress to the Wi-Fi setup
        const int  w = SCR_W - tx - 14, fill = (int)(w * (held_ms > 8000 ? 8000 : held_ms) / 8000);
        char       b[24];
        snprintf(b, sizeof b, "Keep holding: %lu s", (unsigned long)((8000 - (held_ms > 8000 ? 8000 : held_ms) + 999) / 1000));
        ui_text(&ui_font_s, "Wi-Fi setup", tx, 80, txt, strip, y0, y1);
        ui_rrect(tx, 110, w, 14, 7, UI_RGB(50, 54, 66), strip, y0, y1);
        if (fill > 14) {
            ui_rrect(tx, 110, fill, 14, 7, acc, strip, y0, y1);
        }
        ui_text(&ui_font_s, b, tx, 140, dim, strip, y0, y1);
        return;
    }
    if (!ip) {
        ui_text(&ui_font_s, "Not on Wi-Fi.", tx, 68, dim, strip, y0, y1);
    } else {
        ui_text(&ui_font_s, "Scan with the", tx, 68, dim, strip, y0, y1);
        ui_text(&ui_font_s, "phone camera,", tx, 86, dim, strip, y0, y1);
        ui_text(&ui_font_s, "or open:", tx, 104, dim, strip, y0, y1);
        ui_text(&ui_font_s, "st-cousin.local", tx, 128, acc, strip, y0, y1);
        ui_text(&ui_font_s, ip, tx, 148, acc, strip, y0, y1);
        ui_text(&ui_font_s, "(same Wi-Fi)", tx, 166, dim, strip, y0, y1);
    }
    ui_text(&ui_font_s, "Hold OK 8 s:", tx, 188, dim, strip, y0, y1);
    ui_text(&ui_font_s, "new Wi-Fi", tx, 206, dim, strip, y0, y1);
    ui_text(&ui_font_s, "Other key: back", tx, 228, dim, strip, y0, y1);
}
