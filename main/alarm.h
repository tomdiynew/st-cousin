#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Alarms (any mode): kept in NVS, edited on the web page (/api/alarms), checked once a second.
 * Ringing: full-screen card + beeps (louder over 30 s), up to 3 min. Short press = stop, long press = snooze. */
#define ALARM_MAX 6

typedef struct {
    uint8_t on;
    uint8_t hh, mi;
    uint8_t days;       // bit 0 = Monday ... bit 6 = Sunday; 0 = once (switches itself off after ringing)
    char    label[24];  // ASCII
} alarm_t;

void alarm_init(void);                     // load from NVS
void alarm_tick(void);                     // call from the main loop
bool alarm_ringing(void);
void alarm_key(bool long_press);           // while ringing: stop or snooze
void alarm_render(int64_t now_ms, uint16_t* strip, int y0, int y1);
bool alarm_next(char* out, int n);         // "Mon 07:30" of the next one, false if none
void alarm_test(void);                     // ring now (web page)

struct httpd_req;
void alarm_register_http(void* server);    // GET/POST /api/alarms
