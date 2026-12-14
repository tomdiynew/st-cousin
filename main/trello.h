#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Mode "Trello": counts the open cards of one Trello board - all of them (minus the "done" lists), those in
 * QA / review lists and those in development lists - and shows them on the screen.
 * The board fetches https://api.trello.com itself every 5 minutes, only while this mode runs (TLS needs ~40 KB).
 * Settings (NVS namespace "trello", web page tab Trello, POST /api/trello): API key, token (write-only: never sent
 * back), board (short link or URL), and the comma-separated words that sort a list into QA / dev / done
 * (case-insensitive, part of the list name; done is checked first, then QA, then dev). */
#define TRELLO_MAX_LISTS 24

enum { TR_KIND_OTHER, TR_KIND_QA, TR_KIND_DEV, TR_KIND_DONE };
enum { TR_NOCFG, TR_WAIT, TR_OK, TR_ERR };  // not set up / first fetch running or no Wi-Fi / fresh data / last fetch failed

typedef struct {
    int     state;
    char    err[48];   // why the last fetch failed (TR_ERR; older counts may still be shown)
    char    board[40]; // board name (ASCII)
    bool    have;      // the counts below came from a fetch
    int     total, qa, dev;
    int     nlists;
    struct {
        char    name[28];
        int     n;
        uint8_t kind;
    } lists[TRELLO_MAX_LISTS];
    int64_t updated_ms;  // esp_timer ms of the last good fetch
} trello_snap_t;

void trello_snapshot(trello_snap_t* out);  // copy of the latest state
void trello_refresh(void);                 // fetch now (no-op outside the mode)
void trello_start(void);                   // mode start: begins fetching
void trello_register_http(void* srv);      // GET / POST /api/trello

/* screen side (trello_ui.c) */
void trello_render(int64_t now_ms, uint16_t* strip, int y0, int y1);
void trello_step(int dir);
void trello_long(void);
