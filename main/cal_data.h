#pragma once
#include <stdbool.h>

/* Calendar arithmetic, no hardware: Gregorian helpers and public holidays by country. */

int  cal_days_in_month(int y, int m);
int  cal_weekday(int y, int m, int d);        // 0 = Monday ... 6 = Sunday
int  cal_iso_week(int y, int m, int d);
long cal_day_number(int y, int m, int d);     // days since 1970-01-01
void cal_from_day_number(long n, int* y, int* m, int* d);

/* Holidays: the public holidays of one country (CAL_HOL_*; NONE still shows Christmas) */
enum { CAL_HOL_NONE, CAL_HOL_IT, CAL_HOL_PT, CAL_HOL_ES, CAL_HOL_FR, CAL_HOL_DE, CAL_HOL_UK, CAL_HOL_US, CAL_HOL_COUNT };
const char* cal_country_name(int c);

/* Name of the holiday on that day, or NULL; *is_public = a day off in that country */
const char* cal_holiday(int y, int m, int d, int country, bool* is_public);

/* The next holiday from (y,m,d) on, within 400 days: its name and how many days away (0 = today) */
const char* cal_next_holiday(int y, int m, int d, int country, int* days);
