#pragma once

/* Wi-Fi + a small HTTP API on the LAN, so the board can be updated without USB (tools/push.sh):
 *   GET  /api/info          version, mode, OTA slot, heap, IP (no token)
 *   POST /api/ota           new firmware image (.bin), then restart        (X-Token)
 *   POST /api/part/song     raw MP3 into the "song" partition, then restart (X-Token)
 *   GET  /                  settings page (main/www/index.html), also http://desk-buddy.local
 *   GET/POST /api/settings  settings (settings.h), POST body "key=value&..."   (no token: LAN only)
 *   POST /api/action?do=mode&m=N | replay | restart
 * A freshly updated firmware rolls back to the previous one if it is not online for 15 s within 3 minutes. */
void net_start(int mode);

/* Modes without Wi-Fi (Bluetooth speaker): mark a freshly updated firmware good, so it is not rolled back */
void net_confirm_firmware(void);

/* The board's IP address once connected, else NULL */
const char* net_ip(void);
