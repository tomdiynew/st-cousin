#pragma once
#include <stdbool.h>

#include "esp_http_server.h"

/* Wi-Fi with setup from the phone (no networks in the firmware):
 *  - up to WIFI_MAX networks remembered in NVS ("wifi"/"nets"); at boot the first set comes from secrets.h,
 *  - joins whichever is in range; if none works for WIFI_AP_AFTER_S, it opens its own open hotspot WIFI_AP_SSID
 *    with a captive portal (every DNS name → 192.168.4.1, the phone pops up the settings page), and keeps trying,
 *  - the page adds a network (tried first, kept only if it connects; else back to the old one) or forgets one,
 *  - hold the key 8 s (or POST /api/action?do=setup) to open the hotspot at once. */
#define WIFI_AP_SSID     "st-cousin"
#define WIFI_MAX         5
#define WIFI_AP_AFTER_S  60

void        wifi_start(void);
const char* wifi_ip(void);        // the address on the home network, NULL while offline
bool        wifi_ap_active(void); // own hotspot open
void        wifi_setup_now(void); // open the hotspot now (10 minutes, or until a network was added)
void        wifi_register_http(httpd_handle_t srv);  // /api/wifi, /api/wifi/scan, /api/wifi/add, /api/wifi/forget
