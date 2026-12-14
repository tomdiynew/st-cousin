#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Mode "Trello": counts the open cards of one Trello board - all of them (minus the "done" lists), those in
 * QA / review lists and those in development lists - and shows them on the screen.
 * The board fetches https://api.trello.com itself every 5 minutes, only while this mode runs (TLS needs ~40 KB).
 * Settings (NVS namespace "trello", web page tab Trello, POST /api/trello): API key, token (write-only: never sent
 * back), board (short link or URL), and per kind the comma-separated words that sort a list into it
 * (case-insensitive, part of the list name). */
#define TRELLO_MAX_LISTS 24

/* where a list sits in the flow; sorted by words in its name, checked in this order:
 * delivered, release, passed, qa, review, dev, todo (so "QA Review" is QA and "Code Review" is review) */
enum { TR_KIND_OTHER, TR_KIND_TODO, TR_KIND_DEV, TR_KIND_REVIEW, TR_KIND_QA, TR_KIND_PASSED, TR_KIND_RELEASE,
       TR_KIND_DELIVERED, TR_KIND_COUNT };
#define TRELLO_QA_CARDS 8
#define TRELLO_WATCH    4  // cards to watch closely (their links on the web page), fetched every minute
enum { TR_NOCFG, TR_WAIT, TR_OK, TR_ERR };  // not set up / first fetch running or no Wi-Fi / fresh data / last fetch failed

typedef struct {
    int     state;
    char    err[48];   // why the last fetch failed (TR_ERR; older counts may still be shown)
    char    board[40]; // board name (ASCII)
    bool    have;      // the counts below came from a fetch
    int     total, qa, dev;             // open (not delivered), in QA, in development
    int     kind_n[TR_KIND_COUNT];      // cards per kind
    int     ship_this, ship_last;       // cards in "Delivered <this month>" / last month's list, -1 = no such list
    int     qa_oldest_d, qa_stale;      // QA: days since the oldest card last moved; cards waiting 3 days or more
    int     nqa;                        // the QA queue, oldest first (names from GET lists/<id>/cards)
    struct {
        char    name[56];
        int16_t age_d;
    } qa_cards[TRELLO_QA_CARDS];
    int     nw;                         // watched cards
    struct {
        char    id[12];                 // short link from the card's URL
        char    name[72];
        char    list[28];               // the list it is in now
        uint8_t kind;                   // TR_KIND_* of that list
        int16_t age_d;                  // days since it last changed, -1 = unknown
        char    due[11];                // "2026-12-18" or ""
        bool    due_done, closed;
        char    act[2][96];             // latest activity, newest first ("Anna moved it to QA Review")
        int64_t act_t[2];               // when (UTC seconds), 0 = none
        char    err[24];                // "Card not found" ...
    } w[TRELLO_WATCH];
    uint32_t moved_seq;                 // +1 each time a watched card moves to another list
    int      moved_idx;                 // ... which one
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
