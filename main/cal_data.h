#pragma once
#include <stdbool.h>

/* Calendar arithmetic, no hardware: Gregorian helpers, the Chinese lunar date (1950-2098), the 24 solar terms
 * (computed from the Sun's longitude, China time like the published tables) and holidays. */

int  cal_days_in_month(int y, int m);
int  cal_weekday(int y, int m, int d);        // 0 = Monday ... 6 = Sunday
int  cal_iso_week(int y, int m, int d);
long cal_day_number(int y, int m, int d);     // days since 1970-01-01
void cal_from_day_number(long n, int* y, int* m, int* d);

typedef struct {
    int  year, month, day;  // lunar year (as the Gregorian year it starts in), month 1-12, day 1-30
    bool leap;              // a leap (repeated) month
} lunar_t;

bool        lunar_from_solar(int y, int m, int d, lunar_t* out);  // false outside 1950-2098
const char* lunar_animal(int lunar_year);                         // "Horse"

/* The solar term in force on that day (the last one that began on or before it): index 0 = Spring Equinox
 * (0 degrees) ... 17 = Major Snow (255) ...; *days_ago = 0 on the day it begins */
int         solar_term(int y, int m, int d, int* days_ago);
const char* solar_term_name(int i);

/* Holidays: the public holidays of one country (CAL_HOL_*; NONE still shows Christmas), and with `chinese` the
 * Chinese festivals (New Year, Lantern, Qingming, Dragon Boat, Mid-Autumn) */
enum { CAL_HOL_NONE, CAL_HOL_IT, CAL_HOL_PT, CAL_HOL_ES, CAL_HOL_FR, CAL_HOL_DE, CAL_HOL_UK, CAL_HOL_US, CAL_HOL_COUNT };
const char* cal_country_name(int c);

/* Name of the holiday on that day, or NULL; *is_public = a day off in that country */
const char* cal_holiday(int y, int m, int d, int country, bool chinese, bool* is_public);

/* The next holiday from (y,m,d) on, within 400 days: its name and how many days away (0 = today) */
const char* cal_next_holiday(int y, int m, int d, int country, bool chinese, int* days);
