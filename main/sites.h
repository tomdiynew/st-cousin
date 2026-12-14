#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Mode "Sites": a website monitor. Up to SITES_MAX addresses (name + URL, edited on the web page, NVS "sites"),
 * each fetched every g "every" minutes (default 10) while this mode runs: up = an answer below 400, or 401/403
 * (alive, wants a login); a failure is tried once more after 5 s before the site counts as down.
 * A site going down chimes (sound, volume and "also when back up" on the web page) and (option) turns the
 * LED strip red until every site is up again. */
#define SITES_MAX 12
#define SITES_HIST 24  // last checks kept per site (bit 1 = up)

enum { SITE_UNKNOWN, SITE_UP, SITE_DOWN };

typedef struct {
    int     n, up, down;
    int     checking;     // index being checked now, -1 = idle
    int     every_min;
    int64_t checked_ms;   // esp_timer ms when the last round ended, 0 = none yet
    int64_t next_ms;      // when the next round starts
    struct {
        char     name[24];
        char     url[100];
        uint8_t  state;
        int16_t  code;     // last HTTP status, 0 = no answer
        uint16_t ms;       // response time of the last check
        char     err[20];  // why it is down ("No answer", "HTTP 502", ...)
        uint32_t hist;     // bit 0 = newest
        uint8_t  nhist;
        int64_t  since_ms; // in this state since
    } s[SITES_MAX];
} sites_snap_t;

void sites_snapshot(sites_snap_t* out);
void sites_check_now(void);
void sites_start(void);
void sites_register_http(void* srv);  // GET / POST /api/sites

/* screen (sites_ui.c) */
void sites_render(int64_t now_ms, uint16_t* strip, int y0, int y1);
void sites_step(int dir);
void sites_long(void);
/* options (also on the web page); change them, then sites_opts_save() */
typedef struct {
    uint8_t every;  // minutes between checks
    uint8_t led;    // strip red while a site is down
    uint8_t snd;    // 0 off, 1 when a site goes down, 2 also when it is back up
    uint8_t vol;    // 0..100 %
} sites_opts_t;
extern sites_opts_t g_sites_opt;
void sites_opts_save(void);
