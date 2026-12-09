#pragma once
/* Simulator: a tiny stand-in for espressif/qrcode built on the real generator is not available, so the
 * QR is drawn from a fixed pattern (only the layout is checked in the simulator). */
#include <stdint.h>
#include "esp_err.h"
typedef const uint8_t* esp_qrcode_handle_t;
typedef struct { void (*display_func)(esp_qrcode_handle_t); int max_qrcode_version; int qrcode_ecc_level; } esp_qrcode_config_t;
enum { ESP_QRCODE_ECC_LOW };
static inline int  esp_qrcode_get_size(esp_qrcode_handle_t q) { return 25; }
static inline int  esp_qrcode_get_module(esp_qrcode_handle_t q, int x, int y)
{
    const int f = (x < 7 && y < 7) || (x > 17 && y < 7) || (x < 7 && y > 17);  // finder squares
    if (f) { const int cx = x > 17 ? x - 18 : x, cy = y > 17 ? y - 18 : y; return cx == 0 || cy == 0 || cx == 6 || cy == 6 || (cx > 1 && cx < 5 && cy > 1 && cy < 5); }
    return ((x * 7 + y * 13 + x * y) % 5) < 2;
}
static inline esp_err_t esp_qrcode_generate(esp_qrcode_config_t* c, const char* t) { c->display_func((esp_qrcode_handle_t)t); return 0; }
