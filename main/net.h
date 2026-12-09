#pragma once

/* Wi-Fi + a small HTTP API on the LAN, so the board can be updated without USB (tools/push.sh):
 *   GET  /api/info          version, mode, OTA slot, heap, IP (no token)
 *   POST /api/ota           new firmware image (.bin), then restart        (X-Token)
 *   POST /api/part/song     raw MP3 into the "song" partition, then restart (X-Token)
 * A freshly updated firmware rolls back to the previous one if it is not online for 15 s within 3 minutes. */
void net_start(int mode);

/* Modes without Wi-Fi (Bluetooth speaker): mark a freshly updated firmware good, so it is not rolled back */
void net_confirm_firmware(void);
