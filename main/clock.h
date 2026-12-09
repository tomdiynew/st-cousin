#pragma once
#include <stdbool.h>

/* Local time at the city in the settings (UTC from SNTP + g_set.tz_off) */
typedef struct {
    int  y, m, d, wd;  // wd: 0 = Monday
    int  hh, mi, ss;
    long day;          // days since 1970-01-01 (local)
} local_t;

bool clock_local(local_t* t);  // false until the clock is set
