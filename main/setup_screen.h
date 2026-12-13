#pragma once
#include <stdint.h>

/* Full-screen Wi-Fi setup card while the board's own hotspot is open: QR code (the phone camera joins
 * the open hotspot WIFI_AP_SSID) and the steps. */
void setup_screen_render(uint16_t* strip, int y0, int y1);

/* Menu card "Settings": QR code + address of the settings web page */
void settings_screen_render(uint32_t held_ms, uint16_t* strip, int y0, int y1);  // held_ms: OK held for (8 s = Wi-Fi setup)
