/* See cal_data.h */
#include "cal_data.h"

#include <stddef.h>


/* ------------------------------------------------------------------ Gregorian ----------------------------- */

static bool leap_year(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

int cal_days_in_month(int y, int m)
{
    static const int n[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return m == 2 && leap_year(y) ? 29 : n[m - 1];
}

long cal_day_number(int y, int m, int d)  // Howard Hinnant's days_from_civil
{
    y -= m <= 2;
    const long     era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long)doe - 719468;
}

void cal_from_day_number(long z, int* y, int* m, int* d)
{
    z += 719468;
    const long     era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp  = (5 * doy + 2) / 153;
    *d                 = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m                 = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y                 = (int)(yoe + era * 400 + (*m <= 2));
}

int cal_weekday(int y, int m, int d)
{
    const long n = cal_day_number(y, m, d);  // 1970-01-01 was a Thursday (3)
    return (int)(((n % 7) + 7 + 3) % 7);
}

int cal_iso_week(int y, int m, int d)
{
    const long n        = cal_day_number(y, m, d);
    const long thursday = n - cal_weekday(y, m, d) + 3;  // the week belongs to the year of its Thursday
    int        ty, tm, td;
    cal_from_day_number(thursday, &ty, &tm, &td);
    return (int)((thursday - cal_day_number(ty, 1, 1)) / 7 + 1);
}

/* ------------------------------------------------------------------ holidays ------------------------------ */

static long easter(int y)  // anonymous Gregorian algorithm
{
    const int a = y % 19, b = y / 100, c = y % 100, d = b / 4, e = b % 4, f = (b + 8) / 25, g = (b - f + 1) / 3;
    const int h = (19 * a + b - d - g + 15) % 30, i = c / 4, k = c % 4, l = (32 + 2 * e + 2 * i - h - k) % 7;
    const int m = (a + 11 * h + 22 * l) / 451, month = (h + l - 7 * m + 114) / 31, day = (h + l - 7 * m + 114) % 31 + 1;
    return cal_day_number(y, month, day);
}

/* One rule: F = fixed m/d, E = Easter + d days, N = the n-th weekday wd (0 = Monday) of month m, n = -1 the last */
typedef struct {
    char          kind;
    signed char   m, d, wd;
    short         from;  // first year it applies (0 = always)
    const char*   name;
} hol_rule_t;

#define F(m, d, name)       {'F', m, d, 0, 0, name}
#define E(d, name)          {'E', 0, d, 0, 0, name}
#define N(m, n, wd, name)   {'N', m, n, wd, 0, name}
#define END                 {0, 0, 0, 0, 0, NULL}

static const hol_rule_t R_IT[] = {
    F(1, 1, "New Year's Day"), F(1, 6, "Epiphany"), E(0, "Easter"), E(1, "Easter Monday"),
    F(4, 25, "Liberation Day"), F(5, 1, "Labour Day"), F(6, 2, "Republic Day"), F(8, 15, "Ferragosto"),
    {'F', 10, 4, 0, 2026, "St Francis Day"}, F(11, 1, "All Saints' Day"), F(12, 8, "Immaculate Conception"),
    F(12, 25, "Christmas"), F(12, 26, "St Stephen's Day"), END};
static const hol_rule_t R_PT[] = {
    F(1, 1, "New Year's Day"), E(-47, "Carnival"), E(-2, "Good Friday"), E(0, "Easter"), F(4, 25, "Freedom Day"),
    F(5, 1, "Labour Day"), E(60, "Corpus Christi"), F(6, 10, "Portugal Day"), F(8, 15, "Assumption"),
    F(10, 5, "Republic Day"), F(11, 1, "All Saints' Day"), F(12, 1, "Independence Day"),
    F(12, 8, "Immaculate Conception"), F(12, 25, "Christmas"), END};
static const hol_rule_t R_ES[] = {
    F(1, 1, "New Year's Day"), F(1, 6, "Epiphany"), E(-2, "Good Friday"), E(0, "Easter"), F(5, 1, "Labour Day"),
    F(8, 15, "Assumption"), F(10, 12, "National Day"), F(11, 1, "All Saints' Day"), F(12, 6, "Constitution Day"),
    F(12, 8, "Immaculate Conception"), F(12, 25, "Christmas"), END};
static const hol_rule_t R_FR[] = {
    F(1, 1, "New Year's Day"), E(0, "Easter"), E(1, "Easter Monday"), F(5, 1, "Labour Day"), F(5, 8, "Victory Day"),
    E(39, "Ascension"), E(50, "Whit Monday"), F(7, 14, "Bastille Day"), F(8, 15, "Assumption"),
    F(11, 1, "All Saints' Day"), F(11, 11, "Armistice Day"), F(12, 25, "Christmas"), END};
static const hol_rule_t R_DE[] = {
    F(1, 1, "New Year's Day"), E(-2, "Good Friday"), E(0, "Easter"), E(1, "Easter Monday"), F(5, 1, "Labour Day"),
    E(39, "Ascension"), E(50, "Whit Monday"), F(10, 3, "Unity Day"), F(12, 25, "Christmas"),
    F(12, 26, "Boxing Day"), END};
static const hol_rule_t R_UK[] = {
    F(1, 1, "New Year's Day"), E(-2, "Good Friday"), E(0, "Easter"), E(1, "Easter Monday"),
    N(5, 1, 0, "Early May holiday"), N(5, -1, 0, "Spring holiday"), N(8, -1, 0, "Summer holiday"),
    F(12, 25, "Christmas"), F(12, 26, "Boxing Day"), END};
static const hol_rule_t R_US[] = {
    F(1, 1, "New Year's Day"), N(1, 3, 0, "MLK Day"), N(2, 3, 0, "Presidents' Day"), E(0, "Easter"),
    N(5, -1, 0, "Memorial Day"), F(6, 19, "Juneteenth"), F(7, 4, "Independence Day"), N(9, 1, 0, "Labor Day"),
    N(10, 2, 0, "Columbus Day"), F(11, 11, "Veterans Day"), N(11, 4, 3, "Thanksgiving"), F(12, 25, "Christmas"), END};
static const hol_rule_t R_NONE[] = {F(12, 25, "Christmas"), END};

static const hol_rule_t* const RULES[CAL_HOL_COUNT] = {R_NONE, R_IT, R_PT, R_ES, R_FR, R_DE, R_UK, R_US};

const char* cal_country_name(int c)
{
    static const char* const n[CAL_HOL_COUNT] = {"None", "Italy", "Portugal", "Spain", "France", "Germany", "UK", "US"};
    return c >= 0 && c < CAL_HOL_COUNT ? n[c] : "?";
}

static bool rule_hits(const hol_rule_t* r, int y, int m, int d, long n)
{
    if (r->from && y < r->from) {
        return false;
    }
    switch (r->kind) {
    case 'F':
        return r->m == m && r->d == d;
    case 'E':
        return n == easter(y) + r->d;
    case 'N': {
        if (r->m != m || cal_weekday(y, m, d) != r->wd) {
            return false;
        }
        return r->d > 0 ? (d - 1) / 7 + 1 == r->d : d + 7 > cal_days_in_month(y, m);
    }
    }
    return false;
}

const char* cal_holiday(int y, int m, int d, int country, bool* is_public)
{
    if (is_public) {
        *is_public = false;
    }
    const long n = cal_day_number(y, m, d);
    for (const hol_rule_t* r = RULES[country >= 0 && country < CAL_HOL_COUNT ? country : 0]; r->name; r++) {
        if (rule_hits(r, y, m, d, n)) {
            if (is_public) {
                *is_public = country != CAL_HOL_NONE;  // with no country, Christmas is only shown
            }
            return r->name;
        }
    }
    return NULL;
}

const char* cal_next_holiday(int y, int m, int d, int country, int* days)
{
    const long n = cal_day_number(y, m, d);
    for (int k = 0; k < 400; k++) {
        int yy, mm, dd;
        cal_from_day_number(n + k, &yy, &mm, &dd);
        const char* h = cal_holiday(yy, mm, dd, country, NULL);
        if (h) {
            *days = k;
            return h;
        }
    }
    return NULL;
}
