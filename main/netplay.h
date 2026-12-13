#pragma once
#include <stdbool.h>

#include "esp_http_server.h"

/* LAN music: plays tracks from the music server on a computer (tools/music/server.py, address in g_set.music_srv),
 * any mode. The page (tab Music) lists the server's songs and sends GET/POST /api/music.
 * While it plays, the Christmas song waits; alarms and chimes interrupt it like they interrupt the song. */
bool netplay_busy(void);                          // a track is playing, buffering or paused
void netplay_register_http(httpd_handle_t srv);   // GET /api/music (state), POST /api/music (commands)
void netplay_stop_wait(void);                     // stop and give the memory back (before an update: it needs ~30 KB)
