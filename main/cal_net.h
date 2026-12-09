#pragma once
#include <stdbool.h>
#include <time.h>

/* Calendar mode, network side: SNTP time and the Open-Meteo forecast for the city in g_set (every 30 min, at once
 * after the city changes). No API key; plain HTTP. */
#define CAL_DAYS 5

typedef struct {
    bool   ok;               // there is a forecast
    time_t at;               // when it was fetched (UTC)
    float  now_t;            // current temperature, Celsius
    int    now_code;         // current WMO weather code
    int    code[CAL_DAYS];   // daily: [0] = today at the city
    float  hi[CAL_DAYS], lo[CAL_DAYS];
    int    pop[CAL_DAYS];    // max chance of rain %, -1 = unknown
} cal_weather_t;

void cal_net_start(void);
bool cal_weather_get(cal_weather_t* out);  // copy of the latest forecast; false if none yet
bool cal_time_now(time_t* utc);            // false until SNTP has set the clock
